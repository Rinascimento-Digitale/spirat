package hub

import (
	"crypto/subtle"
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

const MaxTrackedDevices = 4096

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
	mu               sync.RWMutex
	tokens           map[string]string
	allowInsecureDev bool
	devs             map[string]*deviceEntry
}

func New(allowedTokens map[string]string, allowInsecureDev ...bool) *Hub {
	t := make(map[string]string, len(allowedTokens))
	for k, v := range allowedTokens {
		t[k] = v
	}
	insecure := false
	if len(allowInsecureDev) > 0 {
		insecure = allowInsecureDev[0]
	}
	return &Hub{
		tokens:           t,
		allowInsecureDev: insecure,
		devs:             make(map[string]*deviceEntry),
	}
}

func constantTimeEquals(a, b string) bool {
	if len(a) == 0 || len(a) != len(b) {
		return false
	}
	return subtle.ConstantTimeCompare([]byte(a), []byte(b)) == 1
}

func (h *Hub) Authorize(deviceID, token string) error {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if len(h.tokens) == 0 {
		if h.allowInsecureDev {
			return nil
		}
		return ErrUnauthorized
	}
	expected, ok := h.tokens[deviceID]
	if !ok || !constantTimeEquals(expected, token) {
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

	entry, ok := h.devs[deviceID]
	if !ok {
		if len(h.devs) >= MaxTrackedDevices {
			return nil, errors.New("device registry full")
		}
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
	ch := make(chan []byte, 16)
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

// UpdateState updates state only if ch matches the currently active connection (prevents stale socket clobber).
func (h *Hub) UpdateState(deviceID string, ch <-chan []byte, st DeviceState) bool {
	h.mu.Lock()
	defer h.mu.Unlock()
	entry, ok := h.devs[deviceID]
	if !ok || (ch != nil && entry.sendCh != ch) {
		return false
	}
	st.DeviceID = deviceID
	st.Online = entry.sendCh != nil
	st.LastSeen = time.Now().UTC()
	entry.state = st
	return true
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
	defer h.mu.RUnlock()

	entry, ok := h.devs[deviceID]
	if !ok {
		return ErrDeviceNotFound
	}
	if entry.sendCh == nil {
		return ErrDeviceOffline
	}
	select {
	case entry.sendCh <- payload:
		return nil
	default:
		return errors.New("device command queue full")
	}
}
