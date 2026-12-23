# Spirat Universal PCB v1 — Pin-by-Pin Schematic & Netlist

Ready to draw 1:1 in **EasyEDA** (direct 1-click export to JLCPCB) or **KiCad**.
Paired BOM: [`BOM_JLCPCB_V1.csv`](BOM_JLCPCB_V1.csv).

## 1. Power Input & Protection (4.5V–16V → 3.3V)

```
J2.1 (VIN_HVAC, 5-15V) ──> F1 (PTC 500mA) ──> D1 (SS34, anode->cathode) ──┬──> VIN_PROT
                                                                           ├──> D2 (SMBJ18A cathode; anode->GND)
                                                                           └──> C5 (10uF 25V -> GND)

USB-C J1 (VBUS 5V) ──> D3 (SS34 optional OR-ing diode) ───────────────────┴──> VIN_PROT
```

### Synchronous Buck Converter (`U2 = SY8120B1ABC`, SOT-23-6)
- Pin 1 (`BS`): `C3 (100nF)` to Pin 6 (`LX`)
- Pin 2 (`GND`): `GND`
- Pin 3 (`FB`): junction of `R9 (100kΩ)` to `+3V3` and `R10 (22kΩ)` to `GND`
  - Output voltage: $V_{out} = 0.6 \times (1 + 100/22) = \mathbf{3.327\text{ V}}$
- Pin 4 (`EN`): `100kΩ` pull-up to `VIN_PROT`
- Pin 5 (`IN`): `VIN_PROT`
- Pin 6 (`LX`): `L1 (4.7µH 2A)` → `+3V3` → `C6 (10µF)` + `C7 (10µF)` + `C1 (100nF)` to `GND`

## 2. MCU (`U1 = ESP32-C6-MINI-1-N4`)

| ESP32-C6 Pin | Net | Function |
|---|---|---|
| `3V3` | `+3V3` | Power (+ `C2 100nF` close to pin) |
| `GND` (all + thermal pad) | `GND` | Solid ground plane |
| `EN` | `CHIP_EN` | `R7 (10kΩ)` to `+3V3` + `C4 (100nF)` to `GND` + `SW2 (RESET)` to `GND` |
| `GPIO9` | `BOOT_BTN` | `R8 (10kΩ)` to `+3V3` + `SW1 (BOOT/PAIR)` to `GND` |
| `GPIO12` | `USB_D-` | To `J1 (USB-C D-)` via `U3 (USBLC6-2SC6)` |
| `GPIO13` | `USB_D+` | To `J1 (USB-C D+)` via `U3 (USBLC6-2SC6)` |
| `GPIO4` | `UART_RX_3V3` | HVAC bus RX (3.3V side of `Q1`) |
| `GPIO5` | `UART_TX_3V3` | HVAC bus TX (3.3V side of `Q2`) |
| `GPIO6` | `BUS_AUX_3V3` | Spare 3rd line for 3-wire protocols like MHI CNS (3.3V side of `Q3`) |
| `GPIO8` | `STATUS_LED` | Optional onboard status LED |

> **USB-C Bench Flashing (`J1`)**: Connect `CC1` and `CC2` each through `5.1kΩ` (`R11`, `R12`) to `GND`. No external USB-UART chip needed — ESP32-C6 has built-in USB-Serial/JTAG on GPIO12/13!

## 3. Bidirectional 3.3V ↔ 5V Level Shifter (3 channels: `Q1`, `Q2`, `Q3 = BSS138`)

Repeat identically for each of the 3 channels (`RX`, `TX`, `AUX`):
- **Gate (`G`)**: `+3V3`
- **Source (`S`)**: 3.3V MCU pin (`GPIO4` / `GPIO5` / `GPIO6`) + `10kΩ` pull-up to `+3V3`
- **Drain (`D`)**: 5V HVAC bus pin (`J2.4` / `J2.5` / `J2.6`) + `10kΩ` pull-up to `VREF_5V` (`J2.3`)
- **ESD**: Route `J2.4` and `J2.5` through `U4 (USBLC6-2SC6)` before the MOSFET drains.

## 4. Universal HVAC Connector (`J2 = JST-GH 6-pin SMD`)

| Pin | Net | Mitsubishi CN105 Cable | Daikin S21 Cable | Midea UART Cable |
|---:|---|---|---|---|
| 1 | `VIN_HVAC` | CN105 Pin 1 (`+12V`) | S21 Pin 1 (`+12V`) | USB `+5V` |
| 2 | `GND` | CN105 Pin 2 (`GND`) | S21 Pin 5 (`GND`) | USB `GND` |
| 3 | `VREF_5V` | CN105 Pin 3 (`+5V`) | S21 Pin 2 (`+5V`) | USB `+5V` |
| 4 | `BUS_RX` (AC→ESP) | CN105 Pin 4 (`TX`) | S21 Pin 4 (`TX`) | `TX` |
| 5 | `BUS_TX` (ESP→AC) | CN105 Pin 5 (`RX`) | S21 Pin 3 (`RX`) | `RX` |
| 6 | `BUS_AUX` | NC | NC | NC (used by MHI CNS) |

## 5. PCB Layout Rules (Critical for CE / RF)
1. **Antenna keep-out**: Place `ESP32-C6-MINI-1` at the short edge of the board with its PCB antenna overhanging or with **zero copper on all layers** in the 15×6 mm antenna zone.
2. **Ground plane**: Solid uninterrupted GND pour on Bottom layer; stitch with vias around the buck converter and ESP32 GND pad.
3. **Buck loop**: Keep `U2`, `C5`, `L1`, `C6` tightly grouped (< 8 mm loop) and away from the RF antenna.
4. **Single-sided SMD**: Place all components on **Top** layer only to cut JLCPCB PCBA cost in half.
