# PC tools

Python tools for analysing scans on a PC. Run them from the repository root.
They are temporary helpers: the target is to run the analysis in the phone app (see `docs/ROADMAP.md`).

Install the dependencies with:

```bash
pip install -r tools/requirements.txt
```

| Tool | Purpose |
|---|---|
| `plot_results.py` | Monitor log (`logs/*.log`) → PLY point cloud |
| `ply2dxf.py` | PLY point cloud → 2D DXF (R12) for Siemens NX |
| `pio_git_version.py` | PlatformIO pre-build script: defines `FW_VERSION` from `git describe` (not run by hand) |

## plot_results.py

```bash
python3 tools/plot_results.py logs/<file>.log --angular-offset <deg>
```

Pairs distance lines with encoder counts from the log, converts them to points in the XZ plane (mm), and writes `<log name>.ply` to the current directory.

It reads the `S,` sample lines (roadmap 1.4, angle from `enc_after`) and the older formats. It will be replaced by `parse_log.py` (roadmap 2.1).

Known limitation: the angle uses 4096 counts/rev with an empirical 3.45 % correction. This will be replaced by the calibrated value (see `docs/CALIBRATION_PROCEDURE.md`, E1).

## ply2dxf.py

Convert PLY point clouds (e.g. laser scans saved from FreeCAD) into a 2D DXF file
that can be imported into Siemens NX.

### Requirements

- Python 3
- numpy (`pip install numpy`)

No other dependencies (the DXF is written directly, `ezdxf` is not needed).

### Quick start

```bash
python3 tools/ply2dxf.py data/samples/legacy/wneka_pod_schodami.ply
```

This writes `wneka_pod_schodami_t15.dxf` next to the input file (the name includes the tolerance used).

### Usage

```
python3 tools/ply2dxf.py FILE.ply [FILE2.ply ...] [options]
```

| Option | Description |
|---|---|
| `-o, --output OUT.dxf` | Output file name (only with a single input file). Default: `<input>_t<tolerance>.dxf`, e.g. `scan_t15.dxf`. |
| `--plane auto\|xy\|xz\|yz` | Which two PLY axes become DXF X/Y. Default `auto`: the axis with the smallest spread is dropped. |
| `-t, --tolerance T` | Merge points into straight polyline segments: a point is dropped if it is within `T` of the line (PLY units). Default `15`; `0` keeps every point. |
| `--split GAP` | Start a new polyline wherever consecutive points are further apart than `GAP` (same units as the PLY). |
| `--no-points` | Do not write POINT entities. |
| `--no-polyline` | Do not write the polyline. |

### Examples

```bash
python3 tools/ply2dxf.py scan.ply -o profile.dxf      # custom output name
python3 tools/ply2dxf.py a.ply b.ply c.ply            # batch convert
python3 tools/ply2dxf.py scan.ply -t 5                # finer detail (more segments)
python3 tools/ply2dxf.py scan.ply -t 0                # no simplification, every point
python3 tools/ply2dxf.py scan.ply --split 100         # separate curves at gaps > 100
python3 tools/ply2dxf.py scan.ply --plane xz          # force XZ plane (PLY X -> DXF X, PLY Z -> DXF Y)
python3 tools/ply2dxf.py scan.ply --no-points         # polyline only
```

### What it does

1. Reads the vertices of an ASCII or binary (little/big endian) PLY. Faces and other elements are ignored.
2. Drops the flat axis (or the one you chose with `--plane`) and keeps the other two as X/Y, Z = 0.
3. Removes consecutive duplicate points.
   The polyline is then simplified (Ramer-Douglas-Peucker) with `--tolerance`, so noisy straight runs become single lines (the stairs scan becomes 5 vertices).
4. Writes an R12 ASCII DXF with two layers:
   - `POINTS`: one POINT entity per sample.
   - `SCAN_PATH`: a POLYLINE through the simplified points in scan order (several polylines with `--split`).

Values are copied unchanged (probably mm). NX uses the units you select in its DXF import dialog.

### Importing into NX

`File > Import > AutoCAD DXF/DWG`, select the `.dxf`, and choose the units that match your scan.

### Limitations

- Meant for planar scans. A true 3D cloud has no flat axis, so `auto` just drops the axis with the least spread. Pass `--plane` explicitly in that case.
- The polyline follows measurement order, so jumps between separate features appear as straight connecting lines. Use `--split GAP` to break them.
- Lists inside the vertex element of a PLY are not supported.
