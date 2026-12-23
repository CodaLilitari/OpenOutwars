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

    def test_the_table(self) -> None:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(em.main([str(GAME)]), 0)
        self.assertIn("a voice                              0.700  0.700", out.getvalue())


if __name__ == "__main__":
    unittest.main()
