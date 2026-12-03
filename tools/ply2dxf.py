#!/usr/bin/env python3
"""Convert PLY point clouds (ascii or binary) to a 2D DXF (R12) for Siemens NX.

Usage:
    python3 ply2dxf.py file.ply [more.ply ...] [-o out.dxf] [--plane auto|xy|xz|yz]
                       [--split GAP] [--tolerance T] [--no-points] [--no-polyline]

The flattened axis is dropped automatically (--plane auto): the axis with the
smallest spread is removed and the remaining two become DXF X/Y.
--tolerance T (default 15) merges points into straight segments (Ramer-Douglas-Peucker);
use 0 to keep every point.
--split GAP starts a new polyline when consecutive points are further apart than GAP.
Requires only numpy.
"""
import argparse
import sys
from pathlib import Path

import numpy as np

PLY_TYPES = {
    "char": "i1", "int8": "i1", "uchar": "u1", "uint8": "u1",
    "short": "i2", "int16": "i2", "ushort": "u2", "uint16": "u2",
    "int": "i4", "int32": "i4", "uint": "u4", "uint32": "u4",
    "float": "f4", "float32": "f4", "double": "f8", "float64": "f8",
}


def read_ply(path):
    """Return an (N, 3) float array with the vertex x, y, z."""
    with open(path, "rb") as f:
        if f.readline().strip() != b"ply":
            raise ValueError("not a PLY file")
        fmt, elements = None, []  # elements: [name, count, [(prop, type)]]
        while True:
            line = f.readline()
            if not line:
                raise ValueError("missing end_header")
            p = line.decode("ascii", "replace").split()
            if not p:
                continue
            if p[0] == "format":
                fmt = p[1]
            elif p[0] == "element":
                elements.append([p[1], int(p[2]), []])
            elif p[0] == "property":
                if p[1] == "list":
                    if len(elements) == 1:
                        raise ValueError("list property in vertex element not supported")
                    continue  # e.g. face lists: ignored, only vertices are read
                elements[-1][2].append((p[2], p[1]))
            elif p[0] == "end_header":
                break

        vert = elements[0]
        if vert[0] != "vertex":
            raise ValueError("first element is not 'vertex'")
        names = [n for n, _ in vert[2]]
        if not {"x", "y", "z"} <= set(names):
            raise ValueError("vertex has no x/y/z")

        if fmt == "ascii":
            data = np.loadtxt(f, max_rows=vert[1], ndmin=2)
            cols = [names.index(c) for c in "xyz"]
            return data[:, cols].astype(float)

        endian = "<" if fmt == "binary_little_endian" else ">"
        dt = np.dtype([(n, endian + PLY_TYPES[t]) for n, t in vert[2]])
        arr = np.frombuffer(f.read(dt.itemsize * vert[1]), dtype=dt, count=vert[1])
        return np.column_stack([arr[c].astype(float) for c in "xyz"])


def flatten(pts, plane):
    if plane == "auto":
        flat = int(np.argmin(np.ptp(pts, axis=0)))
        keep = [i for i in range(3) if i != flat]
        spread = np.ptp(pts, axis=0)[flat]
        print(f"  dropping axis {'xyz'[flat]} (spread {spread:.3f})")
    else:
        keep = ["xyz".index(c) for c in plane]
    return pts[:, keep]


def simplify(pts, tol):
    """Ramer-Douglas-Peucker: merge points into straight segments so that no
    dropped point is further than `tol` from the resulting line."""
    if tol <= 0 or len(pts) < 3:
        return pts
    keep = np.zeros(len(pts), bool)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        a, b = stack.pop()
        if b <= a + 1:
            continue
        d = pts[b] - pts[a]
        seg = pts[a + 1:b] - pts[a]
        n = np.hypot(*d)
        dist = np.hypot(seg[:, 0], seg[:, 1]) if n == 0 else \
            np.abs(d[0] * seg[:, 1] - d[1] * seg[:, 0]) / n
        i = int(np.argmax(dist))
        if dist[i] > tol:
            k = a + 1 + i
            keep[k] = True
            stack += [(a, k), (k, b)]
    return pts[keep]


def write_dxf(path, pts2d, points=True, polyline=True, split=None, tol=0.0):
    o = ["0", "SECTION", "2", "ENTITIES"]
    if points:
        for x, y in pts2d:
            o += ["0", "POINT", "8", "POINTS", "10", f"{x:.6f}", "20", f"{y:.6f}", "30", "0.0"]
    if polyline:
        if split:
            d = np.linalg.norm(np.diff(pts2d, axis=0), axis=1)
            parts = np.split(pts2d, np.where(d > split)[0] + 1)
        else:
            parts = [pts2d]
        for part in parts:
            part = simplify(part, tol)
            if len(part) < 2:
                continue
            o += ["0", "POLYLINE", "8", "SCAN_PATH", "66", "1", "70", "0"]
            for x, y in part:
                o += ["0", "VERTEX", "8", "SCAN_PATH", "10", f"{x:.6f}", "20", f"{y:.6f}", "30", "0.0"]
            o += ["0", "SEQEND", "8", "SCAN_PATH"]
    o += ["0", "ENDSEC", "0", "EOF"]
    Path(path).write_text("\n".join(o) + "\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+", help="input .ply file(s)")
    ap.add_argument("-o", "--output", help="output .dxf (only with a single input)")
    ap.add_argument("--plane", default="auto", choices=["auto", "xy", "xz", "yz"])
    ap.add_argument("--split", type=float, help="break polyline at gaps larger than this")
    ap.add_argument("-t", "--tolerance", type=float, default=15.0,
                    help="merge points into straight polyline segments; max deviation "
                         "allowed from the line, in PLY units (default 15, 0 = keep every point)")
    ap.add_argument("--no-points", action="store_true")
    ap.add_argument("--no-polyline", action="store_true")
    a = ap.parse_args()
    if a.output and len(a.files) > 1:
        ap.error("-o works with a single input file")

    for src in a.files:
        dst = a.output or str(Path(src).with_name(f"{Path(src).stem}_t{a.tolerance:g}.dxf"))
        print(f"{src} -> {dst}")
        pts = flatten(read_ply(src), a.plane)
        keep = np.ones(len(pts), bool)
        keep[1:] = np.any(pts[1:] != pts[:-1], axis=1)  # drop consecutive duplicates
        pts = pts[keep]
        write_dxf(dst, pts, not a.no_points, not a.no_polyline, a.split, a.tolerance)
        print(f"  {len(pts)} points, X {pts[:,0].min():.1f}..{pts[:,0].max():.1f}, "
              f"Y {pts[:,1].min():.1f}..{pts[:,1].max():.1f}")


if __name__ == "__main__":
    sys.exit(main())
