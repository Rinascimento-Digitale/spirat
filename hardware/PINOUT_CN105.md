# Mitsubishi Electric CN105 Pinout & Protocol Notes

## Connector
- **Housing**: JST `PAP-05V-S` (5-pin, 2.0 mm pitch, locking tab)
- **Mating header on AC PCB**: `S5B-PA-2` / `B5B-PA-2` (red or white 5-pin socket labeled `CN105`)

## Pinout (looking at the PCB header with locking slot facing up, left to right)

| Pin | Signal | Voltage | Direction (from AC) | Notes |
|---:|---|---|---|---|
| 1 | `+12V` | 12V DC | Power out | Primary power source for Spirat buck converter |
| 2 | `GND` | 0V | Ground | Common reference |
| 3 | `+5V` | 5V DC | Power out | Used only as 5V logic reference (HV) for level shifter |
| 4 | `TX` | 5V TTL | AC → Spirat | Connects to Spirat UART RX via level shifter |
| 5 | `RX` | 5V TTL | Spirat → AC | Connects to Spirat UART TX via level shifter |

## Serial Parameters
- **Baud rate**: `2400` bps (default handshake; newer units also support 9600 after negotiation, 2400 is universal)
- **Framing**: `8E1` (8 data bits, Even parity, 1 stop bit)
- **Packet structure**:
  - Byte 0: `0xFC` (start byte)
  - Byte 1: Packet type (`0x5A` connect, `0x42` info request, `0x41` set command, `0x62` info response, `0x61` set ack, `0x7A` connect ack)
  - Byte 2: `0x01`
  - Byte 3: `0x30`
  - Byte 4: Payload length `N` (typically `0x02` for connect, `0x10` for info/set)
  - Bytes `5 .. 5+N-1`: Payload
  - Byte `5+N`: Checksum = `(0xFC - sum(bytes[0 .. 5+N-1])) & 0xFF`
