# Prototype BOM — Mitsubishi Electric CN105 (v0.1)

Build a working bench prototype in one evening before ordering the custom PCB.

## Shopping List

| Qty | Component | Spec / Notes | Approx. Cost |
|---:|---|---|---:|
| 1 | **ESP32-C6 SuperMini** (or ESP32-C6-DevKitC-1) | 4–8 MB flash, Wi-Fi 6 + BLE 5 | ~4–6 € |
| 1 | **Logic Level Shifter 4-ch** | BSS138 bidirectional 3.3V ↔ 5V breakout | ~1 € |
| 1 | **Mini Buck Converter** | 4.5V–24V to 3.3V or 5V (e.g. MP1584 / Mini-360 fixed 5V or 3.3V) | ~1.50 € |
| 1 | **JST PAP-05V-S** connector + pre-crimped 5-pin cable | 2.0 mm pitch, 5-pin (Mitsubishi CN105 plug) | ~1–2 € |
| 1 | **100 µF 16V electrolytic cap** + **100 nF ceramic cap** | Power rail stability during Wi-Fi TX bursts | ~0.20 € |
| 1 | **1N5819 / SS34 Schottky diode** | Blocks back-feeding 5V/12V between buck output and USB-C port | ~0.10 € |
| 1 | **10 kΩ pull-up resistors** (x2, optional) | Only if your level shifter lacks built-in pull-ups | ~0.10 € |

> **Tip:** Search for `JST PA 5 pin 2.0mm cable` (exact housing part number: `PAP-05V-S`, contacts `SPHD-001T-P0.5`). Do **not** confuse with JST-PH (different locking tab).

## Prototype Wiring (CN105 → ESP32-C6)

```
Mitsubishi CN105              Buck / Level Shifter           ESP32-C6
----------------              --------------------           --------
Pin 1 (+12V)   ─────────────> Buck IN+ ──(5V OUT)──|>| (SS34)──> 5V / VIN (NEVER connect USB-C at the same time without diode!)
Pin 2 (GND)    ─────────────> Buck GND + LV/HV GND ────────> GND
Pin 3 (+5V)    ─────────────> Level Shifter HV (reference)   (do not power ESP from Pin 3)
Pin 4 (TX 5V)  ─────────────> Level Shifter HV1 ── LV1 ────> GPIO4 (UART1 RX)
Pin 5 (RX 5V)  ─────────────> Level Shifter HV2 ── LV2 ────> GPIO5 (UART1 TX)
                              Level Shifter LV <───────────> 3V3
```

### Why take power from Pin 1 (+12V) instead of Pin 3 (+5V)?
Some Mitsubishi indoor units limit current on the 5V rail of CN105; during Wi-Fi TX spikes (300–400 mA), powering an ESP32 from Pin 3 can cause brownouts or reboot loops. Using a tiny buck converter from Pin 1 (+12V) draws ~60–90 mA at 12V and works reliably across all residential MSZ-* and Ecodan units.

## Safety Warning
1. **Always switch off the circuit breaker** to the AC unit and wait 2 minutes before opening the indoor unit cover or plugging/unplugging CN105.
2. **Never plug a laptop USB-C cable into the dev board while it is simultaneously powered from the AC** unless a Schottky blocking diode (`1N5819` / `SS34`) isolates the buck converter from `VBUS`.
