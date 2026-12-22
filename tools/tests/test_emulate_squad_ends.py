"""Tests for tools/emulate_squad_ends.py.

The emulation itself needs the unicorn module and the game's executable; those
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
import emulate_squad_ends as ends  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = (ROOT / "tests" / "phase4" / "squad_ends_golden.h").read_text(encoding="utf-8")


def rows(name: str) -> list[list[str]]:
    """The rows of one of the header's tables, as their fields"""
    table = re.search(rf"\b{name}\[\w+\] = \{{\n(.*?)\n\}};", GOLDEN, re.S)[1]
    return [re.findall(r"[-\w]+", line) for line in table.splitlines()]


class HeaderTests(unittest.TestCase):
    def test_the_header_covers_what_the_tool_does(self):
        self.assertEqual(len(rows("k_ends")), 36)
        self.assertEqual([(int(raw), int(m)) for raw, m in rows("k_shots")], list(ends.HITS))
        self.assertEqual([int(r[0]) for r in rows("k_hits")], list(ends.HIT_CLASSES))
        self.assertEqual([tuple(map(int, r[:4])) for r in rows("k_returns")], list(ends.RETURNS))

    def test_who_breaks_and_who_bursts(self):
        """Only marines and dropships die without a draw; the second one of a
        squad has no fragments, so most others draw nothing for him either."""
        table = rows("k_ends")
        calm = {int(r[0]) for r in table if r[3] == "0x00000007u"}
        self.assertEqual(calm, {100, 150, 200, 250, 300, 350, 400, 450, 1200, 5012})
        restless = {int(r[0]) for r in table if r[4] != "0x00000008u"}
        self.assertEqual(restless, {1140, *ends.QUEENS})
        self.assertEqual({int(r[0]) for r in table if r[1] == "0"},
                         {1100, 1140, 1200, 1300, 5012, 5028, 5040, 5050, 5060})

    def test_every_squad_ends_with_its_last_member(self):
        for kind, *_, events, _, _ in rows("k_hits"):
            self.assertRegex(events, "^2+$" if kind == "5012" else "^2+3$")


@unittest.skipUnless(eul.Uc is not None and EXE.is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR/outwars.exe")
class EmulationTests(unittest.TestCase):
    def test_the_header_is_the_tools_output(self):
        self.assertEqual(ends.header(EXE), GOLDEN)


if __name__ == "__main__":
    unittest.main()
