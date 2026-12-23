package main

import (
	"crypto/subtle"
	"embed"
	"encoding/json"
	"errors"
	"io/fs"
	"log"
	"net/http"
	"os"
	"strings"
	"time"

	"github.com/Rinascimento-Digitale/spirat/cloud/internal/hub"
	"github.com/gorilla/websocket"
)

//go:embed web/*
var webFiles embed.FS

const (
	wsReadLimitBytes = 8192
	wsPongWait       = 75 * time.Second
	wsPingPeriod     = 30 * time.Second
	wsWriteWait      = 10 * time.Second
)

var upgrader = websocket.Upgrader{
	CheckOrigin: func(r *http.Request) bool {
		// Device connections authenticate via per-device token, not browser cookies.
		return true
	},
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

func extractBearerOrQueryToken(r *http.Request, queryKey string) string {
	auth := strings.TrimSpace(r.Header.Get("Authorization"))
	if strings.HasPrefix(auth, "Bearer ") {
		return strings.TrimSpace(strings.TrimPrefix(auth, "Bearer "))
	}
	if queryKey != "" {
		return strings.TrimSpace(r.URL.Query().Get(queryKey))
	}
	return ""
}

func requireAPIAuth(apiToken string, allowInsecureDev bool, next http.HandlerFunc) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		if apiToken == "" {
			if allowInsecureDev {
				next(w, r)
				return
			}
			http.Error(w, "SPIRAT_API_TOKEN not configured", http.StatusUnauthorized)
			return
		}
		got := extractBearerOrQueryToken(r, "")
		if len(got) != len(apiToken) || subtle.ConstantTimeCompare([]byte(got), []byte(apiToken)) != 1 {
			http.Error(w, "unauthorized", http.StatusUnauthorized)
			return
		}
		next(w, r)
	}
}

func main() {
	addr := os.Getenv("SPIRAT_ADDR")
	if addr == "" {
		addr = ":8080"
	}
	allowInsecureDev := os.Getenv("SPIRAT_ALLOW_INSECURE_DEV") == "true"
	apiToken := strings.TrimSpace(os.Getenv("SPIRAT_API_TOKEN"))
	tokens := parseTokensEnv(os.Getenv("SPIRAT_DEVICE_TOKENS"))

	if len(tokens) == 0 || apiToken == "" {
		if allowInsecureDev {
			log.Println("WARNING: SPIRAT_ALLOW_INSECURE_DEV=true; unauthenticated dev mode enabled")
		} else {
			log.Println("NOTE: Set SPIRAT_API_TOKEN and SPIRAT_DEVICE_TOKENS (or SPIRAT_ALLOW_INSECURE_DEV=true for local dev)")
		}
	}

	h := hub.New(tokens, allowInsecureDev)
	mux := http.NewServeMux()

	mux.HandleFunc("GET /healthz", func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte("ok\n"))
	})

	mux.HandleFunc("GET /ws/device", func(w http.ResponseWriter, r *http.Request) {
		id := strings.TrimSpace(r.URL.Query().Get("id"))
		if id == "" || len(id) > 64 {
			http.Error(w, "invalid id", http.StatusBadRequest)
			return
		}
		token := extractBearerOrQueryToken(r, "token")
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

		conn.SetReadLimit(wsReadLimitBytes)
		_ = conn.SetReadDeadline(time.Now().Add(wsPongWait))
		conn.SetPongHandler(func(string) error {
			return conn.SetReadDeadline(time.Now().Add(wsPongWait))
		})

		go func() {
			ticker := time.NewTicker(wsPingPeriod)
			defer func() {
				ticker.Stop()
				_ = conn.Close()
			}()
			for {
				select {
				case msg, ok := <-sendCh:
					if !ok {
						return
					}
					_ = conn.SetWriteDeadline(time.Now().Add(wsWriteWait))
					if err := conn.WriteMessage(websocket.TextMessage, msg); err != nil {
						return
					}
				case <-ticker.C:
					_ = conn.SetWriteDeadline(time.Now().Add(wsWriteWait))
					if err := conn.WriteMessage(websocket.PingMessage, nil); err != nil {
						return
					}
				}
			}
		}()

		for {
			_, data, err := conn.ReadMessage()
			if err != nil {
				return
			}
			_ = conn.SetReadDeadline(time.Now().Add(wsPongWait))
			var env deviceEnvelope
			if err := json.Unmarshal(data, &env); err != nil {
				continue
			}
			if env.Type == "state" {
				var st hub.DeviceState
				if err := json.Unmarshal(env.Payload, &st); err == nil {
					h.UpdateState(id, sendCh, st)
				}
			}
		}
	})

	mux.HandleFunc("GET /api/v1/devices", requireAPIAuth(apiToken, allowInsecureDev, func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(h.ListDevices())
	}))

	mux.HandleFunc("POST /api/v1/devices/{id}/command", requireAPIAuth(apiToken, allowInsecureDev, func(w http.ResponseWriter, r *http.Request) {
		ct := strings.ToLower(strings.TrimSpace(r.Header.Get("Content-Type")))
		if !strings.HasPrefix(ct, "application/json") {
			http.Error(w, "Content-Type must be application/json", http.StatusUnsupportedMediaType)
			return
		}
		r.Body = http.MaxBytesReader(w, r.Body, 4096)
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
	}))

	webSub, err := fs.Sub(webFiles, "web")
	if err != nil {
		log.Fatal(err)
	}
	mux.Handle("/", http.FileServer(http.FS(webSub)))

	srv := &http.Server{
		Addr:              addr,
		Handler:           mux,
		ReadHeaderTimeout: 5 * time.Second,
		ReadTimeout:       15 * time.Second,
		WriteTimeout:      15 * time.Second,
		IdleTimeout:       60 * time.Second,
	}
	log.Printf("Spirat Cloud listening on %s", addr)
	log.Fatal(srv.ListenAndServe())
}
