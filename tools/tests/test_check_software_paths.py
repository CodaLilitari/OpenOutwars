"""Tests for the seven software packet observers, with synthetic counters."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_software_paths import check_paths


class PathChecks(unittest.TestCase):
    def setUp(self):
        self.trace = [
            "ENTRY packet_draw 5", "PKTYPE 1 0 40 5", "PKTYPE 1 1 A2 20",
            "PKTOTAL sw=25 d3=0 bad=0", "TARGET 4F9FC4 0 25 0",
            "TARGETS 1 0 25 0 outside=0,0,0",
            "SWPATH outside=0 nested=0 twice=0 loss=0",
            "SWKIND 2 A2 12", "SWKIND 4 A2 7", "SWKIND 5 40 5",
            "SWFROM 2 4FA477 12", "SWFROM 4 4FA44A 7", "SWFROM 5 4FB85C 5",
            "SWSKIP A2 1",
        ]

    def test_split_paths_and_uncovered_polygon(self):
        self.assertEqual(check_paths(self.trace)[1:], [
            "40 5 0 4FDF0C=5", "A2 20 1 4FC22C=12 4FCF3C=7",
        ])

    def test_reject_changed_path_site_or_count(self):
        for old, new in [("4FA477", "4FA468"), ("SWKIND 2", "SWKIND 1"),
                         ("A2 12", "A0 12"), ("4FA44A 7", "4FA44A 6"),
                         ("SWSKIP A2", "SWSKIP 40"), ("twice=0", "twice=1"),
                         ("outside=0 nested", "outside=1 nested")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_paths([s.replace(old, new) for s in self.trace])

    def test_duplicate_or_missing_path(self):
        for pos in (6, 7, 10, 13):
            with self.subTest(duplicate=pos), self.assertRaises(ValueError):
                check_paths(self.trace + [self.trace[pos]])
            with self.subTest(missing=pos), self.assertRaises(ValueError):
                check_paths(self.trace[:pos] + self.trace[pos + 1:])


if __name__ == "__main__":
    unittest.main()
