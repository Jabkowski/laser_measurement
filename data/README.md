# Data

| Folder | Content | In git |
|---|---|---|
| `raw/` | Raw monitor logs of measurement runs, named `<date>_<experiment>_<run>.log` (e.g. `2026-12-10_E3_cold_01.log`). Copied from `logs/` after a run. Never edited. | No |
| `results/` | Analysis outputs (CSV, plots, reports) from the tools in `tools/`. | Yes |
| `samples/legacy/` | Small scans from the PoC, kept as test input for the tools. | Yes |

## samples/legacy

All files were recorded with the PoC firmware (continuous mode, step on each laser frame).
The angle in the `.ply` files uses the old 4096-count scale with a 3.45 % empirical correction, so they are **not** calibrated.

| File | Content |
|---|---|
| `first_measurement.txt`, `second_test.txt` | Early raw logs (`<m> Enc: <count> dt=<ms>`) |
| `garderoba_1.txt`, `garderoba_1.ply` | Wardrobe scan: raw log and point cloud |
| `wneka_pod_schodami.ply` | Niche under the stairs, point cloud |
