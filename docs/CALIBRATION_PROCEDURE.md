# Calibration and accuracy procedure

This procedure answers one question: **what accuracy can the laser + encoder set achieve after calibration?**
Follow the steps in order. Fill in the `Result` fields and keep the raw logs.

Prerequisite: firmware phases 1.1–1.6 and tools 2.1–2.5 from [ROADMAP.md](ROADMAP.md).
Every experiment uses the **stop-and-measure** mode unless stated otherwise.

## Reference niche

A machine-cut rectangular frame with straight white inner walls, chosen for good laser reflection.
The scanner is mounted on the back panel, and the laser head reaches through a hole.
The scan plane is parallel to the back panel, so the beam sweeps the inner white walls of the frame.

| Parameter                                        | Value |
|--------------------------------------------------|-------|
| Inner width W (nominal / measured), mm           |       |
| Inner height H (nominal / measured), mm          |       |
| Wall depth (frame depth above the back panel), mm|       |
| Scan plane height above the back panel, mm       |       |
| Reference instrument and its accuracy            |       |
| Scanner position (hole centre to left/bottom wall), mm |  |

## Run log convention

- One log file per run. The monitor writes to `logs/`. After the run, copy the log to `data/raw/<date>_<experiment>_<run>.log`.
- Before each run, write down the room temperature, the time since power-on (laser warm-up), and the firmware commit.
- Do not edit raw logs. Analysis outputs go to `data/results/`.

---

## E0: Setup and reference dimensions

**Purpose:** know the ground truth and make sure the scan plane really lies inside the frame walls.

1. Measure the inner W and H of the niche with the best available tool, at 3 places along each wall. Write down the spread; it shows how straight and parallel the walls are.
2. Check that the motor shaft is perpendicular to the back panel. Use a square, or check that the laser spot stays at the same height above the back panel on all four walls. A tilted plane makes the beam hit the back panel or leave the frame, and it stretches dimensions by 1/cos(tilt).
3. Measure r₀ mechanically, as far as possible: the distance from the rotation axis to the laser's reference face (front edge of the module). This gives a starting value for calibration.
4. Zero the encoder manually at a marked reference angle, for example beam pointing at the bottom wall, perpendicular. Turn the shaft to the mark, then press the zero button (GPIO32) or send `zero`. This zeroes the encoder and the Tic position together. Log the `enc_before` value it prints: repeated zeroing at the same mark gives the repeatability of the manual reference.

**Result:** W = ___, H = ___, wall spread = ___, r₀ (mechanical) = ___, tilt check = ___

## E1: Encoder counts per revolution

**Purpose:** confirm the angle scale (expected 4000 counts/rev for HEDM-5500 option B in full quad). This replaces the 4096 − 3.45 % fudge factor.

The cable loop allows only about one turn, so the scale is measured over a single revolution, and the laser itself serves as a precise angle mark.

1. Find the angle at which the beam is perpendicular to one wall: the minimum measured distance, found by fine stepping around it. Record the encoder count.
2. Rotate +360° and find the same minimum again. Record the count.
3. Rotate back to the start and check that the count returns to the step 1 value.
4. Repeat 3 times, and on 2 different walls.

**Analysis:** counts/rev = count difference between steps 2 and 1. Check how far the count returns after the round trip: this shows missed or glitch counts. Fitting a parabola to the distance-vs-count values around the minimum gives sub-count precision.
**Pass:** the return error is ≤ 1–2 counts. The counts/rev value is consistent between runs.
**Result:** counts/rev = ___, return error = ___

## E2: Microstep vs encoder linearity

**Purpose:** at 1/8 microstepping, how unevenly does the shaft really move? The motor seems to "skip" finer microsteps. This shows why the angle must come from the encoder and not from the step count.

1. Run one full revolution in single microsteps (1600 µsteps), with the settle time, and record `tic_pos` and the encoder count at every position.
2. Repeat in the opposite direction.

**Analysis:** plot encoder count against µstep, and the deviation from a straight line. Look for steps or plateaus at full-step positions, and for hysteresis between directions.
**Result:** max deviation = ___ counts, hysteresis = ___ counts

## E3: Laser static noise and warm-up

**Purpose:** the distance noise of a single measurement, and its drift after power-on.

1. Cold start: power on, point at the middle of a wall perpendicular to it, and record 200 single measurements right away. Record the laser temperature (0x0007) every 20 measurements.
2. After 15 minutes of operation, repeat 200 measurements.
3. Repeat step 2 at the shortest and the longest wall distance in the niche.

**Analysis:** mean, σ, min/max, and the trend over time. Compare cold and warm.
**Result:** σ = ___ mm (near), ___ mm (far), warm-up drift = ___ mm, warm-up time needed = ___

## E4: Laser distance offset

**Purpose:** a constant distance bias (the laser reference point, plus r₀).

1. With the beam perpendicular to each of the four walls (find the minimum distance by fine stepping around the expected angle), take 50 measurements.
2. Compare: d_left + d_right + 2·(r₀ + offset) = W, and the same for top/bottom with H.

**Analysis:** solve for (r₀ + offset) from both axes. The two values should agree. If they do not, suspect a scale error or a tilted plane.
**Result:** r₀ + offset from W = ___, from H = ___

## E5: Full niche scans (baseline data)

**Purpose:** the main data set for calibration and accuracy.

1. Warm up the laser (per E3).
2. Run 5 full 360° stop-and-measure scans. Suggested settings: step = 3 µsteps (about 0.7°), K = 3 measurements per position.
3. Run 2 scans with step = 1 µstep, to see whether finer resolution improves the fitted dimensions.

**Analysis** (`fit_niche.py`, with nominal parameters, no calibration yet):
- Residuals of the points from each wall line (σ, max): the noise.
- Width, height and corner angles compared with E0: the raw systematic error.
- Spread between the 5 scans: repeatability.

**Result:** raw W error = ___, H error = ___, corner angle error = ___, repeatability = ___

## E6: Geometry calibration

**Purpose:** estimate the model parameters from the data, instead of tuning them by hand.

Model: `P = R(θ + θ₀) · [r₀ + d, e]`, where `θ = count · 360 / counts_per_rev`.

1. Fit counts/rev, θ₀, r₀ and e (plus the unknown scanner pose inside the niche) with `calibrate.py`, using 3 of the 5 E5 scans.
2. Check that the fitted counts/rev agrees with E1, and that r₀ agrees with E0 and E4. A big disagreement means a model or setup error, not a parameter to keep.

**Result:** counts/rev = ___, θ₀ = ___, r₀ = ___, e = ___

## E7: Validation

**Purpose:** prove that the calibration generalises and was not fitted to one data set.

1. Apply the E6 parameters to the 2 E5 scans that were **not** used in the fit.
2. If possible, mount the scanner in a **second position** (another hole or offset mount) and scan 3 times. Parameters that are only fitted to one position can hide errors.

**Analysis:** W and H error, corner angles, residuals.
**Result (final accuracy):** wall dimension error = ___ mm, single point error (σ) = ___ mm, at distances ___

## E8: Fast mode comparison (phase 4)

**Purpose:** decide whether a faster scan mode is good enough.

1. Run 3 scans with each fast-mode variant (A, B, C from the roadmap), using the E6 calibration.
2. Compare W, H and residuals with the E7 stop-and-measure results, and record the scan time.

**Result:** variant / time / W error / H error / residual σ: ___

---

## Error budget reference

The lateral error from 1 encoder count (4000 counts/rev ≈ 0.09°):

| Distance | Error |
|---|---|
| 0.5 m | 0.8 mm |
| 1 m | 1.6 mm |
| 2 m | 3.1 mm |

Laser datasheet accuracy is ±2 mm.
A single point is therefore limited to a few mm. Wall dimensions come from lines fitted to many points, so they can be considerably better. That is why the final result is expressed as a **fitted dimension error**.
