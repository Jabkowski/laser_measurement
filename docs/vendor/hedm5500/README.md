# Broadcom HEDM-5500 B13 optical encoder

Source: Broadcom (Avago) datasheet **AV02-1046EN**, "HEDS-5500/5540, HEDS-5600/5640, HEDM-5500/5540, HEDM-5600/5640", dated November 25, 2009.
Copy used: <https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/2988/HEDM-55xx,560x,%20HEDS-55xx,56xx.pdf> (read 2026-12-08).

## Part number

`HEDM-5500 B13` (ordering table, film codewheel): HEDM-5 · **5** standard mounting · **0** two channels (no index) · **0** no through hole · **B** 1000 CPR · **13** 8 mm shaft.
Full quadrature gives 4 × 1000 = 4000 counts/rev (nominal; confirmed by calibration E1).

## Values used by the firmware

| Parameter | Sym. | Typ. | Max. | Unit | Note |
|---|---|---|---|---|---|
| Pulse width error (HEDM-5500, two channel) | ΔP | 10 | 45 | °e | deviation from 180 °e |
| Logic state width error | ΔS | 10 | 45 | °e | deviation from 90 °e |
| Phase error | ΔΦ | 2 | 15 | °e | |
| Position error | ΔΘ | 10 | 40 | min of arc | |
| Cycle error | ΔC | 3 | 7.5 | °e | |
| Count frequency | f | | 100 | kHz | rpm × N / 60; guaranteed to 100 kHz |
| Supply voltage | VCC | 4.5–5.5 | | V | ripple < 100 mVp-p |
| Rise time | tr | 200 | | ns | CL = 25 pF |

Typical values at VCC = 5.0 V, 25 °C.

**Glitch filter** (`ENC_FILTER_APB_CYCLES` in `include/hw_config.h`): the shortest legitimate logic state is 90 − ΔS max = **45 °e**, i.e. 1/8 of a count cycle.
With the PCNT maximum filter of 1023 APB cycles (12.79 µs at 80 MHz), real edges pass up to 9.78 rev/s (15640 µstep/s at 1/8 microstepping).
The scanner runs far slower than that.

The ESP32 inputs see the outputs through resistor dividers (5 V → 3.3 V). With the input capacitance this slows the edges somewhat; check on a scope if count errors ever show up in E1.
