"""Tests for tools/emulate_mixer.py.

The library is the game's QMIXER.DLL, so those tests run when the unicorn
module and OW_TEST_GAME_DIR are there, and are skipped otherwise.
"""
from __future__ import annotations

import contextlib
import io
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_mixer as em  # noqa: E402
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
GOLDEN = ROOT / "tests" / "phase3" / "mixer_golden.h"


class ToneTest(unittest.TestCase):
    def test_the_tone_is_measured_as_it_is(self) -> None:
        one = em.tone()
        self.assertEqual(len(one), em.RATE)
        self.assertAlmostEqual(max(one), em.LOUD, delta=0.01 * em.LOUD)
        left, right = em.sides([(x, x // 2) for x in one])
        self.assertAlmostEqual(left, 1.0, places=3)
        self.assertAlmostEqual(right, 0.5, places=3)
        self.assertEqual(em.tone(2, 1)[:6], [0, one[0], 0, one[1], 0, one[2]])

    def test_around(self) -> None:
        for degrees, where in ((0, (0, 0, 1)), (90, (1, 0, 0)), (180, (0, 0, -1)), (-90, (-1, 0, 0))):
            for a, b in zip(em.around(degrees, 1), where):
                self.assertAlmostEqual(a, b)


class SceneTest(unittest.TestCase):
    def test_the_rows_of_the_view(self) -> None:
        for turn in range(24):
            for tilt in range(-2, 3):
                rows = em.view(turn, tilt)
                right, down, ahead = rows[:3], rows[3:6], rows[6:]
                for a, b in ((right, down), (down, ahead), (ahead, right)):
                    self.assertLess(abs(sum(x * y for x, y in zip(a, b))), 0.001 * 4096 ** 2)
                for row in (right, down, ahead):
                    self.assertAlmostEqual(sum(v * v for v in row) ** 0.5, 4096, delta=3)
                self.assertGreater((ahead[2] > 0) == (tilt > 0) or tilt == 0, 0)
        self.assertEqual(em.view(0, 0), [4096, 0, 0, 0, 0, -4096, 0, 4096, 0])     # to the north, with x to the right

    def test_everything_happens(self) -> None:
        scene, seen = em.Scene(), []
        for _ in range(em.STEPS):
            for what, k in scene.step():
                seen.append((what, k, scene.sounds[k].there, scene.sounds[k].far == -1))
        for i, values in enumerate(({"begins", "goes", "ends"}, {0, 1, 2}, {True, False}, {True, False})):
            self.assertEqual({s[i] for s in seen}, values)
        self.assertEqual([len(w) for w in scene.waves], list(em.LONG))


@unittest.skipUnless(w32.uc and (GAME / "QMIXER.DLL").is_file(), "needs unicorn and OW_TEST_GAME_DIR")
class LibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.library = em.Library(GAME)
        cls.one = cls.library.wave(em.tone())

    def heard(self, place, **more) -> tuple[float, float]:
        return em.sides(self.library.play(self.one, place, **more))

    def test_right_is_right(self) -> None:
        for degrees in (15, 30, 60, 90, 120, 150):
            left, right = self.heard(em.around(degrees))
            self.assertGreater(right, left + 0.1, degrees)
            left, right = self.heard(em.around(-degrees))
            self.assertGreater(left, right + 0.1, degrees)

    def test_less_the_farther_away(self) -> None:
        for fades in (0.25, 0.5, 1.35):
            for far in (0.1, 0.53, 1.0, 5.0, 20.0):
                want = 0.7 * (1.0 if far <= em.NEAR else em.NEAR / (em.NEAR + fades * (far - em.NEAR)))
                for side in self.heard(em.around(0, far), fades=fades):
                    self.assertAlmostEqual(side, want, delta=0.002)
        self.assertAlmostEqual(self.heard(em.around(0, 40.0), fades=0.0)[0], 0.7, delta=0.002)
        self.assertLess(self.heard(em.around(0, 0.1), near=0.0, fades=1.0)[0], 0.001)

    def test_a_voice_and_a_file_with_two_sides(self) -> None:
        for volume, part in ((em.FULL, 1.0), (0x2000, 0.25)):
            for side in em.sides(self.library.play(self.one, volume=volume)):
                self.assertAlmostEqual(side, 0.7 * part, delta=0.002)
        left, right = em.sides(self.library.play(self.library.wave(em.tone(2, 0), 2)))
        self.assertAlmostEqual(left, 1.0, delta=0.002)
        self.assertEqual(right, 0.0)

    def test_the_golden_header(self) -> None:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(em.main([str(GAME), "--golden"]), 0)
        self.assertEqual(out.getvalue(), GOLDEN.read_text(encoding="utf-8"))

    def test_the_table(self) -> None:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(em.main([str(GAME)]), 0)
        self.assertIn("a voice                              0.700  0.700", out.getvalue())


if __name__ == "__main__":
    unittest.main()
