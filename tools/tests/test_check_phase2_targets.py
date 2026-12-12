"""Verify target CSV provenance, including counts independent of totals."""

import csv
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_phase2_targets import CD, HEADER, check_table, target_rows


class TargetTableChecks(unittest.TestCase):
    def setUp(self):
        self.a = {CD: (1, 0, 0), 1: (5, 6, 7), 3: (1, 0, 0)}
        self.b = {1: (5, 9, 3), 2: (0, 0, 1)}
        self.args = ({CD: ("cd",), 3: ("mapped",)}, {CD: 1}, {2: ("input",)},
                     {1: ["call, A", "call B"], 2: ["C"], CD: ["D"]}, {3: ["E"], 4: ["F"]})
        self.rows = list(target_rows(self.a, self.b, *self.args))

    def check(self, rows):
        stream = io.StringIO()
        csv.writer(stream).writerows([HEADER, *rows])
        stream.seek(0)
        return check_table(stream, self.rows)

    def test_full_inventory(self):
        self.assertEqual(self.check(self.rows),
                         "Checked 5 targets, 1 unresolved observed, 1 during play")
        self.assertEqual(self.rows[0][4:10], ("5", "6", "7", "5", "9", "3"))
        self.assertEqual(self.rows[0][10], "call, A | call B")
        self.assertEqual([r[2] for r in self.rows],
                         ["unresolved", "import", "mapped original", "unresolved",
                          "retained GOG CD stub"])
        self.assertEqual(self.rows[3][3], "0")

    def test_wrong_walk_with_same_target_totals(self):
        other = dict(self.a)
        other[1] = (5, 8, 7)
        with self.assertRaisesRegex(ValueError, "software_mission"):
            self.check(target_rows(other, self.b, *self.args))
        with self.assertRaises(ValueError):
            self.check(target_rows(self.b, self.a, *self.args))

    def test_missing_extra_and_wrong_binding(self):
        for rows in [self.rows[1:], self.rows + self.rows[:1], self.rows[::-1]]:
            with self.assertRaises(ValueError):
                self.check(rows)
        with self.assertRaises(ValueError):
            list(target_rows({9: (0, 0, 1)}, self.b, *self.args))
