# CLAUDE.md

Guidance for Claude Code when working in this repository.

## Purpose

A single-plane ("frame") 360° laser scanner for measuring rooms and niches.
It speeds up on-site measurements for furniture and built-in cabinetry design.

**Measuring principle:** a laser rangefinder is mounted perpendicular to a stepper motor shaft.
The shaft lies parallel to the floor, so one full rotation sweeps a vertical plane.
Each sample is an `(angle, distance)` pair, which gives a 2D polar profile of the room cross-section.

**Status:** a proof of concept works. The firmware is about to be almost fully rewritten.
Treat the existing code (`src/`, `plot_results.py`) as reference for how the hardware behaves, not as an architecture to extend.

## Hardware

- **MCU:** ESP32 DevKit V1. PlatformIO board `esp32doit-devkit-v1`, Arduino framework.
- **Motor:** Joy-IT NEMA08-05HS stepper, direct drive (no gearing). 1/8 microstepping, so one revolution is 1600 µsteps. Finer modes make the motor skip microsteps.
- **Motor driver:** Pololu Tic T825, controlled over I2C (default address `0x0F`). Library: `pololu/Tic`. The command timeout is disabled in the Tic settings, on purpose.
- **Encoder:** Broadcom HEDM-5500 B13, on the same shaft as the motor. It is powered from 5 V, and its outputs go through resistor dividers to 3.3 V. Read in full-quadrature mode with `madhephaestus/ESP32Encoder`, with the PCNT glitch filter at its maximum (1023 APB cycles, derived from the datasheet in `hw_config.h`). Counts/rev must be confirmed by measurement (option "B" is 1000 CPR per the datasheet, which gives 4000 counts/rev). Datasheet summary: `docs/vendor/hedm5500/`. There is no index pulse. The angle zero is set manually with the zero button (GPIO32) or the `zero` command, which zero the encoder count and the Tic position together.
- **Laser rangefinder:** M01, **5 m variant**, UART at 9600 8N1. Datasheet: ±2 mm, 0.3–4 s per single measurement. In continuous mode, frames arrive about every 335 ms, and the module stops continuous mode on its own after a while. Binary protocol: frames start with `0xAA`, the checksum is the sum of bytes `[1..n-2]`, and the distance is BCD in mm. Vendor docs (images, incomplete) and a summary are in `docs/vendor/m01/`.
- **Mechanics:** the laser cable runs through the motor shaft and the encoder, with a cable loop at the back that allows one free 360° turn. Do not rotate more than about one turn in one direction. The firmware enforces soft limits of ±850 µsteps around position 0 (`MOTOR_LIMIT_MIN/MAX` in `hw_config.h`), so position 0 must be set with the cable in its neutral position.

### Current hardware: hand-wired prototype (development target)

**All development currently targets the prototype.** The pins below are the ones in use now.

| Signal               | ESP32 pin        | Notes                                      |
|----------------------|------------------|--------------------------------------------|
| Encoder A / B        | GPIO34 / GPIO35  | Input-only pins, no internal pull-ups      |
| Laser UART2 RX / TX  | GPIO17 / GPIO16  | As configured in `LZR.begin(...)`          |
| Laser ENA            | GPIO5            | HIGH = on; used for power-cycle reset      |
| I2C SDA / SCL        | GPIO21 / GPIO22  | Tic T825                                   |
| Zero button          | GPIO32           | Manual push button to GND, internal pull-up, software debounce |

### Future hardware: dedicated PCB (in production, not yet assembled)

KiCad project: `/home/pawel-services/Workspace/pcb_laser/laser_pcb`.
The firmware will be migrated to it once the PCB is assembled. Differences from the prototype: encoder A/B are swapped, laser RX/TX are swapped, there is no laser ENA line, the manual zero button on GPIO32 is replaced by the D2F-01F home switch (same pin, also active LOW, with an external pull-up and RC filter), and a status LED is added.

| Signal               | ESP32 pin        | Notes                                      |
|----------------------|------------------|--------------------------------------------|
| Encoder A            | GPIO35           | 5 V signal through divider, input-only pin |
| Encoder B            | GPIO34           | 5 V signal through divider, input-only pin |
| Laser UART2 RX       | GPIO16           | ESP RX ← laser TX                          |
| Laser UART2 TX       | GPIO17           | ESP TX → laser RX                          |
| I2C SDA / SCL        | GPIO21 / GPIO22  | Shared by Tic T825 and an OLED header      |
| Home switch (D2F-01F)| GPIO32           | RC-filtered                                |
| Status LED           | GPIO4            |                                            |

Power: 12 V input → Tic VIN, and an LM2596 regulator → 5 V for the ESP32 and encoder.

## Target architecture

- **ESP32 = thin real-time acquisition device.** It handles motor control, encoder reading, laser communication and homing. It streams raw samples (encoder count, distance, sequence number) over **BLE**.
- **Phone app = all processing.** It builds the point cloud, detects walls and corners, computes dimensions and handles export. The ESP32 is too weak for heavier algorithms, so keep it out of that role.
- The Python tools in `tools/` (log → PLY, PLY → DXF) are temporary PC-side analysis tools.

## Engineering rules

- Write code, comments and documentation in English.
- Do not use empirical "fudge factors". Constants must come from datasheets or from a documented calibration procedure.
- All hardware constants (pins, I2C addresses, resolutions, baud rates) live in `include/hw_config.h`. Do not hard-code them elsewhere.
- The hardware variant is selected by the PlatformIO env: `proto` (`-DHW_PROTO`, default) now, and `pcb` (`-DHW_PCB`, currently commented out) after the PCB is assembled.
- Do not commit `logs/` or `data/raw/`.

## Repository layout

```
src/            firmware (PlatformIO, Arduino)
lib/            hardware-independent firmware libraries (unit-tested on the PC)
test/           Unity tests for lib/ (env: native)
include/        hw_config.h: hardware constants per board
tools/          Python PC tools (see tools/README.md)
data/           measurement data (see data/README.md)
docs/           roadmap, calibration procedure, vendor docs (docs/vendor/m01/)
logs/           serial monitor logs from the log2file filter (gitignored)
```

## Commands

```sh
pio run                  # build (default env: proto)
pio run -t upload        # flash
pio test -e native       # unit tests for lib/ on the PC (no hardware)
pio device monitor       # serial monitor (logs saved to logs/)
python3 tools/plot_results.py logs/<file>.log --angular-offset <deg>   # log → .ply
python3 tools/ply2dxf.py <file>.ply                                    # .ply → .dxf (Siemens NX)
```

Serial output: samples are `S,<seq>,<t_req_ms>,<t_rx_ms>,<enc_before>,<enc_after>,<tic_pos>,<dist_mm>,<quality>` lines (format in `lib/SampleFormat`), and a `#H,...` scan header plus a `#C,...` column line describe them. Every other line starts with `#`.

Serial commands are lines (press Enter); `?` prints the full list. A single letter is a laser/test command (`Q` single shot, `C`/`X` continuous, `T`/`V`/`E` status, `H` hex dump, `M` max loop period).
Motor commands are words: `en`/`de` energize/de-energize (the only way the motor powers down), `mv <n>` move by n µsteps, `mt <pos>` move to position, `stop`, `zero` (encoder count and Tic position = 0, refused while moving; a click on the zero button does the same), `ms` status (also shows the button state).

## Planning docs

- [docs/ROADMAP.md](docs/ROADMAP.md): the ordered work plan. Check it before starting a task, and update its status markers.
- [docs/CALIBRATION_PROCEDURE.md](docs/CALIBRATION_PROCEDURE.md): accuracy experiments on the reference niche (E0–E8).

## Open decisions (TBD)

- Target measurement accuracy and angular resolution. These will come from the calibration results.
- BLE protocol and phone app technology.
- Geometry model parameters (r₀, e, θ₀). To be measured in the calibration procedure.
