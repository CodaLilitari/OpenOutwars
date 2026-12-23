"""Tests for tools/emulate_music.py.

The emulation itself needs the unicorn module and the game's files; that test
runs when both are present (OW_TEST_GAME_DIR names the game directory) and is
skipped otherwise.
"""
from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_music as em  # noqa: E402
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
GOLDEN = (ROOT / "tests" / "phase4" / "music_golden.h").read_text(encoding="utf-8")
TEST = (ROOT / "tests" / "phase4" / "test_music.c").read_text(encoding="utf-8")


def golden() -> list[int]:
    return [int(v, 16) for v in re.findall(r"0x([0-9A-F]{4})u", GOLDEN)]


def numbers(name: str) -> list[int]:
    """Of an array in the port's test"""
    text = re.search(rf"\b{name}(?:\[\d+\])+ = (.*?);", TEST, re.S)[1]
    return [int(v, 0) for v in re.findall(r"-?\b(?:0x[0-9A-Fa-f]+|\d+)\b", text)]


class SceneTests(unittest.TestCase):
    def test_the_header_has_a_hash_for_every_row(self):
        sizes = {name: int(v) for name, v in re.findall(r"^#define (\w+) (\d+)$", GOLDEN, re.M)}
        self.assertEqual(sizes, {"SCENES": em.SCENES, "FRAMES": em.FRAMES})
        self.assertEqual(len(golden()), em.ROWS)
        self.assertNotIn(0, golden())

    def test_the_port_makes_the_same_scenes(self):
        for name in ("WIDE", "HIGH", "HEALTH", "LONG"):
            self.assertEqual(numbers(name), list(getattr(em, name)), name)
        self.assertEqual(numbers("STEPS"), [v for step in em.STEPS for v in step])
        self.assertEqual(numbers("EARS"), [v for ear in em.EARS for v in ear])
        along = TEST[TEST.index("static void on_the_edge("):]
        for name, there in (("HIGH", em.HIGH_EDGES), ("EDGES", em.EAR_EDGES), ("HEIGHTS", em.EAR_HEIGHTS)):
            text = re.search(rf"\b{name}\[\d+\] = (.*?)[;}}]", along, re.S)[1]
            self.assertEqual([int(v, 0) for v in re.findall(r"-?\b(?:0x[0-9A-Fa-f]+|\d+)\b", text)], list(there), name)

    def test_a_scene_has_something_of_everything(self):
        g = em.ScenePicks()
        s, seen = em.Scene(g, em.MENUS, 0), []
        for _ in range(3000):
            s.next()
            seen.append((s.step, max(s.enemies), s.machines, s.wings, s.generator, s.under, s.sting, s.health, s.script, s.wish))
        for i, values in enumerate(zip(*seen)):
            self.assertGreater(len(set(values)), 1, i)
        self.assertEqual({v[-2] for v in seen}, set(range(8)))
        self.assertEqual({v[-1] for v in seen}, set(range(7)))
        self.assertTrue(s.missions)
        self.assertFalse(em.Scene(g, em.ROWS - 1, 0).missions)

    def test_every_other_scene_stays_as_it_is_now_and_then(self):
        g, longest = em.ScenePicks(), [0, 0]
        for scene in range(20):
            s, last, n = em.Scene(g, 0, scene), None, 0
            for _ in range(em.FRAMES):
                s.next()
                now = (*s.enemies, *s.sorts, s.machines, s.health, *s.place, *s.ear)
                n, last = n + 1 if now == last else 1, now
                longest[scene % 2] = max(longest[scene % 2], n)
        self.assertEqual(longest, [1, 131])

    def test_the_last_scene_goes_along_the_edges(self):
        s, places, ears = em.Scene(em.ScenePicks(), 8, em.SCENES - 1), set(), set()
        for _ in range(em.FRAMES):
            s.next()
            self.assertEqual((s.step, s.ticks), (1_000_007, 60))
            if s.under:                 # what is under water is not heard, so that comes after the edges
                continue
            places.add((s.place[0], s.place[2]))
            ears.add(tuple(s.ear))
        for high in em.HIGH_EDGES:
            self.assertLessEqual({(x, high + d) for x in (-24001, -24000, -23999) for d in (-1, 0, 1)}, places)
        for y in em.EAR_EDGES:
            self.assertLessEqual({(0, y + d, z) for d in (-1, 0, 1) for z in em.EAR_HEIGHTS}, ears)
        x, *rest = em.EARS[0]
        self.assertLessEqual({(x + away + d, *rest) for away in (4200, 5300) for d in (-1, 0, 1)}, ears)


@unittest.skipUnless(w32.uc is not None and (GAME / "outwars.exe").is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR with the game")
class EmulationTests(unittest.TestCase):
    def test_some_rows(self):
        for only in (0, 8, em.MENUS, 0x1B):
            [(row, records)] = em.rows(GAME, only)
            self.assertEqual((row, len(records)), (only, em.SCENES * em.FRAMES))
            self.assertEqual(em.row_hash(records), golden()[only])
            self.assertGreater(sum(not text.startswith(" 0 0 ") for text in records), 100, "something happens")


if __name__ == "__main__":
    unittest.main()
