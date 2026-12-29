"""The reference is numeric. Running the original also needs Unicorn and game data."""
import hashlib
import os
import re
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_direct3d as card  # noqa: E402
import emulate_picture as picture  # noqa: E402
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
GOLDEN = ROOT / "tests" / "phase4" / "direct3d_golden.h"
LINE = re.compile(r'\{"(\w+)", (\d+)u, (\d+)u, (\d+)u, 0x[0-9a-f]{6}u, "[0-9a-f]{64}"\},')


class CardTests(unittest.TestCase):
    def test_reference_has_the_same_moments_as_the_software_picture(self):
        lines = GOLDEN.read_text(encoding="ascii").splitlines()[1:]
        ours = [LINE.fullmatch(line).groups() for line in lines]
        scenes = (ROOT / "tests" / "phase4" / "picture_golden.h").read_text(encoding="ascii").splitlines()[1:]
        theirs = [re.match(r'\{"(\w+)", (\d+)u, (\d+)u, ', line).groups() for line in scenes]
        self.assertEqual([line[:3] for line in ours], theirs)
        self.assertEqual([(s.name, n) for s, frames in picture.cases() for n in frames],
                         [(name, int(n)) for name, n, *_ in ours])
        self.assertTrue(all(int(count) > 0 for *_, count in ours))

    def scene(self):
        game = object.__new__(card.Card)
        game.lines, game.wanted, game.results, game.texts = ["update"], [1], {}, {}
        game.states = {card.FILTER: 2, card.FROM: 5, card.TO: 6, card.FOG_COLOUR: 0x0A141E}
        game.when, game.draws = 77, None
        game.texture = lambda handle: "name" if handle else "-"
        game.mu = Mock()
        game.mu.mem_read.side_effect = lambda at, size: struct.pack("<8I", at, 2, 3, 4, 5, 6, 7, 8)
        return game

    def test_a_polygon_is_a_line(self):
        game = self.scene()
        game.c_Card_DrawPrimitive(1, 9, 9, 0, 3, 0)         # not in a scene, so nobody looks
        game.scene_begins()
        game.states[card.HANDLE], game.states[card.FOG], game.states[card.MIX] = 0x1000, 1, 1
        game.c_Card_DrawPrimitive(1, card.FAN, card.CORNERS, 0x100, 2, 0)
        game.states[card.HANDLE], game.states[card.FOG], game.states[card.MIX] = 0, 0, 0
        game.c_Card_DrawPrimitive(1, card.FAN, card.CORNERS, 0x100, 1, 0)
        with self.assertRaises(ValueError):
            game.c_Card_DrawPrimitive(1, 3, card.CORNERS, 0x100, 2, 0)
        game.scene_ends()
        rest = ",00000002,00000003,00000004,00000005,"
        text = (f"name 1 2 5:6 00000100{rest}00000006,00000007,00000008 00000120{rest}00000006,00000007,00000008\n"
                f"- 0 0 - 00000100{rest}00000000,00000000,00000000\n")
        self.assertEqual(game.texts, {1: text})
        self.assertEqual(game.results, {1: (77, 2, 0x0A141E, hashlib.sha256(text.encode()).hexdigest())})
        with self.assertRaises(ValueError):                 # the same moment twice
            game.scene_begins()
            game.scene_ends()

    def test_only_what_is_asked_for(self):
        game = self.scene()
        game.lines = ["one", "two"]
        game.scene_begins()
        self.assertIsNone(game.draws)
        game.scene_ends()
        self.assertEqual(game.results, {})

    @unittest.skipUnless(w32.uc is not None and (GAME / "outwars.exe").is_file(),
                         "needs Unicorn and OW_TEST_GAME_DIR with the game")
    def test_original(self):
        sample, frames = next((s, f) for s, f in picture.cases() if s.name == "Jug01_fight6")
        with tempfile.TemporaryDirectory() as folder:
            lines = card.measure(GAME, sample, frames[:1], Path(folder))
            self.assertIn(lines[0], GOLDEN.read_text(encoding="ascii").splitlines())
            text = (Path(folder) / f"{sample.name}_{frames[0]}.polygons").read_bytes()
            self.assertIn(hashlib.sha256(text).hexdigest(), lines[0])
            self.assertTrue((Path(folder) / f"{sample.name}.owtr").is_file())


if __name__ == "__main__":
    unittest.main()
