"""Unit tests for tools/run_local_tests.py (synthetic only, no game files)."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

TOOLS_DIR = pathlib.Path(__file__).resolve().parent.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import run_local_tests as rlt  # noqa: E402


class TestRunLocalTests(unittest.TestCase):
    def test_validate_game_dir_accepts_minimal_layout(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            (root / "OUTWARS.MML").write_bytes(b"mml")
            (root / "outwars.cmp").write_bytes(b"cmp")
            (root / "SinTab.dat").write_bytes(b"sin")
            (root / "UNITS.FF").write_bytes(b"u")
            (root / "motion.ff").write_bytes(b"m")
            (root / "Misn").mkdir()
            (root / "Misn" / "Mik01.MIS").write_bytes(b"mis")
            (root / "Structs").mkdir()
            (root / "Structs" / "mik01.dpc").write_bytes(b"dpc")

            ok, count, missing = rlt.validate_game_dir(root)
            self.assertTrue(ok)
            self.assertEqual(count, 7)
            self.assertEqual(missing, [])

    def test_validate_game_dir_reports_missing_entries(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            (root / "outwars.mml").write_bytes(b"mml")
            ok, count, missing = rlt.validate_game_dir(root)
            self.assertFalse(ok)
            self.assertEqual(count, 1)
            self.assertIn("units.ff", missing)
            self.assertIn("misn", missing)

    def test_parse_ctest_output_passed_skipped_failed(self) -> None:
        sample = """
Test project /tmp/build
      Start  1: phase3_vfs
 1/18 Test  #1: phase3_vfs .......................   Passed    1.35 sec
      Start  6: phase3_renderer_sdl3gpu
 6/18 Test  #6: phase3_renderer_sdl3gpu ..........***Skipped   0.00 sec
      Start 11: phase3_e2e
11/18 Test #11: phase3_e2e .......................***Failed    2.10 sec
"""
        parsed = rlt.parse_ctest_output(sample)
        self.assertEqual(parsed["total"], 3)
        self.assertEqual(parsed["passed"], 1)
        self.assertEqual(parsed["skipped"], 1)
        self.assertEqual(parsed["failed"], 1)
        self.assertEqual(parsed["skipped_names"], ["phase3_renderer_sdl3gpu"])
        self.assertEqual(parsed["failed_names"], ["phase3_e2e"])

    def test_parse_unittest_output(self) -> None:
        sample = "Ran 133 tests in 0.412s\n\nOK (skipped=1)\n"
        parsed = rlt.parse_unittest_output(sample)
        self.assertEqual(parsed["ran"], 133)
        self.assertEqual(parsed["skipped"], 1)
        self.assertEqual(parsed["failed"], 0)
        self.assertEqual(parsed["errors"], 0)

    def test_parse_cargo_test_output(self) -> None:
        sample = """
test result: ok. 11 passed; 0 failed; 0 ignored; 0 measured; 0 filtered out
test result: ok. 7 passed; 0 failed; 1 ignored; 0 measured; 0 filtered out
"""
        parsed = rlt.parse_cargo_test_output(sample)
        self.assertEqual(parsed["suites"], 2)
        self.assertEqual(parsed["passed"], 18)
        self.assertEqual(parsed["failed"], 0)
        self.assertEqual(parsed["ignored"], 1)

    def test_parse_mik01_state_json(self) -> None:
        out = 'some log line\n{"tick":30,"state_hash":"1dce79883ff74f7d"}\ntrailing'
        st = rlt.parse_mik01_state_json(out)
        self.assertIsNotNone(st)
        assert st is not None
        self.assertEqual(st["tick"], 30)
        self.assertEqual(st["state_hash"], "1dce79883ff74f7d")

    def test_format_pr_summary_contains_table_and_hash(self) -> None:
        results = [
            rlt.StageResult("CMake + CTest (real game data)", "PASS", "18/18 passed", 12.34),
            rlt.StageResult(
                "Mik01 30f CLI repeatability",
                "PASS",
                "hash `1dce79883ff74f7d...` (2/2 runs bit-identical)",
                0.25,
                extra={"state_hash": "1dce79883ff74f7d"},
            ),
        ]
        md = rlt.format_pr_summary(
            sha="9b56af6d4c2a",
            branch="vespera/fix-item8-build-hygiene",
            dirty=False,
            game_file_count=2014,
            sdl3gpu="OFF",
            net="ON",
            webrtc="OFF",
            build_type="Release",
            compiler_desc="gcc 15.2.0",
            results=results,
            repro_cmd="python3 tools/run_local_tests.py --game-dir <GAME_DIR>",
        )
        self.assertIn("- **Result:** `PASS`", md)
        self.assertIn("2,014 files", md)
        self.assertIn("| CMake + CTest (real game data) | **PASS** | 18/18 passed | 12.34s |", md)
        self.assertIn("`1dce79883ff74f7d`", md)
        self.assertNotIn("/mnt/c", md)


if __name__ == "__main__":
    unittest.main()
