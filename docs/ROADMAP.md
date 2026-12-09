# Roadmap

Ordered work plan, from the current PoC to a calibrated scanner.
The immediate goal is phase 3: **measure the accuracy the laser + encoder can actually achieve**, using the reference niche.
The experiment itself is described step by step in [CALIBRATION_PROCEDURE.md](CALIBRATION_PROCEDURE.md).

All firmware work targets the **hand-wired prototype** until the PCB is assembled (phase 6).

Status legend: `[ ]` todo, `[~]` in progress, `[x]` done.

---

## Phase 0: Housekeeping (done)

- [x] **Consolidate the two code copies.** `main` now contains the later firmware variant and `ply2dxf.py`. The legacy scans from the old folder (`~/Documents/other/laser_tic_encoder`) were copied to `data/samples/legacy/`. The old folder is no longer needed.
- [x] **Repository layout:** `src/`, `include/`, `tools/` (with `requirements.txt`), `docs/`, and `data/` (`raw/` gitignored, `results/`, `samples/`). See `data/README.md` and `tools/README.md`.
- [x] **Vendor docs:** the M01 documentation was copied to `docs/vendor/m01/`, with an English summary in its README.
- [x] **Hardware config header** `include/hw_config.h`, with the PlatformIO env `proto` (`-DHW_PROTO`, default). The `pcb` env is prepared but commented out. The firmware uses the header for all pins, the I2C address and baud rates.

## Phase 1: Firmware for reliable measurements

Goal: every sample is a provable `(encoder count, distance)` pair, taken while the shaft is not moving.

- [x] **1.1 Non-blocking laser driver.** Protocol in `lib/M01Protocol` (unit tests: `pio test -e native`), driver in `src/LaserM01.*`. Verified on the prototype (2026-12-06): single shot 352–385 ms, register reads 25–72 ms, loop period < 1 ms, bytes 10–11 = signal strength (BCD). Details and the remaining open checks: [vendor/m01/README.md](vendor/m01/README.md#to-verify-on-hardware-roadmap-11).
  Continuous mode works but **cannot be stopped on command yet** (see phase 4). Phases 1–3 use single shots only.
  - A UART byte parser as a state machine. Remove the blocking `readMeters()` and `delay()` from `loop()`.
  - Commands: single measurement (0x0020), continuous (0x0021), read result (0x0022), laser on/off (0x01BE), status/error (0x0000), temperature (0x0007), input voltage (0x0006).
  - A raw hex dump debug mode.
  - **Verify the 13-byte result frame.** Bytes 6–9 are the BCD distance. Bytes 10–11 are probably signal quality, but this is not in the docs. Confirm by covering or angling the target.
- [x] **1.2 Motor control fixes.** `TicManager` replaced by `src/Motor.*` and a line command parser (`en`, `de`, `mv`, `mt`, `stop`, `zero`, `ms`). Tested on the prototype on 2026-12-08: energize, relative/absolute moves, 1 µstep moves and soft limits work; the encoder follows at about 2.5 counts/µstep.
  Decisions (2026-12-06/07): soft limits ±850 µsteps around 0 (cable loop, see `hw_config.h`); the Tic command timeout stays disabled on purpose, so the firmware sends no keep-alive; the Tic step mode is checked against `TIC_MICROSTEPS` at boot; after an ESP32-only reset the Tic keeps its position, so the firmware reports it and never zeroes it on its own.
  - Detect the end of a move with `getCurrentPosition() == target`, not `getTargetPosition()`.
  - Keep the motor energized for the whole scan. Energize and de-energize only through explicit commands.
  - Take the limits from config. At 1/8 microstepping, one revolution is 1600 µsteps.
  - Tic command timeout must be disabled in the Tic settings (deliberate choice). Found enabled (~2 s) on the prototype on 2026-12-08: the Tic de-energized the motor about 2 s after every command (errors 0x00C0). The firmware now reads this setting at boot and refuses moves if it is not 0 (`ms` shows `cmd_timeout`). It also sends "Reset command timeout" at boot and on `de`, to clear the CommandTimeout bit latched at Tic startup.
- [x] **1.3 Encoder.** Enable the glitch filter (`encoder.setFilter(...)`). Read the count exactly at sample events. Add a command to zero it (zeroing is manual until the home switch exists). Verified on the prototype 2026-12-09: `enc_before == enc_after` at standstill, a 1600 µstep round trip returns within 1–2 counts (no lost edges), measurement window 302–383 ms.
  Findings for 1.5 / E1: the count can still change by 1 count during a measurement taken 1.3 s after "move done" (settling, or the shaft resting on an encoder edge); the before/after check catches it. One revolution (1600 µsteps, ends approached from opposite directions) gave 3983 counts instead of 4000; the likely cause is direction hysteresis and the cable load, so E1 must approach both ends from the same direction.
  - [x] Zero: the `zero` command and a manual push button on GPIO32 (prototype, added 2026-12-07) both zero the encoder and the Tic position together, at standstill. The button is debounced in software (`lib/Debounce`, unit-tested).
  - [x] Glitch filter: `ENC_FILTER_APB_CYCLES = 1023` (12.79 µs, the PCNT maximum), set explicitly instead of the library's undocumented default of 250. It is derived from the HEDM-5500 datasheet (AV02-1046EN: minimum state width 90 − ΔS max 45 = 45 °e) and passes real edges up to 15640 µstep/s. The boot output and `ms` warn if the Tic max_speed exceeds that. Values: [vendor/hedm5500/README.md](vendor/hedm5500/README.md).
  - [x] Count at sample events: `LaserM01` reads the encoder through a stamp hook at both edges of the measurement window. `enc_before` is taken right before the measurement command goes to the UART; `enc_after` when the result frame completes. In continuous mode frames have no request, so a window runs from the previous frame (or the start command) to this frame.
- [x] **1.4 Machine-readable output.** Format in `lib/SampleFormat` (unit-tested). One line per sample:
  ```
  S,<seq>,<t_req_ms>,<t_rx_ms>,<enc_before>,<enc_after>,<tic_pos>,<dist_mm>,<quality>
  ```
  `t_req_ms` was added (2026-12-08) so the measurement duration and midpoint can be computed (E3, phase 4 variant C). `quality` = signal strength from bytes 10–11, −1 if not valid BCD. `tic_pos` = the last Tic position read, at the time the line is printed.
  Header: `#H,fw=<git describe>,mode=<mode>,step=<n>,settle_ms=<n>,repeats=<n>` (`-` = not used), followed by `#C,<column names>`. It is printed at boot (`mode=idle`), before the first `Q`/`P` (`mode=single`), and on `C` (`mode=poc_cont`, `step=1`). The firmware version comes from `tools/pio_git_version.py`.
  All other lines start with `#`. The monitor's `time` filter puts a timestamp before every logged line, so parsers must accept an optional time prefix before `S,`/`#`.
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

**Prerequisite: stopping continuous mode.** Deferred until calibration is done and the single-shot scan speed is known; only then is it clear whether continuous mode is needed at all. Known so far (2026-12-06):
- Laser-off (0x01BE) is acknowledged but does **not** stop continuous mode.
- The module stops by itself after 455 frames (~160.8 s); the driver auto-restarts it after 4 s without frames.
- Result frames carry the code of the last command received in their func field, not a measurement code.
- Not tested yet: stop byte 0x58, single-shot command, status read. The firmware can try each (`Z` selects the method, `X` sends it and reports how many frames still arrive in the next 4 s). ENA power cycle (`R`) works on the prototype only; the PCB has no ENA line.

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
- [ ] Homing routine on the D2F-01F switch, and a repeatable angle zero. GPIO32 input handling (`src/HomeSwitch.*`) already exists from the prototype button; only the motor search routine is new. Measure homing repeatability with the encoder.
- [ ] Re-run E1 and E5 to confirm nothing changed.

## Phase 7: BLE and phone app

- [ ] Design the BLE protocol (raw samples + scan metadata + calibration constants).
- [ ] Choose the phone app technology.
- [ ] Port the analysis (wall fitting, dimensions, DXF export) from the Python tools to the app.
