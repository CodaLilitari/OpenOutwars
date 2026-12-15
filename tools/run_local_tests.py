#!/usr/bin/env python3
"""Run OpenOutwars' full local verification suite against a local game install.

CI has no retail/GOG game data, so real-mission CTest suites never run there.
This script runs all local checks read-only against your own Outwars install
and prints a Markdown summary block ready to paste into a pull request:

  1. CMake configure + build + CTest with OW_TEST_GAME_DIR=<game-dir>
  2. Deterministic Mik01 CLI repeatability receipt (--frames 30 --seed 42)
  3. Python reference tools unit tests (tools/tests)
  4. Rust modding-tools workspace tests (cargo test --workspace)
  5. Outwars Dropzone lobby tests (cargo test --manifest-path lobby/Cargo.toml --all-targets)

Standard library only (Python 3.9+). Strictly read-only on --game-dir.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
from typing import Dict, List, Optional, Sequence, Tuple


REPO_ROOT = Path(__file__).resolve().parent.parent

REQUIRED_GAME_ENTRIES = (
    "outwars.mml",
    "outwars.cmp",
    "sintab.dat",
    "units.ff",
    "motion.ff",
    "misn",
    "structs",
)


@dataclass
class StageResult:
    name: str
    status: str  # PASS, FAIL, SKIP
    detail: str
    duration_s: float
    command: str = ""
    returncode: int = 0
    extra: Dict[str, object] = field(default_factory=dict)


def detect_repo_root() -> Path:
    return REPO_ROOT


def git_info(repo_root: Path) -> Tuple[str, str, bool]:
    """Return (short_sha, branch, dirty)."""
    sha = "unknown"
    branch = "unknown"
    dirty = False
    try:
        r = subprocess.run(
            ["git", "-C", str(repo_root), "rev-parse", "--short=12", "HEAD"],
            capture_output=True,
            text=True,
            check=False,
        )
        if r.returncode == 0 and r.stdout.strip():
            sha = r.stdout.strip()
        b = subprocess.run(
            ["git", "-C", str(repo_root), "rev-parse", "--abbrev-ref", "HEAD"],
            capture_output=True,
            text=True,
            check=False,
        )
        if b.returncode == 0 and b.stdout.strip():
            branch = b.stdout.strip()
        st = subprocess.run(
            ["git", "-C", str(repo_root), "status", "--porcelain"],
            capture_output=True,
            text=True,
            check=False,
        )
        if st.returncode == 0:
            dirty = bool(st.stdout.strip())
    except OSError:
        pass
    return sha, branch, dirty


def validate_game_dir(game_dir: Path) -> Tuple[bool, int, List[str]]:
    """Read-only validation of an Outwars install directory.

    Returns (is_valid, total_file_count, missing_entries).
    """
    if not game_dir.is_dir():
        return False, 0, [f"directory does not exist: {game_dir}"]

    top_lower = {entry.name.lower() for entry in game_dir.iterdir()}
    missing = [req for req in REQUIRED_GAME_ENTRIES if req not in top_lower]

    total_files = 0
    for _dirpath, _dirnames, filenames in os.walk(game_dir):
        total_files += len(filenames)

    return len(missing) == 0, total_files, missing


def resolve_sdl3gpu_flag(mode: str) -> str:
    """Resolve --sdl3gpu auto|on|off into 'ON' or 'OFF'."""
    low = mode.lower()
    if low == "on":
        return "ON"
    if low == "off":
        return "OFF"
    if shutil.which("glslc") or shutil.which("dxc"):
        return "ON"
    return "OFF"


def compiler_env_flags(compiler: str) -> List[str]:
    low = compiler.lower()
    if low == "gcc":
        return ["-DCMAKE_C_COMPILER=gcc", "-DCMAKE_CXX_COMPILER=g++"]
    if low == "clang":
        return ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]
    return []


def first_line_output(cmd: Sequence[str]) -> str:
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, check=False)
        out = (r.stdout or r.stderr or "").strip().splitlines()
        return out[0].strip() if out else "unknown"
    except OSError:
        return "unavailable"


def parse_ctest_output(output: str) -> Dict[str, object]:
    """Parse CTest console output for passed/skipped/failed suite counts."""
    passed = 0
    skipped = 0
    failed = 0
    failed_names: List[str] = []
    skipped_names: List[str] = []

    line_re = re.compile(
        r"^\s*\d+/\d+\s+Test\s+#\d+:\s+(\S+)\s+\.+\s*(.+?)\s+\d+\.\d+\s+sec\s*$",
        re.MULTILINE,
    )
    for m in line_re.finditer(output):
        name, state = m.group(1), m.group(2)
        low = state.lower()
        if "pass" in low:
            passed += 1
        elif "skip" in low:
            skipped += 1
            skipped_names.append(name)
        else:
            failed += 1
            failed_names.append(name)

    total = passed + skipped + failed
    return {
        "total": total,
        "passed": passed,
        "skipped": skipped,
        "failed": failed,
        "skipped_names": skipped_names,
        "failed_names": failed_names,
    }


def parse_unittest_output(output: str) -> Dict[str, object]:
    """Parse Python unittest console output."""
    ran = 0
    skipped = 0
    failed = 0
    errors = 0

    m_ran = re.search(r"Ran\s+(\d+)\s+tests?\s+in\s+[\d.]+s", output)
    if m_ran:
        ran = int(m_ran.group(1))
    m_skip = re.search(r"skipped=(\d+)", output)
    if m_skip:
        skipped = int(m_skip.group(1))
    m_fail = re.search(r"failures=(\d+)", output)
    if m_fail:
        failed = int(m_fail.group(1))
    m_err = re.search(r"errors=(\d+)", output)
    if m_err:
        errors = int(m_err.group(1))

    return {
        "ran": ran,
        "skipped": skipped,
        "failed": failed,
        "errors": errors,
    }


def parse_cargo_test_output(output: str) -> Dict[str, object]:
    """Aggregate all `test result:` summary lines from cargo test output."""
    passed = 0
    failed = 0
    ignored = 0
    suites = 0

    res_re = re.compile(
        r"test result:\s+\w+\.\s+(\d+)\s+passed;\s+(\d+)\s+failed;\s+(\d+)\s+ignored;",
    )
    for m in res_re.finditer(output):
        suites += 1
        passed += int(m.group(1))
        failed += int(m.group(2))
        ignored += int(m.group(3))

    return {
        "suites": suites,
        "passed": passed,
        "failed": failed,
        "ignored": ignored,
    }


def parse_mik01_state_json(output: str) -> Optional[Dict[str, object]]:
    """Extract the JSON payload emitted by `openoutwars --print-state`."""
    start = output.find("{")
    end = output.rfind("}")
    if start < 0 or end <= start:
        return None
    try:
        obj = json.loads(output[start : end + 1])
        if isinstance(obj, dict):
            return obj
    except json.JSONDecodeError:
        return None
    return None


def find_openoutwars_binary(build_dir: Path) -> Optional[Path]:
    candidates = [
        build_dir / "openoutwars",
        build_dir / "openoutwars.exe",
        build_dir / "Release" / "openoutwars.exe",
        build_dir / "Debug" / "openoutwars.exe",
    ]
    for path in candidates:
        if path.is_file():
            return path
    return None


def run_logged(
    cmd: Sequence[str],
    *,
    cwd: Path,
    env: Optional[Dict[str, str]] = None,
    quiet: bool = False,
) -> Tuple[int, str, float]:
    """Run a subprocess, streaming output unless quiet, and return (rc, combined_output, elapsed_s)."""
    t0 = time.monotonic()
    proc = subprocess.Popen(
        list(cmd),
        cwd=str(cwd),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    )
    chunks: List[str] = []
    assert proc.stdout is not None
    for line in proc.stdout:
        chunks.append(line)
        if not quiet:
            sys.stdout.write(line)
            sys.stdout.flush()
    rc = proc.wait()
    elapsed = time.monotonic() - t0
    return rc, "".join(chunks), elapsed


def run_cmake_and_ctest(
    repo_root: Path,
    build_dir: Path,
    game_dir: Path,
    *,
    build_type: str,
    compiler: str,
    generator: Optional[str],
    sdl3gpu: str,
    net: str,
    webrtc: str,
    jobs: int,
    extra_cmake_args: Sequence[str],
    quiet: bool,
) -> Tuple[StageResult, StageResult]:
    """Configure, build, run CTest with OW_TEST_GAME_DIR, and run Mik01 30f CLI check."""
    cfg_cmd: List[str] = ["cmake", "-S", str(repo_root), "-B", str(build_dir)]
    if generator:
        cfg_cmd.extend(["-G", generator])
    cfg_cmd.extend(
        [
            f"-DCMAKE_BUILD_TYPE={build_type}",
            f"-DOW_ENABLE_SDL3GPU={sdl3gpu}",
            f"-DOW_ENABLE_NET={net}",
            f"-DOW_ENABLE_WEBRTC={webrtc}",
            "-DOW_ENABLE_STANDALONE=ON",
            "-DOW_ENABLE_TESTS=ON",
            f"-DOW_TEST_GAME_DIR={game_dir}",
        ]
    )
    cfg_cmd.extend(compiler_env_flags(compiler))
    cfg_cmd.extend(extra_cmake_args)

    t_all = time.monotonic()
    if not quiet:
        print(f"\n=== [1/4] CMake Configure + Build + CTest ({build_dir}) ===")
    rc, _out, _ = run_logged(cfg_cmd, cwd=repo_root, quiet=quiet)
    if rc != 0:
        elapsed = time.monotonic() - t_all
        return (
            StageResult(
                name="CMake + CTest (real game data)",
                status="FAIL",
                detail=f"CMake configure failed (exit {rc})",
                duration_s=elapsed,
                returncode=rc,
            ),
            StageResult(
                name="Mik01 30f CLI repeatability",
                status="SKIP",
                detail="skipped (build did not complete)",
                duration_s=0.0,
            ),
        )

    build_cmd = ["cmake", "--build", str(build_dir), "--parallel", str(jobs)]
    rc, _out, _ = run_logged(build_cmd, cwd=repo_root, quiet=quiet)
    if rc != 0:
        elapsed = time.monotonic() - t_all
        return (
            StageResult(
                name="CMake + CTest (real game data)",
                status="FAIL",
                detail=f"CMake build failed (exit {rc})",
                duration_s=elapsed,
                returncode=rc,
            ),
            StageResult(
                name="Mik01 30f CLI repeatability",
                status="SKIP",
                detail="skipped (build did not complete)",
                duration_s=0.0,
            ),
        )

    test_env = os.environ.copy()
    test_env["OW_TEST_GAME_DIR"] = str(game_dir)
    if platform.system() != "Windows":
        test_env.setdefault("SDL_VIDEODRIVER", "offscreen")
        test_env.setdefault("SDL_AUDIODRIVER", "dummy")

    ctest_cmd = ["ctest", "--test-dir", str(build_dir), "--output-on-failure"]
    rc, ctest_out, _ = run_logged(ctest_cmd, cwd=repo_root, env=test_env, quiet=quiet)
    parsed = parse_ctest_output(ctest_out)
    elapsed = time.monotonic() - t_all

    passed = int(parsed["passed"])
    skipped = int(parsed["skipped"])
    failed = int(parsed["failed"])
    total = int(parsed["total"])
    detail = f"{passed}/{total} passed"
    if skipped:
        detail += f", {skipped} skipped ({', '.join(parsed['skipped_names'])})"
    if failed:
        detail += f", {failed} failed ({', '.join(parsed['failed_names'])})"

    ctest_res = StageResult(
        name="CMake + CTest (real game data)",
        status="PASS" if rc == 0 and failed == 0 else "FAIL",
        detail=detail,
        duration_s=elapsed,
        returncode=rc,
        extra=parsed,
    )

    # Run deterministic 30-frame Mik01 CLI check against the freshly built engine.
    exe = find_openoutwars_binary(build_dir)
    if exe is None:
        mik_res = StageResult(
            name="Mik01 30f CLI repeatability",
            status="FAIL",
            detail="openoutwars executable not found in build directory",
            duration_s=0.0,
            returncode=1,
        )
    else:
        mik_cmd = [
            str(exe),
            "--headless",
            "--renderer",
            "none",
            "--game-dir",
            str(game_dir),
            "--mission",
            "Mik01",
            "--seed",
            "42",
            "--frames",
            "30",
            "--print-state",
        ]
        rc_a, out_a, dt_a = run_logged(mik_cmd, cwd=repo_root, env=test_env, quiet=True)
        rc_b, out_b, dt_b = run_logged(mik_cmd, cwd=repo_root, env=test_env, quiet=True)
        st_a = parse_mik01_state_json(out_a)
        st_b = parse_mik01_state_json(out_b)
        hash_a = str(st_a.get("state_hash", "")) if st_a else ""
        hash_b = str(st_b.get("state_hash", "")) if st_b else ""
        if rc_a == 0 and rc_b == 0 and hash_a and hash_a == hash_b:
            mik_res = StageResult(
                name="Mik01 30f CLI repeatability",
                status="PASS",
                detail=f"hash `{hash_a[:16]}...` (2/2 runs bit-identical)",
                duration_s=dt_a + dt_b,
                extra={"state_hash": hash_a, "state": st_a},
            )
        else:
            mik_res = StageResult(
                name="Mik01 30f CLI repeatability",
                status="FAIL",
                detail=f"CLI repeatability check failed (rc={rc_a}/{rc_b}, hash_a={hash_a!r}, hash_b={hash_b!r})",
                duration_s=dt_a + dt_b,
                returncode=1,
            )

    return ctest_res, mik_res


def run_python_tests(repo_root: Path, quiet: bool) -> StageResult:
    if not quiet:
        print("\n=== [2/4] Python Reference Tools (`tools/tests`) ===")
    cmd = [sys.executable, "-m", "unittest", "discover", "-s", "tools/tests", "-v"]
    rc, out, elapsed = run_logged(cmd, cwd=repo_root, quiet=quiet)
    parsed = parse_unittest_output(out)
    detail = f"{parsed['ran']} tests"
    if parsed["skipped"]:
        detail += f" ({parsed['skipped']} skipped)"
    if parsed["failed"] or parsed["errors"]:
        detail += f" ({parsed['failed']} failed, {parsed['errors']} errors)"
    return StageResult(
        name="Python `tools/tests`",
        status="PASS" if rc == 0 else "FAIL",
        detail=detail,
        duration_s=elapsed,
        returncode=rc,
        extra=parsed,
    )


def run_cargo_suite(
    repo_root: Path,
    *,
    label: str,
    banner: str,
    args: Sequence[str],
    quiet: bool,
) -> StageResult:
    if not quiet:
        print(f"\n=== {banner} ===")
    if not shutil.which("cargo"):
        return StageResult(
            name=label,
            status="FAIL",
            detail="cargo not found on PATH (pass --skip-rust / --skip-lobby if Rust is not installed)",
            duration_s=0.0,
            returncode=127,
        )
    cmd = ["cargo", *args]
    rc, out, elapsed = run_logged(cmd, cwd=repo_root, quiet=quiet)
    parsed = parse_cargo_test_output(out)
    detail = f"{parsed['passed']} passed, {parsed['ignored']} ignored, {parsed['failed']} failed"
    return StageResult(
        name=label,
        status="PASS" if rc == 0 and parsed["failed"] == 0 else "FAIL",
        detail=detail,
        duration_s=elapsed,
        returncode=rc,
        extra=parsed,
    )


def format_pr_summary(
    *,
    sha: str,
    branch: str,
    dirty: bool,
    game_file_count: int,
    sdl3gpu: str,
    net: str,
    webrtc: str,
    build_type: str,
    compiler_desc: str,
    results: Sequence[StageResult],
    repro_cmd: str,
) -> str:
    """Render a clean Markdown summary block suitable for PR descriptions."""
    overall = "PASS" if all(r.status in ("PASS", "SKIP") for r in results) else "FAIL"
    dirty_suffix = " (dirty)" if dirty else ""
    lines = [
        "### Local Verification Summary (`tools/run_local_tests.py`)",
        "",
        f"- **Result:** `{overall}`",
        f"- **Commit:** `{sha}` (`{branch}`{dirty_suffix})",
        f"- **Host:** `{platform.system()} {platform.machine()}` | **C Compiler:** `{compiler_desc}` | **Build:** `{build_type}` (`SDL3GPU={sdl3gpu}`, `NET={net}`, `WEBRTC={webrtc}`)",
        f"- **Game Data:** local Outwars install ({game_file_count:,} files, read-only; no game files committed)",
        "",
        "| Suite | Status | Result | Time |",
        "| --- | --- | --- | ---: |",
    ]
    for r in results:
        lines.append(f"| {r.name} | **{r.status}** | {r.detail} | {r.duration_s:.2f}s |")

    for r in results:
        if r.name == "Mik01 30f CLI repeatability" and r.extra.get("state_hash"):
            lines.extend(
                [
                    "",
                    f"- **Mik01 `--seed 42 --frames 30` state hash:** `{r.extra['state_hash']}`",
                ]
            )
            break

    lines.extend(
        [
            "",
            "Reproduce locally:",
            "```bash",
            repro_cmd,
            "```",
        ]
    )
    return "\n".join(lines)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Run OpenOutwars local verification (CMake+CTest with real game data, Python tools/tests, Rust workspace + lobby) and emit a PR-ready Markdown summary.",
    )
    parser.add_argument(
        "--game-dir",
        type=Path,
        default=None,
        help="Read-only path to a local Outwars install (defaults to $OW_TEST_GAME_DIR).",
    )
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=None,
        help="Out-of-tree CMake build directory (defaults to <tempdir>/openoutwars-local-tests).",
    )
    parser.add_argument(
        "--build-type",
        default="Release",
        choices=("Release", "Debug", "RelWithDebInfo"),
        help="CMake build type (default: Release).",
    )
    parser.add_argument(
        "--compiler",
        default="default",
        choices=("default", "gcc", "clang"),
        help="C/C++ compiler toolchain (default: system default).",
    )
    parser.add_argument(
        "--generator",
        default=None,
        help="CMake generator (defaults to Ninja if available).",
    )
    parser.add_argument(
        "--sdl3gpu",
        default="auto",
        choices=("auto", "on", "off"),
        help="OW_ENABLE_SDL3GPU toggle (default: auto based on glslc/dxc availability).",
    )
    parser.add_argument(
        "--net",
        default="on",
        choices=("on", "off"),
        help="OW_ENABLE_NET toggle (default: on).",
    )
    parser.add_argument(
        "--webrtc",
        default="on",
        choices=("on", "off"),
        help="OW_ENABLE_WEBRTC toggle (default: on).",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=max(1, os.cpu_count() or 1),
        help="Parallel build jobs (default: CPU count).",
    )
    parser.add_argument(
        "--cmake-arg",
        action="append",
        default=[],
        help="Extra argument forwarded verbatim to CMake configure, e.g. --cmake-arg=-DKEY=VAL (repeatable).",
    )
    parser.add_argument("--skip-cmake", action="store_true", help="Skip CMake build & CTest.")
    parser.add_argument("--skip-python", action="store_true", help="Skip Python tools/tests.")
    parser.add_argument("--skip-rust", action="store_true", help="Skip Rust root workspace cargo test.")
    parser.add_argument("--skip-lobby", action="store_true", help="Skip Rust lobby/ cargo test.")
    parser.add_argument(
        "--keep-going",
        action="store_true",
        help="Run all selected stages even if an earlier stage fails.",
    )
    parser.add_argument(
        "--quiet",
        action="store_true",
        help="Suppress streaming subprocess logs and print only the final summary.",
    )
    parser.add_argument(
        "--markdown-out",
        type=Path,
        default=None,
        help="Optional path to write the PR-ready Markdown summary block.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    repo_root = detect_repo_root()

    game_dir = args.game_dir
    if game_dir is None:
        env_dir = os.environ.get("OW_TEST_GAME_DIR", "").strip()
        if env_dir:
            game_dir = Path(env_dir)

    if not args.skip_cmake:
        if game_dir is None:
            parser.error("--game-dir (or OW_TEST_GAME_DIR) is required unless --skip-cmake is set")
        ok, file_count, missing = validate_game_dir(game_dir)
        if not ok:
            print(
                f"ERROR: --game-dir ({game_dir}) is missing required Outwars entries: {', '.join(missing)}",
                file=sys.stderr,
            )
            return 2
    else:
        file_count = 0
        if game_dir is not None and game_dir.is_dir():
            _, file_count, _ = validate_game_dir(game_dir)

    build_dir = args.build_dir or (Path(tempfile.gettempdir()) / "openoutwars-local-tests")
    if build_dir.resolve() == repo_root.resolve():
        print("ERROR: --build-dir must be out-of-tree (not the repository root).", file=sys.stderr)
        return 2

    generator = args.generator
    if generator is None and shutil.which("ninja"):
        generator = "Ninja"

    sdl3gpu = resolve_sdl3gpu_flag(args.sdl3gpu)
    net = args.net.upper()
    webrtc = "OFF" if net == "OFF" else args.webrtc.upper()

    if args.compiler == "clang":
        compiler_desc = first_line_output(["clang", "--version"])
    elif args.compiler == "gcc":
        compiler_desc = first_line_output(["gcc", "--version"])
    else:
        compiler_desc = first_line_output(["cc", "--version"])

    results: List[StageResult] = []
    aborted = False

    if not args.skip_cmake:
        assert game_dir is not None
        ctest_res, mik_res = run_cmake_and_ctest(
            repo_root,
            build_dir,
            game_dir,
            build_type=args.build_type,
            compiler=args.compiler,
            generator=generator,
            sdl3gpu=sdl3gpu,
            net=net,
            webrtc=webrtc,
            jobs=args.jobs,
            extra_cmake_args=args.cmake_arg,
            quiet=args.quiet,
        )
        results.append(ctest_res)
        results.append(mik_res)
        if (ctest_res.status == "FAIL" or mik_res.status == "FAIL") and not args.keep_going:
            aborted = True
    else:
        results.append(StageResult("CMake + CTest (real game data)", "SKIP", "skipped via --skip-cmake", 0.0))

    if not aborted and not args.skip_python:
        py_res = run_python_tests(repo_root, quiet=args.quiet)
        results.append(py_res)
        if py_res.status == "FAIL" and not args.keep_going:
            aborted = True
    elif args.skip_python:
        results.append(StageResult("Python `tools/tests`", "SKIP", "skipped via --skip-python", 0.0))

    if not aborted and not args.skip_rust:
        rust_res = run_cargo_suite(
            repo_root,
            label="Rust workspace (`cargo test --workspace`)",
            banner="[3/4] Rust Modding Tools Workspace (`cargo test --workspace`)",
            args=["test", "--workspace"],
            quiet=args.quiet,
        )
        results.append(rust_res)
        if rust_res.status == "FAIL" and not args.keep_going:
            aborted = True
    elif args.skip_rust:
        results.append(StageResult("Rust workspace (`cargo test --workspace`)", "SKIP", "skipped via --skip-rust", 0.0))

    if not aborted and not args.skip_lobby:
        lobby_res = run_cargo_suite(
            repo_root,
            label="Dropzone lobby (`lobby/`)",
            banner="[4/4] Outwars Dropzone Lobby (`cargo test --manifest-path lobby/Cargo.toml --all-targets`)",
            args=["test", "--manifest-path", "lobby/Cargo.toml", "--all-targets"],
            quiet=args.quiet,
        )
        results.append(lobby_res)
    elif args.skip_lobby:
        results.append(StageResult("Dropzone lobby (`lobby/`)", "SKIP", "skipped via --skip-lobby", 0.0))

    sha, branch, dirty = git_info(repo_root)
    repro_parts = ["python3 tools/run_local_tests.py --game-dir <GAME_DIR>"]
    if args.compiler != "default":
        repro_parts.append(f"--compiler {args.compiler}")
    if args.sdl3gpu != "auto":
        repro_parts.append(f"--sdl3gpu {args.sdl3gpu}")
    if args.net != "on":
        repro_parts.append(f"--net {args.net}")
    if args.webrtc != "on":
        repro_parts.append(f"--webrtc {args.webrtc}")

    summary = format_pr_summary(
        sha=sha,
        branch=branch,
        dirty=dirty,
        game_file_count=file_count,
        sdl3gpu=sdl3gpu,
        net=net,
        webrtc=webrtc,
        build_type=args.build_type,
        compiler_desc=compiler_desc,
        results=results,
        repro_cmd=" ".join(repro_parts),
    )

    print("\n" + "=" * 72)
    print(summary)
    print("=" * 72)

    if args.markdown_out is not None:
        args.markdown_out.parent.mkdir(parents=True, exist_ok=True)
        args.markdown_out.write_text(summary + "\n", encoding="utf-8")

    return 0 if all(r.status in ("PASS", "SKIP") for r in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
