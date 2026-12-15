#!/usr/bin/env python3
"""Compare an OpenOutwars standalone render against an original outwars.exe
capture (or another reference PNG) at the exact same camera pose.

Pure Python 3 standard library only (zero third-party dependencies).
NEVER commit captured game-art PNGs into git (AGENTS.md); keep temporary
captures outside the repository (e.g. under a build directory).

Usage examples:
  # 1. Compare two existing PNG captures (full frame or cropped 3D viewport):
  python3 tools/compare_render_camera.py \\
      --ref /tmp/outwars_orig.png \\
      --cand /tmp/openoutwars_classic_sw.png \\
      --crop-bottom 0.18

  # 2. Invoke standalone openoutwars at the exact same camera & compare:
  python3 tools/compare_render_camera.py \\
      --ref /tmp/outwars_orig.png \\
      --exe /path/to/openoutwars \\
      --game-dir /path/to/outwars-gog \\
      --mission Mik01 \\
      --visual-mode classic_sw \\
      --detail 2 \\
      --camera-yaw-pitch 43200,12800,4300,0,-5 \\
      --no-hud

  # 3. Sweep all three original detail levels (Low/Medium/High) at one pose:
  python3 tools/compare_render_camera.py \\
      --ref /tmp/outwars_orig.png \\
      --exe /path/to/openoutwars \\
      --game-dir /path/to/outwars-gog \\
      --mission Mik01 \\
      --visual-mode classic_sw \\
      --sweep-detail \\
      --camera 43200,12800,4300,43200,32800,3600 \\
      --no-hud --json
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

PNG_SIG = b"\x89PNG\r\n\x1a\n"


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_png(path: str | Path) -> Tuple[int, int, bytearray]:
    """Decode a non-interlaced PNG (color types 0, 2, 3, 4, 6; 8- or 16-bit)
    into (width, height, rgb_bytes) where rgb_bytes has length w * h * 3."""
    raw = Path(path).read_bytes()
    if len(raw) < 33 or raw[:8] != PNG_SIG:
        raise ValueError(f"Not a valid PNG file: {path}")

    pos = 8
    width = height = 0
    bit_depth = color_type = interlace = 0
    palette: bytes = b""
    idat_chunks: List[bytes] = []

    while pos + 12 <= len(raw):
        length = struct.unpack(">I", raw[pos : pos + 4])[0]
        ctype = raw[pos + 4 : pos + 8]
        cdata = raw[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            if length != 13:
                raise ValueError(f"Invalid IHDR length {length} in {path}")
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(
                ">IIBBBBB", cdata
            )
            if comp != 0 or filt != 0:
                raise ValueError(f"Unsupported PNG compression/filter in {path}")
            if interlace != 0:
                raise ValueError(f"Interlaced PNG is not supported: {path}")
            if bit_depth not in (8, 16):
                raise ValueError(f"Unsupported PNG bit depth {bit_depth} in {path}")
        elif ctype == b"PLTE":
            palette = cdata
        elif ctype == b"IDAT":
            idat_chunks.append(cdata)
        elif ctype == b"IEND":
            break

    if width <= 0 or height <= 0 or not idat_chunks:
        raise ValueError(f"Incomplete PNG data in {path}")

    channels_map = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
    if color_type not in channels_map:
        raise ValueError(f"Unsupported PNG color type {color_type} in {path}")
    channels = channels_map[color_type]
    bytes_per_sample = bit_depth // 8
    bpp = channels * bytes_per_sample
    stride = width * bpp

    inflated = zlib.decompress(b"".join(idat_chunks))
    expected = height * (1 + stride)
    if len(inflated) < expected:
        raise ValueError(
            f"Truncated PNG image data in {path}: got {len(inflated)}, expected {expected}"
        )

    prev = bytearray(stride)
    rgb = bytearray(width * height * 3)
    src_off = 0
    dst_off = 0

    for _y in range(height):
        ftype = inflated[src_off]
        src_off += 1
        row = bytearray(inflated[src_off : src_off + stride])
        src_off += stride

        if ftype == 0:
            pass
        elif ftype == 1:  # Sub
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:  # Average
            for i in range(bpp):
                row[i] = (row[i] + (prev[i] >> 1)) & 0xFF
            for i in range(bpp, stride):
                row[i] = (row[i] + ((row[i - bpp] + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:  # Paeth
            for i in range(bpp):
                row[i] = (row[i] + _paeth(0, prev[i], 0)) & 0xFF
            for i in range(bpp, stride):
                row[i] = (row[i] + _paeth(row[i - bpp], prev[i], prev[i - bpp])) & 0xFF
        else:
            raise ValueError(f"Unknown PNG scanline filter {ftype} in {path}")

        prev = row

        # Convert unfiltered scanline to 8-bit RGB
        if color_type == 2 and bit_depth == 8:
            rgb[dst_off : dst_off + stride] = row
            dst_off += stride
        elif color_type == 6 and bit_depth == 8:
            # Strip alpha channel using fast slice assignment
            rgb[dst_off : dst_off + width * 3 : 3] = row[0::4]
            rgb[dst_off + 1 : dst_off + width * 3 : 3] = row[1::4]
            rgb[dst_off + 2 : dst_off + width * 3 : 3] = row[2::4]
            dst_off += width * 3
        elif color_type == 0 and bit_depth == 8:
            rgb[dst_off : dst_off + width * 3 : 3] = row
            rgb[dst_off + 1 : dst_off + width * 3 : 3] = row
            rgb[dst_off + 2 : dst_off + width * 3 : 3] = row
            dst_off += width * 3
        elif color_type == 4 and bit_depth == 8:
            g = row[0::2]
            rgb[dst_off : dst_off + width * 3 : 3] = g
            rgb[dst_off + 1 : dst_off + width * 3 : 3] = g
            rgb[dst_off + 2 : dst_off + width * 3 : 3] = g
            dst_off += width * 3
        elif color_type == 3:
            if not palette:
                raise ValueError(f"Indexed PNG missing PLTE chunk: {path}")
            plen = len(palette) // 3
            for x in range(width):
                idx = row[x]
                if idx < plen:
                    p3 = idx * 3
                    rgb[dst_off] = palette[p3]
                    rgb[dst_off + 1] = palette[p3 + 1]
                    rgb[dst_off + 2] = palette[p3 + 2]
                dst_off += 3
        elif bit_depth == 16:
            if color_type == 2:
                rgb[dst_off : dst_off + width * 3 : 3] = row[0::6]
                rgb[dst_off + 1 : dst_off + width * 3 : 3] = row[2::6]
                rgb[dst_off + 2 : dst_off + width * 3 : 3] = row[4::6]
            elif color_type == 6:
                rgb[dst_off : dst_off + width * 3 : 3] = row[0::8]
                rgb[dst_off + 1 : dst_off + width * 3 : 3] = row[2::8]
                rgb[dst_off + 2 : dst_off + width * 3 : 3] = row[4::8]
            elif color_type == 0:
                g = row[0::2]
                rgb[dst_off : dst_off + width * 3 : 3] = g
                rgb[dst_off + 1 : dst_off + width * 3 : 3] = g
                rgb[dst_off + 2 : dst_off + width * 3 : 3] = g
            else:  # color_type == 4
                g = row[0::4]
                rgb[dst_off : dst_off + width * 3 : 3] = g
                rgb[dst_off + 1 : dst_off + width * 3 : 3] = g
                rgb[dst_off + 2 : dst_off + width * 3 : 3] = g
            dst_off += width * 3

    return width, height, rgb


def write_rgb_png(path: str | Path, width: int, height: int, rgb: bytes | bytearray) -> None:
    """Write an 8-bit RGB PNG using only Python stdlib (helper for tests)."""
    if len(rgb) != width * height * 3:
        raise ValueError("RGB buffer size does not match width * height * 3")

    def _chunk(ctype: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(ctype + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + ctype + data + struct.pack(">I", crc)

    raw_rows = bytearray()
    stride = width * 3
    for y in range(height):
        raw_rows.append(0)  # Filter None
        raw_rows.extend(rgb[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), level=6)
    out = PNG_SIG + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat) + _chunk(b"IEND", b"")
    Path(path).write_bytes(out)


def resize_rgb_nearest(
    src_w: int, src_h: int, src_rgb: bytes | bytearray, dst_w: int, dst_h: int
) -> bytearray:
    """Resize RGB image to (dst_w, dst_h) via area-centered nearest sampling."""
    if src_w == dst_w and src_h == dst_h:
        return bytearray(src_rgb)
    out = bytearray(dst_w * dst_h * 3)
    x_map = [min(src_w - 1, int((x + 0.5) * src_w / dst_w)) * 3 for x in range(dst_w)]
    for y in range(dst_h):
        sy = min(src_h - 1, int((y + 0.5) * src_h / dst_h))
        srow = sy * src_w * 3
        drow = y * dst_w * 3
        for x, sx3 in enumerate(x_map):
            s = srow + sx3
            d = drow + x * 3
            out[d] = src_rgb[s]
            out[d + 1] = src_rgb[s + 1]
            out[d + 2] = src_rgb[s + 2]
    return out


def crop_rgb(
    w: int, h: int, rgb: bytes | bytearray, x0: int, y0: int, cw: int, ch: int
) -> Tuple[int, int, bytearray]:
    """Crop sub-rectangle [x0, x0+cw) x [y0, y0+ch) from RGB buffer."""
    x0 = max(0, min(x0, w - 1))
    y0 = max(0, min(y0, h - 1))
    cw = max(1, min(cw, w - x0))
    ch = max(1, min(ch, h - y0))
    if x0 == 0 and y0 == 0 and cw == w and ch == h:
        return w, h, bytearray(rgb)
    out = bytearray(cw * ch * 3)
    s_stride = w * 3
    d_stride = cw * 3
    for row in range(ch):
        s_off = (y0 + row) * s_stride + x0 * 3
        d_off = row * d_stride
        out[d_off : d_off + d_stride] = rgb[s_off : s_off + d_stride]
    return cw, ch, out


def _rgb_to_luma(rgb: bytes | bytearray, n_pixels: int) -> List[float]:
    r = rgb[0::3]
    g = rgb[1::3]
    b = rgb[2::3]
    return [0.299 * r[i] + 0.587 * g[i] + 0.114 * b[i] for i in range(n_pixels)]


def _image_summary(w: int, h: int, rgb: bytes | bytearray, file_sha256: Optional[str]) -> Dict[str, Any]:
    n = w * h
    r_bytes = rgb[0::3]
    g_bytes = rgb[1::3]
    b_bytes = rgb[2::3]

    mean_r = sum(r_bytes) / n
    mean_g = sum(g_bytes) / n
    mean_b = sum(b_bytes) / n

    var_r = sum((v - mean_r) ** 2 for v in r_bytes) / n
    var_g = sum((v - mean_g) ** 2 for v in g_bytes) / n
    var_b = sum((v - mean_b) ** 2 for v in b_bytes) / n

    non_black = sum(1 for i in range(n) if (r_bytes[i] + g_bytes[i] + b_bytes[i]) > 12)
    mean_luma = 0.299 * mean_r + 0.587 * mean_g + 0.114 * mean_b

    band_h = max(1, h // 4)
    band_n = band_h * w
    top_r = sum(r_bytes[:band_n]) / band_n
    top_g = sum(g_bytes[:band_n]) / band_n
    top_b = sum(b_bytes[:band_n]) / band_n
    bot_r = sum(r_bytes[n - band_n :]) / band_n
    bot_g = sum(g_bytes[n - band_n :]) / band_n
    bot_b = sum(b_bytes[n - band_n :]) / band_n

    return {
        "width": w,
        "height": h,
        "sha256": file_sha256 or "",
        "non_black_pct": round(100.0 * non_black / n, 3),
        "mean_rgb": [round(mean_r, 3), round(mean_g, 3), round(mean_b, 3)],
        "std_rgb": [
            round(math.sqrt(var_r), 3),
            round(math.sqrt(var_g), 3),
            round(math.sqrt(var_b), 3),
        ],
        "mean_luma": round(mean_luma, 3),
        "sky_top_rgb": [round(top_r, 3), round(top_g, 3), round(top_b, 3)],
        "sky_top_luma": round(0.299 * top_r + 0.587 * top_g + 0.114 * top_b, 3),
        "ground_bottom_rgb": [round(bot_r, 3), round(bot_g, 3), round(bot_b, 3)],
        "ground_bottom_luma": round(0.299 * bot_r + 0.587 * bot_g + 0.114 * bot_b, 3),
    }


def _pearson(xs: Sequence[float], ys: Sequence[float]) -> float:
    n = len(xs)
    if n == 0:
        return 0.0
    mx = sum(xs) / n
    my = sum(ys) / n
    num = 0.0
    dx2 = 0.0
    dy2 = 0.0
    for i in range(n):
        dx = xs[i] - mx
        dy = ys[i] - my
        num += dx * dy
        dx2 += dx * dx
        dy2 += dy * dy
    if dx2 <= 1e-12 and dy2 <= 1e-12:
        return 1.0 if abs(mx - my) < 1e-6 else 0.0
    if dx2 <= 1e-12 or dy2 <= 1e-12:
        return 0.0
    return num / math.sqrt(dx2 * dy2)


def _bhattacharyya(hist_a: Sequence[int], hist_b: Sequence[int], total: int) -> float:
    if total <= 0:
        return 0.0
    inv = 1.0 / total
    return sum(math.sqrt((a * inv) * (b * inv)) for a, b in zip(hist_a, hist_b))


def _sobel_grid(w: int, h: int, rgb: bytes | bytearray, target_w: int = 160, target_h: int = 120) -> List[float]:
    """Compute Sobel gradient magnitudes on a normalized grid (fast & scale-consistent)."""
    gw = min(w, target_w)
    gh = min(h, target_h)
    if gw < 3 or gh < 3:
        return [0.0]
    small = resize_rgb_nearest(w, h, rgb, gw, gh)
    luma = _rgb_to_luma(small, gw * gh)
    mags: List[float] = []
    for y in range(1, gh - 1):
        r0 = (y - 1) * gw
        r1 = y * gw
        r2 = (y + 1) * gw
        for x in range(1, gw - 1):
            gx = (
                -luma[r0 + x - 1] + luma[r0 + x + 1]
                - 2.0 * luma[r1 + x - 1] + 2.0 * luma[r1 + x + 1]
                - luma[r2 + x - 1] + luma[r2 + x + 1]
            )
            gy = (
                -luma[r0 + x - 1] - 2.0 * luma[r0 + x] - luma[r0 + x + 1]
                + luma[r2 + x - 1] + 2.0 * luma[r2 + x] + luma[r2 + x + 1]
            )
            mags.append(math.hypot(gx, gy))
    return mags


def compare_rgb_buffers(
    ref_w: int,
    ref_h: int,
    ref_rgb: bytes | bytearray,
    cand_w: int,
    cand_h: int,
    cand_rgb: bytes | bytearray,
    *,
    ref_sha256: Optional[str] = None,
    cand_sha256: Optional[str] = None,
    region: Optional[Tuple[int, int, int, int]] = None,
    crop_bottom: float = 0.0,
) -> Dict[str, Any]:
    """Compute pixel, luminance, histogram, sky/ground, and Sobel edge similarity metrics."""
    resized = (ref_w != cand_w) or (ref_h != cand_h)
    cand_aligned = (
        resize_rgb_nearest(cand_w, cand_h, cand_rgb, ref_w, ref_h)
        if resized
        else bytearray(cand_rgb)
    )
    w, h = ref_w, ref_h
    ref_eval = bytearray(ref_rgb)
    cand_eval = cand_aligned

    eval_rect = [0, 0, w, h]
    if region is not None:
        rx, ry, rw, rh = region
        w, h, ref_eval = crop_rgb(w, h, ref_eval, rx, ry, rw, rh)
        _, _, cand_eval = crop_rgb(ref_w, ref_h, cand_eval, rx, ry, rw, rh)
        eval_rect = [rx, ry, w, h]
    elif crop_bottom > 0.0:
        keep_h = max(1, int(round(h * (1.0 - min(0.9, crop_bottom)))))
        w, h, ref_eval = crop_rgb(w, h, ref_eval, 0, 0, w, keep_h)
        _, _, cand_eval = crop_rgb(ref_w, ref_h, cand_eval, 0, 0, w, keep_h)
        eval_rect = [0, 0, w, h]

    n = w * h
    n3 = n * 3

    abs_sum = 0
    sq_sum = 0
    within_16 = 0
    within_32 = 0
    for i in range(n3):
        d = abs(ref_eval[i] - cand_eval[i])
        abs_sum += d
        sq_sum += d * d
        if d <= 16:
            within_16 += 1
        if d <= 32:
            within_32 += 1

    mae_rgb = abs_sum / n3
    mse_rgb = sq_sum / n3
    rmse_rgb = math.sqrt(mse_rgb)
    psnr_db = 99.99 if mse_rgb <= 1e-12 else 10.0 * math.log10((255.0 * 255.0) / mse_rgb)

    ref_luma = _rgb_to_luma(ref_eval, n)
    cand_luma = _rgb_to_luma(cand_eval, n)
    mae_luma = sum(abs(a - b) for a, b in zip(ref_luma, cand_luma)) / n
    luma_corr = _pearson(ref_luma, cand_luma)

    # 32-bin luminance histogram Bhattacharyya similarity
    hl_ref = [0] * 32
    hl_cand = [0] * 32
    for v in ref_luma:
        hl_ref[min(31, int(v) >> 3)] += 1
    for v in cand_luma:
        hl_cand[min(31, int(v) >> 3)] += 1
    luma_hist_sim = _bhattacharyya(hl_ref, hl_cand, n)

    # 16-bin per-channel RGB histogram Bhattacharyya similarity
    rgb_sims: List[float] = []
    for ch in range(3):
        hr = [0] * 16
        hc = [0] * 16
        for v in ref_eval[ch::3]:
            hr[v >> 4] += 1
        for v in cand_eval[ch::3]:
            hc[v >> 4] += 1
        rgb_sims.append(_bhattacharyya(hr, hc, n))
    rgb_hist_sim = sum(rgb_sims) / 3.0

    # Structural geometry alignment via Sobel gradient magnitude correlation & top-edge F1
    edge_ref = _sobel_grid(w, h, ref_eval)
    edge_cand = _sobel_grid(w, h, cand_eval)
    edge_corr = _pearson(edge_ref, edge_cand)

    mean_er = sum(edge_ref) / len(edge_ref)
    mean_ec = sum(edge_cand) / len(edge_cand)
    thr_r = max(24.0, mean_er * 1.25)
    thr_c = max(24.0, mean_ec * 1.25)
    tp = fp = fn = 0
    for er, ec in zip(edge_ref, edge_cand):
        mr = er >= thr_r
        mc = ec >= thr_c
        if mr and mc:
            tp += 1
        elif mc and not mr:
            fp += 1
        elif mr and not mc:
            fn += 1
    if tp == 0 and fp == 0 and fn == 0:
        edge_f1 = 1.0
    elif (2 * tp + fp + fn) == 0:
        edge_f1 = 0.0
    else:
        edge_f1 = (2.0 * tp) / (2.0 * tp + fp + fn)

    ref_sum = _image_summary(w, h, ref_eval, ref_sha256)
    cand_sum = _image_summary(w, h, cand_eval, cand_sha256)

    return {
        "ref_original_size": [ref_w, ref_h],
        "cand_original_size": [cand_w, cand_h],
        "resized_candidate": resized,
        "eval_region": eval_rect,
        "ref": ref_sum,
        "cand": cand_sum,
        "metrics": {
            "mae_rgb": round(mae_rgb, 4),
            "rmse_rgb": round(rmse_rgb, 4),
            "psnr_db": round(psnr_db, 3),
            "mae_luma": round(mae_luma, 4),
            "luma_pearson_r": round(luma_corr, 4),
            "luma_hist_bhattacharyya": round(luma_hist_sim, 4),
            "rgb_hist_bhattacharyya": round(rgb_hist_sim, 4),
            "sobel_edge_corr": round(edge_corr, 4),
            "sobel_edge_f1": round(edge_f1, 4),
            "sky_luma_diff": round(abs(ref_sum["sky_top_luma"] - cand_sum["sky_top_luma"]), 3),
            "ground_luma_diff": round(
                abs(ref_sum["ground_bottom_luma"] - cand_sum["ground_bottom_luma"]), 3
            ),
            "pct_channels_within_16": round(100.0 * within_16 / n3, 3),
            "pct_channels_within_32": round(100.0 * within_32 / n3, 3),
        },
    }


def compare_png_files(
    ref_path: str | Path,
    cand_path: str | Path,
    *,
    region: Optional[Tuple[int, int, int, int]] = None,
    crop_bottom: float = 0.0,
) -> Dict[str, Any]:
    ref_bytes = Path(ref_path).read_bytes()
    cand_bytes = Path(cand_path).read_bytes()
    rw, rh, rrgb = decode_png(ref_path)
    cw, ch, crgb = decode_png(cand_path)
    res = compare_rgb_buffers(
        rw,
        rh,
        rrgb,
        cw,
        ch,
        crgb,
        ref_sha256=hashlib.sha256(ref_bytes).hexdigest(),
        cand_sha256=hashlib.sha256(cand_bytes).hexdigest(),
        region=region,
        crop_bottom=crop_bottom,
    )
    res["ref_path"] = str(ref_path)
    res["cand_path"] = str(cand_path)
    return res


def parse_render_stats_output(stdout_text: str) -> Optional[Dict[str, Any]]:
    """Extract the RENDER_STATS JSON object printed by openoutwars --print-render-stats."""
    for line in stdout_text.splitlines():
        line = line.strip()
        if line.startswith("RENDER_STATS "):
            return json.loads(line[len("RENDER_STATS ") :])
    return None


def capture_standalone_frame(
    exe: str | Path,
    game_dir: str | Path,
    mission: str,
    out_png: str | Path,
    *,
    renderer: str = "gl3",
    visual_mode: str = "classic_sw",
    detail: int = 2,
    width: int = 640,
    height: int = 480,
    camera: Optional[str] = None,
    camera_yaw_pitch: Optional[str] = None,
    frames: int = 0,
    no_hud: bool = True,
    no_fog: bool = False,
) -> Tuple[Path, Optional[Dict[str, Any]], str]:
    """Run standalone openoutwars headlessly to capture a PNG + RENDER_STATS."""
    cmd = [
        str(exe),
        "--game-dir",
        str(game_dir),
        "--mission",
        str(mission),
        "--headless",
        "--renderer",
        renderer,
        "--visual-mode",
        visual_mode,
        "--detail",
        str(detail),
        "--width",
        str(width),
        "--height",
        str(height),
        "--frames",
        str(frames),
        "--capture-png",
        str(out_png),
        "--print-render-stats",
    ]
    if no_hud:
        cmd.append("--no-hud")
    if no_fog:
        cmd.append("--no-fog")
    if camera:
        cmd.extend(["--camera", camera])
    elif camera_yaw_pitch:
        cmd.extend(["--camera-yaw-pitch", camera_yaw_pitch])

    env = os.environ.copy()
    env.setdefault("SDL_VIDEODRIVER", "offscreen")
    env.setdefault("SDL_AUDIODRIVER", "dummy")

    proc = subprocess.run(cmd, env=env, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(
            f"openoutwars exited with code {proc.returncode}:\n"
            f"CMD: {' '.join(cmd)}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    stats = parse_render_stats_output(proc.stdout)
    return Path(out_png), stats, proc.stdout


def _parse_region(s: Optional[str]) -> Optional[Tuple[int, int, int, int]]:
    if not s:
        return None
    parts = [int(p.strip()) for p in s.split(",")]
    if len(parts) != 4:
        raise ValueError(f"--region expects x,y,w,h (got {s!r})")
    return (parts[0], parts[1], parts[2], parts[3])


def _format_report(entries: Sequence[Dict[str, Any]]) -> str:
    lines: List[str] = []
    for entry in entries:
        label = entry.get("label", "comparison")
        m = entry["metrics"]
        ref = entry["ref"]
        cand = entry["cand"]
        lines.append(f"=== {label} ===")
        lines.append(
            f"  Region: {entry['eval_region']} "
            f"(ref={entry['ref_original_size'][0]}x{entry['ref_original_size'][1]}, "
            f"cand={entry['cand_original_size'][0]}x{entry['cand_original_size'][1]})"
        )
        lines.append(
            f"  Ref : non_black={ref['non_black_pct']:.2f}% mean_rgb={ref['mean_rgb']} "
            f"sky_luma={ref['sky_top_luma']:.1f} ground_luma={ref['ground_bottom_luma']:.1f}"
        )
        lines.append(
            f"  Cand: non_black={cand['non_black_pct']:.2f}% mean_rgb={cand['mean_rgb']} "
            f"sky_luma={cand['sky_top_luma']:.1f} ground_luma={cand['ground_bottom_luma']:.1f}"
        )
        lines.append(
            f"  Diff: MAE_rgb={m['mae_rgb']:.2f} RMSE_rgb={m['rmse_rgb']:.2f} "
            f"PSNR={m['psnr_db']:.2f}dB MAE_luma={m['mae_luma']:.2f} "
            f"within16={m['pct_channels_within_16']:.1f}% within32={m['pct_channels_within_32']:.1f}%"
        )
        lines.append(
            f"  Sim : luma_r={m['luma_pearson_r']:.4f} luma_hist={m['luma_hist_bhattacharyya']:.4f} "
            f"rgb_hist={m['rgb_hist_bhattacharyya']:.4f} "
            f"sobel_r={m['sobel_edge_corr']:.4f} sobel_f1={m['sobel_edge_f1']:.4f}"
        )
        rs = entry.get("render_stats")
        if rs:
            lines.append(
                f"  Scene: mode={rs['visual_mode']} detail={rs['detail_level']}({rs['detail_name']}) "
                f"lod_div={rs['lod_divisor']} meshes={rs['meshes_emitted']} "
                f"sphere_culled={rs['meshes_sphere_culled']} tris={rs['tris_emitted']} "
                f"lod_eval={rs['lod_nodes']} lod_culled={rs['lod_culled']} "
                f"lod_bands={rs['lod_bands']} zones(eval={rs['zones_eval']},in={rs['zones_in']},out={rs['zones_out']}) "
                f"fog={rs['fog_enabled']}(range={rs['fog_range']:.0f},d3d_end={rs['d3d_fog_end']:.0f}) "
                f"clip={rs['clip_range']:.0f} zfar={rs['zfar']:.0f}"
            )
    return "\n".join(lines)


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(
        description="Compare standalone OpenOutwars renders against an original outwars.exe capture at the same camera."
    )
    ap.add_argument("--ref", required=True, help="Reference PNG (e.g. original outwars.exe capture)")
    ap.add_argument("--cand", help="Existing candidate PNG (omit to auto-capture with --exe)")
    ap.add_argument("--exe", help="Path to standalone openoutwars executable")
    ap.add_argument("--game-dir", help="Read-only GOG Outwars data directory")
    ap.add_argument("--mission", default="Mik01", help="Mission name (default: Mik01)")
    ap.add_argument("--renderer", default="gl3", help="Renderer backend: gl3 or sdl3gpu (default: gl3)")
    ap.add_argument(
        "--visual-mode",
        default="classic_sw",
        help="Visual mode: classic_sw|classic, classic_d3d|classic_filtered, enhanced",
    )
    ap.add_argument("--detail", type=int, default=2, choices=[0, 1, 2], help="Detail level: 0=Low, 1=Medium, 2=High")
    ap.add_argument("--sweep-detail", action="store_true", help="Compare all 3 detail levels (0, 1, 2) against --ref")
    ap.add_argument("--width", type=int, default=640, help="Capture width (default: 640)")
    ap.add_argument("--height", type=int, default=480, help="Capture height (default: 480)")
    ap.add_argument("--frames", type=int, default=0, help="Simulation ticks before capture (default: 0)")
    ap.add_argument("--camera", help="Explicit camera ex,ey,ez,tx,ty,tz")
    ap.add_argument("--camera-yaw-pitch", help="Explicit camera ex,ey,ez,yaw_deg,pitch_deg")
    ap.add_argument("--no-hud", action="store_true", help="Disable 2D HUD during standalone capture")
    ap.add_argument("--no-fog", action="store_true", help="Disable fog during standalone capture")
    ap.add_argument("--out-dir", help="Optional temp directory for generated PNGs (must be outside git)")
    ap.add_argument("--region", help="Crop comparison rectangle x,y,w,h")
    ap.add_argument(
        "--crop-bottom",
        type=float,
        default=0.0,
        help="Crop bottom fraction (e.g. 0.18 to exclude bottom HUD bar from comparison)",
    )
    ap.add_argument("--json", action="store_true", help="Print full JSON report")
    ap.add_argument("--min-psnr", type=float, default=None, help="Optional minimum PSNR threshold (dB)")
    ap.add_argument("--max-mae", type=float, default=None, help="Optional maximum RGB MAE threshold")
    ap.add_argument("--min-edge-corr", type=float, default=None, help="Optional minimum Sobel edge correlation")

    args = ap.parse_args(argv)
    region = _parse_region(args.region)

    if not args.cand and not (args.exe and args.game_dir):
        ap.error("Provide either --cand <png> OR both --exe <openoutwars> and --game-dir <dir>")

    entries: List[Dict[str, Any]] = []
    if args.cand:
        res = compare_png_files(args.ref, args.cand, region=region, crop_bottom=args.crop_bottom)
        res["label"] = f"{Path(args.ref).name} vs {Path(args.cand).name}"
        entries.append(res)
    else:
        details = [0, 1, 2] if args.sweep_detail else [args.detail]
        tmp_ctx = (
            tempfile.TemporaryDirectory(prefix="ow_cam_cmp_")
            if not args.out_dir
            else None
        )
        out_root = Path(args.out_dir) if args.out_dir else Path(tmp_ctx.name)
        out_root.mkdir(parents=True, exist_ok=True)
        try:
            for d in details:
                png_out = out_root / f"cand_{args.mission}_{args.visual_mode}_d{d}.png"
                cap_path, rstats, _stdout = capture_standalone_frame(
                    args.exe,
                    args.game_dir,
                    args.mission,
                    png_out,
                    renderer=args.renderer,
                    visual_mode=args.visual_mode,
                    detail=d,
                    width=args.width,
                    height=args.height,
                    camera=args.camera,
                    camera_yaw_pitch=args.camera_yaw_pitch,
                    frames=args.frames,
                    no_hud=args.no_hud,
                    no_fog=args.no_fog,
                )
                res = compare_png_files(args.ref, cap_path, region=region, crop_bottom=args.crop_bottom)
                res["label"] = f"{args.mission} {args.visual_mode} detail={d}"
                res["render_stats"] = rstats
                entries.append(res)
        finally:
            if tmp_ctx is not None:
                tmp_ctx.cleanup()

    if args.json:
        payload = entries[0] if len(entries) == 1 else {"comparisons": entries}
        print(json.dumps(payload, indent=2))
    else:
        print(_format_report(entries))

    # Optional threshold gates
    failed = False
    for e in entries:
        m = e["metrics"]
        if args.min_psnr is not None and m["psnr_db"] < args.min_psnr:
            print(f"FAIL {e['label']}: PSNR {m['psnr_db']} < {args.min_psnr}", file=sys.stderr)
            failed = True
        if args.max_mae is not None and m["mae_rgb"] > args.max_mae:
            print(f"FAIL {e['label']}: MAE {m['mae_rgb']} > {args.max_mae}", file=sys.stderr)
            failed = True
        if args.min_edge_corr is not None and m["sobel_edge_corr"] < args.min_edge_corr:
            print(
                f"FAIL {e['label']}: sobel_edge_corr {m['sobel_edge_corr']} < {args.min_edge_corr}",
                file=sys.stderr,
            )
            failed = True

    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
