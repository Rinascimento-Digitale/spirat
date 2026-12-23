package hub

import (
	"encoding/json"
	"errors"
	"testing"
)

func TestHubConnectUpdateReconnectAndCommand(t *testing.T) {
	// Closed by default when no tokens and allowInsecureDev=false
	closedHub := New(nil)
	if _, err := closedHub.Connect("spirat-01", "any"); !errors.Is(err, ErrUnauthorized) {
		t.Fatalf("expected ErrUnauthorized when tokens empty and insecure dev disabled, got %v", err)
	}

	h := New(map[string]string{"spirat-01": "secret-123"})

	if _, err := h.Connect("spirat-01", "wrong"); !errors.Is(err, ErrUnauthorized) {
		t.Fatalf("expected ErrUnauthorized, got %v", err)
	}

	ch1, err := h.Connect("spirat-01", "secret-123")
	if err != nil {
		t.Fatalf("connect failed: %v", err)
	}

	if !h.UpdateState("spirat-01", ch1, DeviceState{
		Driver:      "mitsubishi_cn105",
		Connected:   true,
		Power:       true,
		Mode:        "cool",
		TargetTempC: 23.5,
		RoomTempC:   25.0,
		Fan:         "medium",
		Vane:        "auto",
	}) {
		t.Fatal("expected UpdateState on active connection to succeed")
	}

	// Simulate reconnect: ch1 must be closed and stale updates from ch1 must be rejected
	ch2, err := h.Connect("spirat-01", "secret-123")
	if err != nil {
		t.Fatalf("reconnect failed: %v", err)
	}
	if _, open := <-ch1; open {
		t.Fatal("expected superseded sendCh ch1 to be closed on reconnect")
	}
	if h.UpdateState("spirat-01", ch1, DeviceState{Mode: "heat", TargetTempC: 30.0}) {
		t.Fatal("expected stale connection ch1 UpdateState to be rejected")
	}

	devs := h.ListDevices()
	if len(devs) != 1 || !devs[0].Online || devs[0].TargetTempC != 23.5 {
		t.Fatalf("unexpected device list: %+v", devs)
	}

	temp := 22.0
	if err := h.SendCommand("spirat-01", Command{TargetTempC: &temp}); err != nil {
		t.Fatalf("send command failed: %v", err)
	}

	raw := <-ch2
	var got Command
	if err := json.Unmarshal(raw, &got); err != nil {
		t.Fatalf("unmarshal command: %v", err)
	}
	if got.TargetTempC == nil || *got.TargetTempC != 22.0 {
		t.Fatalf("unexpected command payload: %s", string(raw))
	}

	h.Disconnect("spirat-01", ch2)
	if err := h.SendCommand("spirat-01", Command{TargetTempC: &temp}); !errors.Is(err, ErrDeviceOffline) {
		t.Fatalf("expected ErrDeviceOffline after disconnect, got %v", err)
	}
}
