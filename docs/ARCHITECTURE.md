# Spirat Architecture

## Design Philosophy

1. **One Universal PCB, Many Brand Cables**
   Most residential HVAC indoor units expose an internal 5V UART control bus powered by 5V–15V DC. By placing an `ESP32-C6-MINI-1-N4` (footprint-compatible with `-N8`), a wide-input buck converter (4.0V–36V -> 3.3V), electrical protections, automatic 5V reference fallback, and a 3-channel 3.3V<->5V level shifter on one compact PCB with a standard JST-GH 6-pin port, a single CE-certified board can support multiple HVAC brands simply by swapping the adapter cable and selecting the protocol driver.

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

- **`HvacDriver` (`firmware/lib/spirat_hvac/hvac_driver.h`)**: Brand-agnostic interface (`serialConfig`, `poll`, `feedByte`, `state`, `applyCommand`).
- **Protocol Drivers (`firmware/lib/spirat_hvac/`)**: `MitsubishiCN105` (2400 8E1), `DaikinS21` (2400 8E2), `MideaUart` (9600 8N1), and `DemoDriver`.
- **Transport Layer**:
  - Local HTTP server (`GET /api/v1/info`, `GET /api/v1/state`, `POST /api/v1/command`) + mDNS `_spirat._tcp`.
  - Outbound Cloud WebSocket client (`/ws/device`) pushing state snapshots and receiving commands in real time.
- **Provisioning (Wi-Fi Only, Zero BLE)**:
  - On first boot (or `GPIO9` button hold > 5s), starts a WPA2 SoftAP (`spirat-XXXX`, unique per-device key in QR label) with captive portal (`DNSServer`) to configure Wi-Fi, operating mode (`cloud`, `local`, `both`), brand driver, and optional custom cloud URL. Keeping Bluetooth/BLE completely disabled avoids the $12,000 Bluetooth SIG qualification fee.
