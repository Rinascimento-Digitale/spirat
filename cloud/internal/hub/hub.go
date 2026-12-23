package hub

import (
	"encoding/json"
	"errors"
	"sort"
	"sync"
	"time"
)

var (
	ErrDeviceNotFound = errors.New("device not found")
	ErrDeviceOffline  = errors.New("device offline")
	ErrUnauthorized   = errors.New("unauthorized device token")
)

type DeviceState struct {
	DeviceID    string    `json:"device_id"`
	Driver      string    `json:"driver"`
	Connected   bool      `json:"connected"`
	Online      bool      `json:"online"`
	Power       bool      `json:"power"`
	Mode        string    `json:"mode"`
	TargetTempC float64   `json:"target_temp_c"`
	RoomTempC   float64   `json:"room_temp_c"`
	Fan         string    `json:"fan"`
	Vane        string    `json:"vane"`
	LastSeen    time.Time `json:"last_seen"`
}

type Command struct {
	Power       *bool    `json:"power,omitempty"`
	Mode        *string  `json:"mode,omitempty"`
	TargetTempC *float64 `json:"target_temp_c,omitempty"`
	Fan         *string  `json:"fan,omitempty"`
	Vane        *string  `json:"vane,omitempty"`
}

type deviceEntry struct {
	state  DeviceState
	sendCh chan []byte
}

type Hub struct {
	mu     sync.RWMutex
	tokens map[string]string // device_id -> token; empty map means open dev mode
	devs   map[string]*deviceEntry
}

func New(allowedTokens map[string]string) *Hub {
	t := make(map[string]string, len(allowedTokens))
	for k, v := range allowedTokens {
		t[k] = v
	}
	return &Hub{
		tokens: t,
		devs:   make(map[string]*deviceEntry),
	}
}

func (h *Hub) Authorize(deviceID, token string) error {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if len(h.tokens) == 0 {
		return nil
	}
	expected, ok := h.tokens[deviceID]
	if !ok || expected != token {
		return ErrUnauthorized
	}
	return nil
}

func (h *Hub) Connect(deviceID, token string) (<-chan []byte, error) {
	if err := h.Authorize(deviceID, token); err != nil {
		return nil, err
	}
	h.mu.Lock()
	defer h.mu.Unlock()

	ch := make(chan []byte, 16)
	entry, ok := h.devs[deviceID]
	if !ok {
		entry = &deviceEntry{
			state: DeviceState{
				DeviceID: deviceID,
				Mode:     "off",
				Fan:      "auto",
				Vane:     "auto",
			},
		}
		h.devs[deviceID] = entry
	} else if entry.sendCh != nil {
		close(entry.sendCh)
	}
	entry.sendCh = ch
	entry.state.Online = true
	entry.state.LastSeen = time.Now().UTC()
	return ch, nil
}

func (h *Hub) Disconnect(deviceID string, ch <-chan []byte) {
	h.mu.Lock()
	defer h.mu.Unlock()
	entry, ok := h.devs[deviceID]
	if !ok || entry.sendCh != ch {
		return
	}
	close(entry.sendCh)
	entry.sendCh = nil
	entry.state.Online = false
	entry.state.LastSeen = time.Now().UTC()
}

func (h *Hub) UpdateState(deviceID string, st DeviceState) {
	h.mu.Lock()
	defer h.mu.Unlock()
	entry, ok := h.devs[deviceID]
	if !ok {
		entry = &deviceEntry{}
		h.devs[deviceID] = entry
	}
	st.DeviceID = deviceID
	st.Online = entry.sendCh != nil
	st.LastSeen = time.Now().UTC()
	entry.state = st
}

func (h *Hub) ListDevices() []DeviceState {
	h.mu.RLock()
	defer h.mu.RUnlock()
	out := make([]DeviceState, 0, len(h.devs))
	for _, e := range h.devs {
		out = append(out, e.state)
	}
	sort.Slice(out, func(i, j int) bool {
		return out[i].DeviceID < out[j].DeviceID
	})
	return out
}

func (h *Hub) SendCommand(deviceID string, cmd Command) error {
	payload, err := json.Marshal(cmd)
	if err != nil {
		return err
	}
	h.mu.RLock()
	entry, ok := h.devs[deviceID]
	if !ok {
		h.mu.RUnlock()
		return ErrDeviceNotFound
	}
	ch := entry.sendCh
	if ch == nil {
		h.mu.RUnlock()
		return ErrDeviceOffline
	}
	select {
	case ch <- payload:
		h.mu.RUnlock()
		return nil
	default:
		h.mu.RUnlock()
		return errors.New("device command queue full")
	}
}
