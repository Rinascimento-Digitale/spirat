# Spirat

**Open-hardware, plug-and-play Wi-Fi controller for air conditioners and heat pumps.**

Spirat replaces expensive, cloud-locked OEM Wi-Fi dongles across **multiple HVAC brands** using **one universal PCB**, swappable adapter cables, and runtime-selectable protocol drivers (`mitsubishi_cn105`, `daikin_s21`, `midea_uart`, `demo`, with Haier, Panasonic, Fujitsu, and MHI on the roadmap — see [`docs/PROTOCOLS.md`](docs/PROTOCOLS.md)).

Each Spirat board works in **three modes** out of the box:
1. **Local / Home Assistant** — Zero cloud, zero MQTT broker required. Discovered automatically via mDNS (`_spirat._tcp.local.`).
2. **Autonomous Open-Source Cloud** — Connects directly over TLS (port 443) to the public Spirat Cloud or your own self-hosted `docker compose` instance. Ideal for users without Home Assistant or a local server.
3. **Hybrid** — Local LAN control for Home Assistant + remote cloud access at the same time.

> **Disclaimer:** Spirat is an independent open-hardware project and is not affiliated with, endorsed by, or manufactured by Mitsubishi Electric or any other HVAC manufacturer. Brand names are used solely to indicate compatibility.

## Repository Layout

- [`hardware/`](hardware/) — Prototype BOM, CN105 pinout, and universal ESP32-C6 PCB v1 specifications.
- [`firmware/`](firmware/) — Modular C++ firmware (`HvacDriver` abstraction + `MitsubishiCN105` driver + native unit tests).
- [`cloud/`](cloud/) — Lightweight, self-hostable open-source cloud server (Go) + embedded mobile-first PWA + `docker-compose.yml`.
- [`ha-integration/`](ha-integration/) — Local Home Assistant custom integration with mDNS auto-discovery.
- [`docs/`](docs/) — System architecture, multi-brand protocol roadmap, and EU CE compliance checklist.

## Quickstart

### 1. Run the Open-Source Cloud locally
```bash
cd cloud
go run ./cmd/spirat-cloud
# Open http://localhost:8080
```
Or with Docker:
```bash
cd cloud
docker compose up -d
```

### 2. Run Firmware Protocol Unit Tests (no hardware required)
```bash
cd firmware
pio test -e native
```

### 3. Build the Mitsubishi CN105 Prototype
See [`hardware/PROTOTYPE_BOM.md`](hardware/PROTOTYPE_BOM.md) and [`hardware/PINOUT_CN105.md`](hardware/PINOUT_CN105.md).

## License

- Software (`firmware/`, `cloud/`, `ha-integration/`): **Apache-2.0**
- Hardware (`hardware/`): **CERN-OHL-S v2** (Strongly Reciprocal Open Hardware License)
