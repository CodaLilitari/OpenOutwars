"""Unit tests for tools/replay_traces.py and committed OWTR v1 traces."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

TOOLS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIR))

import replay_traces as rt  # noqa: E402


SAMPLE_OWTR = """\
# synthetic numeric trace
OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=1
T 0 2 33333 0x0 0 0 23090 22241 3179 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | 0,23090,22241,3179,50,0xf;1,25000,25000,3179,30,0x7
T 1 2 33333 0x1 0 0 23090 22290 3179 0 0 0 0 144 0 50 20 0 0 1 0x0 0 | 0 | 0,23090,22290,3179,50,0xf;1,25000,25000,3179,30,0x7
E ticks=2 final_result=0 final_pos=23090,22290,3179 final_hp=50 final_armour=20
"""


class ReplayTracesTests(unittest.TestCase):
    def test_validate_valid_owtr(self):
        meta = rt.validate_owtr_text(SAMPLE_OWTR, "sample.owtr")
        self.assertEqual(meta["header"]["mission"], "Mik01")
        self.assertEqual(meta["header"]["original_sim"], 1)
        self.assertEqual(meta["tick_count"], 2)
        self.assertEqual(meta["footer"]["ticks"], 2)

    def test_validate_rejects_bad_header_or_non_numeric(self):
        with self.assertRaises(ValueError):
            rt.validate_owtr_text("NOT_OWTR\n")
        bad_text = SAMPLE_OWTR.replace("23090 22241", "hello 22241")
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(bad_text)
        unsorted_units = SAMPLE_OWTR.replace(
            "0,23090,22241,3179,50,0xf;1,25000,25000,3179,30,0x7",
            "1,25000,25000,3179,30,0x7;0,23090,22241,3179,50,0xf",
        )
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(unsorted_units)
        dup_tick = SAMPLE_OWTR.replace("T 1 ", "T 0 ")
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(dup_tick)

    def test_validate_rand_state_section(self):
        self.assertEqual(rt.validate_owtr_text(SAMPLE_OWTR)["rng_ticks"], 0)
        lines = SAMPLE_OWTR.splitlines()
        lines[2] += " | r=0x1234abcd"
        meta = rt.validate_owtr_text("\n".join(lines) + "\n")
        self.assertEqual(meta["tick_count"], 2)
        self.assertEqual(meta["rng_ticks"], 1)
        for bad in (" | r=", " | x=0x1", " | r=0x123456789", " | r=12", " | r=0x1 | r=0x2",
                    " | c=1 r=0x1", " | r=0x1 c=1 c=2", " | c=", " | c=0x10", " | ",
                    " | r=0x1 x=2"):
            broken = list(SAMPLE_OWTR.splitlines())
            broken[2] += bad
            with self.assertRaises(ValueError, msg=bad):
                rt.validate_owtr_text("\n".join(broken) + "\n")

    def test_validate_clock_tokens_and_load_states(self):
        lines = SAMPLE_OWTR.splitlines()
        lines[1] += " rng_at_load=0x9e3779b9 rng_after_load=0x0"
        lines[2] += " | r=0x1234abcd c=33340"
        lines[3] += " | c=66702"
        meta = rt.validate_owtr_text("\n".join(lines) + "\n")
        self.assertEqual(meta["rng_ticks"], 1)
        self.assertEqual(meta["clock_ticks"], 2)
        self.assertEqual(meta["header"]["rng_at_load"], 0x9E3779B9)
        self.assertEqual(meta["header"]["rng_after_load"], 0)
        plain = rt.validate_owtr_text(SAMPLE_OWTR)
        self.assertIsNone(plain["header"]["rng_at_load"])
        self.assertIsNone(plain["header"]["rng_after_load"])
        self.assertEqual(plain["clock_ticks"], 0)
        # only rng_after_load is allowed alone; the order is fixed
        only_after = SAMPLE_OWTR.replace("driver=1", "driver=1 rng_after_load=0x5")
        self.assertEqual(rt.validate_owtr_text(only_after)["header"]["rng_after_load"], 5)
        for bad in (" rng_after_load=0x1 rng_at_load=0x2", " rng_at_load=", " rng_at_load=12",
                    " rng_at_load=0x123456789", " extra=1"):
            with self.assertRaises(ValueError, msg=bad):
                rt.validate_owtr_text(SAMPLE_OWTR.replace("driver=1", "driver=1" + bad))

    def test_validate_standalone_dump_end_state(self):
        # ow_trace_format_frame writes the ending RNG state after r= and c=.
        lines = SAMPLE_OWTR.replace("original_sim=1", "original_sim=0").splitlines()
        for section in ("e=0x0", "r=0xfff00123 e=0x9506bc3", "c=32222 e=0x1",
                        "r=0xfff00123 c=32222 e=0x9506bc3"):
            sample = lines.copy()
            sample[2] += " | " + section
            meta = rt.validate_owtr_text("\n".join(sample))
            self.assertEqual(meta["rng_end_ticks"], 1)
            self.assertEqual(meta["rng_ticks"], int("r=" in section))
            self.assertEqual(meta["clock_ticks"], int("c=" in section))
        for bad in ("e=", "e=1", "e=0x123456789", "e=0x1 e=0x2", "e=0x1 c=2",
                    "e=0x1 r=0x2", "r=0x1 c=2 e=0x3 e=0x4"):
            sample = lines.copy()
            sample[2] += " | " + bad
            with self.assertRaises(ValueError, msg=bad):
                rt.validate_owtr_text("\n".join(sample))
        # Original recordings only supply r= and c=.
        sample = SAMPLE_OWTR.splitlines()
        sample[2] += " | r=0x1 c=2 e=0x3"
        with self.assertRaises(ValueError):
            rt.validate_owtr_text("\n".join(sample))

    def test_format_summary_table(self):
        table = rt.format_summary_table([
            {
                "trace_file": "Mik01_route.owtr",
                "mission": "Mik01",
                "original_sim": 1,
                "ticks_compared": 1858,
                "matched": False,
                "first_div_tick": 0,
                "first_div_fields": "player.pos,player.vel",
                "first_div_delta": 14.0,
                "orig_final": {"result": 4, "hp": 37, "pos": [42898, 63458, 4288]},
                "sa_final": {"result": 0, "hp": 50, "pos": [23090, 22241, 3179]},
            },
            {
                "trace_file": "SYNTH.owtr",
                "mission": "SYNTH",
                "original_sim": 1,
                "ticks_compared": 10,
                "matched": True,
                "first_div_tick": -1,
                "first_div_fields": "",
                "first_div_delta": 0.0,
                "orig_final": {"result": 0, "hp": 50, "pos": [0, 0, 0]},
                "sa_final": {"result": 0, "hp": 50, "pos": [0, 0, 0]},
            },
        ])
        self.assertIn("Mik01_route.owtr", table)
        self.assertIn("player.pos,player.vel", table)
        self.assertIn("MATCH", table)
        self.assertIn("r=4 hp=37 z=4288", table)

    def test_replay_one_parses_cli_json(self):
        fake_json = json.dumps({
            "mission": "Mik01",
            "original_sim": 1,
            "ticks_compared": 2,
            "matched": False,
            "first_div_tick": 1,
            "first_div_fields": "player.pos",
            "first_div_delta": 12.5,
        })
        fake_proc = mock.Mock(returncode=0, stdout=fake_json + "\n", stderr="")
        with mock.patch("subprocess.run", return_value=fake_proc) as mrun:
            res = rt.replay_one(Path("/bin/openoutwars"), Path("/game"), Path("Mik01.owtr"))
            self.assertEqual(res["first_div_tick"], 1)
            self.assertEqual(res["trace_file"], "Mik01.owtr")
            self.assertIn("--replay-trace", mrun.call_args[0][0])

    def test_committed_original_traces_are_numeric_and_valid(self):
        traces_dir = rt.DEFAULT_TRACES_DIR
        if not traces_dir.is_dir():
            return
        files = rt.discover_traces(traces_dir)
        for f in files:
            with self.subTest(trace=f.name):
                meta = rt.validate_owtr_file(f)
                self.assertEqual(meta["header"]["original_sim"], 1)
                self.assertGreater(meta["tick_count"], 0)
                self.assertIsNotNone(meta["footer"])

    def test_cli_validate_only_tempdir(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "test.owtr"
            p.write_text(SAMPLE_OWTR, encoding="ascii")
            rc = rt.main(["--validate-only", "--traces-dir", d])
            self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()
