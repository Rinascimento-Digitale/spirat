# Supported HVAC Protocols & Roadmap

Spirat uses **one universal PCB** (`ESP32-C6-MINI-1-N8`, 4.5V–16V buck, 3-channel 3.3V↔5V level shifter, 6-pin JST-GH connector) and selects the protocol driver at runtime via NVS configuration (`driver`).

## Driver Matrix

| Driver ID | Brand(s) | Bus / Framing | Adapter Cable | Status |
|---|---|---|---|---|
| `mitsubishi_cn105` | Mitsubishi Electric (MSZ-*, Ecodan) | UART 5V, `2400 8E1` | JST-GH 6p → JST PAP-05V-S | Implemented & unit-tested |
| `daikin_s21` | Daikin (S21 port) | UART 5V, `2400 8E2` | JST-GH 6p → JST EH-5P | Implemented & unit-tested |
| `demo` | Virtual bench simulator | None (in-memory) | None | Implemented & unit-tested |
| `midea_uart` | Midea / Olimpia Splendid / Comfee / Bosch / Baxi / Electra | UART 5V, `9600 8N1` | JST-GH 6p → USB-A / JST XH-4P | Implemented & unit-tested |
| `haier_uart` | Haier (SmartAir2 / hOn) | UART 5V, `9600 8N1` | JST-GH 6p → JST XH-4P | Planned |
| `panasonic_cncnt` | Panasonic (CN-CNT) | UART 5V, `9600 8E1` | JST-GH 6p → JST PAP-05V-S | Planned |
| `mhi_cns` | Mitsubishi Heavy Industries (CNS) | 3-wire SPI-like 5V | JST-GH 6p → JST XH-5P (`BUS_AUX`) | Planned |

## Adding a New Brand Driver

1. Implement `spirat::HvacDriver` in `firmware/lib/spirat_hvac/<brand>.h/.cpp`:
   - `driverName()`, `serialConfig()`, `state()`, `applyCommand()`, `feedByte()`, `poll()`.
2. Register it in `firmware/lib/spirat_hvac/driver_registry.cpp`.
3. Add protocol encode/decode unit tests in `firmware/test/test_hvac/test_hvac.cpp`.
4. Document the cable pinout in `hardware/`.
