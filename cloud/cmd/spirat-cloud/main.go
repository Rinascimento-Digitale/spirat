package main

import (
	"embed"
	"encoding/json"
	"errors"
	"io/fs"
	"log"
	"net/http"
	"os"
	"strings"

	"github.com/gorilla/websocket"
	"github.com/Rinascimento-Digitale/spirat/cloud/internal/hub"
)

//go:embed web/*
var webFiles embed.FS

var upgrader = websocket.Upgrader{
	CheckOrigin: func(r *http.Request) bool { return true },
}

type deviceEnvelope struct {
	Type    string          `json:"type"`
	Payload json.RawMessage `json:"payload"`
}

func parseTokensEnv(raw string) map[string]string {
	out := make(map[string]string)
	for _, pair := range strings.Split(raw, ",") {
		pair = strings.TrimSpace(pair)
		if pair == "" {
			continue
		}
		parts := strings.SplitN(pair, ":", 2)
		if len(parts) == 2 {
			out[strings.TrimSpace(parts[0])] = strings.TrimSpace(parts[1])
		}
	}
	return out
}

func main() {
	addr := os.Getenv("SPIRAT_ADDR")
	if addr == "" {
		addr = ":8080"
	}
	tokens := parseTokensEnv(os.Getenv("SPIRAT_DEVICE_TOKENS"))
	if len(tokens) == 0 {
		log.Println("WARNING: SPIRAT_DEVICE_TOKENS not set; running in open dev mode")
	}

	h := hub.New(tokens)
	mux := http.NewServeMux()

	mux.HandleFunc("GET /healthz", func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte("ok\n"))
	})

	mux.HandleFunc("GET /ws/device", func(w http.ResponseWriter, r *http.Request) {
		id := r.URL.Query().Get("id")
		token := r.URL.Query().Get("token")
		if id == "" {
			http.Error(w, "missing id", http.StatusBadRequest)
			return
		}
		sendCh, err := h.Connect(id, token)
		if err != nil {
			http.Error(w, err.Error(), http.StatusUnauthorized)
			return
		}
		conn, err := upgrader.Upgrade(w, r, nil)
		if err != nil {
			h.Disconnect(id, sendCh)
			return
		}
		defer func() {
			h.Disconnect(id, sendCh)
			_ = conn.Close()
		}()

		go func() {
			for msg := range sendCh {
				if err := conn.WriteMessage(websocket.TextMessage, msg); err != nil {
					_ = conn.Close()
					return
				}
			}
		}()

		for {
			_, data, err := conn.ReadMessage()
			if err != nil {
				return
			}
			var env deviceEnvelope
			if err := json.Unmarshal(data, &env); err != nil {
				continue
			}
			if env.Type == "state" {
				var st hub.DeviceState
				if err := json.Unmarshal(env.Payload, &st); err == nil {
					h.UpdateState(id, st)
				}
			}
		}
	})

	mux.HandleFunc("GET /api/v1/devices", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(h.ListDevices())
	})

	mux.HandleFunc("POST /api/v1/devices/{id}/command", func(w http.ResponseWriter, r *http.Request) {
		id := r.PathValue("id")
		var cmd hub.Command
		if err := json.NewDecoder(r.Body).Decode(&cmd); err != nil {
			http.Error(w, "invalid json", http.StatusBadRequest)
			return
		}
		if err := h.SendCommand(id, cmd); err != nil {
			status := http.StatusInternalServerError
			if errors.Is(err, hub.ErrDeviceNotFound) {
				status = http.StatusNotFound
			} else if errors.Is(err, hub.ErrDeviceOffline) {
				status = http.StatusServiceUnavailable
			}
			http.Error(w, err.Error(), status)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`{"ok":true}`))
	})

	webSub, err := fs.Sub(webFiles, "web")
	if err != nil {
		log.Fatal(err)
	}
	mux.Handle("/", http.FileServer(http.FS(webSub)))

	log.Printf("Spirat Cloud listening on %s", addr)
	log.Fatal(http.ListenAndServe(addr, mux))
}
