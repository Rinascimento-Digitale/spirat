# Spirat Architecture

## Design Philosophy

1. **One Universal PCB, Many Brand Cables**
   Most residential HVAC indoor units expose an internal 5V UART control bus powered by 5V–15V DC. By placing an ESP32-C6-MINI-1-N8, a wide-input buck converter (4.5V–16V -> 3.3V), electrical protections, and a 3-channel 3.3V<->5V level shifter on one compact PCB with a standard JST-GH 6-pin port, a single CE-certified board can support multiple HVAC brands simply by swapping the adapter cable and selecting the protocol driver.

2. **Autonomous Cloud + Zero-Broker Home Assistant**
   - **Non-technical users** plug Spirat into their AC, scan the QR code, enter Wi-Fi credentials, and immediately control the AC from the Spirat PWA via the autonomous cloud uplink (outbound WebSocket over TLS on port 443 — no port forwarding, no local server).
   - **Home Assistant users** can disable the cloud completely and use the local HTTP/JSON API with automatic mDNS discovery (`_spirat._tcp.local.`), without needing an MQTT broker.
   - **Tinkerers** can always flash ESPHome or custom firmware via the exposed UART/USB pads.

## System Topology

```
                     ┌──────────────────────────────────────┐
                     │          HVAC Indoor Unit            │
                     │   (e.g. Mitsubishi Electric CN105)   │
                     └──────────────────┬───────────────────┘
                                        │ Brand Adapter Cable (5V UART + 12V/5V)
                     ┌──────────────────┴───────────────────┐
                     │         Spirat Universal PCB         │
                     │    ESP32-C6-MINI-1-N8 + HvacDriver   │
                     └──────────┬────────────────┬──────────┘
                                │                │
              Local LAN (mDNS)  │                │ Outbound WSS (port 443)
              HTTP/JSON API     │                │ Per-device auth token
                                ▼                ▼
                     ┌──────────────────┐ ┌─────────────────────────┐
                     │  Home Assistant  │ │   Spirat Cloud (OSS)    │
                     │ (custom_comp.)   │ │ Go Server + Embedded PWA│
                     └──────────────────┘ └─────────────────────────┘
```

## Firmware Layering

- **`HvacDriver` (`firmware/include/hvac_driver.h`)**: Brand-agnostic interface (`begin`, `loop`, `getState`, `applyCommand`).
- **`MitsubishiCN105` (`firmware/src/mitsubishi_cn105.cpp`)**: First driver implementing the 2400 baud 8E1 CN105 protocol (handshake, periodic status polling, setpoint/mode/fan/vane control, remote room temperature support).
- **Transport Layer**:
  - Local HTTP server (`GET /api/v1/info`, `GET /api/v1/state`, `POST /api/v1/command`) + mDNS `_spirat._tcp`.
  - Outbound Cloud WebSocket client (`/ws/device`) pushing state snapshots and receiving commands in real time.
- **Provisioning**:
  - On first boot (or button hold > 5s), starts a Wi-Fi SoftAP (`Spirat-XXXX`) with captive portal (and BLE Improv in v0.2) to configure Wi-Fi, operating mode (`cloud`, `local`, `both`), brand driver, and optional custom cloud URL.
