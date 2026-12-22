"""Tests for tools/emulate_marines.py.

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
import emulate_marines as em  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = (ROOT / "tests" / "phase4" / "marines_golden.h").read_text(encoding="utf-8")


def scenes(kind: str, command: int = 0, count: int = 200) -> list[dict]:
    g = em.ScenePicks()
    g.seed += command
    return [em.scene(g, kind, command) for _ in range(count)]


class SceneTests(unittest.TestCase):
    def test_the_header_has_the_tools_numbers(self):
        sizes = {name: int(v) for name, v in re.findall(r"^#define (\w+) (\d+)$", GOLDEN, re.M)}
        self.assertEqual(len(sizes), 10)
        for name, value in sizes.items():
            self.assertEqual(value, getattr(em, name), name)
        self.assertEqual(re.findall(r'^    \{"([a-z ]+)", 0x[0-9A-F]{8}u\},$', GOLDEN, re.M), list(em.ORDERS))

    def test_the_same_scenes_every_time(self):
        self.assertEqual(scenes("orders", 3), scenes("orders", 3))
        self.assertNotEqual(scenes("orders", 3), scenes("orders", 4))

    def test_the_scenes_cover_the_squads(self):
        some = scenes("orders", 5)
        self.assertEqual({s["type"] for s in some}, set(em.TYPES))
        self.assertEqual({s["mine"] for s in some}, {True, False})
        self.assertEqual({s["members"] for s in some if s["mine"]}, {1, 2, 3})
        self.assertEqual({s["members"] for s in some if not s["mine"]}, {1, 2, 3, 4, 5})
        self.assertEqual({s["formation"] for s in some}, set(range(8)))
        self.assertTrue(any(s["glider"] for s in some))
        self.assertTrue(all(s["mine"] for s in some if s["glider"]))
        self.assertEqual({s["order"]["command"] for s in some}, {5})
        self.assertTrue(all(s["mine"] for s in scenes("mutiny")))

    def test_what_happens_in_them(self):
        g = em.ScenePicks()
        s = em.scene(g, "orders", 0)
        ticks = [em.changes(g, s, "orders") for _ in range(4000)]
        hits = [c["hit"] for c in ticks if c["hit"]]
        self.assertEqual({c["dt"] for c in ticks}, set(em.DTS))
        self.assertEqual({c["order"]["command"] for c in ticks if c["order"]}, set(range(13)))
        self.assertEqual({h["who"] for h in hits}, set(range(s["members"])))
        self.assertTrue(any(h["damage"] >= 25 for h in hits))   # worth a cry
        self.assertTrue(any(8 <= h["weapon"] <= 9 for h in hits))  # a mine

    def test_the_players_commands(self):
        some = scenes("commands", 5)
        self.assertTrue(all(s["mine"] and s["parade"] and s["order"]["command"] == 9 for s in some))
        self.assertEqual({s["others"] for s in some}, {0, 9, 10, 30})   # a second draw from place 10 on
        self.assertEqual({s["woman"] for s in some}, {0, 1})
        self.assertFalse(any(s["parade"] for s in scenes("orders", 5)))
        g = em.ScenePicks()
        s = em.scene(g, "commands", 5)
        given = [c["command"] for c in (em.changes(g, s, "commands") for _ in range(4000)) if c["command"]]
        self.assertEqual({command for command, _ in given}, {3, 5, 8, 9, 11, 12})
        self.assertEqual({whom for _, whom in given}, set(range(-1, em.FOES)))
        self.assertTrue(all(em.changes(g, s, "orders")["command"] is None for _ in range(200)))


@unittest.skipUnless(eul.Uc is not None and EXE.is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_a_part_of_the_header(self):
        """The mutinies, from the exe again: 24 squads in 50 ticks each."""
        records = em.records(em.Marines(EXE), "mutiny", 5, *em.KINDS["mutiny"])
        self.assertEqual(len(records), em.MUTINIES * em.MUTINY_TICKS)
        want = re.search(r"\bmutiny_golden = 0x([0-9A-F]{8})u;", GOLDEN)[1]
        self.assertEqual(f"{em.fnv(em.flat(records)):08X}", want)
        turned = [r for r in records if r[7] == 2]              # the squad's side
        self.assertTrue(turned)
        self.assertTrue(all(r[6] == 0 and r[8] == 3 for r in turned))  # not his any more, and on the attack


if __name__ == "__main__":
    unittest.main()
