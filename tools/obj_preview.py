#!/usr/bin/env python3
"""Render an OBJ export to a PNG, with its textures, to check a model decode by eye.

    python tools/obj_preview.py out/rag01.obj out/rag01.png [--yaw 35] [--pitch 35] [--zoom 1.6]

Reads the OBJ that `dpc_tool.py --obj` writes, its .mtl and the PNG textures
beside it, and draws them with a small z-buffered software rasteriser:
perspective-correct texture coordinates, repeating textures, see-through
texels, and flat shading from a fixed light. The camera looks at the middle of
the model (the 2nd to 98th percentile of its vertices) from the given yaw and
pitch, in degrees; a larger zoom moves it closer. +z is up.

This is a checking tool, not a renderer for the game: it ignores blend modes
and fog, and a big level takes a minute or so.

Requires: pip install numpy pillow
"""
from __future__ import annotations

import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image


def load(obj: Path):
    vertices, uvs, faces = [], [], []
    material = None
    for line in obj.read_text().splitlines():
        if line.startswith("v "):
            vertices.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("vt "):
            uvs.append([float(x) for x in line.split()[1:3]])
        elif line.startswith("usemtl "):
            material = line.split()[1]
        elif line.startswith("f "):
            refs = [r.split("/") for r in line.split()[1:]]
            faces.append(([int(r[0]) - 1 for r in refs],
                          [int(r[1]) - 1 if len(r) > 1 and r[1] else -1 for r in refs], material))
    textures, colours = {}, {}
    mtl = obj.with_suffix(".mtl")
    if mtl.exists():
        name = None
        for line in mtl.read_text().splitlines():
            if line.startswith("newmtl "):
                name = line.split()[1]
            elif line.startswith("map_Kd "):
                textures[name] = np.asarray(Image.open(obj.parent / line.split()[1]).convert("RGBA"))
            elif line.startswith("Kd "):
                colours[name] = np.array([float(x) for x in line.split()[1:4]])
    return np.array(vertices), np.array(uvs) if uvs else np.zeros((1, 2)), faces, textures, colours


def render(obj: Path, out: Path, yaw: float, pitch: float, zoom: float, width: int, height: int) -> int:
    V, VT, faces, textures, colours = load(obj)
    lo, hi = np.percentile(V, 2, axis=0), np.percentile(V, 98, axis=0)
    centre, radius = (lo + hi) / 2, np.linalg.norm(hi - lo) / 2 / zoom
    y, p = math.radians(yaw), math.radians(pitch)
    forward = np.array([math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), -math.sin(p)])
    right = np.cross(forward, [0, 0, 1])
    right /= np.linalg.norm(right)
    up = np.cross(right, forward)
    rel = V - (centre - forward * radius * 2.2)
    cx, cy, cz = rel @ right, rel @ up, rel @ forward
    focal = width / 2 / math.tan(math.radians(30))
    sx = width / 2 + focal * cx / np.maximum(cz, 1e-3)
    sy = height / 2 - focal * cy / np.maximum(cz, 1e-3)
    image = np.full((height, width, 3), (40, 40, 60), np.uint8)
    depth = np.full((height, width), np.inf)
    light = np.array([0.4, 0.3, 0.85])
    light /= np.linalg.norm(light)
    triangles = 0
    for vi, ti, mat in faces:
        for k in range(1, len(vi) - 1):
            a, b, c = vi[0], vi[k], vi[k + 1]
            ta, tb, tc = ti[0], ti[k], ti[k + 1]
            if min(cz[a], cz[b], cz[c]) < 1:
                continue
            xs, ys = np.array([sx[a], sx[b], sx[c]]), np.array([sy[a], sy[b], sy[c]])
            x0, x1 = int(max(0, xs.min())), int(min(width - 1, xs.max())) + 1
            y0, y1 = int(max(0, ys.min())), int(min(height - 1, ys.max())) + 1
            area = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
            if x0 >= x1 or y0 >= y1 or abs(area) < 1e-9:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            w0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / area
            w1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / area
            w2 = 1 - w0 - w1
            z = w0 * cz[a] + w1 * cz[b] + w2 * cz[c]
            window = depth[y0:y1, x0:x1]
            visible = (w0 >= 0) & (w1 >= 0) & (w2 >= 0) & (z < window)
            if not visible.any():
                continue
            normal = np.cross(V[b] - V[a], V[c] - V[a])
            length = np.linalg.norm(normal)
            shade = 0.45 + 0.55 * abs(normal @ light) / length if length else 1.0
            if mat in textures and ta >= 0:
                tex = textures[mat]
                th, tw = tex.shape[:2]
                iz = w0 / cz[a] + w1 / cz[b] + w2 / cz[c]
                u = (w0 * VT[ta, 0] / cz[a] + w1 * VT[tb, 0] / cz[b] + w2 * VT[tc, 0] / cz[c]) / iz
                v = (w0 * VT[ta, 1] / cz[a] + w1 * VT[tb, 1] / cz[b] + w2 * VT[tc, 1] / cz[c]) / iz
                texel = tex[np.floor((1 - v) * th).astype(int) % th, np.floor(u * tw).astype(int) % tw]
                visible &= texel[..., 3] > 0
                rgb = texel[..., :3] * shade
            else:
                rgb = np.broadcast_to(colours.get(mat, np.array([0.8, 0.8, 0.8])) * 255 * shade, window.shape + (3,))
            window[visible] = z[visible]
            image[y0:y1, x0:x1][visible] = np.clip(rgb[visible], 0, 255).astype(np.uint8)
            triangles += 1
    Image.fromarray(image).save(out)
    return triangles


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("obj", type=Path)
    ap.add_argument("png", type=Path)
    ap.add_argument("--yaw", type=float, default=35.0)
    ap.add_argument("--pitch", type=float, default=35.0)
    ap.add_argument("--zoom", type=float, default=1.0)
    ap.add_argument("--size", default="1400x900", help="width x height in pixels")
    a = ap.parse_args()
    width, height = (int(n) for n in a.size.lower().split("x"))
    drawn = render(a.obj, a.png, a.yaw, a.pitch, a.zoom, width, height)
    print(f"wrote {a.png}: {drawn} triangles drawn")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
