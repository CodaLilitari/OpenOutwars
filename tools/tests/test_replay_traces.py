"""Unit tests for tools/replay_traces.py and committed OWTR v1 traces."""

from __future__ import annotations

import io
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
        spaced = SAMPLE_OWTR.replace(" ", " \t ").replace(",", ",\t").replace(";", "; ")
        self.assertEqual(rt.validate_owtr_text(spaced), meta)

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

    def test_rejects_hidden_separators(self):
        for bad in (SAMPLE_OWTR + "# end\0\n", SAMPLE_OWTR.replace("T 0 2", "T 0\v2"),
                    SAMPLE_OWTR.replace("T 0 2", "T 0\u00a02")):
            with self.assertRaises(ValueError):
                rt.validate_owtr_text(bad)

    def test_dump_end_states(self):
        lines = SAMPLE_OWTR.replace("original_sim=1", "original_sim=0").splitlines()
        for prefix in ("", "r=0x12 ", "c=-123 ", "r=0x12 c=456 "):
            dump = list(lines)
            dump[2] += f" | {prefix}e=0xFEDCBA98"
            meta = rt.validate_owtr_text("\n".join(dump))
            self.assertEqual(meta["rng_end_ticks"], 1)
            self.assertEqual(meta["rng_ticks"], int("r=" in prefix))
            self.assertEqual(meta["clock_ticks"], int("c=" in prefix))
            dump[2] += " p=0x12345678"
            self.assertEqual(rt.validate_owtr_text("\n".join(dump)), meta)
            for sounds in ("s=41.0*67@1,-2,3;/52;\"judd/hooah\";\"\"", "f=38.1@4,5,6"):  # what is heard
                dump[2] += " " + sounds
                self.assertEqual(rt.validate_owtr_text("\n".join(dump)), meta)
        for bad in ("e=", "e=10", "e=0x100000000", "e=0x1 e=0x2", "p=", "p=0x1 e=0x2", "e=0x1 p=2", "p=0x1 p=0x1",
                    "e=0x1 r=0x2", "r=0x1 e=0x2 c=3", "c=2147483648", "c=-2147483649", "s=", "f=", "f=54 s=54",
                    "s=54 e=0x1", "s=54 s=54"):
            dump = list(lines)
            dump[2] += f" | {bad}"
            with self.assertRaises(ValueError, msg=bad):
                rt.validate_owtr_text("\n".join(dump))
        # Original recordings only supply r= and c=.
        original = SAMPLE_OWTR.splitlines()
        for more in ("e=0x3", "s=54"):
            with self.assertRaises(ValueError):
                rt.validate_owtr_text("\n".join(original[:2] + [original[2] + f" | r=0x1 c=2 {more}"] + original[3:]))

    def test_extended_dump_and_opt_in_emulated_recording(self):
        extra = 'r=0x1 c=2 e=0x3 p=0x4 v=1,0,-2@2147483647,3,-2147483648 s=/12 f=15 m=c*30583;c6-1d010206'
        lines = SAMPLE_OWTR.splitlines()

        def frame(more):
            return "\n".join(lines[:2] + [lines[2] + f" | {more}"] + lines[3:])

        native = frame(extra).replace("original_sim=1", "original_sim=0")
        self.assertEqual(rt.validate_owtr_text(native)["rng_end_ticks"], 1)
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(frame(extra))
        self.assertEqual(rt.validate_owtr_text(frame(extra), emulated=True)["rng_ticks"], 1)
        lines[1] += " whole=12,-2"
        self.assertEqual(rt.validate_owtr_text(frame(extra), emulated=True)["header"]["whole"], [12, -2])
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(frame("r=0x1"))
        for suffix in ("v=0,0,1", "v=0@0,0,0,0,0", "v=1,2,3@4,5,2147483648",
                       "v=1,2,3@4,5,6,7", "m=", "m=c m=c", "m=c s=a", "s=a v=0,0,0@0,0,0",
                       "v=0,0,0@0,0,0 v=0,0,0@0,0,0", "m=c unknown=x"):
            with self.assertRaises(ValueError, msg=suffix):
                rt.validate_owtr_text(frame("r=0x1 " + suffix), emulated=True)
        with self.assertRaisesRegex(ValueError, "mission"):
            rt.validate_owtr_text("# change 0:ff\n" + frame(extra), emulated=True)

    def test_footer_is_optional_but_must_be_last_and_count_frames(self):
        lines = SAMPLE_OWTR.splitlines()
        self.assertIsNone(rt.validate_owtr_text("\n".join(lines[:-1]))["footer"])
        self.assertEqual(rt.validate_owtr_text(SAMPLE_OWTR + "# end\n")["footer"]["ticks"], 2)
        for bad in (lines + [lines[-1]], lines[:3] + [lines[-1], lines[-2]],
                    lines[:-1] + [lines[-1].replace("ticks=2", "ticks=1")]):
            with self.assertRaises(ValueError):
                rt.validate_owtr_text("\n".join(bad))

    def test_frame_id_lists_are_sorted_unique_and_fit_in_replay(self):
        lines = SAMPLE_OWTR.splitlines()

        def validate(triggers="-", units="-"):
            sample = list(lines)
            sample[2] = sample[2].split("|")[0] + f"| {triggers} | {units}"
            rt.validate_owtr_text("\n".join(sample))

        triggers = ",".join(map(str, range(64)))
        units = ";".join(f"{uid},1,2,3,4,0xf" for uid in range(64))
        validate(triggers, units)
        for bad in ("1,1", "2,1", "-1", "-0", triggers + ",64"):
            with self.assertRaises(ValueError, msg=bad):
                validate(triggers=bad)
        for bad in ("1,0,0,0,0,0x0;1,1,2,3,4,0x1", "-1,0,0,0,0,0x0",
                    "-0,0,0,0,0,0x0", units + ";64,1,2,3,4,0xf"):
            with self.assertRaises(ValueError, msg=bad):
                validate(units=bad)

    def test_action_width_is_specific_to_the_writer(self):
        def action(bits):
            return SAMPLE_OWTR.replace("33333 0x0", "33333 " + bits, 1)

        light = action(hex(1 << 54))
        self.assertEqual(rt.validate_owtr_text(light, emulated=True)["tick_count"], 2)
        self.assertEqual(rt.validate_owtr_text(light.replace("original_sim=1", "original_sim=0"))["tick_count"], 2)
        with self.assertRaises(ValueError):
            rt.validate_owtr_text(light)  # the DLL recorder still writes a uint32_t
        for bad in (action("0x10000000000000000"), light.replace(",50,0xf", ",50,0x100000000"),
                    light.replace(" 1 0x0 0 |", " 1 0x100000000 0 |")):
            with self.assertRaises(ValueError):
                rt.validate_owtr_text(bad, emulated=True)

    def test_integer_fields_fit_the_c_replayer(self):
        for old, bad in (("tick_rate=60", "tick_rate=0"), ("seed=0", "seed=4294967296"),
                         ("T 0 ", "T -0 "), ("T 1 ", "T 2147483648 "), ("Mik01", "a" * 64),
                         ("33333", "-1"), ("0x0", "0x100000000"),
                         ("23090", "-2147483649"), (",30,0x7", ",2147483648,0x7"),
                         ("final_hp=50", "final_hp=2147483648")):
            with self.assertRaises(ValueError, msg=bad):
                rt.validate_owtr_text(SAMPLE_OWTR.replace(old, bad))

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

    def test_cli_rejects_failed_or_partial_replay(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "test.owtr").write_text(SAMPLE_OWTR, encoding="ascii")
            args = ["--exe", "fake", "--game-dir", d, "--traces-dir", d, "--json"]
            report = dict(mission="Mik01", original_sim=1, ticks_compared=2,
                          matched=True, first_div_tick=-1)
            for rc, output in ((1, report), (0, dict(report, ticks_compared=1)),
                               (0, dict(report, matched=False, first_div_tick=-2)),
                               (0, dict(report, original_sim=True)), (0, dict(report, ticks_compared=2.0)),
                               (0, dict(report, matched="false")), (0, dict(report, mission="Other"))):
                proc = mock.Mock(returncode=rc, stdout=json.dumps(output), stderr="test")
                with mock.patch("subprocess.run", return_value=proc), \
                     mock.patch("sys.stderr", new_callable=io.StringIO) as err, \
                     mock.patch("sys.stdout", new_callable=io.StringIO) as out:
                    self.assertEqual(rt.main(args), 1)
                    self.assertIn("test.owtr", err.getvalue())
                    self.assertEqual(out.getvalue(), "")

    def test_continuous_preserves_boundaries_and_requires_confirmation(self):
        lines = SAMPLE_OWTR.splitlines()
        lines[2] += " | r=0x12"
        lines[3] += " | r=0x34"
        text = "\n".join(lines) + "\n"
        report = dict(mission="Mik01", original_sim=1, ticks_compared=2, matched=True, first_div_tick=-1,
                      max_pos_err=0.0, max_pos_err_tick=-1)
        with tempfile.TemporaryDirectory() as d:
            trace = Path(d) / "test.owtr"
            trace.write_text(text, encoding="ascii")
            args = ["--exe", "fake", "--game-dir", d, "--traces-dir", d, "--continuous"]
            with mock.patch("subprocess.run") as run, mock.patch("sys.stdout", new_callable=io.StringIO) as out, \
                 mock.patch("sys.stderr", new_callable=io.StringIO):
                run.return_value = mock.Mock(returncode=0, stderr="", stdout=json.dumps(report))
                self.assertEqual(rt.main(args), 1)  # a binary ignoring the request cannot establish continuity
                report["frame_rng"] = dict(continuous=True, synchronized_ticks=1, compared=1, alike=1, first_div=-1)
                run.return_value.stdout = json.dumps(report)
                self.assertEqual(rt.main(args), 0)
                self.assertIn("--trace-continuous", run.call_args.args[0])
                self.assertIn(str(trace), run.call_args.args[0])
                self.assertIn("1/1", out.getvalue())
                del report["frame_rng"]["alike"]
                run.return_value.stdout = json.dumps(report)
                self.assertEqual(rt.main(args), 1)
                report["frame_rng"]["alike"] = 1
                report["frame_rng"]["synchronized_ticks"] = 2
                run.return_value.stdout = json.dumps(report)
                self.assertEqual(rt.main(args), 1)
                with self.assertRaises(SystemExit):
                    rt.main(args + ["--free-run"])

    def test_free_run_leaves_out_only_the_tick_states(self):
        lines = SAMPLE_OWTR.replace("driver=1", "driver=1 rng_at_load=0x5").splitlines()
        lines[2] += " | r=0x12 c=456"
        lines[3] += " | r=0x34"
        text = "\n".join(lines) + "\n"
        meta = rt.validate_owtr_text(rt.free_run_text(text))
        self.assertEqual((meta["rng_ticks"], meta["clock_ticks"], meta["tick_count"]), (0, 1, 2))
        self.assertEqual(meta["header"]["rng_at_load"], 5)
        self.assertEqual(rt.free_run_text(text), text.replace(" r=0x12", "").replace(" | r=0x34", ""))
        seen = []

        def fake_run(cmd, **_):
            seen.append(Path(cmd[cmd.index("--replay-trace") + 1]).read_text(encoding="ascii"))
            return mock.Mock(returncode=0, stderr="", stdout=json.dumps(dict(
                mission="Mik01", original_sim=1, ticks_compared=2, matched=True, first_div_tick=-1)))

        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "test.owtr").write_text(text, encoding="ascii")
            args = ["--exe", "fake", "--game-dir", d, "--traces-dir", d, "--json"]
            with mock.patch("subprocess.run", side_effect=fake_run), \
                 mock.patch("sys.stdout", new_callable=io.StringIO):
                self.assertEqual(rt.main(args), 0)
                self.assertEqual(rt.main(args + ["--free-run"]), 0)
        self.assertEqual(seen, [text, rt.free_run_text(text)])

    def test_cli_shows_unit_flags_only_when_reported(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "test.owtr").write_text(SAMPLE_OWTR, encoding="ascii")
            args = ["--exe", "fake", "--game-dir", d, "--traces-dir", d]
            for flags in (None, -1, 0):
                categories = {"units": 1, "mode": -1}
                if flags is not None:
                    categories["unit_flags"] = flags
                report = dict(mission="Mik01", original_sim=1, ticks_compared=2,
                              matched=False, first_div_tick=0 if flags == 0 else 1,
                              category_first_div=categories, max_pos_err=0, max_pos_err_tick=-1)
                proc = mock.Mock(returncode=0, stdout=json.dumps(report), stderr="")
                with mock.patch("subprocess.run", return_value=proc), \
                     mock.patch("sys.stdout", new_callable=io.StringIO) as out:
                    self.assertEqual(rt.main(args), 0)
                    self.assertIn("unit=1", out.getvalue())
                    if flags is None:
                        self.assertNotIn("unit_flags=", out.getvalue())
                    else:
                        self.assertIn(f"unit_flags={flags}", out.getvalue())

    def test_committed_original_traces_are_numeric_and_valid(self):
        traces_dir = rt.DEFAULT_TRACES_DIR
        files = rt.discover_traces(traces_dir)
        expected = {"Anub01_combat_jet", "ANUB03_death", "ANUB03_glider", "ANUB05_idle",
                    "Jug01_idle", "Mik01_route", "oasis6_idle", "rag02_idle"}
        self.assertFalse(expected - {f.stem for f in files}, "missing round 2 recordings")
        for f in files:
            with self.subTest(trace=f.name):
                meta = rt.validate_owtr_file(f)
                self.assertEqual(meta["header"]["original_sim"], 1)
                self.assertGreater(meta["tick_count"], 0)
                self.assertIsNotNone(meta["footer"])
                if f.stem in expected:
                    self.assertIsNotNone(meta["header"]["rng_at_load"])
                    self.assertIsNotNone(meta["header"]["rng_after_load"])
                    self.assertEqual(meta["rng_ticks"], meta["tick_count"])
                    self.assertEqual(meta["clock_ticks"], meta["tick_count"])
                    self.assertEqual(meta["rng_end_ticks"], 0)

    def test_cli_validate_only_tempdir(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "test.owtr"
            p.write_text(SAMPLE_OWTR, encoding="ascii")
            rc = rt.main(["--validate-only", "--traces-dir", d])
            self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()
