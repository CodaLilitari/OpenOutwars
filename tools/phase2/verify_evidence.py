"""Cross-platform offline verifier for committed Phase 2 live-comparison evidence.

Python 3, standard library only. Runs on Linux, macOS, and Windows with ZERO
game files or compiled DLLs required.

Checks an evidence directory (default: docs/evidence/phase2) against the live
repository source (src/hook/dinput_proxy.c, symbols/outwars_gog_1.00.csv) using
the exact verification functions in:
  - tools/phase2_inventory.py
  - tools/check_mik01.py
  - tools/check_movie.py
  - tools/check_packet_kinds.py
  - tools/check_phase2_calls.py
  - tools/check_phase2_targets.py

Also enforces zero binaries/game assets inside the evidence tree and supports
--regenerate-table to refresh batch181_targets.csv if symbols/outwars_gog_1.00.csv
gains new symbol names without re-running Windows.
"""

from __future__ import annotations

import argparse
import io
import json
from pathlib import Path
import re
import sys

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_DEFAULT = Path(__file__).resolve().parents[2]
EVIDENCE_DEFAULT = REPO_DEFAULT / "docs" / "evidence" / "phase2"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import check_mik01  # noqa: E402
import check_movie  # noqa: E402
import check_phase2_targets  # noqa: E402
import phase2_inventory  # noqa: E402

from phase2 import qa_instrument, run_live_comparisons  # noqa: E402

ALLOWED_TEXT_EXTENSIONS = {".csv", ".json", ".md", ".txt", ".log"}
REQUIRED_MOVIE_HOOKS = (
    "movie_play", "movie_place", "movie_open", "movie_close",
    "movie_wait", "movie_finished", "message_pump",
)
HOST_PATH_LEAK_RE = re.compile(r"(?i)[A-Za-z]:\\Users\\|/home/[A-Za-z0-9_.-]+/|/Users/[A-Za-z0-9_.-]+/")


def check_clean_text_tree(evidence_dir: Path) -> int:
    """Verify every file under evidence_dir is plain UTF-8 text with zero binaries or host path leaks."""
    count = 0
    for path in sorted(evidence_dir.rglob("*")):
        if path.is_dir():
            continue
        count += 1
        ext = path.suffix.lower()
        check_mik01.require(
            ext in ALLOWED_TEXT_EXTENSIONS,
            f"Forbidden file extension in evidence tree: {path.relative_to(evidence_dir)}",
        )
        raw = path.read_bytes()
        check_mik01.require(b"\x00" not in raw, f"NUL byte (binary data) in {path.relative_to(evidence_dir)}")
        check_mik01.require(not raw.startswith(b"MZ"), f"PE header in {path.relative_to(evidence_dir)}")
        text = raw.decode("utf-8")
        leak = HOST_PATH_LEAK_RE.search(text)
        check_mik01.require(
            leak is None,
            f"Host user path leaked in {path.relative_to(evidence_dir)}: {leak.group(0) if leak else ''}",
        )
    check_mik01.require(count > 0, f"Empty evidence directory: {evidence_dir}")
    return count


def verify_movie_evidence(evidence_dir: Path, proxy_source: str) -> dict[str, object]:
    """Verify committed movie-end & movie-quit runs using check_movie.check_trace() verbatim."""
    movie_json_path = evidence_dir / "batch181_movie.json"
    movie_meta = json.loads(movie_json_path.read_text(encoding="utf-8-sig"))
    check_mik01.require(
        movie_meta.get("exe_sha256") == check_mik01.GOG
        and movie_meta.get("clip_sha256") == check_movie.MIK01B,
        "batch181_movie.json exe or MIK01B.AVI SHA-256 mismatch",
    )

    runs_dir = evidence_dir / "runs"
    results: dict[str, object] = {}
    fingerprints = []
    for run_name, interrupted in (("movie-end", False), ("movie-quit", True)):
        run_dir = runs_dir / run_name
        option = "clipcheck-quit" if interrupted else "clipcheck"
        meta = json.loads((run_dir / "end.json").read_text(encoding="utf-8-sig"))
        check_mik01.require(
            meta["stop"] is None and meta["exit"] == 0,
            f"{run_name}: aborted or nonzero exit",
        )
        check_mik01.require(
            meta["exe"] == check_mik01.GOG and meta["mode"] == "mik01"
            and meta["place"] == "GOG" and meta["renderer"] == "0"
            and meta["options"] == [option],
            f"{run_name}: unexpected clip metadata",
        )
        log = (run_dir / "owhook.log").read_text(encoding="utf-8-sig", errors="replace")
        installs, comparisons = phase2_inventory.check_hook_log(proxy_source, log)
        check_mik01.require(
            not comparisons and not re.search(r"failed|mismatch #|[1-9]\d* mismatches", log, re.I),
            f"{run_name}: unexpected comparison mode or hook failure",
        )
        log_lines = log.splitlines()
        for hook_name in REQUIRED_MOVIE_HOOKS:
            check_mik01.require(
                f"owhook: {hook_name} hooked" in log_lines,
                f"{run_name}: missing {hook_name} hook",
            )
        trace_lines = (run_dir / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
        check_mik01.require(
            check_mik01.one(trace_lines, "QA ") == f"QA mode=mik01 renderer=0 opts={option}",
            f"{run_name}: QA header disagrees with metadata",
        )
        mci_count = check_movie.check_trace(trace_lines, interrupted=interrupted)
        fingerprints.append((meta["wrapper"], meta["config"], meta["proxy"], installs))
        results[run_name] = {"installs": installs, "mci_commands": mci_count}

        recorded = movie_meta["runs"][run_name]
        check_mik01.require(
            recorded["hook_installs"] == installs and recorded["mci_commands"] == mci_count,
            f"{run_name}: batch181_movie.json disagrees with raw logs",
        )

    check_mik01.require(
        fingerprints[0] == fingerprints[1],
        "Wrapper, config, proxy hash or hook installs changed between movie-end and movie-quit",
    )
    return {
        "installs": fingerprints[0][3],
        "natural_mci_commands": results["movie-end"]["mci_commands"],
        "early_quit_mci_commands": results["movie-quit"]["mci_commands"],
    }


def verify_evidence(evidence_dir: Path, repo_root: Path = REPO_DEFAULT) -> dict[str, object]:
    """Run all offline checks over a committed Phase 2 evidence directory."""
    evidence_dir = evidence_dir.resolve()
    repo_root = repo_root.resolve()

    text_file_count = check_clean_text_tree(evidence_dir)

    proxy_source = (repo_root / phase2_inventory.PROXY).read_text(encoding="utf-8-sig")
    tile_ref_source = qa_instrument._strip_tile_hooks(proxy_source)

    close_meta = json.loads((evidence_dir / "batch181_close.json").read_text(encoding="utf-8-sig"))
    check_mik01.require(close_meta.get("exe_sha256") == check_mik01.GOG,
                        "batch181_close.json unexpected exe SHA-256")
    d3d_is_flip = close_meta.get("d3d_mode") == "dgvoodoo2-flip"

    runs_dir = evidence_dir / "runs"
    soft_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-soft", proxy_source, expect_shadow=False,
    )
    tile_ref_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-tile-ref", tile_ref_source, expect_shadow=False,
    )
    matched_tiles = check_mik01.compare_tiles(
        runs_dir / "mik01-soft", runs_dir / "mik01-tile-ref"
    )
    shadow_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-soft-shadow", proxy_source, expect_shadow=True,
    )
    d3d_info = run_live_comparisons.verify_mik01_trace_common(
        runs_dir / "mik01-d3d", proxy_source, expect_shadow=False,
        require_d3d_samples=d3d_is_flip,
    )

    # Cross-check batch181_close.json numeric counts against freshly parsed raw logs.
    for key, computed in (
        ("mik01-soft", soft_info),
        ("mik01-tile-ref", tile_ref_info),
        ("mik01-soft-shadow", shadow_info),
        ("mik01-d3d", d3d_info),
    ):
        recorded = close_meta["runs"][key]
        for field in ("hook_installs", "shadow_comparisons", "polls", "draws",
                      "present_blt", "present_flip", "surface_samples", "end_xy", "proxy_sha256"):
            check_mik01.require(
                recorded.get(field) == computed.get(field),
                f"batch181_close.json runs.{key}.{field} mismatch: "
                f"recorded={recorded.get(field)!r}, raw={computed.get(field)!r}",
            )

    # Verify packet kinds & target table verbatim.
    soft_lines = (runs_dir / "mik01-soft" / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    d3d_lines = (runs_dir / "mik01-d3d" / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    sw_pkts = run_live_comparisons.summarize_packet_kinds(soft_lines, direct3d=False)
    d3_pkts = run_live_comparisons.summarize_packet_kinds(d3d_lines, direct3d=True)
    check_mik01.require(
        close_meta["packet_kinds"]["mik01-soft"] == sw_pkts
        and close_meta["packet_kinds"]["mik01-d3d"] == d3_pkts,
        "batch181_close.json packet_kinds disagrees with raw traces",
    )

    expected_rows, target_summary, _csv_text = run_live_comparisons.build_targets_table(
        repo_root, soft_lines, d3d_lines
    )
    table_path = evidence_dir / "batch181_targets.csv"
    with table_path.open(encoding="utf-8-sig", newline="") as handle:
        table_verdict = check_phase2_targets.check_table(handle, expected_rows)

    movie_info = verify_movie_evidence(evidence_dir, proxy_source)

    return {
        "clean_text_files": text_file_count,
        "mik01_soft_installs": soft_info["hook_installs"],
        "mik01_soft_polls": soft_info["polls"],
        "tile_samples_matched": matched_tiles,
        "shadow_trampolines_checked": shadow_info["shadow_comparisons"],
        "mik01_d3d_polls": d3d_info["polls"],
        "mik01_d3d_samples": d3d_info["surface_samples"],
        "d3d_mode": close_meta["d3d_mode"],
        "targets_verdict": table_verdict,
        "targets_observed": target_summary["combined_observed"],
        "movie_natural_commands": movie_info["natural_mci_commands"],
        "movie_early_quit_commands": movie_info["early_quit_mci_commands"],
    }


def regenerate_targets_table(evidence_dir: Path, repo_root: Path = REPO_DEFAULT) -> str:
    """Regenerate batch181_targets.csv & update targets section of batch181_close.json."""
    evidence_dir = evidence_dir.resolve()
    repo_root = repo_root.resolve()
    runs_dir = evidence_dir / "runs"
    soft_lines = (runs_dir / "mik01-soft" / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    d3d_lines = (runs_dir / "mik01-d3d" / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    _rows, target_summary, csv_text = run_live_comparisons.build_targets_table(
        repo_root, soft_lines, d3d_lines
    )
    (evidence_dir / "batch181_targets.csv").write_text(csv_text, encoding="utf-8", newline="\n")
    close_path = evidence_dir / "batch181_close.json"
    if close_path.is_file():
        close_meta = json.loads(close_path.read_text(encoding="utf-8-sig"))
        close_meta["targets"] = target_summary
        close_meta["verdicts"]["targets_table"] = target_summary["check_table_verdict"]
        close_path.write_text(json.dumps(close_meta, indent=2) + "\n", encoding="utf-8", newline="\n")
        summary_md = run_live_comparisons.render_summary_markdown(close_meta)
        (evidence_dir / "batch181_summary.md").write_text(summary_md, encoding="utf-8", newline="\n")
    return str(target_summary["check_table_verdict"])


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("evidence_dir", type=Path, nargs="?", default=EVIDENCE_DEFAULT,
                        help="Path to Phase 2 evidence directory (default: docs/evidence/phase2)")
    parser.add_argument("--repo-root", type=Path, default=REPO_DEFAULT,
                        help="Path to OpenOutwars repository root")
    parser.add_argument("--regenerate-table", action="store_true",
                        help="Regenerate batch181_targets.csv from committed traces against current symbols CSV")
    parser.add_argument("--json", action="store_true", help="Print verification summary as JSON")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.regenerate_table:
            verdict = regenerate_targets_table(args.evidence_dir, args.repo_root)
            print(f"Regenerated batch181_targets.csv: {verdict}")
        summary = verify_evidence(args.evidence_dir, args.repo_root)
        if args.json:
            print(json.dumps(summary, indent=2))
        else:
            print(
                f"PASS: {summary['clean_text_files']} clean text files, "
                f"{summary['mik01_soft_installs']} hooks, {summary['tile_samples_matched']} tile matches, "
                f"{summary['shadow_trampolines_checked']} shadow trampolines (0 mismatches), "
                f"D3D ({summary['d3d_mode']}, {summary['mik01_d3d_samples']} samples), "
                f"movie ({summary['movie_natural_commands']}/{summary['movie_early_quit_commands']} MCI), "
                f"{summary['targets_verdict']}"
            )
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        parser.error(str(exc))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
