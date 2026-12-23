# Spirat Universal PCB v1 Specification

Target: single-sided SMD PCBA (JLCPCB / PCBWay), compact enough to fit inside any split AC Wi-Fi bay, pre-certified RF module for EU CE compliance.

## Dimensions & Mechanical
- **Board size**: `32 mm × 22 mm` (2-layer FR4, 1.6 mm, lead-free HASL / ENIG for RoHS)
- **Enclosure**: Snap-fit 2-piece shell (~36 × 26 × 11 mm), PA12 SLS / PETG for pilot batches, ABS/PC-ABS for injection molding.

## Key Blocks

1. **RF & MCU**: `ESP32-C6-MINI-1-N8` (8 MB flash, PCB antenna, CE/FCC/RED pre-certified, Matter-ready).
   - Keep-out zone under antenna per Espressif hardware design guidelines.
2. **Power Stage**:
   - Wide-input synchronous buck converter: **4.5V–18V → 3.3V @ 600 mA+** (e.g. `TPS560430` or `MP2359` / `LMR33620`).
   - Input polarity protection: P-MOSFET or Schottky diode (`SS34`).
   - Overcurrent protection: **500 mA PTC resettable fuse** on VIN.
   - Input surge protection: `SMBJ18A` TVS diode on VIN.
3. **HVAC Bus Interface (Universal 6-pin JST-GH)**:
   - Pin 1: `VIN` (5V–16V)
   - Pin 2: `GND`
   - Pin 3: `VREF_5V` (5V logic reference from AC; falls back to internal 5V boost/LDO if absent)
   - Pin 4: `BUS_RX` (5V TTL → 3.3V MCU)
   - Pin 5: `BUS_TX` (3.3V MCU → 5V TTL)
   - Pin 6: `BUS_AUX` (bidirectional 5V↔3.3V spare GPIO for 3-wire protocols like MHI CNS)
   - ESD protection: `USBLC6-2SC6` / `PESD5V0` on all 3 data lines.
   - Level shifting: `TXS0104E` or discrete `BSS138` FETs (BSS138 preferred for slow 2400–9600 bps open-drain/push-pull UARTs — rock solid, zero oscillation).
4. **User & Factory Interface**:
   - 1× tactile button (pairing / factory reset on 5s hold)
   - 1× addressable status LED (`WS2812B-2020` or bi-color LED)
   - USB-C (or pogo-pin pads on bottom for mass production flashing + QR label on top).

## Multi-Brand Cable Matrix (Same PCB)

| Brand | Protocol | Adapter Cable |
|---|---|---|
| Mitsubishi Electric | CN105 (2400 8E1) | JST-GH 6p → JST PAP-05V-S |
| Daikin | S21 (2400 8E2) | JST-GH 6p → JST EH-5P |
| Midea / Carrier / Electra | UART (9600 8N1) | JST-GH 6p → USB-A / JST XH-4P |
| Haier | SmartAir2 / hOn (9600 8N1) | JST-GH 6p → JST XH-4P |
| Panasonic | CN-CNT (9600 8E1) | JST-GH 6p → JST PAP-05V-S |
| Mitsubishi Heavy (MHI) | CNS (3-wire SPI-like) | JST-GH 6p → JST XH-5P (uses `BUS_AUX`) |
