"""Surface sample checks for the local Mik01 verifier. Standard library."""

import json
from tempfile import TemporaryDirectory
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_mik01 import FRAMES, check_opening, check_samples, check_software_target, compare_tiles, tile_samples


class OpeningTests(unittest.TestCase):
    def test_position_and_sample_count(self):
        point = {"f": "51", "xy": "23090,22241,3179"}
        check_opening([point])
        for samples in ([{"f": "50"}, {"f": "56"}], [point, point]):
            with self.assertRaisesRegex(ValueError, "one opening sample"):
                check_opening(samples)
        with self.assertRaisesRegex(ValueError, "changed to 23092,22241,3181"):
            check_opening([dict(point, xy="23092,22241,3181")])


class ReadbackTests(unittest.TestCase):
    def setUp(self):
        self.samples = [
            f"SAMPLE f={n} hr=0 target=0 same=1 create=0 blt=0 "
            f"copy=0,1,{n},2 direct=0,1,{n},2" for n in FRAMES
        ]

    def test_target_activity_tracks_the_installed_path(self):
        log = "owhook: backbuffer_lock hooked\nowhook: backbuffer_unlock hooked"
        calls = dict(sw_target_set=0, backbuffer_lock=3, backbuffer_unlock=3)
        record = "BACKBUFFER locks=3 unlocks=3 bad=0"
        check_software_target([], dict(sw_target_set=1), "")
        check_software_target([record], calls, log)
        with self.assertRaises(ValueError):
            check_software_target([record], calls, "")
        for trace in ([], [record, record], [record[:-1] + "1"], [record.replace("3", "2")]):
            with self.assertRaises(ValueError):
                check_software_target(trace, calls, log)

    def test_renderer_and_frame_set(self):
        self.assertEqual(check_samples([], False), 0)
        self.assertEqual(check_samples(self.samples, True), 16)
        with self.assertRaises(ValueError):
            check_samples(self.samples, False)
        with self.assertRaises(ValueError):
            check_samples(self.samples[1:] + self.samples[-1:], True)

    def test_target_copy_and_variation(self):
        for old, new in [("same=1", "same=0"), ("direct=0", "direct=1"),
                         ("copy=0,1", "copy=0,2"), (",2,2", ",1,2")]:
            with self.subTest(new=new), self.assertRaises(ValueError):
                check_samples([s.replace(old, new) for s in self.samples], True)

    def test_full_tile_sample_set(self):
        rows = [f"TILES n={i} x=640 y=480 nx=81 ny=61 start=170 eax=013f9848 "
                "masks=3182f4a3 bounds=90b9bc5b flags=5707a86c pitch=68a9e1c5"
                for i in (1, 3, 12, 50, 100)]
        self.assertEqual(len(tile_samples(rows)), 5)
        for wrong in (rows[1:], rows[::-1], rows + rows[:1],
                      [s.replace("nx=81", "nx=80") for s in rows],
                      [s.replace("pitch=68a9e1c5", "pitch=bad") for s in rows]):
            with self.assertRaises(ValueError):
                tile_samples(wrong)

    def test_tile_comparison_requires_an_original(self):
        with TemporaryDirectory() as tmp:
            ref, new = Path(tmp) / "ref", Path(tmp) / "new"
            hooks = "".join(f"owhook: {k} hooked\n" for k in (
                "sw_tiles_begin", "sw_tiles_init", "sw_view_setup",
                "sw_view_select", "sw_tiles_pitch", "sw_target_set"))
            samples = "".join(f"TILES n={i} x=640 y=480 nx=81 ny=61 start=170 "
                              "eax=013f9848 masks=3182f4a3 bounds=90b9bc5b "
                              "flags=5707a86c pitch=68a9e1c5\n"
                              for i in (1, 3, 12, 50, 100))
            for run in (ref, new):
                run.mkdir()
                (run / "end.json").write_text(json.dumps(dict(
                    renderer="0", exe="game", wrapper="test", config="file", options=["walk"])))
                (run / "owhook.log").write_text(hooks if run == new else "")
                (run / "trace.txt").write_text(samples)
            self.assertEqual(compare_tiles(new, ref), 5)
            with self.assertRaises(ValueError):
                compare_tiles(new, new)
            (new / "trace.txt").write_text(samples.replace("3182f4a3", "3182f4a4", 1))
            with self.assertRaisesRegex(ValueError, "mismatch at sample 1"):
                compare_tiles(new, ref)


if __name__ == "__main__":
    unittest.main()
