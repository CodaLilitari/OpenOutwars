"""Tests for tools/emulate_laborer_rules.py.

The emulation itself needs the unicorn module and the game's outwars.exe;
that test runs when both are present (OW_TEST_GAME_DIR names the game
directory) and is skipped otherwise.
"""
from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_laborer_rules as elr  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = ROOT / "tests" / "phase4" / "hy_orders_golden.h"
GRAB = ROOT / "tests" / "phase4" / "hy_grab_golden.h"
SHOTS = ROOT / "tests" / "phase4" / "hy_shots_golden.h"


class SceneTests(unittest.TestCase):
    def scenes(self) -> list[list[dict]]:
        g = elr.ScenePicks()
        return [elr.order_scene(g) for _ in range(elr.ORDER_SCENES)]

    def test_the_same_scenes_every_time(self):
        self.assertEqual(self.scenes(), self.scenes())

    def test_scenes_reach_the_edges(self):
        scenes = self.scenes()
        self.assertTrue(all(len(s) == elr.ORDER_STEPS for s in scenes))
        lined_up = [s for s in scenes if s[0]["px"] == s[0]["tx"] and s[0]["h2"] == 0]
        self.assertGreater(len(lined_up), elr.ORDER_SCENES // 5)
        self.assertEqual({step["a2"] for s in lined_up for step in s}, set(elr.ORDER_EDGES))
        apart = {abs(s[0]["ty"] - s[0]["py"]) for s in lined_up}
        self.assertTrue({0xC80, 0xC81, 0x7D00, 0x7D01} <= apart)

    def test_the_header_covers_every_class_and_rule(self):
        rows = re.findall(r"^    \{(\d+), \{([^}]*)\}\},$", GOLDEN.read_text(encoding="utf-8"), re.M)
        self.assertEqual([int(t) for t, _ in rows], list(elr.ORDER_TYPES))
        self.assertTrue(all(len(h.split(",")) == len(elr.ORDER_NAMES) for _, h in rows))

    def test_the_grab_and_shot_headers_cover_their_classes(self):
        for header, types in ((GRAB, elr.GRAB_TYPES), (SHOTS, elr.SHOT_TYPES)):
            rows = re.findall(r"^    \{(\d+), 0x[0-9A-F]{8}u, (\d+)", header.read_text(encoding="utf-8"), re.M)
            self.assertEqual([int(t) for t, _ in rows], list(types))
            self.assertTrue(all(int(n) > 0 for _, n in rows), "every class grabs or fires in its scenes")


@unittest.skipUnless(eul.Uc is not None and EXE.is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_the_header_is_the_tools_output(self):
        """One class's row, from the exe again."""
        hashes = [elr.fnv([v for rec in elr.order_records(EXE, 1110, name) for v in rec])
                  for name in elr.ORDER_NAMES]
        row = "    {1110, {" + ", ".join(f"0x{h:08X}u" for h in hashes) + "}},"
        self.assertIn(row, GOLDEN.read_text(encoding="utf-8").splitlines())

    def test_a_grab_and_the_shots_from_the_exe_again(self):
        self.assertIn(elr.grab_row(1210, elr.grab_records(EXE, 1210)),
                      GRAB.read_text(encoding="utf-8").splitlines())
        for typ in (1210, 5012):
            self.assertIn(elr.shot_row(typ, elr.shot_records(EXE, typ)),
                          SHOTS.read_text(encoding="utf-8").splitlines())

    def test_the_dropship_carries_a_pulse_rifle(self):
        """Not the mortar whose branch of unit_create it shares (0x413B94)."""
        self.assertIn((5012, 0, -1), elr.class_guns(EXE))


if __name__ == "__main__":
    unittest.main()
