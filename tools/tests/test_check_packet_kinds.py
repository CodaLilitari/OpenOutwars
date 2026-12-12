"""Tests for original packet consumer counters, independent of game files."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_packet_kinds import check_vertices, submissions


class PacketKindsTests(unittest.TestCase):
    def setUp(self):
        self.lines = [
            "ENTRY packet_draw 5",
            "PKTYPE 0 0 20 2",
            "PKTYPE 1 0 22 3",
            "PKTYPE 1 1 A0 7",
            "PKTYPE 2 1 22 1",
            "PKTOTAL sw=13 d3=0 bad=0",
            "TARGET 4F9FC4 2 10 1",
            "TARGETS 1 2 10 1 outside=0,0,0",
        ]

    def test_bit_two_and_both_routes(self):
        self.assertEqual(submissions(self.lines, False), {
            (0x20, 0, False): 2, (0x20, 0, True): 3,
            (0xA0, 1, False): 7, (0x20, 1, True): 1,
        })

    def test_direct3d_consumer(self):
        lines = [s.replace("A0", "82").replace("4F9FC4", "4F15B4")
                 .replace("sw=13 d3=0", "sw=0 d3=13") for s in self.lines]
        self.assertEqual(submissions(lines, True)[0x80, 1, True], 7)
        with self.assertRaises(ValueError):
            submissions(lines, False)
        with self.assertRaises(ValueError):
            submissions([s.replace("82", "A0") for s in lines], True)

    def test_replay_vertex_counts_match_each_kind(self):
        lines = ["D3CMP fixtures=80 blend=72 states=4 draws=16 tl=6 vertices=29"]
        data = {(0x80, 1, True): 6, (0x28, 0, False): 3,
                (0x40, 0, False): 5, (0x24, 0, True): 1, (0x7C, 0, True): 1}
        check_vertices(lines, data)
        for old, new in (("tl=6", "tl=5"), ("vertices=29", "vertices=28")):
            with self.assertRaises(ValueError):
                check_vertices([lines[0].replace(old, new)], data)

    def test_duplicate_and_missing_records(self):
        for lines in (self.lines + [self.lines[2]], self.lines + [self.lines[5]],
                      self.lines[:3] + self.lines[4:]):
            with self.assertRaises(ValueError):
                submissions(lines, False)

    def test_invalid_byte_count_or_route(self):
        for record in ("1 1 80 7", "1 1 FF 7", "1 1 1A0 7", "1 1 A0 0",
                       "1 2 A0 7", "3 1 A0 7", "1 0 A0 7", "0 1 A0 7"):
            with self.subTest(record=record), self.assertRaises(ValueError):
                submissions([s.replace("1 1 A0 7", record) for s in self.lines], False)

    def test_missing_group_even_if_entry_total_agrees(self):
        lines = [s.replace("1 1 A0", "1 0 A0").replace("2 1 22", "2 0 22")
                 .replace("draw 5", "draw 13") for s in self.lines]
        with self.assertRaises(ValueError):
            submissions(lines, False)

    def test_wrong_footer_or_unattributed_caller(self):
        for footer in ("sw=12 d3=1 bad=0", "sw=13 d3=0 bad=1", "sw=0 d3=13 bad=0"):
            with self.subTest(footer=footer), self.assertRaises(ValueError):
                submissions([s.replace("sw=13 d3=0 bad=0", footer) for s in self.lines], False)


if __name__ == "__main__":
    unittest.main()
