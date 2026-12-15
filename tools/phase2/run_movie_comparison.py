"""Phase 2 movie playback & quit comparison driver for OpenOutwars (batch 181+).

Python 3, standard library only. Clean, parameterized successor to the external
movie_close181.py harness.

Workflow (native Windows, serialized outwars.exe runs):
  1. Verifies the user's movies/MIK01B.AVI SHA-256 matches tools/check_movie.py.
  2. Builds an out-of-tree ClipQA driver (qa-movie-181) from src/hook/ with
     Open Watcom 2.0 (all 965 hook sites, 964 with OW_CD_FINDER=gog, never
     modifying repository src/hook/).
  3. Stages a disposable copy of the read-only GOG 1.0 Outwars install.
  4. Runs two isolated private-desktop movie checks via tools/phase2/launch.py:
       - movie-end  (clipcheck      : plays MIK01B.AVI muted to natural end, then quits)
       - movie-quit (clipcheck-quit : posts WM_QUIT during active playback, closes cleanly)
  5. Verifies both runs verbatim with tools/check_movie.py and
     tools/phase2_inventory.py, exporting clean JSON + text logs (zero binaries
     or media files).
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import sys

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_DEFAULT = Path(__file__).resolve().parents[2]

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import check_movie  # noqa: E402
import phase2_inventory  # noqa: E402

from phase2 import launch, qa_instrument, run_live_comparisons  # noqa: E402


def _find_clip_path(game_dir: Path) -> Path:
    for rel in ("movies/MIK01B.AVI", "MOVIES/MIK01B.AVI", "movies/mik01b.avi"):
        cand = game_dir / rel
        if cand.is_file():
            return cand
    movies_dir = game_dir / "movies"
    if movies_dir.is_dir():
        for item in movies_dir.iterdir():
            if item.is_file() and item.name.lower() == "mik01b.avi":
                return item
    raise FileNotFoundError(f"Missing movies/MIK01B.AVI under {game_dir}")


def _extract_elapsed_ms(trace_lines: list[str]) -> int | None:
    for line in trace_lines:
        match = re.search(r"^CLIP done .* elapsed=(\d+)$", line)
        if match:
            return int(match.group(1))
    return None


def build_plan(*, repo_root: Path, game_dir: Path | None, watcom_dir: Path | None,
               out_dir: Path, results_dir: Path | None, timeout: int) -> dict[str, object]:
    """Validate arguments and return a deterministic execution plan."""
    launch.validate_timeout(timeout)
    repo_root = repo_root.resolve()
    if not (repo_root / "src" / "hook" / "dinput_proxy.c").is_file():
        raise FileNotFoundError(f"Missing src/hook/dinput_proxy.c under {repo_root}")
    out_dir = out_dir.resolve()
    run_live_comparisons._ensure_outside(out_dir, repo_root, "--out-dir")
    if game_dir is not None:
        game_dir = game_dir.resolve()
        run_live_comparisons._ensure_outside(out_dir, game_dir, "--out-dir")
        if results_dir is not None:
            run_live_comparisons._ensure_outside(results_dir.resolve(), game_dir, "--results-dir")
    return {
        "repo_root": str(repo_root),
        "game_dir": str(game_dir) if game_dir else None,
        "watcom_dir": str(watcom_dir.resolve()) if watcom_dir else None,
        "out_dir": str(out_dir),
        "results_dir": str(results_dir.resolve()) if results_dir else None,
        "timeout": timeout,
        "clip": "movies/MIK01B.AVI",
        "expected_clip_sha256": check_movie.MIK01B,
        "build": "qa-movie-181",
        "runs": [
            {"tag": "movie-end", "renderer": "0", "options": ["clipcheck"], "place": "GOG"},
            {"tag": "movie-quit", "renderer": "0", "options": ["clipcheck-quit"], "place": "GOG"},
        ],
    }


def export_clean_movie_results(dst_dir: Path, *, report: dict[str, object],
                               run_dirs: dict[str, Path],
                               sanitize_prefixes: list[Path | None]) -> None:
    """Export ONLY clean JSON + text logs (never AVI/DLL/binary data)."""
    dst_dir.mkdir(parents=True, exist_ok=True)
    (dst_dir / "batch181_movie.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    for name, src_run in run_dirs.items():
        out_run = dst_dir / "runs" / name
        out_run.mkdir(parents=True, exist_ok=True)
        for fname in run_live_comparisons.RUN_TEXT_FILES:
            raw_text = (src_run / fname).read_text(encoding="utf-8-sig", errors="replace")
            clean_text = run_live_comparisons.sanitize_log_text(raw_text, *sanitize_prefixes)
            clean_text = clean_text.replace("\r\n", "\n").replace("\r", "\n")
            if not clean_text.endswith("\n"):
                clean_text += "\n"
            (out_run / fname).write_text(clean_text, encoding="utf-8", newline="\n")


def run_suite(*, repo_root: Path, game_dir: Path, watcom_dir: Path, out_dir: Path,
              results_dir: Path | None = None, timeout: int = 120) -> dict[str, object]:
    """Build qa-movie-181, run natural-end & early-quit clip checks, verify via check_movie.py."""
    if sys.platform != "win32":
        raise RuntimeError("run_movie_comparison.py executes native Windows builds/runs only (use --dry-run on non-Windows)")

    plan = build_plan(
        repo_root=repo_root, game_dir=game_dir, watcom_dir=watcom_dir,
        out_dir=out_dir, results_dir=results_dir, timeout=timeout,
    )
    repo_root = Path(plan["repo_root"])
    game_dir = Path(plan["game_dir"])
    watcom_dir = Path(plan["watcom_dir"])
    out_dir = Path(plan["out_dir"])

    exe_path = game_dir / "outwars.exe"
    if not exe_path.is_file():
        raise FileNotFoundError(f"Missing outwars.exe in {game_dir}")
    exe_sha = launch.sha256_file(exe_path)
    if exe_sha != launch.GOG_EXE_SHA256:
        raise ValueError(f"Unexpected outwars.exe SHA-256 {exe_sha} (expected {launch.GOG_EXE_SHA256})")

    clip_path = _find_clip_path(game_dir)
    clip_sha = launch.sha256_file(clip_path)
    if clip_sha != check_movie.MIK01B:
        raise ValueError(f"Unexpected MIK01B.AVI SHA-256 {clip_sha} (expected {check_movie.MIK01B})")

    if out_dir.exists() and any(out_dir.iterdir()):
        raise FileExistsError(f"--out-dir must be empty or nonexistent: {out_dir}")
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Build out-of-tree movie QA driver
    qa_movie_dir = out_dir / "builds" / "qa-movie-181"
    print("[1/4] Building out-of-tree movie QA driver (qa-movie-181)...", flush=True)
    qa_instrument.prepare_instrumented_tree(repo_root, qa_movie_dir, "movie_qa")
    qa_movie_build = qa_instrument.build_hook_dll(qa_movie_dir, watcom_dir, run_tests=False)
    if qa_movie_build["warnings"]:
        raise RuntimeError(f"qa-movie-181 build warnings: {qa_movie_build['warnings'][:5]}")

    # 2. Stage disposable game copy
    print("[2/4] Staging disposable game copy...", flush=True)
    staged_gog = out_dir / "staged" / "game-gog"
    qa_instrument.stage_game_copy(game_dir, staged_gog)

    # 3. Run natural completion + early quit
    print("[3/4] Running MIK01B.AVI natural completion & early-quit runs...", flush=True)
    runs_root = out_dir / "runs"
    run_dirs = {
        "movie-end": runs_root / "movie-end",
        "movie-quit": runs_root / "movie-quit",
    }
    end_meta = launch.run_game(
        tag="movie-end", game_dir=staged_gog, hook_dll=qa_movie_dir / "dinput.dll",
        out_dir=run_dirs["movie-end"], timeout=timeout, mode="mik01",
        renderer="0", options=["clipcheck"], place="GOG", version="qa-movie-181", shadow="0",
    )
    quit_meta = launch.run_game(
        tag="movie-quit", game_dir=staged_gog, hook_dll=qa_movie_dir / "dinput.dll",
        out_dir=run_dirs["movie-quit"], timeout=timeout, mode="mik01",
        renderer="0", options=["clipcheck-quit"], place="GOG", version="qa-movie-181", shadow="0",
    )

    # 4. Verify verbatim with tools/check_movie.py & phase2_inventory.py
    print("[4/4] Verifying both runs via tools/check_movie.py...", flush=True)
    verdict = check_movie.verify(
        run_dirs["movie-end"], run_dirs["movie-quit"], qa_movie_dir, clip_path
    )
    movie_src = (qa_movie_dir / "src" / "hook" / "dinput_proxy.c").read_text(encoding="utf-8-sig")
    end_installs, end_cmp = phase2_inventory.check_hook_log(
        movie_src, (run_dirs["movie-end"] / "owhook.log").read_text(encoding="utf-8-sig", errors="replace")
    )
    quit_installs, quit_cmp = phase2_inventory.check_hook_log(
        movie_src, (run_dirs["movie-quit"] / "owhook.log").read_text(encoding="utf-8-sig", errors="replace")
    )

    end_lines = (run_dirs["movie-end"] / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    quit_lines = (run_dirs["movie-quit"] / "trace.txt").read_text(encoding="utf-8-sig").splitlines()

    report: dict[str, object] = {
        "schema_version": 1,
        "batch": 181,
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "exe_sha256": exe_sha,
        "clip": "movies/MIK01B.AVI",
        "clip_sha256": clip_sha,
        "qa_build": {
            "version": "qa-movie-181",
            "dll_sha256": qa_movie_build["dll_sha256"],
            "warnings": qa_movie_build["warnings"],
        },
        "check_movie_verdict": verdict,
        "runs": {
            "movie-end": {
                "option": "clipcheck",
                "exit": end_meta["exit"],
                "stop": end_meta["stop"],
                "elapsed_s": end_meta["elapsed"],
                "clip_elapsed_ms": _extract_elapsed_ms(end_lines),
                "hook_installs": end_installs,
                "shadow_comparisons": end_cmp,
                "mci_commands": check_movie.check_trace(end_lines, interrupted=False),
                "wrapper": end_meta["wrapper"],
                "config": end_meta["config"],
            },
            "movie-quit": {
                "option": "clipcheck-quit",
                "exit": quit_meta["exit"],
                "stop": quit_meta["stop"],
                "elapsed_s": quit_meta["elapsed"],
                "hook_installs": quit_installs,
                "shadow_comparisons": quit_cmp,
                "mci_commands": check_movie.check_trace(quit_lines, interrupted=True),
                "wrapper": quit_meta["wrapper"],
                "config": quit_meta["config"],
            },
        },
    }

    sanitize_prefixes = [staged_gog, game_dir, out_dir]
    export_clean_movie_results(
        out_dir / "results",
        report=report,
        run_dirs=run_dirs,
        sanitize_prefixes=sanitize_prefixes,
    )
    if results_dir is not None:
        export_clean_movie_results(
            results_dir.resolve(),
            report=report,
            run_dirs=run_dirs,
            sanitize_prefixes=sanitize_prefixes,
        )

    print(f"PASS: {verdict}")
    return report


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=Path, default=REPO_DEFAULT,
                        help="Path to OpenOutwars repository root (default: auto-detected)")
    parser.add_argument("--game-dir", type=Path, default=None,
                        help="Read-only GOG 1.0 Outwars install containing outwars.exe and movies/MIK01B.AVI")
    parser.add_argument("--watcom", type=Path, default=None,
                        help="Open Watcom 2.0 installation root")
    parser.add_argument("--out-dir", type=Path, required=True,
                        help="Temporary build/run directory outside the repo and game directory")
    parser.add_argument("--results-dir", type=Path, default=None,
                        help="Optional directory to export clean JSON + text logs (zero binaries)")
    parser.add_argument("--timeout", type=int, default=120,
                        help=f"Per-run wall-clock timeout in seconds (1..{launch.MAX_TIMEOUT_SECONDS}, default 120)")
    parser.add_argument("--dry-run", action="store_true",
                        help="Validate arguments and print planned movie run matrix without executing")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.dry_run:
        plan = build_plan(
            repo_root=args.repo_root, game_dir=args.game_dir, watcom_dir=args.watcom,
            out_dir=args.out_dir, results_dir=args.results_dir, timeout=args.timeout,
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
        timeout=args.timeout,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
