"""The picture list is numeric. Running the original also needs Unicorn and game data."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_picture as picture  # noqa: E402


class PictureTests(unittest.TestCase):
    def test_schedule(self):
        runs = list(picture.cases())
        self.assertEqual(len(runs), 54)
        for sample, wanted in runs:
            self.assertTrue(wanted)
            self.assertGreater(min(wanted), 0)
            self.assertLessEqual(max(wanted), len(sample.run.keys))
            self.assertTrue(all(sample.moves[n - 1] >= 0 for n in wanted))
        self.assertEqual(len({sample.run.mission for sample, _ in runs}), 27)

    def test_panel_keeps_the_software_layer(self):
        import hashlib
        import struct
        from unittest.mock import Mock

        frame = object.__new__(picture.Picture)
        frame.cockpit = True
        frame.in_mission = True
        frame.surfaces = {9: (640, 480, 0x10000)}
        frame.lines = ["update"]
        frame.wanted = [1]
        frame.tiles = frame.fill = None
        frame.pixels = 0
        frame.results = {}
        frame.mu = Mock()
        frame.mu.mem_read.return_value = struct.pack("<4i", 0, 0, 640, 404)
        frame.r32 = {81: 0x43B9, picture.SURFACE: 0x10000, picture.PITCH: 1280}.__getitem__
        frame.reg = {"eax": 73500}.__getitem__
        frame.water()
        frame.c_Surface_Blt(9, 17, 0, 0, 0x400, 1)
        frame.mu.mem_write.assert_called_once_with(0x10000, b"\xb9\x43" * (640 * 404))
        frame.mu.reset_mock()
        frame.empty()
        frame.begin()
        frame.mu.mem_write.assert_not_called()
        frame.mu.mem_read.assert_not_called()
        data = b"\xef\x01" * (640 * 480)
        frame.mu.mem_read.return_value = data
        frame.end()
        frame.mu.mem_read.assert_called_once_with(0x10000, len(data))
        self.assertEqual(frame.results, {1: (73500, hashlib.sha256(data).hexdigest())})

    def test_reference(self):
        expected = [(sample.name, n) for sample, wanted in picture.cases() for n in wanted]
        clocks = []
        for name in ("picture_golden.h", "cockpit_golden.h"):
            with self.subTest(name=name):
                rows = (ROOT / "tests/phase4" / name).read_text(encoding="ascii").splitlines()
                got, times = [], []
                for line in rows:
                    if line.startswith("/*"):
                        continue
                    self.assertRegex(line, r'^\{"[\w]+", \d+u, \d+u, "[0-9a-f]{64}"\},$')
                    fields = line.split(", ")
                    got.append((fields[0][2:-1], int(fields[1][:-1])))
                    times.append(int(fields[2][:-1]))
                self.assertEqual(got, expected)
                clocks.append(times)
        if len(clocks) == 2:
            self.assertEqual(clocks[0], clocks[1])


if __name__ == "__main__":
    unittest.main()
