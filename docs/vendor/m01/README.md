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

### Read requests and register replies (pages 6–8)

- A read request is only 5 bytes: `AA 80 00 <func> <cs>`, e.g. temperature `AA 80 00 07 87`.
- The reply has count = 1 and two data bytes: `AA 80 00 <func> 00 01 <hi> <lo> <cs>` (9 bytes).
  Vendor example: hardware version `AA 80 00 0A 00 01 25 02 B2`, which confirms the checksum rule.
- Status (0x0000): the two data bytes are the error code. The vendor example `AA 80 00 00 00 01 FF FF 7F` is listed without explanation.
- Writes (laser on/off, measurement commands) use `RW/addr = 0x00`, count = 1 and one 16-bit data word.

The parser in `lib/M01Protocol` uses this length rule: measurement funcs with count = 4 → 13 bytes (observed), otherwise `7 + 2 × count`. Every frame is also checked by its checksum.

## Result frame: observed, not documented

The firmware receives 13-byte frames: `AA <rw/addr> 00 <func> 00 04 <d3 d2 d1 d0> <x1 x0> <checksum>`, where `func` is 0x20, 0x21 or 0x22.
The count field says 4, yet 6 data bytes follow.
- Bytes 6–9: distance in mm, BCD.
- Bytes 10–11: unknown. Probably signal quality, to be verified (roadmap 1.1).

## To verify on hardware (roadmap 1.1)

Use the firmware's hex dump (`H`) and record the results here:

- [ ] Which command triggers a single measurement: write 0x0020 (`Q`) or the PoC's write 0x0022 (`P`). Measured reply time.
- [ ] Whether laser on/off (0x01BE) and the measurement commands send an acknowledge frame, and its format.
- [ ] How continuous mode stops: laser off (`X`), any other command, or only on its own. Time until it stops on its own.
- [ ] Error frames: format of the reply when there is no target or the signal is too weak.
- [ ] Bytes 10–11 of the result frame: at a fixed distance, compare a white wall, the wall covered with dark cloth, and the target tilted at about 60° (about 20 shots each). If the value follows the return strength while the distance stays, it is signal quality.
- [ ] Register read reply time (the driver's `REG_TIMEOUT_MS` = 200 ms is a guess).
