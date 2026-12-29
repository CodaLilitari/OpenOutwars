"""The picture list is numeric. Running the original also needs Unicorn and game data."""
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_picture as picture  # noqa: E402
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))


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

    def test_detail_key_once_then_read_back(self):
        from unittest.mock import Mock

        frame = object.__new__(picture.Picture)
        frame.set_reg = Mock()
        frame.detail = "medium"
        frame.detailed = False
        frame.in_mission = False
        frame._detail()
        frame.set_reg.assert_not_called()
        frame.in_mission = True
        frame._detail()
        frame._detail()
        frame.set_reg.assert_called_once_with("eax", 1)
        frame.r32 = {0x52D1D4: 1, 0x52D21C: 2248}.__getitem__
        frame.check_detail()
        frame.detail = "high"
        with self.assertRaisesRegex(ValueError, "detail"):
            frame.check_detail()

    def test_a_scene_that_nobody_asks_for_is_passed_over(self):
        from unittest.mock import Mock

        for cockpit, moved in ((False, True), (True, False)):   # a full frame leaves something for the next one
            frame = object.__new__(picture.Picture)
            frame.set_reg = Mock()
            frame.lines, frame.wanted, frame.cockpit = ["update"], [2], cockpit
            frame.begin()
            self.assertEqual(frame.set_reg.call_args_list == [(("eip", picture.DRAWN),)], moved)

    def test_what_is_kept(self):
        import struct
        import tempfile
        from types import SimpleNamespace

        self.assertEqual(picture.rgba(struct.pack("<4H", 0, 0xFFFF, 0xF800, 0x07FF)),
                         bytes((0, 0, 0, 255, 255, 255, 255, 255, 255, 0, 0, 255, 0, 255, 255, 255)))
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "new"
            game = SimpleNamespace(dots={20: b"\x34\x12" * (picture.WIDTH * 2)}, cockpit=False)
            picture.keep(out, "Mik01_low", game, "OWTR 1\n")
            self.assertEqual((out / "Mik01_low.owtr").read_text(encoding="utf-8"), "OWTR 1\n")
            head = (out / "Mik01_low_20_scene.png").read_bytes()[:24]
            self.assertEqual(head, b"\x89PNG\r\n\x1a\n" + struct.pack(">I4s2I", 13, b"IHDR", picture.WIDTH, 2))

    def test_reduced_detail_keeps_inputs_and_hashes_the_stream(self):
        import hashlib
        from dataclasses import replace

        sample, _ = next(picture.cases())
        run = replace(sample.run, keys=[(0, 0, 0), (32, -2, 0)], steps=[0, 32259],
                      clocks=[0, 32259], states=[23, 41])
        a = "T 0 0 0 0x0 0 0 | - | - | r=0x17 c=0 e=0x12 p=0x13 v=0,0,0@0,0,0"
        b = "T 1 2 32259 0x20 -2 0 | - | - | r=0x13 c=32259 e=0x29 p=0x30 v=0,0,0@0,0,0"
        # The next state is allowed to differ from the high-detail run.
        states = picture.detail_states(run, [a + " s=5", b + " m=7"], [1, 2])
        self.assertEqual(states[1], hashlib.sha256((a + "\n").encode()).hexdigest())
        self.assertEqual(states[2], hashlib.sha256((a + "\n" + b + "\n").encode()).hexdigest())
        for lines in ([a], [a.replace("0x17", "0x2"), b], [a, b.replace("-2", "2")],
                      [a, b.replace("c=32259", "c=32260")], [a, b.split(" v=")[0]]):
            with self.assertRaises(ValueError):
                picture.detail_states(run, lines, [1, 2])
        moved = picture.detail_states(run, [a.replace("p=0x13", "p=0x14"), b], [1, 2])
        self.assertNotEqual(states[2], moved[2])

    def test_pair_requires_one_play_and_clock(self):
        from unittest.mock import patch

        sample, _ = next(picture.cases())
        scene = ({1: (100, "sky")}, {1: "same"})
        cockpit = ({1: (100, "hud")}, {1: "same"})
        with patch.object(picture, "reference", side_effect=[scene, cockpit]):
            self.assertEqual(picture.measure(GAME, sample, [1], detail="low", pair=True),
                             ['{{"' + sample.name + '", 1u, 100u, "sky"}, "hud", "same"},'])
        for other in (({1: (200, "hud")}, {1: "same"}), ({1: (100, "hud")}, {1: "other"})):
            with patch.object(picture, "reference", side_effect=[scene, other]):
                with self.assertRaisesRegex(ValueError, "different"):
                    picture.measure(GAME, sample, [1], detail="medium", pair=True)

    def test_panel_keeps_the_software_layer(self):
        import hashlib
        import struct
        from unittest.mock import Mock

        frame = object.__new__(picture.Picture)
        frame.detail = None
        frame.cockpit = True
        frame.in_mission = True
        frame.surfaces = {9: (640, 480, 0x10000)}
        frame.lines = ["update"]
        frame.wanted = [1]
        frame.tiles = frame.fill = None
        frame.pixels = 0
        frame.results = {}
        frame.dots = {}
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

    @unittest.skipUnless(w32.uc is not None and (GAME / "outwars.exe").is_file(),
                         "needs Unicorn and OW_TEST_GAME_DIR with the game")
    def test_gog_detail_ranges(self):
        # The actual clip conversions and software fog conversion, stopping
        # at each setter. The 0x4CDF84 helper saves and restores the x87 mode.
        exe = w32.Windows(GAME / "outwars.exe")
        stack = w32.STACK_TOP - 64
        exe.set_reg("esp", stack)
        exe.set_reg("edx", exe.HEAP)
        control = exe.mu.reg_read(w32.x86.UC_X86_REG_FPCW)
        for raw, low, medium in ((1001, 500, 750), (1003, 501, 752), (-3, -1, -2)):
            exe.w32(exe.HEAP + 0x3BC4, raw)
            exe.put(stack + 8, "f", raw * .75)
            for start, stop, expected in ((0x46D820, 0x46D837, low), (0x46D8B6, 0x46D8CD, medium),
                                          (0x4E7EC2, 0x4E7ED1, medium)):
                exe.mu.emu_start(start, stop, count=60)
                self.assertEqual(exe.reg("eip"), stop)
                self.assertEqual(exe.i32(stack), expected)
                self.assertEqual(exe.mu.reg_read(w32.x86.UC_X86_REG_FPCW), control)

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
        for name in ("picture_low_golden.h", "picture_medium_golden.h"):
            with self.subTest(name=name):
                rows = (ROOT / "tests/phase4" / name).read_text(encoding="ascii").splitlines()
                self.assertIn("--pair --detail " + name.split("_")[1], rows[0])
                for line in rows[1:]:
                    self.assertRegex(line, r'^\{\{"[\w]+", \d+u, \d+u, "[0-9a-f]{64}"\}, "[0-9a-f]{64}", "[0-9a-f]{64}"\},$')
                self.assertEqual([(line.split('"')[1], int(line.split(", ")[1][:-1])) for line in rows[1:]], expected)


if __name__ == "__main__":
    unittest.main()
