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
- **Encoder:** Broadcom HEDM-5500 B13, on the same shaft as the motor. It is powered from 5 V, and its outputs go through resistor dividers to 3.3 V. Read in full-quadrature mode with `madhephaestus/ESP32Encoder`. Counts/rev must be confirmed by measurement (option "B" is expected to be 1000 CPR, which gives 4000 counts/rev). There is no index or home yet, so zero is set manually.
- **Laser rangefinder:** M01, **5 m variant**, UART at 9600 8N1. Datasheet: ±2 mm, 0.3–4 s per single measurement. In continuous mode, frames arrive about every 335 ms, and the module stops continuous mode on its own after a while. Binary protocol: frames start with `0xAA`, the checksum is the sum of bytes `[1..n-2]`, and the distance is BCD in mm. Vendor docs (images, incomplete) are in `~/Documents/Freecad_files/laser_models/dane_lasera_z_ali/`.
- **Mechanics:** the laser cable runs through the motor shaft and the encoder, with a cable loop at the back that allows one free 360° turn. Do not rotate more than about one turn in one direction.

### Current hardware: hand-wired prototype (development target)

**All development currently targets the prototype.** The pins below are the ones in use now.

| Signal               | ESP32 pin        | Notes                                      |
|----------------------|------------------|--------------------------------------------|
| Encoder A / B        | GPIO34 / GPIO35  | Input-only pins, no internal pull-ups      |
| Laser UART2 RX / TX  | GPIO17 / GPIO16  | As configured in `LZR.begin(...)`          |
| Laser ENA            | GPIO5            | HIGH = on; used for power-cycle reset      |
| I2C SDA / SCL        | GPIO21 / GPIO22  | Tic T825                                   |

### Future hardware: dedicated PCB (in production, not yet assembled)

KiCad project: `/home/pawel-services/Workspace/pcb_laser/laser_pcb`.
The firmware will be migrated to it once the PCB is assembled. Differences from the prototype: encoder A/B are swapped, laser RX/TX are swapped, there is no laser ENA line, and a home switch and status LED are added.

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
- `plot_results.py` (log → PLY point cloud) is a temporary PC-side analysis tool.

## Engineering rules

- Write code, comments and documentation in English.
- Do not use empirical "fudge factors". Constants must come from datasheets or from a documented calibration procedure.
- Keep all hardware constants (pins, I2C addresses, resolutions, baud rates) in one config location that matches the PCB.
- Keep pin assignments switchable between prototype and PCB (e.g. a build flag or a separate PlatformIO env), so the PCB migration is a config change.
- Do not commit `logs/`.

## Commands

```sh
pio run                  # build
pio run -t upload        # flash
pio device monitor       # serial monitor (logs saved to logs/)
python plot_results.py logs/<file>.log --angular-offset <deg>   # log → .ply
```

## Planning docs

- [docs/ROADMAP.md](docs/ROADMAP.md): the ordered work plan. Check it before starting a task, and update its status markers.
- [docs/CALIBRATION_PROCEDURE.md](docs/CALIBRATION_PROCEDURE.md): accuracy experiments on the reference niche (E0–E8).

An older copy of the project, `~/Documents/other/laser_tic_encoder`, holds a later firmware variant and `ply2dxf.py`. It is to be merged here (roadmap phase 0).

## Open decisions (TBD)

- Target measurement accuracy and angular resolution. These will come from the calibration results.
- BLE protocol and phone app technology.
- Geometry model parameters (r₀, e, θ₀). To be measured in the calibration procedure.
