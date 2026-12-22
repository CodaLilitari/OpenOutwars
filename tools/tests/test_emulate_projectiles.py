"""Tests for tools/emulate_projectiles.py.

The emulation itself needs the unicorn module and the game's files; those
tests run when both are present (OW_TEST_GAME_DIR names the game directory)
and are skipped otherwise.
"""
from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_projectiles as ep  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = (ROOT / "tests" / "phase4" / "projectiles_golden.h").read_text(encoding="utf-8")


def golden(name: str) -> int:
    return int(re.search(rf"\b{name} = 0x([0-9A-F]{{8}})u;", GOLDEN)[1], 16)


class HeaderTests(unittest.TestCase):
    def test_the_same_scenes_every_time(self):
        a, b = ep.ScenePicks(), ep.ScenePicks()
        scenes = [ep.launch_scene(a) for _ in range(200)]
        self.assertEqual(scenes, [ep.launch_scene(b) for _ in range(200)])
        self.assertEqual({s["target"] for s in scenes}, {True, False})
        self.assertEqual({s["muzzle"] for s in scenes}, set(ep.MUZZLES))
        self.assertEqual({s["scale"] for s in scenes}, set(ep.SCALES))

    def test_the_touches_cover_every_case(self):
        g = ep.ScenePicks()
        scenes = [ep.touch_scene(g) for _ in range(ep.TOUCHES)]
        self.assertEqual({s["weapon"] for s in scenes}, set(ep.WEAPONS))
        self.assertEqual({(s["network"], s["mode"], s["ttl"]) for s in scenes},
                         {(n, m, t) for n in range(2) for m in range(6) for t in ep.LIVES})
        self.assertTrue(all(sum(p["player"] for p in s["party"]) == (3 if s["network"] else 1) for s in scenes))
        self.assertTrue(all(s["network"] or s["party"][0]["side"] == 0 for s in scenes))

    def test_the_header_has_the_tools_numbers(self):
        sizes = {name: int(v) for name, v in re.findall(r"^#define (\w+) (\d+)$", GOLDEN, re.M)}
        for name, value in sizes.items():
            self.assertEqual(value, ep.LIVE if name == "FLIGHT_LIVE" else getattr(ep, name), name)
        self.assertEqual(len(sizes), 14)

    def test_the_header_covers_every_weapon_and_mission(self):
        rows = re.findall(r"^    \{(\d+), (\d+), 0x[0-9A-F]{8}u, 0x[0-9A-F]{8}u\},$", GOLDEN, re.M)
        self.assertEqual([int(w) for w, _ in rows], list(ep.WEAPONS))
        made = {int(w): int(n) for w, n in rows}
        self.assertEqual({w for w, n in made.items() if n == 0}, {14, 15})
        self.assertEqual({w for w, n in made.items() if n == 4}, {4, 22, 30})
        self.assertEqual({n for n in made.values()}, {0, 1, 4})
        self.assertEqual(len(re.findall(r'^    \{"\w+", 0x[0-9A-F]{8}u\},$', GOLDEN, re.M)), 38)


@unittest.skipUnless(eul.Uc is not None and EXE.is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_the_header_is_the_tools_output(self):
        """Some of it, from the exe again: a grenade, the seekers, and what a shot meets."""
        lines = GOLDEN.splitlines()
        for weapon in (2, 22):
            self.assertIn(ep.flight_row(EXE, weapon), lines)
        self.assertEqual(ep.fnv(ep.flat(ep.slot_records(EXE))), golden("slot_golden"))
        self.assertEqual(ep.fnv(ep.flat(ep.touch_records(EXE))), golden("touch_golden"))
        self.assertEqual(ep.fnv(ep.flat(ep.landing_records(EXE))), golden("landing_golden"))

    def test_the_two_radii_of_a_weapon(self):
        """How near a shot touches (+0x1C) and how far it bursts (+0x1E)."""
        slots = ep.slot_records(EXE)
        self.assertEqual(slots[2][2:4], [96, 224])
        self.assertEqual(slots[6][2:4], [640, 1600])
        self.assertEqual({w for w, s in enumerate(slots) if s[2] and not s[3]}, {12, 16, 19, 24, 29, 36, 37, 39})

    def test_a_level(self):
        by_name = {m.stem.lower(): m for m in ep.missions(EXE)}
        self.assertEqual(len(by_name), 38)
        records = ep.level_records(EXE, by_name["mik01"])
        self.assertEqual(len(records), ep.LEVEL_STEPS)
        want = re.search(r'\{"(?i:mik01)", 0x([0-9A-F]{8})u\}', GOLDEN)[1]
        self.assertEqual(f"{ep.fnv(ep.flat(records)):08X}", want)


if __name__ == "__main__":
    unittest.main()
