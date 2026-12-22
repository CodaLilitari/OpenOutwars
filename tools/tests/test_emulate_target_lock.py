"""Tests for tools/emulate_target_lock.py.

The emulation itself needs the unicorn module and the game's files; that
test runs when both are present (OW_TEST_GAME_DIR names the game directory)
and is skipped otherwise.
"""
from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_target_lock as tl  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = (ROOT / "tests" / "phase4" / "target_lock_golden.h").read_text(encoding="utf-8")


def scenes(count: int = 300) -> list[dict]:
    g = tl.ScenePicks()
    return [tl.scene(g) for _ in range(count)]


class SceneTests(unittest.TestCase):
    def test_the_header_has_the_tools_numbers(self):
        sizes = {name: int(v) for name, v in re.findall(r"^#define (\w+) (\d+)$", GOLDEN, re.M)}
        self.assertEqual(sizes, {"SCENES": tl.SCENES, "FRAMES": tl.FRAMES, "ACTORS": tl.ACTORS})
        self.assertRegex(GOLDEN, r"\block_golden = 0x[0-9A-F]{8}u;")

    def test_the_same_scenes_every_time(self):
        self.assertEqual(scenes(20), scenes(20))

    def test_the_scenes_cover_the_rules(self):
        some = scenes()
        actors = [a for s in some for a in s["actors"]]
        self.assertEqual({s["count"] for s in some}, set(range(tl.ACTORS + 1)))
        self.assertEqual({s["percent"] for s in some}, set(tl.PERCENTS))
        self.assertEqual({s["sensors"] for s in some}, {0, 1})
        self.assertEqual({a["side"] for a in actors}, {0, 1, 2})
        self.assertEqual({a["turret"] for a in actors}, {0, 1})
        near = [a for a in actors if a["at"][1] > 8 * (abs(a["at"][0]) + abs(a["at"][2]))]
        self.assertGreater(len(near), len(actors) // 8)     # whom he can have by itself
        self.assertTrue(any(a["at"][1] < 0 for a in actors))
        self.assertTrue(any(abs(a["at"][1]) > 32 * 2000 for a in actors))   # out of the lock's range


@unittest.skipUnless(eul.Uc is not None and EXE.is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_the_header(self):
        """All of it, from the exe again."""
        records = tl.records(tl.Lock(EXE))
        self.assertEqual(len(records), tl.SCENES * tl.FRAMES)
        want = re.search(r"\block_golden = 0x([0-9A-F]{8})u;", GOLDEN)[1]
        self.assertEqual(f"{tl.fnv(tl.flat(records)):08X}", want)
        found = [(r[0], r[2]) for r in records]
        self.assertGreater(found.count((1, 0)), 1000)       # by itself
        self.assertGreater(found.count((1, 1)), 1000)       # and with the key
        self.assertNotIn((0, 1), found)


if __name__ == "__main__":
    unittest.main()
