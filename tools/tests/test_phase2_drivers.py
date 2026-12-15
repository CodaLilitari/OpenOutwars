"""Unit tests for tools/phase2/ live-comparison drivers and offline evidence verifier."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = Path(__file__).resolve().parents[2]
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import check_mik01  # noqa: E402
import check_movie  # noqa: E402
import phase2_inventory  # noqa: E402

from phase2 import (  # noqa: E402
    launch,
    qa_instrument,
    run_live_comparisons,
    run_movie_comparison,
    verify_evidence,
)


def _make_hook_log(proxy_source: str, *, shadow: bool = False) -> str:
    """Build a synthetic clean owhook.log matching hook_records(proxy_source)."""
    records = phase2_inventory.hook_records(proxy_source)
    lines = ["owhook: GOG 1.0 exe recognised, installing hooks"]
    if not shadow:
        lines.append("owhook: OW_SHADOW=0, original comparisons disabled")
    lines.append("owhook: OW_CD_FINDER=gog, leaving GOG's stub in place")
    for addr, (_ln, name, shadowed) in records.items():
        if addr == 0x004CE89C:
            continue
        suffix = " (shadow-checking the original)" if (shadow and shadowed) else ""
        lines.append(f"owhook: {name} hooked{suffix}")
    if shadow:
        lines.append("owhook: angles_to_matrix shadow check: 100 calls, 0 mismatches")
    return "\n".join(lines) + "\n"


def _make_mik01_trace(*, direct3d: bool, flip: bool = False,
                      buffered: bool = False, include_tile_entries: bool = True,
                      tile_hash_override: str | None = None) -> str:
    """Build a synthetic Mik01 trace.txt passing check_mik01, packet kinds, and targets."""
    polls = 100
    draws = 100
    tile_h = tile_hash_override or "12345678"
    opts = "walk-flip-repeat" if flip else ("walk-win-repeat" if buffered else "walk")
    lines = [
        f"QA mode=mik01 renderer={int(direct3d)} opts={opts}",
        "MISSION mik01",
        f"DISPLAY first-present at=50 req={int(direct3d)} flag={int(direct3d)} "
        f"dev={'01000000' if direct3d else '0'} view={'02000000' if direct3d else '0'} "
        "surf=03000000 640x480x16 modes=1",
        "SIM ms=10 f=1 ticks=1 poll=1 draw=0 xy=23090,22241,3179 rot=0,0,0 hp=50 armor=50 live=1 gate=0,0,0,0 q=0,0 win=0,0 key=0",
        "SIM ms=510 f=51 ticks=51 poll=51 draw=50 xy=23090,22241,3179 rot=0,0,0 hp=50 armor=50 live=1 gate=0,0,0,0 q=0,0 win=0,0 key=1",
        "SIM ms=950 f=95 ticks=95 poll=95 draw=94 xy=44224,62720,4192 rot=0,0,0 hp=50 armor=50 live=1 gate=0,0,0,0 q=1,120 win=1,1 key=0",
    ]
    if not direct3d:
        for n in (1, 3, 12, 50, 100):
            lines.append(
                f"TILES n={n} x=640 y=480 nx=81 ny=61 start=170 "
                f"eax=013f0000 masks={tile_h} bounds=23456789 flags=3456789a pitch=456789ab"
            )
    if direct3d and flip:
        for idx, frame in enumerate(check_mik01.FRAMES):
            center = f"{idx + 1:08x}"
            lines.append(
                f"SAMPLE f={frame} hr=0 stats=0 tri=10 vert=30 target=0 same=1 "
                f"create=0 blt=0 copy=0,aaaaaaaa,{center},1000 direct=0,aaaaaaaa,{center},1000"
            )
    lines.extend([
        f"END ms=1000 f={polls} ticks={polls} poll={polls} draw={draws} "
        "xy=44224,62720,4192 rot=0,0,0 hp=50 armor=50 live=1 gate=0,0,0,0 q=1,0 win=1,1 key=0",
        "RESULT ret=4 AL=4 setup=0",
        f"BACKBUFFER locks={0 if direct3d else 120} unlocks={0 if direct3d else 120} bad=0",
        f"PRESENT blt={0 if flip else draws} bad=0 flip={draws if flip else 0} bad=0",
        f"FIXTURE bad=0 immediate={0 if buffered else polls} presses={25 if buffered else 0} releases={10 if buffered else 0}",
        f"ENTRY input_poll {polls}",
        f"ENTRY input_keyboard {polls}",
        f"ENTRY input_pointer {polls}",
        f"ENTRY input_joystick {polls}",
        f"ENTRY input_merge_keys {polls}",
        f"ENTRY input_read_keys {0 if buffered else polls}",
        f"ENTRY input_read_events {polls if buffered else 0}",
        f"ENTRY input_sequence {25 if buffered else 0}",
        "ENTRY input_tree_init 1",
        "ENTRY input_tree_build 1",
        f"ENTRY message_pump {polls + (2 if direct3d else 0)}",
        f"ENTRY texture_pumps {2 if direct3d else 0}",
        f"ENTRY sw_tiles_begin {0 if (direct3d or not include_tile_entries) else draws}",
        f"ENTRY sw_tiles_init {0 if (direct3d or not include_tile_entries) else 1}",
        f"ENTRY sw_view_setup {0 if (direct3d or not include_tile_entries) else 1}",
        f"ENTRY sw_view_select {0 if (direct3d or not include_tile_entries) else 1}",
        f"ENTRY sw_tiles_pitch {0 if (direct3d or not include_tile_entries) else 1}",
        "ENTRY sw_target_set 0",
        f"ENTRY backbuffer_lock {0 if direct3d else 120}",
        f"ENTRY backbuffer_unlock {0 if direct3d else 120}",
        f"ENTRY render_begin_scene {draws}",
        f"ENTRY render_end_scene {draws}",
        f"ENTRY d3d_begin_scene {draws if direct3d else 0}",
        f"ENTRY d3d_end_scene {draws if direct3d else 0}",
        f"ENTRY sw_begin_scene {0 if direct3d else draws}",
        "ENTRY packet_draw 20",
        "ENTRY action_cheat_dispatch 0",
        f"ENTRY player_body_control_tick {polls}",
        f"ENTRY mission_sim_tick {polls}",
        "ENTRY unit_stats_init_by_type 5",
        f"ENTRY player_local_actions_tick {polls}",
        f"ENTRY player_sim_tick {polls}",
        "PKTYPE 1 0 20 20",
        "PKTYPE 1 1 24 80",
        f"PKTOTAL sw={0 if direct3d else 100} d3={100 if direct3d else 0} bad=0",
        f"TARGET {'4F15B4' if direct3d else '4F9FC4'} 0 100 0",
        "TARGETS 1 0 100 0 outside=0,0,0",
        "CLOSE181_LIVE 452244 original=40 installed=40 diff=0 live=5",
        "LOADING RETURN",
    ])
    return "\n".join(lines) + "\n"


def _make_movie_trace(*, interrupted: bool) -> str:
    option = "clipcheck-quit" if interrupted else "clipcheck"
    lines = [
        f"QA mode=mik01 renderer=0 opts={option}",
        "CLIP begin MIK01B",
        check_movie.command("open avivideo", alias=0, device=0),
        check_movie.command("open path", alias=0),
        check_movie.command("where mov source"),
        check_movie.command("put mov window client at 0 0 96 128"),
        check_movie.command("window mov state show"),
        check_movie.command("status mov window handle"),
        check_movie.command("setaudio mov volume to 0"),
        check_movie.command("play mov window notify"),
        "CLIP entered wait",
    ]
    if interrupted:
        lines.extend([
            "CLIP waiting with active alias",
            "CLIP posting quit",
            "CLIP movie_close",
            check_movie.command("close mov", playing=1, device=0),
            check_movie.command("close avivideo", alias=0, device=0),
        ])
    else:
        lines.extend([
            "CLIP completion notification",
            check_movie.command("seek mov to end"),
            check_movie.command("close mov"),
            check_movie.command("close avivideo", alias=0, device=0),
            "CLIP done result=0 state=0 alias=0 device=0 elapsed=2100",
            "CLIP posting quit",
            "CLIP movie_close",
        ])
    lines.append(
        "CLIP transfer=1 state=0 alias=0 device=0 close=1 "
        f"finished={int(not interrupted)} plays=1 waits=1"
    )
    return "\n".join(lines) + "\n"


def _build_synthetic_evidence_tree(base_dir: Path, *, flip: bool = False) -> Path:
    """Create a complete synthetic evidence directory passing verify_evidence()."""
    proxy_src = (REPO_ROOT / phase2_inventory.PROXY).read_text(encoding="utf-8-sig")
    tile_ref_src = qa_instrument._strip_tile_hooks(proxy_src)
    proxy_sha = "a" * 64
    tile_sha = "b" * 64
    movie_sha = "c" * 64
    prod_sha = "d" * 64

    runs_dir = base_dir / "runs"

    def write_run(name: str, *, version: str, place: str, renderer: str,
                  options: list[str], proxy: str, log_text: str, trace_text: str,
                  shadow: str = "0") -> None:
        rdir = runs_dir / name
        rdir.mkdir(parents=True, exist_ok=True)
        meta = launch.build_metadata(
            version=version, place=place, pid=1234, desktop_name="OWQATEST",
            mode="mik01", renderer=renderer, options=options,
            exe_sha256=check_mik01.GOG, proxy_sha256=proxy,
            wrapper="dgvoodoo2:1111:2222" if (place == "DG") else "gog-ddraw:2feffa91",
            config="dgVoodoo.conf:3333" if (place == "DG") else "none",
            shadow=shadow, cd_finder="gog",
        )
        meta.update(exit=0, stop=None, elapsed=1.5)
        (rdir / "end.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
        (rdir / "owhook.log").write_text(log_text, encoding="utf-8")
        (rdir / "trace.txt").write_text(trace_text, encoding="utf-8")

    soft_trace = _make_mik01_trace(direct3d=False)
    d3d_trace = _make_mik01_trace(direct3d=True, flip=flip, buffered=True)

    write_run(
        "mik01-soft", version="qa-mission-181", place="GOG", renderer="0",
        options=["walk"], proxy=proxy_sha,
        log_text=_make_hook_log(proxy_src, shadow=False), trace_text=soft_trace,
    )
    write_run(
        "mik01-tile-ref", version="qa-tile-ref-181", place="GOG", renderer="0",
        options=["walk"], proxy=tile_sha,
        log_text=_make_hook_log(tile_ref_src, shadow=False),
        trace_text=_make_mik01_trace(direct3d=False, include_tile_entries=False),
    )
    write_run(
        "mik01-soft-shadow", version="qa-mission-181", place="GOG", renderer="0",
        options=["walk"], proxy=proxy_sha, shadow="1",
        log_text=_make_hook_log(proxy_src, shadow=True), trace_text=soft_trace,
    )
    write_run(
        "mik01-d3d", version="qa-mission-181", place="DG" if flip else "GOG", renderer="1",
        options=["walk-flip-repeat"] if flip else ["walk-win-repeat"], proxy=proxy_sha,
        log_text=_make_hook_log(proxy_src, shadow=False), trace_text=d3d_trace,
    )
    write_run(
        "movie-end", version="qa-movie-181", place="GOG", renderer="0",
        options=["clipcheck"], proxy=movie_sha,
        log_text=_make_hook_log(proxy_src, shadow=False),
        trace_text=_make_movie_trace(interrupted=False),
    )
    write_run(
        "movie-quit", version="qa-movie-181", place="GOG", renderer="0",
        options=["clipcheck-quit"], proxy=movie_sha,
        log_text=_make_hook_log(proxy_src, shadow=False),
        trace_text=_make_movie_trace(interrupted=True),
    )

    soft_info = run_live_comparisons.verify_mik01_trace_common(runs_dir / "mik01-soft", proxy_src)
    tile_info = run_live_comparisons.verify_mik01_trace_common(runs_dir / "mik01-tile-ref", tile_ref_src)
    shadow_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-soft-shadow", proxy_src, expect_shadow=True
    )
    d3d_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-d3d", proxy_src, require_d3d_samples=flip
    )

    _rows, target_summary, csv_text = run_live_comparisons.build_targets_table(
        REPO_ROOT, soft_trace.splitlines(), d3d_trace.splitlines()
    )
    close_report = {
        "schema_version": 1,
        "batch": 181,
        "generated_utc": "2026-12-14T00:00:00Z",
        "exe_sha256": check_mik01.GOG,
        "d3d_mode": "dgvoodoo2-flip" if flip else "gog-windowed",
        "inventory": {
            "csv_functions": 1034,
            "reimplemented": 993,
            "potential_hook_sites": 965,
            "active_hook_sites_gog": 964,
        },
        "production_build": {
            "dll_sha256": prod_sha,
            "build_log_sha256": "e" * 64,
            "suites_passed": 20,
            "warnings": [],
        },
        "qa_builds": {
            "qa-mission-181": {"dll_sha256": proxy_sha, "warnings": []},
            "qa-tile-ref-181": {"dll_sha256": tile_sha, "warnings": []},
        },
        "verdicts": {
            "mik01_soft_with_tile_ref": "ok",
            "mik01_d3d": "ok",
            "mik01_soft_shadow": "ok",
            "targets_table": target_summary["check_table_verdict"],
        },
        "runs": {
            "mik01-soft": soft_info,
            "mik01-tile-ref": tile_info,
            "mik01-soft-shadow": shadow_info,
            "mik01-d3d": d3d_info,
        },
        "packet_kinds": {
            "mik01-soft": run_live_comparisons.summarize_packet_kinds(soft_trace.splitlines(), False),
            "mik01-d3d": run_live_comparisons.summarize_packet_kinds(d3d_trace.splitlines(), True),
        },
        "targets": target_summary,
    }
    movie_report = {
        "schema_version": 1,
        "batch": 181,
        "generated_utc": "2026-12-14T00:00:00Z",
        "exe_sha256": check_mik01.GOG,
        "clip": "movies/MIK01B.AVI",
        "clip_sha256": check_movie.MIK01B,
        "qa_build": {"version": "qa-movie-181", "dll_sha256": movie_sha, "warnings": []},
        "check_movie_verdict": "ok",
        "runs": {
            "movie-end": {"option": "clipcheck", "exit": 0, "stop": None, "hook_installs": 964, "mci_commands": 11},
            "movie-quit": {"option": "clipcheck-quit", "exit": 0, "stop": None, "hook_installs": 964, "mci_commands": 10},
        },
    }

    (base_dir / "batch181_targets.csv").write_text(csv_text, encoding="utf-8")
    (base_dir / "batch181_close.json").write_text(json.dumps(close_report, indent=2) + "\n", encoding="utf-8")
    (base_dir / "batch181_movie.json").write_text(json.dumps(movie_report, indent=2) + "\n", encoding="utf-8")
    (base_dir / "batch181_summary.md").write_text(
        run_live_comparisons.render_summary_markdown(close_report), encoding="utf-8"
    )
    return base_dir


class TestLaunchHelpers(unittest.TestCase):
    def test_validation_accepts_clean_and_rejects_traversal(self) -> None:
        self.assertEqual(launch.validate_tag("mik01-soft_1"), "mik01-soft_1")
        self.assertEqual(launch.validate_place("DG"), "DG")
        self.assertEqual(launch.validate_version("qa-181.0"), "qa-181.0")
        self.assertEqual(launch.validate_timeout(120), 120)
        self.assertEqual(launch.validate_renderer("0"), "0")
        for bad_tag in ("", "../bad", "a/b", "has space"):
            with self.assertRaises(ValueError):
                launch.validate_tag(bad_tag)
        for bad_ver in ("", "..", "a..b", "bad/ver"):
            with self.assertRaises(ValueError):
                launch.validate_version(bad_ver)
        for bad_t in (0, -5, launch.MAX_TIMEOUT_SECONDS + 1):
            with self.assertRaises(ValueError):
                launch.validate_timeout(bad_t)
        with self.assertRaises(ValueError):
            launch.validate_renderer("2")

    def test_build_child_env_strips_phase3_and_sets_qa_vars(self) -> None:
        base = {
            "PATH": "C:\\Windows",
            "OW_RENDERER": "gl3",
            "OW_AUDIO": "miniaudio",
            "OW_INPUT": "sdl3",
            "OW_NET": "udp",
            "OW_VFS": "1",
        }
        env = launch.build_child_env(
            base,
            game_dir=Path("/tmp/game"),
            out_dir=Path("/tmp/out"),
            mode="mik01",
            renderer="1",
            options=["walk-win-repeat"],
            shadow="0",
        )
        for p3_key in ("OW_RENDERER", "OW_AUDIO", "OW_INPUT", "OW_NET", "OW_VFS"):
            self.assertNotIn(p3_key, env)
        self.assertEqual(env["OW_CD_FINDER"], "gog")
        self.assertEqual(env["OW_SHADOW"], "0")
        self.assertEqual(env["OW_QA_MODE"], "mik01")
        self.assertEqual(env["OW_QA_D3D"], "1")
        self.assertEqual(env["OW_QA_PARAMS"], "walk-win-repeat")
        self.assertTrue(env["OUTWARS_PATH"].endswith("\\"))
        self.assertTrue(env["OW_QA_DIR"].endswith("\\"))

        env_shadow = launch.build_child_env(
            {"OW_SHADOW": "0"},
            game_dir=Path("/tmp/game"),
            out_dir=Path("/tmp/out"),
            mode="mik01",
            renderer="0",
            options=["walk"],
            shadow="1",
        )
        self.assertNotIn("OW_SHADOW", env_shadow)

    def test_detect_wrapper_and_config(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            gdir = Path(td)
            self.assertEqual(launch.detect_wrapper_and_config(gdir), ("system-ddraw", "none"))
            (gdir / "ddraw.dll").write_bytes(b"gog-ddraw")
            w1, c1 = launch.detect_wrapper_and_config(gdir)
            self.assertTrue(w1.startswith("gog-ddraw:"))
            self.assertEqual(c1, "none")
            (gdir / "D3DImm.dll").write_bytes(b"dgvoodoo-d3d")
            (gdir / "dgVoodoo.conf").write_text("[General]\n", encoding="utf-8")
            w2, c2 = launch.detect_wrapper_and_config(gdir)
            self.assertTrue(w2.startswith("dgvoodoo2:"))
            self.assertTrue(c2.startswith("dgVoodoo.conf:"))

    def test_parser_accepts_standard_flags(self) -> None:
        args = launch.build_parser().parse_args([
            "--tag", "mik01-soft",
            "--game-dir", "/tmp/game",
            "--hook-dll", "/tmp/dinput.dll",
            "--out-dir", "/tmp/run1",
            "--timeout", "90",
            "--renderer", "0",
            "walk",
        ])
        self.assertEqual(args.tag, "mik01-soft")
        self.assertEqual(args.timeout, 90)
        self.assertEqual(args.options, ["walk"])


class TestQaInstrument(unittest.TestCase):
    def test_all_four_profiles_prepare_cleanly_without_touching_repo(self) -> None:
        proxy_before = hashlib.sha256((REPO_ROOT / phase2_inventory.PROXY).read_bytes()).hexdigest()
        with tempfile.TemporaryDirectory() as td:
            base = Path(td)
            expected_hooks = {
                "production": 965,
                "mission_qa": 965,
                "tile_ref": 959,
                "movie_qa": 965,
            }
            for profile, want_hooks in expected_hooks.items():
                bdir = base / profile
                info = qa_instrument.prepare_instrumented_tree(REPO_ROOT, bdir, profile)
                self.assertEqual(info["profile"], profile)
                self.assertTrue((bdir / "sources.json").is_file())
                self.assertTrue((bdir / "built-sources.json").is_file())
                proxy_text = (bdir / "src" / "hook" / "dinput_proxy.c").read_text(encoding="utf-8")
                hooks = phase2_inventory.hook_records(proxy_text)
                self.assertEqual(len(hooks), want_hooks, f"Hook count mismatch for {profile}")
                if profile in ("mission_qa", "tile_ref"):
                    self.assertTrue((bdir / "src" / "hook" / "qapixels.c").is_file())
                    ps1 = (bdir / "src" / "hook" / "build.ps1").read_text(encoding="utf-8")
                    self.assertIn('"qapixels"', ps1)
                if profile == "tile_ref":
                    names = {rec[1] for rec in hooks.values()}
                    for stripped in qa_instrument.TILE_HOOK_NAMES:
                        self.assertNotIn(stripped, names)
        proxy_after = hashlib.sha256((REPO_ROOT / phase2_inventory.PROXY).read_bytes()).hexdigest()
        self.assertEqual(proxy_before, proxy_after)

    def test_refuses_in_repo_build_dir(self) -> None:
        with self.assertRaises(ValueError):
            qa_instrument.prepare_instrumented_tree(REPO_ROOT, REPO_ROOT / "tmp_bad_build", "production")

    def test_stage_game_copy_gog_and_dgvoodoo(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            retail = root / "retail"
            (retail / "movies").mkdir(parents=True)
            (retail / "__redist").mkdir()
            (retail / "outwars.exe").write_bytes(b"exe")
            (retail / "ddraw.dll").write_bytes(b"gog")
            (retail / "dinput.dll").write_bytes(b"stale")
            (retail / "movies" / "MIK01B.AVI").write_bytes(b"avi")

            staged = root / "staged_gog"
            res = qa_instrument.stage_game_copy(retail, staged)
            self.assertEqual(res["wrapper"], "gog")
            self.assertTrue((staged / "outwars.exe").is_file())
            self.assertTrue((staged / "movies" / "MIK01B.AVI").is_file())
            self.assertFalse((staged / "__redist").exists())
            self.assertFalse((staged / "dinput.dll").exists())

            dg_src = root / "dgvoodoo"
            dg_src.mkdir()
            (dg_src / "DDraw.dll").write_bytes(b"dg-ddraw")
            (dg_src / "D3DImm.dll").write_bytes(b"dg-d3d")
            staged_dg = root / "staged_dg"
            res_dg = qa_instrument.stage_game_copy(retail, staged_dg, dgvoodoo_dir=dg_src)
            self.assertEqual(res_dg["wrapper"], "dgvoodoo2")
            self.assertEqual((staged_dg / "DDraw.dll").read_bytes(), b"dg-ddraw")
            self.assertEqual((staged_dg / "D3DImm.dll").read_bytes(), b"dg-d3d")
            self.assertTrue((staged_dg / "dgVoodoo.conf").is_file())
            # Retail directory untouched
            self.assertEqual((retail / "ddraw.dll").read_bytes(), b"gog")

            with self.assertRaises(ValueError):
                qa_instrument.stage_game_copy(retail, retail / "nested")


class TestDriverPlansAndSanitization(unittest.TestCase):
    def test_live_driver_dry_run_and_path_safety(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td) / "run_out"
            plan = run_live_comparisons.build_plan(
                repo_root=REPO_ROOT, game_dir=None, watcom_dir=None,
                out_dir=out_dir, results_dir=None, dgvoodoo_dir=None,
                timeout=120, skip_production_tests=False,
            )
            self.assertEqual(plan["d3d_mode"], "gog-windowed")
            self.assertEqual(len(plan["runs"]), 4)
            self.assertEqual(plan["runs"][3]["options"], ["walk-win-repeat"])

            plan_dg = run_live_comparisons.build_plan(
                repo_root=REPO_ROOT, game_dir=None, watcom_dir=None,
                out_dir=out_dir, results_dir=None, dgvoodoo_dir=Path(td) / "dg",
                timeout=120, skip_production_tests=True,
            )
            self.assertEqual(plan_dg["d3d_mode"], "dgvoodoo2-flip")
            self.assertEqual(plan_dg["runs"][3]["options"], ["walk-flip-repeat"])

            with self.assertRaises(ValueError):
                run_live_comparisons.build_plan(
                    repo_root=REPO_ROOT, game_dir=None, watcom_dir=None,
                    out_dir=REPO_ROOT / "inside_repo", results_dir=None,
                    dgvoodoo_dir=None, timeout=120, skip_production_tests=False,
                )

    def test_movie_driver_dry_run_and_helpers(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td) / "movie_out"
            plan = run_movie_comparison.build_plan(
                repo_root=REPO_ROOT, game_dir=None, watcom_dir=None,
                out_dir=out_dir, results_dir=None, timeout=90,
            )
            self.assertEqual(plan["expected_clip_sha256"], check_movie.MIK01B)
            self.assertEqual([r["tag"] for r in plan["runs"]], ["movie-end", "movie-quit"])
            self.assertEqual(
                run_movie_comparison._extract_elapsed_ms(
                    ["CLIP done result=0 state=0 alias=0 device=0 elapsed=1450"]
                ),
                1450,
            )

    def test_sanitize_log_text_redacts_host_paths(self) -> None:
        raw = 'owhook: ff_open("C:\\Users\\Tester\\game\\units.ff", slots 16) -> 1\n'
        cleaned = run_live_comparisons.sanitize_log_text(raw, Path("C:/Users/Tester/game"))
        self.assertEqual(cleaned, 'owhook: ff_open("<GAME_DIR>\\units.ff", slots 16) -> 1\n')


class TestVerifyEvidence(unittest.TestCase):
    def test_synthetic_evidence_passes_and_tampering_fails(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            ev = _build_synthetic_evidence_tree(Path(td) / "ev_gog", flip=False)
            summary = verify_evidence.verify_evidence(ev, REPO_ROOT)
            self.assertEqual(summary["mik01_soft_installs"], 964)
            self.assertEqual(summary["tile_samples_matched"], 5)
            self.assertEqual(summary["shadow_trampolines_checked"], 56)
            self.assertEqual(summary["mik01_d3d_samples"], 0)
            self.assertEqual(summary["movie_natural_commands"], 11)
            self.assertEqual(summary["movie_early_quit_commands"], 10)

            # dgVoodoo2 flip fixture also passes with 16 surface samples.
            ev_dg = _build_synthetic_evidence_tree(Path(td) / "ev_dg", flip=True)
            summary_dg = verify_evidence.verify_evidence(ev_dg, REPO_ROOT)
            self.assertEqual(summary_dg["mik01_d3d_samples"], 16)
            self.assertEqual(summary_dg["d3d_mode"], "dgvoodoo2-flip")

            # Tamper 1: forbidden binary file in evidence tree
            bad_dll = ev / "dinput.dll"
            bad_dll.write_bytes(b"MZ\x90\x00")
            with self.assertRaises(ValueError):
                verify_evidence.verify_evidence(ev, REPO_ROOT)
            bad_dll.unlink()

            # Tamper 2: leaked host user path
            summary_file = ev / "batch181_summary.md"
            orig_md = summary_file.read_text(encoding="utf-8")
            summary_file.write_text(orig_md + "\nC:\\Users\\Alice\\game\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                verify_evidence.verify_evidence(ev, REPO_ROOT)
            summary_file.write_text(orig_md, encoding="utf-8")

            # Tamper 3: tile hash mismatch against tile reference
            ref_trace = ev / "runs" / "mik01-tile-ref" / "trace.txt"
            orig_ref = ref_trace.read_text(encoding="utf-8")
            ref_trace.write_text(orig_ref.replace("masks=12345678", "masks=deadbeef", 1), encoding="utf-8")
            with self.assertRaises(ValueError):
                verify_evidence.verify_evidence(ev, REPO_ROOT)
            ref_trace.write_text(orig_ref, encoding="utf-8")

            # Tamper 4: CSV row mismatch
            csv_path = ev / "batch181_targets.csv"
            orig_csv = csv_path.read_text(encoding="utf-8")
            csv_path.write_text(orig_csv.replace(",100,", ",99,", 1), encoding="utf-8")
            with self.assertRaises(ValueError):
                verify_evidence.verify_evidence(ev, REPO_ROOT)
            # --regenerate-table restores clean CSV
            verify_evidence.regenerate_targets_table(ev, REPO_ROOT)
            verify_evidence.verify_evidence(ev, REPO_ROOT)

            # Tamper 5: broken MCI sequence in movie-quit
            quit_trace = ev / "runs" / "movie-quit" / "trace.txt"
            orig_quit = quit_trace.read_text(encoding="utf-8")
            quit_trace.write_text(orig_quit.replace("close avivideo", "close bogus"), encoding="utf-8")
            with self.assertRaises(ValueError):
                verify_evidence.verify_evidence(ev, REPO_ROOT)
            quit_trace.write_text(orig_quit, encoding="utf-8")

    def test_committed_phase2_evidence_if_present(self) -> None:
        ev_dir = REPO_ROOT / "docs" / "evidence" / "phase2"
        if not (ev_dir / "batch181_close.json").is_file():
            self.skipTest("Committed Phase 2 evidence not present yet")
        summary = verify_evidence.verify_evidence(ev_dir, REPO_ROOT)
        self.assertEqual(summary["tile_samples_matched"], 5)
        self.assertGreater(summary["shadow_trampolines_checked"], 0)
        self.assertEqual(summary["movie_natural_commands"], 11)
        self.assertEqual(summary["movie_early_quit_commands"], 10)


if __name__ == "__main__":
    unittest.main()
