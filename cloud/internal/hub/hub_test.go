package hub

import (
	"encoding/json"
	"errors"
	"testing"
)

func TestHubConnectUpdateAndCommand(t *testing.T) {
	h := New(map[string]string{"spirat-01": "secret-123"})

	if _, err := h.Connect("spirat-01", "wrong"); !errors.Is(err, ErrUnauthorized) {
		t.Fatalf("expected ErrUnauthorized, got %v", err)
	}

	ch, err := h.Connect("spirat-01", "secret-123")
	if err != nil {
		t.Fatalf("connect failed: %v", err)
	}

	h.UpdateState("spirat-01", DeviceState{
		Driver:      "mitsubishi_cn105",
		Connected:   true,
		Power:       true,
		Mode:        "cool",
		TargetTempC: 23.5,
		RoomTempC:   25.0,
		Fan:         "medium",
		Vane:        "auto",
	})

	devs := h.ListDevices()
	if len(devs) != 1 || !devs[0].Online || devs[0].TargetTempC != 23.5 {
		t.Fatalf("unexpected device list: %+v", devs)
	}

	temp := 22.0
	if err := h.SendCommand("spirat-01", Command{TargetTempC: &temp}); err != nil {
		t.Fatalf("send command failed: %v", err)
	}

	raw := <-ch
	var got Command
	if err := json.Unmarshal(raw, &got); err != nil {
		t.Fatalf("unmarshal command: %v", err)
	}
	if got.TargetTempC == nil || *got.TargetTempC != 22.0 {
		t.Fatalf("unexpected command payload: %s", string(raw))
	}

	h.Disconnect("spirat-01", ch)
	if err := h.SendCommand("spirat-01", Command{TargetTempC: &temp}); !errors.Is(err, ErrDeviceOffline) {
		t.Fatalf("expected ErrDeviceOffline after disconnect, got %v", err)
	}
}
