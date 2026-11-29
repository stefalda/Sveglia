#!/usr/bin/env python3
"""Anteprima PNG di un STL senza GUI: rasterizzatore z-buffer con ombreggiatura.

Uso: python3 tools/preview3d.py file.stl [uscita.png] [--views front,iso,side]
"""
import math
import pathlib
import struct
import subprocess
import sys
import tempfile

import numpy as np
import trimesh


def rot(axis, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    if axis == "x":
        return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    if axis == "y":
        return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def render(mesh, w, h, R, light_dir):
    v = mesh.vertices @ R.T
    f = mesh.faces
    n = mesh.face_normals @ R.T

    # proiezione ortografica su (x, y), con zin = -z (piu' vicino = z maggiore)
    lo = v[:, :2].min(axis=0)
    hi = v[:, :2].max(axis=0)
    span = max(hi - lo)
    scale = 0.92 * min(w, h) / span
    cx, cy = (lo + hi) / 2
    px = (v[:, 0] - cx) * scale + w / 2
    py = -(v[:, 1] - cy) * scale + h / 2
    pz = -v[:, 2]  # fronte a z=0: profondita' maggiore = piu' vicino

    img = np.zeros((h, w), dtype=np.float32)
    zbuf = np.full((h, w), -1e9, dtype=np.float32)
    shade = np.clip(0.35 + 0.65 * (n @ light_dir), 0.10, 1.0)

    for i in range(len(f)):
        a, b, c = f[i]
        x0, x1 = int(max(0, min(px[a], px[b], px[c]))), int(min(w - 1, max(px[a], px[b], px[c])))
        y0, y1 = int(max(0, min(py[a], py[b], py[c]))), int(min(h - 1, max(py[a], py[b], py[c])))
        if x1 < x0 or y1 < y0:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        ax, ay, bx, by, cx2, cy2 = px[a], py[a], px[b], py[b], px[c], py[c]
        den = (by - cy2) * (ax - cx2) + (cx2 - bx) * (ay - cy2)
        if abs(den) < 1e-9:
            continue
        wa = ((by - cy2) * (X - cx2) + (cx2 - bx) * (Y - cy2)) / den
        wb = ((cy2 - ay) * (X - cx2) + (ax - cx2) * (Y - cy2)) / den
        wc = 1 - wa - wb
        inside = (wa >= -0.02) & (wb >= -0.02) & (wc >= -0.02)
        if not inside.any():
            continue
        z = wa * pz[a] + wb * pz[b] + wc * pz[c]
        sub = zbuf[y0:y1 + 1, x0:x1 + 1]
        m = inside & (z > sub)
        if not m.any():
            continue
        sub[m] = z[m]
        img[y0:y1 + 1, x0:x1 + 1][m] = shade[i]

    return (np.clip(img, 0, 1) * 255).astype(np.uint8)


def save_png(gray, path):
    h, w = gray.shape
    with tempfile.NamedTemporaryFile(suffix=".gray", delete=False) as tmp:
        tmp.write(gray.tobytes())
        raw = tmp.name
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "gray",
                    "-s", f"{w}x{h}", "-i", raw, str(path)], check=True)


def main():
    stl = pathlib.Path(sys.argv[1])
    out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else stl.with_suffix(".png")
    mesh = trimesh.load(stl, force="mesh")
    light = np.array([0.4, -0.5, 0.75])
    light = light / np.linalg.norm(light)
    views = [
        ("front", np.eye(3)),
        ("iso", rot("x", -28) @ rot("z", 22)),
        ("top", rot("x", -90)),
        ("back", rot("y", 180)),
    ]
    tiles = [render(mesh, 420, 300, R, light) for _, R in views]
    gap = np.full((300, 6), 30, dtype=np.uint8)
    row = np.hstack([tiles[0], gap, tiles[1]])
    row2 = np.hstack([tiles[2], gap, tiles[3]])
    hgap = np.full((6, row.shape[1]), 30, dtype=np.uint8)
    save_png(np.vstack([row, hgap, row2]), out)
    print(f"{out} ({row.shape[1]}x{row.shape[0] + row2.shape[0] + 6})")


if __name__ == "__main__":
    main()
