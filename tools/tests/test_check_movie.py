"""Saved movie trace regressions. Python 3, standard library."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_movie import check_trace, command


class MovieTraceTests(unittest.TestCase):
    def setUp(self):
        self.start = ["CLIP begin MIK01B", command("open avivideo", 0, 0, 0),
                      command("open path", 0, 0), command("where mov source"),
                      command("put mov window client at 0 0 96 128"),
                      command("window mov state show"), command("status mov window handle"),
                      command("setaudio mov volume to 0"), command("play mov window notify"),
                      "CLIP entered wait"]
        close = command("close avivideo", 0, 0, 0)
        quit_events = ["CLIP posting quit", "CLIP movie_close"]
        transfer = "CLIP transfer=1 state=0 alias=0 device=0 close=1 finished={} plays=1 waits=1"
        self.normal = self.start + ["CLIP completion notification", command("seek mov to end"),
                                    command("close mov"), close,
                                    "CLIP done result=0 state=0 alias=0 device=0 elapsed=3001"]
        self.normal += quit_events + [transfer.format(1)]
        self.early = (self.start + ["CLIP waiting with active alias"] + quit_events +
                      [command("close mov", 1, 1, 0), close, transfer.format(0)])

    def test_paths_are_distinct(self):
        self.assertEqual(check_trace(self.normal, False), 11)
        self.assertEqual(check_trace(self.early, True), 10)
        for lines, interrupted in ((self.normal, True), (self.early, False)):
            with self.assertRaises(ValueError):
                check_trace(lines, interrupted)

    def test_errors_and_wrong_order(self):
        for old, new in [("status=0", "status=1"), ("playing=1", "playing=0"),
                         ("transfer=1", "transfer=2"), ("close=1", "close=2")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_trace([line.replace(old, new) for line in self.early], True)
        for bad in (self.early[:-1], self.early + ["EX fault"],
                    self.early[:-3] + self.early[-3:-1][::-1] + self.early[-1:]):
            with self.assertRaises(ValueError):
                check_trace(bad, True)


if __name__ == "__main__":
    unittest.main()
