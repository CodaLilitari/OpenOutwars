"""Unit tests for tools/compare_render_camera.py (pure Python stdlib, zero game files)."""

from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import compare_render_camera as crc  # noqa: E402


def _make_scene_rgb(w: int, h: int, *, sky=(40, 80, 140), ground=(90, 75, 55), box_shift=0) -> bytearray:
    rgb = bytearray(w * h * 3)
    horizon = h // 2
    for y in range(h):
        for x in range(w):
            off = (y * w + x) * 3
            if y < horizon:
                c = sky
            else:
                c = ground
            # Draw a high-contrast building silhouette straddling horizon
            if (w // 3 + box_shift) <= x < (2 * w // 3 + box_shift) and (h // 4) <= y < (3 * h // 4):
                c = (200, 190, 175)
            rgb[off] = c[0]
            rgb[off + 1] = c[1]
            rgb[off + 2] = c[2]
    return rgb


def _write_filtered_rgba_png(path: Path, w: int, h: int, rgb: bytes | bytearray) -> None:
    """Write an RGBA PNG exercising all 5 PNG scanline filters (None/Sub/Up/Avg/Paeth)."""
    def _chunk(ctype: bytes, data: bytes) -> bytes:
        c = zlib.crc32(ctype + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + ctype + data + struct.pack(">I", c)

    bpp = 4
    stride = w * bpp
    prev = bytearray(stride)
    raw_rows = bytearray()
    for y in range(h):
        cur = bytearray(stride)
        for x in range(w):
            s = (y * w + x) * 3
            d = x * 4
            cur[d] = rgb[s]
            cur[d + 1] = rgb[s + 1]
            cur[d + 2] = rgb[s + 2]
            cur[d + 3] = 255
        ftype = y % 5
        raw_rows.append(ftype)
        if ftype == 0:
            raw_rows.extend(cur)
        elif ftype == 1:
            for i in range(stride):
                left = cur[i - bpp] if i >= bpp else 0
                raw_rows.append((cur[i] - left) & 0xFF)
        elif ftype == 2:
            for i in range(stride):
                raw_rows.append((cur[i] - prev[i]) & 0xFF)
        elif ftype == 3:
            for i in range(stride):
                left = cur[i - bpp] if i >= bpp else 0
                raw_rows.append((cur[i] - ((left + prev[i]) >> 1)) & 0xFF)
        else:
            for i in range(stride):
                a = cur[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                raw_rows.append((cur[i] - crc._paeth(a, b, c)) & 0xFF)
        prev = cur

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows))
    path.write_bytes(crc.PNG_SIG + _chunk(b"IHDR", ihdr) + _chunk(b"IDAT", idat) + _chunk(b"IEND", b""))


class CompareRenderCameraTests(unittest.TestCase):
    def test_png_roundtrip_all_filters_and_rgba(self) -> None:
        w, h = 48, 36
        rgb = _make_scene_rgb(w, h)
        with tempfile.TemporaryDirectory() as td:
            p_rgb = Path(td) / "a.png"
            p_rgba = Path(td) / "b.png"
            crc.write_rgb_png(p_rgb, w, h, rgb)
            _write_filtered_rgba_png(p_rgba, w, h, rgb)
            w1, h1, out1 = crc.decode_png(p_rgb)
            w2, h2, out2 = crc.decode_png(p_rgba)
            self.assertEqual((w1, h1), (w, h))
            self.assertEqual((w2, h2), (w, h))
            self.assertEqual(out1, rgb)
            self.assertEqual(out2, rgb)

    def test_identical_vs_shifted_and_cropped(self) -> None:
        w, h = 80, 60
        img_a = _make_scene_rgb(w, h, sky=(30, 50, 120), ground=(120, 100, 70))
        img_b = _make_scene_rgb(w, h, sky=(38, 58, 128), ground=(128, 108, 78), box_shift=0)
        img_c = _make_scene_rgb(w, h, sky=(180, 40, 20), ground=(20, 20, 20), box_shift=16)

        same = crc.compare_rgb_buffers(w, h, img_a, w, h, img_a)
        self.assertEqual(same["metrics"]["mae_rgb"], 0.0)
        self.assertEqual(same["metrics"]["psnr_db"], 99.99)
        self.assertAlmostEqual(same["metrics"]["luma_pearson_r"], 1.0, places=4)
        self.assertAlmostEqual(same["metrics"]["sobel_edge_corr"], 1.0, places=4)
        self.assertAlmostEqual(same["metrics"]["sobel_edge_f1"], 1.0, places=4)

        mild = crc.compare_rgb_buffers(w, h, img_a, w, h, img_b)
        diff = crc.compare_rgb_buffers(w, h, img_a, w, h, img_c)
        self.assertLess(mild["metrics"]["mae_rgb"], diff["metrics"]["mae_rgb"])
        self.assertGreater(mild["metrics"]["psnr_db"], diff["metrics"]["psnr_db"])
        self.assertGreater(mild["metrics"]["sobel_edge_corr"], diff["metrics"]["sobel_edge_corr"])
        self.assertGreater(mild["metrics"]["sobel_edge_f1"], 0.9)

        # Verify crop_bottom excludes bottom HUD bar differences
        hud_a = bytearray(img_a)
        hud_b = bytearray(img_a)
        for y in range(int(h * 0.85), h):
            for x in range(w):
                o = (y * w + x) * 3
                hud_b[o : o + 3] = b"\xff\x00\xff"
        full_cmp = crc.compare_rgb_buffers(w, h, hud_a, w, h, hud_b)
        crop_cmp = crc.compare_rgb_buffers(w, h, hud_a, w, h, hud_b, crop_bottom=0.20)
        self.assertGreater(full_cmp["metrics"]["mae_rgb"], 5.0)
        self.assertEqual(crop_cmp["metrics"]["mae_rgb"], 0.0)

    def test_resize_and_cli_json_and_thresholds(self) -> None:
        img_ref = _make_scene_rgb(64, 48)
        img_cand = _make_scene_rgb(32, 24)
        with tempfile.TemporaryDirectory() as td:
            p_ref = Path(td) / "ref.png"
            p_cand = Path(td) / "cand.png"
            crc.write_rgb_png(p_ref, 64, 48, img_ref)
            crc.write_rgb_png(p_cand, 32, 24, img_cand)

            res = crc.compare_png_files(p_ref, p_cand)
            self.assertTrue(res["resized_candidate"])
            self.assertEqual(res["ref_original_size"], [64, 48])
            self.assertEqual(res["cand_original_size"], [32, 24])
            self.assertGreater(res["metrics"]["psnr_db"], 20.0)

            rc_pass = crc.main(["--ref", str(p_ref), "--cand", str(p_ref), "--min-psnr", "50"])
            self.assertEqual(rc_pass, 0)
            rc_fail = crc.main(["--ref", str(p_ref), "--cand", str(p_cand), "--min-psnr", "99.5"])
            self.assertEqual(rc_fail, 1)

    def test_parse_render_stats_output(self) -> None:
        sample = (
            "CAPTURE png=/tmp/x.png mode=classic_sw size=640x480 non_black=99.10% sha256=abc\n"
            'RENDER_STATS {"visual_mode":"classic_sw","detail_level":2,"detail_name":"high",'
            '"lod_divisor":4095,"fog_enabled":1,"fog_range":64000.00,"d3d_fog_end":64000.00,'
            '"clip_range":64000.00,"zfar":64000.00,"bg_rgb":[10,20,30],"fog_rgb":[40,50,60],'
            '"nodes_visited":900,"meshes_emitted":177,"meshes_sphere_culled":12,'
            '"tris_emitted":4200,"lod_nodes":92,"lod_culled":40,"lod_bands":[40,12,0,0],'
            '"zones_eval":0,"zones_in":0,"zones_out":0}\n'
        )
        parsed = crc.parse_render_stats_output(sample)
        self.assertIsNotNone(parsed)
        assert parsed is not None
        self.assertEqual(parsed["lod_divisor"], 4095)
        self.assertEqual(parsed["meshes_emitted"], 177)
        self.assertEqual(parsed["lod_bands"], [40, 12, 0, 0])
        self.assertEqual(json.loads(json.dumps(parsed))["zfar"], 64000.0)


if __name__ == "__main__":
    unittest.main()
