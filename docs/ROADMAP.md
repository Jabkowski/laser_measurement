# Roadmap

Ordered work plan, from the current PoC to a calibrated scanner.
The immediate goal is phase 3: **measure the accuracy the laser + encoder can actually achieve**, using the reference niche.
The experiment itself is described step by step in [CALIBRATION_PROCEDURE.md](CALIBRATION_PROCEDURE.md).

All firmware work targets the **hand-wired prototype** until the PCB is assembled (phase 6).

Status legend: `[ ]` todo, `[~]` in progress, `[x]` done.

---

## Phase 0: Housekeeping

- [ ] **Consolidate the two code copies.** `~/Documents/other/laser_tic_encoder` holds a later firmware variant than this repo. That variant prints a single line per frame (`<m> Enc: <count> dt=<ms>`) and restarts the laser's continuous mode when frames stop, because the module stops continuous mode on its own after a while. It also holds `ply2dxf.py` and older scans. Take the useful parts into this repo, then stop using the old folder.
- [ ] **Repository layout:**
  ```
  src/            firmware (PlatformIO)
  include/        config headers (pins, constants)
  tools/          Python PC tools + requirements.txt
  docs/           roadmap, calibration procedure, vendor docs
  data/           scan data; raw logs gitignored, small reference scans committed
  ```
- [ ] **Vendor docs:** copy the M01 documentation (`~/Documents/Freecad_files/laser_models/dane_lasera_z_ali/`) into `docs/vendor/m01/`.
- [ ] **Hardware config header** (`include/hw_config.h`) holding all pins, the I2C address and resolutions. Add a PlatformIO env `proto` now and a `pcb` env later.

## Phase 1: Firmware for reliable measurements

Goal: every sample is a provable `(encoder count, distance)` pair, taken while the shaft is not moving.

- [ ] **1.1 Non-blocking laser driver.**
  - A UART byte parser as a state machine. Remove the blocking `readMeters()` and `delay()` from `loop()`.
  - Commands: single measurement (0x0020), continuous (0x0021), read result (0x0022), laser on/off (0x01BE), status/error (0x0000), temperature (0x0007), input voltage (0x0006).
  - A raw hex dump debug mode.
  - **Verify the 13-byte result frame.** Bytes 6–9 are the BCD distance. Bytes 10–11 are probably signal quality, but this is not in the docs. Confirm by covering or angling the target.
- [ ] **1.2 Motor control fixes** (`TicManager`).
  - Detect the end of a move with `getCurrentPosition() == target`, not `getTargetPosition()`.
  - Keep the motor energized for the whole scan. Energize and de-energize only through explicit commands.
  - Take the limits from config. At 1/8 microstepping, one revolution is 1600 µsteps.
  - Tic command timeout is currently disabled in the Tic settings. Record this as a deliberate choice.
- [ ] **1.3 Encoder.** Enable the glitch filter (`encoder.setFilter(...)`). Read the count exactly at sample events. Add a command to zero it (zeroing is manual until the home switch exists).
- [ ] **1.4 Machine-readable output.** One line per sample, for example:
  ```
  S,<seq>,<t_ms>,<enc_before>,<enc_after>,<tic_pos>,<dist_mm>,<quality>
  ```
  A `#` header holds the scan parameters (mode, step, settle time, repeats, firmware version). All debug or log lines start with `#`, so parsers skip them.
- [ ] **1.5 Stop-and-measure scan mode** (the calibration baseline). For each position:
  1. Move N µsteps.
  2. Wait for the move to finish.
  3. Wait for the settle time.
  4. Read the encoder.
  5. Take K single measurements.
  6. Read the encoder again.
  7. Emit the sample(s).

  Reject the sample if the encoder changed between the two reads. Parameters: step, settle ms, K, angular range. A scan is allowed to be slow.
- [ ] **1.6 Test commands** used by the calibration procedure:
  - Static repeat: N measurements at the current angle.
  - Encoder revolution test: rotate ±M full revolutions and report counts.
  - Status dump: laser temperature, voltage and error code.

**Timer interrupt?** It is not needed for now. The encoder is counted in hardware (ESP32 PCNT), and the UART has a hardware FIFO, so nothing is lost while `loop()` runs.
The real bottleneck is the laser measurement time: 0.3–4 s for a single shot per the datasheet, and about 335 ms between frames in continuous mode (measured).
A non-blocking `loop()` is enough. Revisit this only if measured timing jitter turns out to matter, or when BLE is added (then use a FreeRTOS task).

## Phase 2: PC analysis tools (`tools/`)

- [ ] **2.1** `parse_log.py`: monitor log → clean scan CSV (replaces the line-proximity pairing in `plot_results.py`).
- [ ] **2.2** Export: scan CSV → PLY, and bring `ply2dxf.py` (DXF for Siemens NX) over from the old folder.
- [ ] **2.3** `analyze_static.py`: noise statistics for static repeat runs (mean, σ, drift over time, histogram).
- [ ] **2.4** `fit_niche.py`: split points into walls, fit lines (least squares with outlier rejection, excluding points near corners), compute width, height and corner angles, residuals, a report and a plot.
- [ ] **2.5** `calibrate.py`: least-squares fit of the geometry parameters (counts/rev, θ₀, r₀, e) against the known niche dimensions.
- [ ] `requirements.txt` (numpy, scipy, matplotlib).

## Phase 3: Characterisation and calibration

- [ ] Run [CALIBRATION_PROCEDURE.md](CALIBRATION_PROCEDURE.md), experiments E0–E7.
- [ ] Write down the results: achievable accuracy for a single point and for a wall dimension. This decides the "target accuracy" open question.

## Phase 4: Fast scan mode

Stop-and-measure is the reference. A fast mode is accepted only if, on the niche, its error stays within an agreed margin of the reference.

- [ ] **A:** Step on every continuous frame. This is the current PoC; the measurement is smeared by the motion.
- [ ] **B:** Step on a frame, then discard the next frame (it was measured during the motion). About 2× slower, but synchronous.
- [ ] **C:** Constant slow rotation with timestamps, and the angle interpolated from the encoder at the measurement midpoint.
- [ ] Run experiment E8 for each variant and pick one.

## Phase 5: Calibrated geometry in the product

- [ ] Calibration constants (counts/rev, θ₀, r₀, e) live in config, each with its source (datasheet or calibration run id and date). No fudge factors.
- [ ] Decide where the geometry model is applied. Proposal: the ESP32 sends raw data plus calibration constants, and the phone or PC applies the model.

## Phase 6: PCB migration (after the PCB is assembled)

- [ ] Add the `pcb` env with the new pin map: encoder A/B swapped, laser RX/TX swapped, no laser ENA, home switch on GPIO32, status LED on GPIO4.
- [ ] Homing routine on the D2F-01F switch, and a repeatable angle zero. Measure homing repeatability with the encoder.
- [ ] Re-run E1 and E5 to confirm nothing changed.

## Phase 7: BLE and phone app

- [ ] Design the BLE protocol (raw samples + scan metadata + calibration constants).
- [ ] Choose the phone app technology.
- [ ] Port the analysis (wall fitting, dimensions, DXF export) from the Python tools to the app.
