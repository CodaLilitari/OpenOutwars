"""Tests for tools/emulate_unit_load.py.

The emulation itself needs the unicorn module and the game's outwars.exe;
those tests run when both are present (OW_TEST_GAME_DIR names the game
directory) and are skipped otherwise.
"""
from __future__ import annotations

import io
import os
import sys
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import emulate_unit_load as eul  # noqa: E402

GAME_DIR = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
EXE = GAME_DIR / "outwars.exe"
HAVE_EMULATION = eul.Uc is not None and EXE.is_file()


def find_mis(name: str) -> Path | None:
    misn = GAME_DIR / "misn"
    if not misn.is_dir():
        return None
    for p in misn.iterdir():
        if p.name.lower() == name.lower():
            return p
    return None


class OfflineTests(unittest.TestCase):
    def test_seeds_start_with_the_fixed_ones(self):
        seeds = eul.seeds_for(12)
        self.assertEqual(len(seeds), 12)
        self.assertEqual(seeds[:5], [1, 0, 0xFFFFFFFF, 0x12345678, 0x9E3779B9])
        self.assertEqual(len(set(seeds)), 12)
        self.assertTrue(all(0 <= s <= 0xFFFFFFFF for s in seeds))
        self.assertEqual(len(eul.seeds_for(1)), 2)  # always two seeds to compare

    def test_without_unicorn_the_tool_says_so(self):
        err = io.StringIO()
        with mock.patch.object(eul, "Uc", None), redirect_stderr(err):
            rc = eul.main(["no-such.exe", "classes"])
        self.assertEqual(rc, 2)
        self.assertIn("unicorn", err.getvalue())

    def test_the_fields_cover_the_drawn_offsets(self):
        self.assertEqual(len(eul.FIELDS), 15)
        self.assertEqual(list(eul.FIELDS), sorted(eul.FIELDS))
        self.assertTrue(set(eul.HYDRAN_FIELDS) <= set(eul.FIELDS))
        self.assertTrue(set(eul.FLYER_FIELDS) <= set(eul.FIELDS))

    def test_order_names_in_both_spellings(self):
        self.assertEqual(eul.order_number("patrol and defend"), 1)
        self.assertEqual(eul.order_number("patrol_defend"), 1)
        self.assertEqual(eul.order_number("search_destroy"), 2)
        self.assertEqual(eul.order_number("flee"), 12)

    def test_the_rule_tables_group_like_classes(self):
        hold = ("hold", 0x10, 0x20, 0x30)
        guard = {0x178: ([], [hold, ("flee", 1, 2, 3)]), 0x180: ([(100, "avoid the cliff edge", 0x40)], [])}
        lines = eul.rules_markdown([(10, guard), (11, {}), (12, dict(guard)),
                                    (13, {0x178: ([], [hold]), 0x184: ([], [("hunt", 4, 5, 6)])})])
        self.assertEqual([ln for ln in lines if ln.startswith("| 1")],
                         ["| 10, 12 | - | - | - | - | - | `0x20` | - | - | - | `0x2` |",
                          "| 13 | - | - | - | - | - | `0x20` | - | - | - | - |",
                          "| 10, 12 | avoid the cliff edge: `0x40` | - |",
                          "| 13 | - | hunt: `0x4`, `0x5`, `0x6` |"])

    def test_an_order_the_tables_do_not_know_is_an_error(self):
        with self.assertRaises(ValueError):
            eul.rules_markdown([(10, {0x178: ([], [("moonwalk", 1, 2, 3)])})])


@unittest.skipUnless(HAVE_EMULATION, "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_laborer_setup(self):
        row = next(r for r in eul.class_rows(EXE) if r["type"] == 1020)
        rep = eul.class_report(EXE, row, eul.seeds_for(4))
        self.assertEqual(rep["draws"], 9)
        self.assertEqual(rep["callers"][:2], list(eul.HYDRAN_SETUP_DRAWS))
        self.assertEqual(rep["drawn"], [0x1BC, 0x1C0, 0x1C4, 0x1C8, 0x1CC, 0x1D0, 0x1F4])

    def test_registered_rules(self):
        rows = {r["type"]: r for r in eul.class_rows(EXE)}
        laborer, mortar, small = (eul.class_rules(EXE, rows[t]) for t in (1020, 1030, 1110))
        self.assertEqual([name for name, *_ in laborer[0x178][1]],
                         ["patrol and evade", "patrol and defend", "search and destroy", "hold",
                          "flee", "attack", "hunt", "fire"])
        self.assertEqual(laborer[0x184][1], [("hunt", 0x445CBC, 0x445EE8, 0x4466EC)])
        self.assertEqual(mortar, small)
        self.assertEqual(eul.class_rules(EXE, rows[100]), {})

    def test_weapon_picks_of_a_combat_marine(self):
        n, picks = eul.weapon_picks(EXE, 200, 1)
        self.assertEqual(n, 2)
        self.assertEqual(picks[2], -1)
        self.assertIn(picks[0], (1, 4))
        self.assertIn(picks[1], (2, 3))

    def test_mik01_load(self):
        mis = find_mis("Mik01.mis")
        if mis is None:
            self.skipTest("Mik01.mis not in the game directory")
        r = eul.mission_load(EXE, mis)
        self.assertEqual((r["draws"], r["squads"], r["actors"]), (641, 27, 77))


if __name__ == "__main__":
    unittest.main()
