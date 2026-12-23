# Spirat Universal PCB v1 — Pin-by-Pin Schematic & Netlist

Ready to draw 1:1 in **EasyEDA** or **KiCad**.
Paired BOM: [`BOM_JLCPCB_V1.csv`](BOM_JLCPCB_V1.csv).

## 1. Power Input, Dual-Rail OR-ing & Protection (4.5V–16V → 3.3V)

```
J2.1 (VIN_HVAC, 5-16V) ──> F1 (PPTC 500mA 30V) ──> D1 (SS34) ──┬──> VIN_PROT
                                                               ├──> D2 (SMBJ18A cathode; anode->GND)
USB-C J1 (VBUS 5V) ────────> D3 (SS34, MANDATORY!) ────────────┴──> C5 (10uF 25V -> GND)
```

> **CRITICAL SAFETY:** `D3 (SS34)` is **mandatory** — never bridge `J1.VBUS` directly to `VIN_PROT`, or connecting a laptop over USB-C while plugged into a 12V–15V HVAC port will back-feed 12V–15V into the host USB-C port.

### Synchronous Buck Converter (`U2 = TPS560430YFDBVR`, SOT-23-6, 4V–36V, 2.1 MHz)
- Pin 1 (`CB`): `C3 (100nF)` to Pin 6 (`SW`)
- Pin 2 (`GND`): `GND`
- Pin 3 (`FB`): junction of `R9 (51kΩ)` to `+3V3` and `R10 (22kΩ)` to `GND`
  - Output voltage ($V_{REF} = 1.0\text{ V}$): $V_{out} = 1.0 \times (1 + 51/22) = \mathbf{3.318\text{ V}}$
- Pin 4 (`EN`): `R13 (100kΩ)` pull-up to `VIN_PROT`
- Pin 5 (`VIN`): `VIN_PROT` (38V abs max safely exceeds `D2 = SMBJ18A` 29.2V max clamp; 4.0V min VIN avoids UVLO on 5V Midea/USB-C rails even after `D1`/`D3` Schottky drop)
- Pin 6 (`SW`): `L1 (4.7µH, SWPA4018S4R7NT)` → `+3V3` → `C6 (10µF)` + `C7 (10µF)` + `C1 (100nF)` to `GND`

### Automatic `VREF_5V` Reference & Fallback (`U6 = HT7550-3`, SOT-89-3, 30V → 5.0V LDO)
Some Daikin S21 indoor units leave S21 Pin 1 (`+5V Ref`) unconnected (`NC`), and bench USB-C testing has `J2` unplugged. To guarantee `VREF_5V` never floats:
- `U6.IN`: `VIN_PROT` (+ `C8 100nF` to `GND`); `U6.GND`: `GND`; `U6.OUT`: `+5V_LDO` → `D5 (SS34)` → `VREF_5V` (+ `C9 100nF` to `GND`)
- `J2.3 (HVAC +5V Ref)` → `D4 (SS34)` → `VREF_5V` (blocks back-feeding into AC!)
- `J1 (USB-C VBUS)` → `D6 (SS34)` → `VREF_5V`

## 2. MCU (`U1 = ESP32-C6-MINI-1-N4`)

| ESP32-C6 Pin | Net | Function |
|---|---|---|
| `3V3` | `+3V3` | Power (+ `C2 100nF` close to pin) |
| `GND` (all + thermal pad) | `GND` | Solid ground plane |
| `EN` | `CHIP_EN` | `R7 (10kΩ)` to `+3V3` + `C4 (100nF)` to `GND` + `SW2 (RESET)` to `GND` |
| `GPIO9` | `BOOT_BTN` | `R8 (10kΩ)` to `+3V3` + `SW1 (BOOT / 5s Factory Reset)` to `GND` |
| `GPIO12` | `USB_D-` | To `J1 (USB-C D-)` via `U3 (USBLC6-2SC6, U3.Pin5 = J1.VBUS)` |
| `GPIO13` | `USB_D+` | To `J1 (USB-C D+)` via `U3 (USBLC6-2SC6, U3.Pin5 = J1.VBUS)` |
| `GPIO4` | `UART_RX_3V3` | HVAC bus RX (3.3V Source of `Q1`) |
| `GPIO5` | `UART_TX_3V3` | HVAC bus TX (3.3V Source of `Q2`) |
| `GPIO6` | `BUS_AUX_3V3` | Spare 3rd line for 3-wire protocols like MHI CNS (3.3V Source of `Q3`) |
| `GPIO8` | `STATUS_LED_N` | **Active-low** LED: `+3V3 → R14 (1kΩ) → LED1 (Anode→Cathode) → GPIO8` |

> **ESP32-C6 Strapping Rule (`GPIO8` & `GPIO9`)**: `GPIO9=0, GPIO8=0` is an invalid boot mode on ESP32-C6! Wiring `LED1` **active-low** from `+3V3` keeps `GPIO8` pulled high at reset so holding `SW1 (GPIO9=0)` reliably enters USB-Serial/JTAG download mode.
> **USB-C (`J1`)**: Connect `CC1` (`R11 = 5.1kΩ`) and `CC2` (`R12 = 5.1kΩ`) each independently to `GND`.

## 3. Bidirectional 3.3V ↔ 5V Level Shifter & ESD (`Q1..Q3 = BSS138`, `U4/U5 = USBLC6-2SC6`)

Repeat identically for each of the 3 channels (`Q1` = RX, `Q2` = TX, `Q3` = AUX):
- **Gate (`G`)**: `+3V3`
- **Source (`S`)**: 3.3V MCU pin (`GPIO4` / `GPIO5` / `GPIO6`) + `10kΩ` (`R1` / `R3` / `R5`) pull-up to `+3V3`
- **Drain (`D`)**: 5V HVAC bus pin (`J2.4` / `J2.5` / `J2.6`) + `10kΩ` (`R2` / `R4` / `R6`) pull-up to `VREF_5V`
- **ESD (`U4` on `J2.4/J2.5`, `U5` on `J2.6`)**: Tie **Pin 2 (`GND`) to `GND`** and **Pin 5 (`VBUS`) to `VREF_5V` (NEVER `+3V3`!)** so 5V signals are never clamped into the 3.3V rail.

## 4. Universal HVAC Connector (`J2 = SM06B-GHS-TB`, 6-pin 1.25mm JST-GH)

| `J2` Pin | Net | Mitsubishi CN105 (`PAP-05V-S`) | Daikin S21 (`JST EH-5P`) | Midea / Olimpia / Bosch (`USB-A Male`*) |
|---:|---|---|---|---|
| 1 | `VIN_HVAC` | CN105 **Pin 1** (`+12V`) | S21 **Pin 4** (`+12V..15V`) | USB-A **Pin 1** (`+5V`) |
| 2 | `GND` | CN105 **Pin 2** (`GND`) | S21 **Pin 5** (`GND`) | USB-A **Pin 4** (`GND`) |
| 3 | `VREF_5V_EXT` | CN105 **Pin 3** (`+5V`) | S21 **Pin 1** (`+5V Ref` or NC) | USB-A **Pin 1** (`+5V`) |
| 4 | `BUS_RX` (AC→ESP) | CN105 **Pin 4** (`TX`) | S21 **Pin 2** (`TX` from AC) | USB-A **Pin 3** (`D+` pos = AC `TX`) |
| 5 | `BUS_TX` (ESP→AC) | CN105 **Pin 5** (`RX`) | S21 **Pin 3** (`RX` to AC) | USB-A **Pin 2** (`D-` pos = AC `RX`) |
| 6 | `BUS_AUX` | NC | NC | NC (used by MHI CNS) |

*\*Note on Midea USB-A connector: Midea/Comfee/Olimpia/Bosch indoor units use a physical USB-A socket carrying **5V TTL UART** (NOT USB 2.0 differential data!). Verify pin order on sub-models using JST XH-4P headers.*

## 5. PCB Layout Rules (Critical for CE / RF)
1. **Antenna keep-out**: Place `ESP32-C6-MINI-1` at the short board edge with its PCB antenna overhanging or with **zero copper on all layers** in the 15×6 mm antenna zone.
2. **Ground plane**: Uninterrupted GND pour on Bottom layer stitched with vias around `U1`, `U2`, and `J1`/`J2` ESD grounds.
3. **Buck loop**: Keep `U2`, `C5`, `L1`, `C6` tightly grouped (< 8 mm loop) away from the RF antenna.
4. **Single-sided SMD**: Keep all components on **Top** layer to halve PCBA assembly fees.
