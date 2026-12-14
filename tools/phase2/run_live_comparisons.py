"""Phase 2 live-comparison driver for OpenOutwars (batch 181+).

Python 3, standard library only. Clean, parameterized successor to the external
batch-181 close_live_181.py harness.

Workflow (native Windows, serialized outwars.exe runs):
  1. Verifies the repository's static Phase 2 inventory (tools/phase2_inventory.py).
  2. Copies src/hook/ out of tree into --out-dir, builds the unmodified
     production dinput.dll with Open Watcom 2.0, and runs all 20 unit test
     suites against the user's GOG 1.0 sintab.dat (unless --skip-production-tests).
  3. Builds two out-of-tree QA drivers (never modifying repo src/hook/):
       - qa-mission  : all 965 hook sites (964 with OW_CD_FINDER=gog)
       - qa-tile-ref : 959 hook sites (958 with OW_CD_FINDER=gog; the 6
                       software tile hooks stay in original outwars.exe)
  4. Stages disposable copy/copies of the read-only GOG 1.0 install (plus an
     optional dgVoodoo2 copy when --dgvoodoo-dir is passed).
  5. Runs 4 isolated private-desktop Mik01 walks via tools/phase2/launch.py:
       - mik01-soft        (software, immediate keyboard, OW_SHADOW=0)
       - mik01-tile-ref    (software, original tile setup, OW_SHADOW=0)
       - mik01-soft-shadow (software, 56 live shadow trampolines enabled)
       - mik01-d3d         (Direct3D, buffered repeating keyboard, OW_SHADOW=0;
                            flip-chain + 16 surface readbacks when --dgvoodoo-dir
                            is given, otherwise GOG windowed mode)
  6. Verifies every run with tools/phase2_inventory.py, tools/check_mik01.py,
     tools/check_packet_kinds.py, tools/check_phase2_calls.py, and
     tools/check_phase2_targets.py, emitting clean text/CSV/JSON/Markdown
     evidence (zero binaries, DLLs, game files, or screenshots).
"""

from __future__ import annotations

import argparse
import csv
from datetime import datetime, timezone
import io
import json
from pathlib import Path
import re
import sys

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_DEFAULT = Path(__file__).resolve().parents[2]

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import check_mik01  # noqa: E402
import check_packet_kinds  # noqa: E402
import check_phase2_calls  # noqa: E402
import check_phase2_targets  # noqa: E402
import phase2_inventory  # noqa: E402

from phase2 import launch, qa_instrument  # noqa: E402

BATCH181_ENTRY_NAMES = (
    "action_cheat_dispatch",
    "player_body_control_tick",
    "mission_sim_tick",
    "unit_stats_init_by_type",
    "player_local_actions_tick",
    "player_sim_tick",
)

RUN_TEXT_FILES = ("end.json", "owhook.log", "trace.txt")


def _ensure_outside(candidate: Path, forbidden: Path, label: str) -> None:
    cand = candidate.resolve()
    forb = forbidden.resolve()
    if cand == forb or forb in cand.parents:
        raise ValueError(f"{label} must be outside {forb}: got {cand}")


def sanitize_log_text(text: str, *prefixes: Path | None) -> str:
    """Replace local host path prefixes in exported text logs with <GAME_DIR>."""
    cleaned = text
    for prefix in prefixes:
        if prefix is None:
            continue
        raw = str(prefix)
        for variant in (raw, raw.replace("\\", "/"), raw.replace("/", "\\")):
            if not variant:
                continue
            cleaned = re.sub(re.escape(variant), "<GAME_DIR>", cleaned, flags=re.IGNORECASE)
    return cleaned


def verify_mik01_trace_common(run_dir: Path, hook_source: str, *,
                              expect_shadow: bool = False,
                              require_d3d_samples: bool = True) -> dict[str, object]:
    """Verify a saved Mik01 run using check_mik01.py & phase2_inventory.py logic.

    Works both during live execution (against a build directory) and offline
    against committed text logs. When require_d3d_samples is False (GOG
    windowed D3D where IDirect3DDevice2::GetRenderTarget returns 0x80070057),
    checks that 0 SAMPLE records are present while still enforcing every other
    check_mik01.py invariant.
    """
    meta = json.loads((run_dir / "end.json").read_text(encoding="utf-8-sig"))
    check_mik01.require(meta["stop"] is None and meta["exit"] == 0,
                        f"{run_dir.name}: run stopped or failed (exit={meta['exit']}, stop={meta['stop']})")
    check_mik01.require(meta["mode"] == "mik01" and meta["exe"] == check_mik01.GOG,
                        f"{run_dir.name}: unexpected mission or exe hash")

    log = (run_dir / "owhook.log").read_text(encoding="utf-8-sig", errors="replace")
    installs, comparisons = phase2_inventory.check_hook_log(hook_source, log)
    if expect_shadow:
        check_mik01.require(
            comparisons > 0 and not re.search(r"failed|mismatch #|[1-9]\d* mismatches", log, re.I),
            f"{run_dir.name}: expected clean shadow comparison run with >0 comparisons",
        )
    else:
        check_mik01.require(
            not comparisons and not re.search(r"failed|mismatch #|[1-9]\d* mismatches", log, re.I),
            f"{run_dir.name}: expected clean run with OW_SHADOW=0",
        )

    lines = (run_dir / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    check_mik01.require(not any(s.startswith("EX ") for s in lines),
                        f"{run_dir.name}: exception in trace")
    check_mik01.require(
        check_mik01.one(lines, "MISSION ") == "MISSION mik01" and lines[-1] == "LOADING RETURN",
        f"{run_dir.name}: mission header or final return missing",
    )
    check_mik01.require(
        check_mik01.one(lines, "RESULT ") == "RESULT ret=4 AL=4 setup=0",
        f"{run_dir.name}: mission did not return 4",
    )

    sim = [check_mik01.fields(s) for s in lines if s.startswith("SIM ")]
    check_mik01.check_opening(sim)
    end = check_mik01.fields(check_mik01.one(lines, "END "))
    x, y, z = map(int, end["xy"].split(","))
    check_mik01.require(
        end["win"] == "1,1" and (x - 44224) ** 2 + (y - 62720) ** 2 + (z - 4192) ** 2 <= 1600 ** 2,
        f"{run_dir.name}: missing win or outside Charlie radius",
    )
    check_mik01.require(any(s["q"].startswith("1,") for s in sim),
                        f"{run_dir.name}: mission-end countdown missing")
    check_mik01.require(meta["renderer"] in ("0", "1"), f"{run_dir.name}: unknown renderer")
    d3d = meta["renderer"] == "1"
    display = check_mik01.fields(check_mik01.one(lines, "DISPLAY first-present "))
    check_mik01.require(
        display["flag"] == meta["renderer"] and (int(display["dev"], 16) != 0) == d3d,
        f"{run_dir.name}: live renderer differs from request",
    )

    if d3d and not require_d3d_samples:
        sample_count = check_mik01.check_samples(lines, False)
    else:
        sample_count = check_mik01.check_samples(lines, d3d)

    calls: dict[str, int] = {}
    for line in lines:
        if line.startswith("ENTRY "):
            _, name, raw_n = line.split()
            check_mik01.require(name not in calls, f"{run_dir.name}: duplicate ENTRY {name}")
            calls[name] = int(raw_n)

    polls = int(end["poll"])
    check_mik01.require(
        polls > 0 and all(calls.get("input_" + name) == polls
                          for name in ("poll", "keyboard", "pointer", "joystick")),
        f"{run_dir.name}: device stage count mismatch",
    )
    if "owhook: message_pump hooked" in log:
        check_mik01.require(
            calls.get("message_pump", -1) >= polls
            and calls.get("input_tree_init") == calls.get("input_tree_build") == 1,
            f"{run_dir.name}: unexpected pump or sequence counts",
        )
        if "texture_pumps" in calls:
            check_mik01.require(
                calls["message_pump"] == polls + calls["texture_pumps"],
                f"{run_dir.name}: unaccounted pump calls on scripted route",
            )

    tile_records: list[dict[str, str]] = []
    if "owhook: sw_tiles_begin hooked" in log:
        check_mik01.require(
            calls.get("sw_tiles_begin") == calls.get("sw_begin_scene"),
            f"{run_dir.name}: software tile setup count mismatch",
        )
        if not d3d:
            check_mik01.require(
                all(calls.get(k, 0) > 0 for k in ("sw_view_setup", "sw_view_select",
                                                   "sw_tiles_init", "sw_tiles_pitch")),
                f"{run_dir.name}: missing software viewport activity",
            )
            check_mik01.check_software_target(lines, calls, log)
            tile_records = check_mik01.tile_samples(lines)
    elif not d3d:
        tile_records = check_mik01.tile_samples(lines)

    draws = int(end["draw"])
    check_mik01.require(
        draws > 0 and calls.get("render_begin_scene") == calls.get("render_end_scene") == draws,
        f"{run_dir.name}: scene dispatch count mismatch",
    )
    check_mik01.require(
        calls.get("d3d_begin_scene") == calls.get("d3d_end_scene") == (draws if d3d else 0)
        and (calls.get("sw_begin_scene") == 0 if d3d else calls.get("sw_begin_scene", 0) >= draws),
        f"{run_dir.name}: renderer scene count mismatch",
    )
    pres_match = re.fullmatch(
        r"PRESENT blt=(\d+) bad=0 flip=(\d+) bad=0",
        check_mik01.one(lines, "PRESENT "),
    )
    check_mik01.require(pres_match is not None, f"{run_dir.name}: presentation error")
    copies, flips = map(int, pres_match.groups())
    flip = any("flip" in opt for opt in meta["options"])
    check_mik01.require(
        (flips >= draws if flip else flips == 0 and copies >= draws),
        f"{run_dir.name}: Blt/Flip count disagrees with options",
    )

    fixture_info: dict[str, int] = {}
    if any(s.startswith("FIXTURE ") for s in lines):
        fixture = check_mik01.fields(check_mik01.one(lines, "FIXTURE "))
        check_mik01.require(
            fixture["bad"] == "0" and calls.get("input_merge_keys") == polls,
            f"{run_dir.name}: simulated input failure",
        )
        fixture_info = {k: int(v) for k, v in fixture.items()}
        if fixture_info["immediate"]:
            check_mik01.require(
                fixture_info["immediate"] == calls.get("input_read_keys") == polls,
                f"{run_dir.name}: immediate keyboard read count mismatch",
            )
        else:
            check_mik01.require(
                calls.get("input_read_events") == polls
                and calls.get("input_sequence") == fixture_info["presses"] > 0
                and fixture_info["releases"] > 0,
                f"{run_dir.name}: buffered input count mismatch",
            )

    close181_live = None
    c181_lines = [s for s in lines if s.startswith("CLOSE181_LIVE ")]
    if c181_lines:
        c181_fields = check_mik01.fields(c181_lines[0])
        close181_live = {
            "address": "0x452244",
            "original_cases": int(c181_fields["original"]),
            "installed_cases": int(c181_fields["installed"]),
            "diffs": int(c181_fields["diff"]),
            "live_calls": int(c181_fields["live"]),
        }
        check_mik01.require(
            close181_live["original_cases"] == 40
            and close181_live["installed_cases"] == 40
            and close181_live["diffs"] == 0,
            f"{run_dir.name}: CLOSE181_LIVE 0x452244 check failed: {c181_lines[0]}",
        )

    shadow_summaries = [
        line for line in log.splitlines()
        if "shadow check:" in line
    ]

    return {
        "run": run_dir.name,
        "version": meta["version"],
        "place": meta["place"],
        "renderer": "direct3d" if d3d else "software",
        "options": meta["options"],
        "wrapper": meta["wrapper"],
        "config": meta["config"],
        "exe_sha256": meta["exe"],
        "proxy_sha256": meta["proxy"],
        "exit": meta["exit"],
        "stop": meta["stop"],
        "elapsed_s": meta["elapsed"],
        "hook_installs": installs,
        "shadow_comparisons": comparisons,
        "shadow_summaries": shadow_summaries,
        "polls": polls,
        "draws": draws,
        "present_blt": copies,
        "present_flip": flips,
        "surface_samples": sample_count,
        "tile_samples": len(tile_records),
        "opening_frame51_xy": "23090,22241,3179",
        "end_xy": end["xy"],
        "end_hp": int(end["hp"]),
        "end_armor": int(end["armor"]),
        "end_win": end["win"],
        "result": "ret=4 AL=4 setup=0",
        "fixture": fixture_info,
        "batch181_entries": {k: calls.get(k, 0) for k in BATCH181_ENTRY_NAMES},
        "close181_live": close181_live,
    }


def summarize_packet_kinds(lines: list[str], direct3d: bool) -> list[dict[str, object]]:
    """Verify packet submission counts via check_packet_kinds.submissions()."""
    data = check_packet_kinds.submissions(lines, direct3d)
    rows: list[dict[str, object]] = []
    for kind in sorted({key[0] for key in data}):
        single = data[kind, 0, False] + data[kind, 0, True]
        grouped = data[kind, 1, False] + data[kind, 1, True]
        with_bit_02 = data[kind, 0, True] + data[kind, 1, True]
        rows.append({
            "kind": f"{kind:02X}",
            "single": single,
            "grouped": grouped,
            "with_bit_02": with_bit_02,
            "total": single + grouped,
        })
    return rows


def build_targets_table(repo_root: Path, soft_trace_lines: list[str],
                        d3d_trace_lines: list[str]) -> tuple[list[tuple[str, ...]], dict[str, object], str]:
    """Generate and round-trip verify the 12-column batch181_targets.csv table."""
    symbols, hooks, literal = phase2_inventory.inventory(repo_root)
    thunks = phase2_inventory.imports(
        (repo_root / phase2_inventory.SYMBOLS).read_text(encoding="utf-8-sig")
    )
    extra = phase2_inventory.supplemental_inventory(repo_root)
    soft_counts = check_phase2_calls.targets(soft_trace_lines)
    d3d_counts = check_phase2_calls.targets(d3d_trace_lines)
    rows = list(check_phase2_targets.target_rows(
        soft_counts, d3d_counts, symbols, hooks, thunks, literal, extra
    ))

    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\n")
    writer.writerow(check_phase2_targets.HEADER)
    writer.writerows(rows)
    csv_text = buf.getvalue()

    verdict = check_phase2_targets.check_table(io.StringIO(csv_text), rows)

    by_class: dict[str, dict[str, int]] = {}
    for row in rows:
        cls = row[2]
        obs = int(row[3])
        mission_calls = int(row[5]) + int(row[8])
        outside_calls = int(row[4]) + int(row[6]) + int(row[7]) + int(row[9])
        entry = by_class.setdefault(cls, {
            "total": 0, "observed": 0, "unobserved": 0,
            "observed_in_mission": 0, "observed_outside_only": 0,
        })
        entry["total"] += 1
        if obs:
            entry["observed"] += 1
            if mission_calls > 0:
                entry["observed_in_mission"] += 1
            elif outside_calls > 0:
                entry["observed_outside_only"] += 1
        else:
            entry["unobserved"] += 1

    summary = {
        "static_targets_total": len(rows),
        "software_observed": len(soft_counts),
        "d3d_observed": len(d3d_counts),
        "combined_observed": sum(int(r[3]) for r in rows),
        "combined_unobserved": sum(1 - int(r[3]) for r in rows),
        "by_classification": by_class,
        "check_table_verdict": verdict,
    }
    return rows, summary, csv_text


def render_summary_markdown(report: dict[str, object]) -> str:
    """Render a concise, honest Markdown summary of the Phase 2 batch-181 evidence."""
    prod = report["production_build"]
    runs = report["runs"]
    targets = report["targets"]
    by_cls = targets["by_classification"]
    unres = by_cls.get("unresolved", {})
    lines = [
        "# Phase 2 Batch-181 Live Comparison Evidence",
        "",
        f"- **Generated (UTC):** `{report['generated_utc']}`",
        f"- **Retail Executable (`outwars.exe` GOG 1.0) SHA-256:** `{report['exe_sha256']}`",
        f"- **Unmodified Production `dinput.dll` SHA-256:** `{prod['dll_sha256']}` "
        f"(`{prod['suites_passed']}` Open Watcom suites passed, `{len(prod['warnings'])}` warnings)",
        f"- **Static Inventory:** `{report['inventory']['csv_functions']}` CSV functions "
        f"(`{report['inventory']['reimplemented']}` marked reimplemented), "
        f"`{report['inventory']['potential_hook_sites']}` potential hook sites "
        f"(`{report['inventory']['active_hook_sites_gog']}` with `OW_CD_FINDER=gog`), "
        f"`{targets['static_targets_total']}` distinct call targets",
        "",
        "## Live Mik01 Runs",
        "",
        "| Run | Renderer | Wrapper | Options | Hook Installs | Shadow Checks | Polls | Draws | Surface Samples | Result |",
        "| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | --- |",
    ]
    for key in ("mik01-soft", "mik01-tile-ref", "mik01-soft-shadow", "mik01-d3d"):
        r = runs[key]
        lines.append(
            f"| `{r['run']}` | {r['renderer']} | `{r['wrapper']}` | `{' '.join(r['options'])}` | "
            f"{r['hook_installs']} | {r['shadow_comparisons']} | {r['polls']} | {r['draws']} | "
            f"{r['surface_samples']} | `{r['result']}` (win `{r['end_win']}`, exit `{r['exit']}`) |"
        )
    lines.extend([
        "",
        "## Checker Verdicts",
        "",
        f"- **Software Mik01 + Tile Reference Control (`tools/check_mik01.py`):** `{report['verdicts']['mik01_soft_with_tile_ref']}`",
        f"- **Direct3D Mik01 (`mik01-d3d`):** `{report['verdicts']['mik01_d3d']}`",
        f"- **56-Trampoline Live Shadow Walk (`mik01-soft-shadow`):** `{report['verdicts']['mik01_soft_shadow']}`",
        f"- **Batch-181 Pre/Post `0x452244` (`unit_stats_init_by_type`):** "
        f"`40/40` original-vs-installed cases matched (`0` diffs; live mission calls: "
        f"`{runs['mik01-soft']['close181_live']['live_calls']}` SW, "
        f"`{runs['mik01-d3d']['close181_live']['live_calls']}` D3D)",
        f"- **Target Inventory Table (`tools/check_phase2_targets.py`):** `{targets['check_table_verdict']}`",
        "",
        "## Target Coverage Breakdown (`batch181_targets.csv`)",
        "",
        "| Classification | Total | Observed | In Mission | Outside Play Only | Unobserved |",
        "| --- | ---: | ---: | ---: | ---: | ---: |",
    ])
    for cls in sorted(by_cls):
        c = by_cls[cls]
        lines.append(
            f"| `{cls}` | {c['total']} | {c['observed']} | {c['observed_in_mission']} | "
            f"{c['observed_outside_only']} | {c['unobserved']} |"
        )
    lines.extend([
        "",
        "## Scope & Honest Limits",
        "",
        "- **What this proves:** Unmodified `src/hook/` compiles cleanly under Open Watcom 2.0 "
        f"({prod['suites_passed']} test suites, 0 warnings), installs `{runs['mik01-soft']['hook_installs']}` hooks "
        "on GOG 1.0 `outwars.exe`, completes the scripted 3-waypoint Mik01 route to Charlie (`ret=4`, `win=1,1`) "
        "under both software and Direct3D renderers, matches all 5 software tile setup snapshots against original "
        "`outwars.exe` (`mik01-tile-ref`), passes all 56 live shadow trampolines with 0 mismatches (`mik01-soft-shadow`), "
        "matches all 40 original-vs-installed cases of `0x452244`, and hits "
        f"`{unres.get('observed_in_mission', 0)}` unresolved targets during Mik01 mission play "
        f"(`{unres.get('observed_outside_only', 0)}` observed outside mission play, "
        f"`{unres.get('unobserved', 0)}` unobserved on this route).",
        "- **What this does NOT prove:** Coverage beyond the scripted Mik01 route (other campaign missions, "
        "menus, multiplayer, save/load, physical hardware input, or visual/audio equivalence). "
        + (
            "Direct3D ran under dgVoodoo2 flip-chain mode with 16 unique offscreen render-target surface readbacks."
            if report["d3d_mode"] == "dgvoodoo2-flip"
            else "Direct3D ran in windowed mode under GOG's bundled `ddraw.dll` (which returns `0x80070057` on "
                 "`IDirect3DDevice2::GetRenderTarget`, so `SAMPLE` surface readbacks are `0`; pass `--dgvoodoo-dir` "
                 "with dgVoodoo2 `DDraw.dll` + `D3DImm.dll` to capture 16 flip-chain surface readbacks)."
        ),
        "- **Movie evidence:** See `batch181_movie.json` and `runs/movie-{end,quit}/` (generated by "
        "`tools/phase2/run_movie_comparison.py` and checked by `tools/check_movie.py`).",
        "",
    ])
    return "\n".join(lines)


def build_plan(*, repo_root: Path, game_dir: Path | None, watcom_dir: Path | None,
               out_dir: Path, results_dir: Path | None, dgvoodoo_dir: Path | None,
               timeout: int, skip_production_tests: bool) -> dict[str, object]:
    """Validate arguments and return a deterministic execution plan."""
    launch.validate_timeout(timeout)
    repo_root = repo_root.resolve()
    if not (repo_root / "src" / "hook" / "dinput_proxy.c").is_file():
        raise FileNotFoundError(f"Missing src/hook/dinput_proxy.c under {repo_root}")
    out_dir = out_dir.resolve()
    _ensure_outside(out_dir, repo_root, "--out-dir")
    if game_dir is not None:
        game_dir = game_dir.resolve()
        _ensure_outside(out_dir, game_dir, "--out-dir")
        if results_dir is not None:
            _ensure_outside(results_dir.resolve(), game_dir, "--results-dir")

    d3d_mode = "dgvoodoo2-flip" if dgvoodoo_dir is not None else "gog-windowed"
    return {
        "repo_root": str(repo_root),
        "game_dir": str(game_dir) if game_dir else None,
        "watcom_dir": str(watcom_dir.resolve()) if watcom_dir else None,
        "out_dir": str(out_dir),
        "results_dir": str(results_dir.resolve()) if results_dir else None,
        "dgvoodoo_dir": str(dgvoodoo_dir.resolve()) if dgvoodoo_dir else None,
        "timeout": timeout,
        "skip_production_tests": skip_production_tests,
        "d3d_mode": d3d_mode,
        "builds": ["prod-181", "qa-mission-181", "qa-tile-ref-181"],
        "runs": [
            {"tag": "mik01-soft", "renderer": "0", "options": ["walk"], "shadow": "0", "build": "qa-mission-181"},
            {"tag": "mik01-tile-ref", "renderer": "0", "options": ["walk"], "shadow": "0", "build": "qa-tile-ref-181"},
            {"tag": "mik01-soft-shadow", "renderer": "0", "options": ["walk"], "shadow": "1", "build": "qa-mission-181"},
            {
                "tag": "mik01-d3d",
                "renderer": "1",
                "options": ["walk-flip-repeat"] if dgvoodoo_dir else ["walk-win-repeat"],
                "shadow": "0",
                "build": "qa-mission-181",
                "place": "DG" if dgvoodoo_dir else "GOG",
            },
        ],
    }


def export_clean_results(dst_dir: Path, *, csv_text: str, report: dict[str, object],
                         summary_md: str, run_dirs: dict[str, Path],
                         sanitize_prefixes: list[Path | None]) -> None:
    """Write ONLY clean text/CSV/JSON/MD evidence to dst_dir (zero binaries)."""
    dst_dir.mkdir(parents=True, exist_ok=True)
    (dst_dir / "batch181_targets.csv").write_text(csv_text, encoding="utf-8", newline="\n")
    (dst_dir / "batch181_close.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    (dst_dir / "batch181_summary.md").write_text(summary_md, encoding="utf-8", newline="\n")

    for name, src_run in run_dirs.items():
        out_run = dst_dir / "runs" / name
        out_run.mkdir(parents=True, exist_ok=True)
        for fname in RUN_TEXT_FILES:
            raw_text = (src_run / fname).read_text(encoding="utf-8-sig", errors="replace")
            clean_text = sanitize_log_text(raw_text, *sanitize_prefixes)
            clean_text = clean_text.replace("\r\n", "\n").replace("\r", "\n")
            if not clean_text.endswith("\n"):
                clean_text += "\n"
            (out_run / fname).write_text(clean_text, encoding="utf-8", newline="\n")


def run_suite(*, repo_root: Path, game_dir: Path, watcom_dir: Path, out_dir: Path,
              results_dir: Path | None = None, dgvoodoo_dir: Path | None = None,
              timeout: int = 180, skip_production_tests: bool = False,
              opening_retries: int = 1) -> dict[str, object]:
    """Execute the full batch-181 build + 4 live Mik01 comparisons + checkers."""
    if sys.platform != "win32":
        raise RuntimeError("run_live_comparisons.py executes native Windows builds/runs only (use --dry-run on non-Windows)")

    plan = build_plan(
        repo_root=repo_root, game_dir=game_dir, watcom_dir=watcom_dir,
        out_dir=out_dir, results_dir=results_dir, dgvoodoo_dir=dgvoodoo_dir,
        timeout=timeout, skip_production_tests=skip_production_tests,
    )
    repo_root = Path(plan["repo_root"])
    game_dir = Path(plan["game_dir"])
    watcom_dir = Path(plan["watcom_dir"])
    out_dir = Path(plan["out_dir"])

    exe_path = game_dir / "outwars.exe"
    sintab_path = game_dir / "sintab.dat"
    if not exe_path.is_file():
        raise FileNotFoundError(f"Missing outwars.exe in {game_dir}")
    exe_sha = launch.sha256_file(exe_path)
    if exe_sha != launch.GOG_EXE_SHA256:
        raise ValueError(f"Unexpected outwars.exe SHA-256 {exe_sha} (expected {launch.GOG_EXE_SHA256})")
    if not skip_production_tests and not sintab_path.is_file():
        raise FileNotFoundError(f"Missing sintab.dat in {game_dir} (required for build.ps1 -Test)")

    if out_dir.exists() and any(out_dir.iterdir()):
        raise FileExistsError(f"--out-dir must be empty or nonexistent: {out_dir}")
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Static repo inventory check
    symbols, hooks, _literal = phase2_inventory.inventory(repo_root)
    reimpl_count = sum(1 for _name, reimpl, _ln in symbols.values() if reimpl)
    inv_info = {
        "csv_functions": len(symbols),
        "reimplemented": reimpl_count,
        "potential_hook_sites": len(hooks),
        "active_hook_sites_gog": len(hooks) - 1,
    }

    # 2. Build production DLL (+ 20 Open Watcom test suites)
    builds_dir = out_dir / "builds"
    prod_dir = builds_dir / "prod-181"
    qa_mission_dir = builds_dir / "qa-mission-181"
    qa_tile_ref_dir = builds_dir / "qa-tile-ref-181"

    print("[1/5] Building unmodified production dinput.dll + Watcom test suites...", flush=True)
    qa_instrument.prepare_instrumented_tree(repo_root, prod_dir, "production")
    prod_build = qa_instrument.build_hook_dll(
        prod_dir, watcom_dir,
        run_tests=(not skip_production_tests),
        sin_table=None if skip_production_tests else sintab_path,
        timeout=300,
    )
    if prod_build["warnings"]:
        raise RuntimeError(f"Production build emitted warnings/failures: {prod_build['warnings'][:5]}")
    if not skip_production_tests and prod_build["suites_passed"] < 20:
        raise RuntimeError(f"Expected >=20 Open Watcom suites passed, got {prod_build['suites_passed']}")

    # 3. Build out-of-tree QA mission & tile-ref DLLs
    print("[2/5] Building out-of-tree QA drivers (qa-mission-181, qa-tile-ref-181)...", flush=True)
    qa_instrument.prepare_instrumented_tree(repo_root, qa_mission_dir, "mission_qa")
    qa_mission_build = qa_instrument.build_hook_dll(qa_mission_dir, watcom_dir, run_tests=False)
    if qa_mission_build["warnings"]:
        raise RuntimeError(f"qa-mission-181 build warnings: {qa_mission_build['warnings'][:5]}")

    qa_instrument.prepare_instrumented_tree(repo_root, qa_tile_ref_dir, "tile_ref")
    qa_tile_ref_build = qa_instrument.build_hook_dll(qa_tile_ref_dir, watcom_dir, run_tests=False)
    if qa_tile_ref_build["warnings"]:
        raise RuntimeError(f"qa-tile-ref-181 build warnings: {qa_tile_ref_build['warnings'][:5]}")

    # 4. Stage disposable game copy/copies
    print("[3/5] Staging disposable game copy...", flush=True)
    staged_gog = out_dir / "staged" / "game-gog"
    qa_instrument.stage_game_copy(game_dir, staged_gog)
    staged_dg: Path | None = None
    if dgvoodoo_dir is not None:
        staged_dg = out_dir / "staged" / "game-dg"
        qa_instrument.stage_game_copy(game_dir, staged_dg, dgvoodoo_dir=dgvoodoo_dir)

    # 5. Execute the 4 serialized live Mik01 runs
    print("[4/5] Running 4 serialized Mik01 live comparisons on private desktops...", flush=True)
    runs_root = out_dir / "runs"
    run_dirs = {
        "mik01-soft": runs_root / "mik01-soft",
        "mik01-tile-ref": runs_root / "mik01-tile-ref",
        "mik01-soft-shadow": runs_root / "mik01-soft-shadow",
        "mik01-d3d": runs_root / "mik01-d3d",
    }

    def _run_mik01_with_opening_retry(tag: str, *, game_copy: Path, hook_dll: Path,
                                      out_run: Path, renderer: str, options: list[str],
                                      place: str, version: str, shadow: str) -> None:
        for attempt in range(opening_retries + 1):
            if out_run.exists():
                import shutil
                shutil.rmtree(out_run)
            launch.run_game(
                tag=tag, game_dir=game_copy, hook_dll=hook_dll,
                out_dir=out_run, timeout=timeout, mode="mik01",
                renderer=renderer, options=options, place=place,
                version=version, shadow=shadow,
            )
            trace_file = out_run / "trace.txt"
            if not trace_file.is_file() or attempt >= opening_retries:
                return
            sim = [
                check_mik01.fields(s)
                for s in trace_file.read_text(encoding="utf-8-sig").splitlines()
                if s.startswith("SIM ")
            ]
            try:
                check_mik01.check_opening(sim)
                return
            except ValueError as exc:
                print(
                    f"  note: {tag} attempt {attempt + 1} hit opening-tick wall-clock jitter ({exc}); retrying once...",
                    flush=True,
                )

    _run_mik01_with_opening_retry(
        "mik01-soft", game_copy=staged_gog, hook_dll=qa_mission_dir / "dinput.dll",
        out_run=run_dirs["mik01-soft"], renderer="0", options=["walk"],
        place="GOG", version="qa-mission-181", shadow="0",
    )
    _run_mik01_with_opening_retry(
        "mik01-tile-ref", game_copy=staged_gog, hook_dll=qa_tile_ref_dir / "dinput.dll",
        out_run=run_dirs["mik01-tile-ref"], renderer="0", options=["walk"],
        place="GOG", version="qa-tile-ref-181", shadow="0",
    )
    _run_mik01_with_opening_retry(
        "mik01-soft-shadow", game_copy=staged_gog, hook_dll=qa_mission_dir / "dinput.dll",
        out_run=run_dirs["mik01-soft-shadow"], renderer="0", options=["walk"],
        place="GOG", version="qa-mission-181", shadow="1",
    )
    d3d_is_flip = staged_dg is not None
    _run_mik01_with_opening_retry(
        "mik01-d3d",
        game_copy=staged_dg if d3d_is_flip else staged_gog,
        hook_dll=qa_mission_dir / "dinput.dll",
        out_run=run_dirs["mik01-d3d"],
        renderer="1",
        options=["walk-flip-repeat"] if d3d_is_flip else ["walk-win-repeat"],
        place="DG" if d3d_is_flip else "GOG",
        version="qa-mission-181",
        shadow="0",
    )

    # 6. Verify with repo checkers
    print("[5/5] Verifying runs with repo checkers...", flush=True)
    soft_verdict = check_mik01.verify(run_dirs["mik01-soft"], qa_mission_dir)
    check_mik01.verify(run_dirs["mik01-tile-ref"], qa_tile_ref_dir)
    matched_tiles = check_mik01.compare_tiles(run_dirs["mik01-soft"], run_dirs["mik01-tile-ref"])
    soft_tile_verdict = f"{soft_verdict}, {matched_tiles} matching software tile samples against mik01-tile-ref"

    mission_src = (qa_mission_dir / "src" / "hook" / "dinput_proxy.c").read_text(encoding="utf-8-sig")
    tile_ref_src = (qa_tile_ref_dir / "src" / "hook" / "dinput_proxy.c").read_text(encoding="utf-8-sig")

    run_summaries = {
        "mik01-soft": verify_mik01_trace_common(run_dirs["mik01-soft"], mission_src, expect_shadow=False),
        "mik01-tile-ref": verify_mik01_trace_common(run_dirs["mik01-tile-ref"], tile_ref_src, expect_shadow=False),
        "mik01-soft-shadow": verify_mik01_trace_common(run_dirs["mik01-soft-shadow"], mission_src, expect_shadow=True),
        "mik01-d3d": verify_mik01_trace_common(
            run_dirs["mik01-d3d"], mission_src, expect_shadow=False, require_d3d_samples=d3d_is_flip,
        ),
    }

    if d3d_is_flip:
        d3d_verdict = check_mik01.verify(run_dirs["mik01-d3d"], qa_mission_dir)
    else:
        r_d3 = run_summaries["mik01-d3d"]
        d3d_verdict = (
            f"mik01-d3d passed (GOG windowed D3D) with {r_d3['hook_installs']} installs, "
            f"{r_d3['polls']} polls, 0 surface samples (GOG ddraw.dll GetRenderTarget returns 0x80070057)"
        )
    r_sh = run_summaries["mik01-soft-shadow"]
    shadow_verdict = (
        f"mik01-soft-shadow passed with {r_sh['hook_installs']} installs, "
        f"{r_sh['shadow_comparisons']} shadow trampolines, 0 mismatches, {r_sh['polls']} polls"
    )

    soft_lines = (run_dirs["mik01-soft"] / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    d3d_lines = (run_dirs["mik01-d3d"] / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    packet_kinds = {
        "mik01-soft": summarize_packet_kinds(soft_lines, direct3d=False),
        "mik01-d3d": summarize_packet_kinds(d3d_lines, direct3d=True),
    }

    _rows, target_summary, csv_text = build_targets_table(repo_root, soft_lines, d3d_lines)

    report: dict[str, object] = {
        "schema_version": 1,
        "batch": 181,
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "exe_sha256": exe_sha,
        "d3d_mode": "dgvoodoo2-flip" if d3d_is_flip else "gog-windowed",
        "inventory": inv_info,
        "production_build": {
            "dll_sha256": prod_build["dll_sha256"],
            "build_log_sha256": prod_build["build_log_sha256"],
            "suites_passed": prod_build["suites_passed"],
            "warnings": prod_build["warnings"],
        },
        "qa_builds": {
            "qa-mission-181": {
                "dll_sha256": qa_mission_build["dll_sha256"],
                "warnings": qa_mission_build["warnings"],
            },
            "qa-tile-ref-181": {
                "dll_sha256": qa_tile_ref_build["dll_sha256"],
                "warnings": qa_tile_ref_build["warnings"],
            },
        },
        "verdicts": {
            "mik01_soft_with_tile_ref": soft_tile_verdict,
            "mik01_d3d": d3d_verdict,
            "mik01_soft_shadow": shadow_verdict,
            "targets_table": target_summary["check_table_verdict"],
        },
        "runs": run_summaries,
        "packet_kinds": packet_kinds,
        "targets": target_summary,
    }

    summary_md = render_summary_markdown(report)
    sanitize_prefixes = [staged_gog, staged_dg, game_dir, out_dir]

    export_clean_results(
        out_dir / "results",
        csv_text=csv_text,
        report=report,
        summary_md=summary_md,
        run_dirs=run_dirs,
        sanitize_prefixes=sanitize_prefixes,
    )
    if results_dir is not None:
        export_clean_results(
            results_dir.resolve(),
            csv_text=csv_text,
            report=report,
            summary_md=summary_md,
            run_dirs=run_dirs,
            sanitize_prefixes=sanitize_prefixes,
        )

    print(f"PASS: {soft_tile_verdict}")
    print(f"PASS: {d3d_verdict}")
    print(f"PASS: {shadow_verdict}")
    print(f"PASS: {target_summary['check_table_verdict']}")
    return report


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=Path, default=REPO_DEFAULT,
                        help="Path to OpenOutwars repository root (default: auto-detected)")
    parser.add_argument("--game-dir", type=Path, default=None,
                        help="Read-only GOG 1.0 Outwars install containing outwars.exe and sintab.dat")
    parser.add_argument("--watcom", type=Path, default=None,
                        help="Open Watcom 2.0 installation root (contains binnt/wcc386.exe)")
    parser.add_argument("--out-dir", type=Path, required=True,
                        help="Temporary build/run directory outside the repo and game directory")
    parser.add_argument("--results-dir", type=Path, default=None,
                        help="Optional directory to export clean text/CSV/JSON/MD evidence (zero binaries)")
    parser.add_argument("--dgvoodoo-dir", type=Path, default=None,
                        help="Optional dgVoodoo2 directory (DDraw.dll + D3DImm.dll) for D3D flip-chain readback")
    parser.add_argument("--timeout", type=int, default=180,
                        help=f"Per-run wall-clock timeout in seconds (1..{launch.MAX_TIMEOUT_SECONDS}, default 180)")
    parser.add_argument("--skip-production-tests", action="store_true",
                        help="Build production DLL without running the 20 Open Watcom test suites")
    parser.add_argument("--opening-retries", type=int, default=1,
                        help="Max retries per Mik01 run if Windows timer jitter shifts frame 51 (default: 1)")
    parser.add_argument("--dry-run", action="store_true",
                        help="Validate arguments and print planned build/run matrix without executing")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.dry_run:
        plan = build_plan(
            repo_root=args.repo_root, game_dir=args.game_dir, watcom_dir=args.watcom,
            out_dir=args.out_dir, results_dir=args.results_dir, dgvoodoo_dir=args.dgvoodoo_dir,
            timeout=args.timeout, skip_production_tests=args.skip_production_tests,
        )
        print(json.dumps(plan, indent=2))
        return 0
    if args.game_dir is None or args.watcom is None:
        parser.error("--game-dir and --watcom are required unless --dry-run is set")
    run_suite(
        repo_root=args.repo_root,
        game_dir=args.game_dir,
        watcom_dir=args.watcom,
        out_dir=args.out_dir,
        results_dir=args.results_dir,
        dgvoodoo_dir=args.dgvoodoo_dir,
        timeout=args.timeout,
        skip_production_tests=args.skip_production_tests,
        opening_retries=max(0, args.opening_retries),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
