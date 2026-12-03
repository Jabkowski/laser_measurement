# M01 laser rangefinder: vendor documentation

The `page_*.jpg` files are screenshots of the vendor's documentation (in Chinese), as received from the AliExpress seller.
The documentation is **incomplete**: the description of the measurement commands and of the result frame layout is missing.

## Summary (from page 1)

| Parameter | Value |
|---|---|
| Accuracy | ±2 mm |
| Range | 0.2–60 m (datasheet). The unit in use is the 5 m variant. |
| Measurement time | 0.3–4 s |
| Laser | Class II, < 1 mW, 620–690 nm |
| Supply | 2.5–3.3 V, 60 mA working, 20 µA standby |
| Size / weight | 42.15 × 17 × 7.1 mm, 3.5 g |
| Operating temperature | −10 to 40 °C |
| Default baud rate | 9600 (configurable) |

## Pins (pages 2–3)

The module has an FPC connector and castellated pads. Signals: MIN, GND, TXD, RXD, ENA (and NC pads).

## Protocol (pages 4–8)

Command frame: `0xAA, R/W+addr, func_hi, func_lo, count_hi, count_lo, data..., checksum`.
- R/W bit: 0 = write to the module, 1 = read from it. Address 0x00 is the default, 0x7F is broadcast.
- Checksum = sum of all bytes after `0xAA`, truncated to 8 bits.

| Code | Function |
|---|---|
| 0x0000 | Status / error code |
| 0x0006 | Input voltage (BCD, e.g. `0x3225` = 3.225 V) |
| 0x0007 | Board temperature (e.g. `0x0225` = 22.5 °C, `0x1015` = −1.5 °C) |
| 0x000A / 0x000C | Hardware / software version |
| 0x000E | Serial number |
| 0x0010 | Set slave address |
| 0x0012 | Set measurement offset |
| 0x0014 | Set baud rate |
| 0x0020 | Single measurement |
| 0x0021 | Continuous measurement |
| 0x0022 | Read measurement result |
| 0x01BE | Laser on/off |

## Result frame: observed, not documented

The firmware receives 13-byte frames: `AA <rw/addr> 00 <func> 00 04 <d3 d2 d1 d0> <x1 x0> <checksum>`, where `func` is 0x20, 0x21 or 0x22.
The count field says 4, yet 6 data bytes follow.
- Bytes 6–9: distance in mm, BCD.
- Bytes 10–11: unknown. Probably signal quality, to be verified (roadmap 1.1).
