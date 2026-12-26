#!/usr/bin/env python3
"""One-command original-trace replayer & diff summary for OpenOutwars.

Python 3 standard library only.

Usage:
    python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG>
    python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG> --continuous
    python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG> --free-run
    python3 tools/replay_traces.py --validate-only [--traces-dir traces/original]

Replays every numeric OWTR v1 trace in traces/original/ through the standalone
openoutwars binary with the exact recorded per-tick inputs and prints a clean
summary table with the exact first tick of divergence and delta for each
recorded mission.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_TRACES_DIR = ROOT / "traces" / "original"

# Match the OWTR storage limits in src/standalone/ow_trace_replay.h.
MAX_TRIGS = 64
MAX_UNITS = 64
HEADER_RE = re.compile(
    r"^OWTR[ \t]+1[ \t]+mission=([A-Za-z0-9_-]{1,63})[ \t]+original_sim=([01])"
    r"[ \t]+tick_rate=(\d+)[ \t]+seed=(\d+)[ \t]+driver=(-?\d+)"
    # optional: the rand() state on either side of mission_load_entities
    r"(?:[ \t]+rng_at_load=(0x[0-9a-fA-F]{1,8}))?"
    r"(?:[ \t]+rng_after_load=(0x[0-9a-fA-F]{1,8}))?"
    r"(?:[ \t]+whole=(-?\d+),(-?\d+))?$"
)
INT_RE = re.compile(r"^-?[0-9]+$")
HEX_RE = re.compile(r"^0x[0-9a-fA-F]{1,8}$")
ACTION64_RE = re.compile(r"^0x[0-9a-fA-F]{1,16}$")
RNG_RE = re.compile(r"^r=0x[0-9a-fA-F]{1,8}$")
RNG_END_RE = re.compile(r"^e=0x[0-9a-fA-F]{1,8}$")
RNG_PICTURE_RE = re.compile(r"^p=0x[0-9a-fA-F]{1,8}$")
VIEW_RE = re.compile(r"v=(-?\d+),(-?\d+),(-?\d+)@(-?\d+),(-?\d+),(-?\d+)")
FOOTER_RE = re.compile(
    r"^E[ \t]+ticks=(\d+)[ \t]+final_result=(-?\d+)"
    r"[ \t]+final_pos=(-?\d+),[ \t]*(-?\d+),[ \t]*(-?\d+)"
    r"[ \t]+final_hp=(-?\d+)[ \t]+final_armour=(-?\d+)$"
)


def _decimal(token: str, where: str, *, unsigned: bool = False) -> int:
    lo, hi = (0, 0xFFFFFFFF) if unsigned else (-0x80000000, 0x7FFFFFFF)
    if INT_RE.match(token) and not (unsigned and token.startswith("-")):
        value = int(token)
        if lo <= value <= hi:
            return value
    raise ValueError(f"{where}: expected an integer in [{lo}, {hi}], got {token!r}")


def _index(token: str, where: str) -> int:
    if token.startswith("-"):
        raise ValueError(f"{where}: expected a nonnegative index, got {token!r}")
    return _decimal(token, where)


def validate_owtr_text(text: str, label: str = "<memory>", *, emulated: bool = False) -> dict[str, Any]:
    """Validate OWTR v1. Only dumps and explicit emulator input have frame diagnostics."""
    header: dict[str, Any] | None = None
    footer: dict[str, Any] | None = None
    prev_tick = -1
    tick_count = 0
    rng_ticks = 0
    rng_boundaries = 0
    first_rng = previous_rng = False
    clock_ticks = 0
    rng_end_ticks = 0

    if "\0" in text or not text.isascii():
        raise ValueError(f"{label}: expected an ASCII trace without NULs")
    for lineno, raw in enumerate(re.split(r"\r\n?|\n", text), 1):
        line = raw.strip(" \t")
        if emulated and line.startswith("# change "):
            raise ValueError(f"{label}:{lineno}: use emulate_game.py compare for a modified mission")
        if not line or line.startswith("#"):
            continue
        where = f"{label}:{lineno}"

        if re.search(r"[\x00-\x08\x0a-\x1f\x7f]", line):
            raise ValueError(f"{where}: unexpected control character")
        if header is None:
            m = HEADER_RE.match(line)
            if not m:
                raise ValueError(f"{where}: invalid OWTR v1 header: {line!r}")
            header = {
                "schema_version": 1,
                "mission": m.group(1),
                "original_sim": int(m.group(2)),
                "tick_rate": _decimal(m.group(3), where, unsigned=True),
                "seed": _decimal(m.group(4), where, unsigned=True),
                "driver": _decimal(m.group(5), where),
                "rng_at_load": int(m.group(6), 16) if m.group(6) else None,
                "rng_after_load": int(m.group(7), 16) if m.group(7) else None,
            }
            if m.group(8) is not None:
                if not emulated:
                    raise ValueError(f"{where}: whole= needs --emulated")
                header["whole"] = [_decimal(m.group(i), where) for i in (8, 9)]
            if header["tick_rate"] == 0:
                raise ValueError(f"{where}: tick_rate must be positive")
            continue

        if footer is not None:
            raise ValueError(f"{where}: unexpected record after OWTR footer")
        if line.startswith(("E ", "E\t")):
            m = FOOTER_RE.match(line)
            if not m:
                raise ValueError(f"{where}: invalid OWTR footer: {line!r}")
            footer = {
                "ticks": _decimal(m.group(1), where, unsigned=True),
                "final_result": _decimal(m.group(2), where),
                "final_pos": [_decimal(m.group(i), where) for i in (3, 4, 5)],
                "final_hp": _decimal(m.group(6), where),
                "final_armour": _decimal(m.group(7), where),
            }
            if footer["ticks"] != tick_count:
                raise ValueError(f"{where}: footer declares {footer['ticks']} ticks, found {tick_count}")
            continue

        if not line.startswith(("T ", "T\t")):
            raise ValueError(f"{where}: unexpected record prefix: {line[:32]!r}")

        parts = line.split("|")
        if len(parts) not in (3, 4):
            raise ValueError(f"{where}: expected 3 or 4 pipe-separated sections")
        has_rng = False
        if len(parts) == 4:
            # The hook records r= and c= only. Dumps and the emulator also
            # have update and picture states, the view and audio events.
            extended = emulated or not header["original_sim"]
            toks = parts[3].split()
            if not toks:
                raise ValueError(f"{where}: empty fourth section")
            original_count = len(toks)
            if RNG_RE.match(toks[0]):
                has_rng = True
                rng_ticks += 1
                toks = toks[1:]
            if toks and toks[0].startswith("c="):
                _decimal(toks[0][2:], where)
                clock_ticks += 1
                toks = toks[1:]
            if toks and extended and RNG_END_RE.match(toks[0]):
                rng_end_ticks += 1
                toks = toks[1:]
            if toks and extended and RNG_PICTURE_RE.match(toks[0]):
                toks = toks[1:]
            if toks and extended and toks[0].startswith("v="):
                view = VIEW_RE.fullmatch(toks[0])
                if not view:
                    raise ValueError(f"{where}: invalid view {toks[0]!r}")
                for component in view.groups():
                    _decimal(component, where)
                toks = toks[1:]
            if len(toks) == original_count:
                raise ValueError(f"{where}: missing RNG, clock or view in fourth section")
            for sounds in ("s=", "f=", "m="):
                if toks and extended and toks[0].startswith(sounds) and len(toks[0]) > 2:
                    toks = toks[1:]
            if toks:
                raise ValueError(
                    f"{where}: expected optional r=0x..., c=..., e=0x..., p=0x..., v=..., s=..., f=..., m=... "
                    f"(the last six for dumps and --emulated only) in order, got {parts[3].strip()!r}"
                )

        cols = parts[0].strip().split()
        if len(cols) != 23 or cols[0] != "T":
            raise ValueError(f"{where}: expected 22 tick fields, got {len(cols) - 1}")

        # Columns: T tick dt_ticks dt_us actions_hex mdx mdy px py pz yaw pitch roll
        #          vx vy vz hp armour fuel weapon grounded mode_hex result
        # Divergence reports store tick indices as int32_t with negative sentinels.
        tick = _index(cols[1], where)
        for idx in range(2, 23):
            tok = cols[idx]
            if idx == 4 and (emulated or not header["original_sim"]):
                if not ACTION64_RE.match(tok):
                    raise ValueError(f"{where}: actions not 64-bit hex: {tok!r}")
            elif idx in (4, 21):
                if not HEX_RE.match(tok):
                    raise ValueError(f"{where}: col {idx} not 32-bit hex: {tok!r}")
            else:
                _decimal(tok, where, unsigned=(idx == 3))

        if tick <= prev_tick:
            raise ValueError(f"{where}: non-monotonic tick {tick} after {prev_tick}")
        prev_tick = tick
        if tick_count == 0:
            first_rng = has_rng
        if previous_rng and has_rng:
            rng_boundaries += 1
        previous_rng = has_rng
        tick_count += 1

        trig_sec = parts[1].strip()
        if trig_sec != "-":
            triggers = trig_sec.split(",")
            if len(triggers) > MAX_TRIGS:
                raise ValueError(f"{where}: more than {MAX_TRIGS} triggers")
            prev_tid = -1
            for ttok in triggers:
                tid = _index(ttok.lstrip(" \t"), where)
                if tid <= prev_tid:
                    raise ValueError(f"{where}: trigger IDs must be strictly increasing")
                prev_tid = tid

        unit_sec = parts[2].strip()
        if unit_sec != "-":
            units = unit_sec.split(";")
            if len(units) > MAX_UNITS:
                raise ValueError(f"{where}: more than {MAX_UNITS} units")
            prev_uid = -1
            for utok in units:
                uf = [field.lstrip(" \t") for field in utok.split(",")]
                if len(uf) != 6:
                    raise ValueError(f"{where}: unit tuple needs 6 fields: {utok!r}")
                uid = _index(uf[0], where)
                if uid <= prev_uid:
                    raise ValueError(f"{where}: unit IDs must be strictly increasing")
                prev_uid = uid
                for tok in uf[1:5]:
                    _decimal(tok, where)
                if not HEX_RE.match(uf[5]):
                    raise ValueError(f"{where}: unit flags not 32-bit hex: {uf[5]!r}")

    if header is None or tick_count == 0:
        raise ValueError(f"{label}: empty or missing OWTR header/ticks")

    return {
        "header": header,
        "tick_count": tick_count,
        "rng_ticks": rng_ticks,
        "first_rng": first_rng,
        "rng_boundaries": rng_boundaries,
        "clock_ticks": clock_ticks,
        "rng_end_ticks": rng_end_ticks,
        "footer": footer,
    }


def validate_owtr_file(path: Path, *, emulated: bool = False) -> dict[str, Any]:
    return validate_owtr_text(path.read_text(encoding="ascii"), label=path.name, emulated=emulated)


def discover_traces(traces_dir: Path) -> list[Path]:
    if not traces_dir.is_dir():
        return []
    return sorted(traces_dir.glob("*.owtr"), key=lambda p: p.name.lower())


def free_run_text(text: str) -> str:
    """Drop each tick's recorded rand() state (r=). The replay then draws from
    the load's state (rng_at_load) on its own stream, never put right."""
    out = []
    for line in text.splitlines():
        if line.lstrip(" \t").startswith("T") and line.count("|") == 3:
            head, tail = line.rsplit("|", 1)
            keep = [tok for tok in tail.split() if not tok.startswith("r=")]
            line = f"{head}| {' '.join(keep)}" if keep else head.rstrip()
        out.append(line)
    return "\n".join(out) + "\n"


def replay_one(
    exe: Path,
    game_dir: Path,
    trace_path: Path,
    pos_tol: int = 0,
    angle_tol: int = 0,
    stat_tol: int = 0,
    unit_tol: int = 0,
    no_vel: bool = False,
    continuous: bool = False,
) -> dict[str, Any]:
    cmd = [
        str(exe),
        "--headless",
        "--renderer",
        "none",
        "--game-dir",
        str(game_dir),
        "--replay-trace",
        str(trace_path),
        "--trace-json",
    ]
    if continuous:
        cmd.append("--trace-continuous")
    if pos_tol > 0:
        cmd.extend(["--trace-pos-tol", str(pos_tol)])
    if angle_tol > 0:
        cmd.extend(["--trace-angle-tol", str(angle_tol)])
    if stat_tol > 0:
        cmd.extend(["--trace-stat-tol", str(stat_tol)])
    if unit_tol > 0:
        cmd.extend(["--trace-unit-tol", str(unit_tol)])
    if no_vel:
        cmd.append("--trace-no-vel")

    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
    if proc.returncode != 0:
        raise RuntimeError(
            f"openoutwars failed on {trace_path.name} (rc={proc.returncode}): "
            f"{proc.stderr.strip() or proc.stdout.strip()}"
        )
    out = proc.stdout.strip()
    start = out.find("{")
    end = out.rfind("}")
    if start < 0 or end < start:
        raise RuntimeError(f"missing JSON output for {trace_path.name}: {out!r}")
    data = json.loads(out[start : end + 1])
    data["trace_file"] = trace_path.name
    return data


def format_summary_table(results: list[dict[str, Any]]) -> str:
    headers = [
        "Trace",
        "Mission",
        "OrigSim",
        "Ticks",
        "First Div Tick",
        "Diverged Field(s)",
        "Delta",
        "Orig Final (res/hp/z)",
        "SA Final (res/hp/z)",
    ]
    rows: list[list[str]] = []
    for r in results:
        matched = bool(r.get("matched", False))
        fdt = "MATCH" if matched else str(r.get("first_div_tick", -1))
        fields = "-" if matched else (r.get("first_div_fields") or "-")
        delta = "0" if matched else f"{float(r.get('first_div_delta', 0.0)):.1f}"
        of = r.get("orig_final", {})
        sf = r.get("sa_final", {})
        op = of.get("pos", [0, 0, 0])
        sp = sf.get("pos", [0, 0, 0])
        orig_str = f"r={of.get('result', 0)} hp={of.get('hp', 0)} z={op[2]}"
        sa_str = f"r={sf.get('result', 0)} hp={sf.get('hp', 0)} z={sp[2]}"
        rows.append([
            str(r.get("trace_file", "?")),
            str(r.get("mission", "?")),
            str(r.get("original_sim", 0)),
            str(r.get("ticks_compared", 0)),
            fdt,
            fields,
            delta,
            orig_str,
            sa_str,
        ])

    widths = [len(h) for h in headers]
    for row in rows:
        for i, cell in enumerate(row):
            widths[i] = max(widths[i], len(cell))

    def fmt_row(cols: list[str]) -> str:
        return "| " + " | ".join(c.ljust(widths[i]) for i, c in enumerate(cols)) + " |"

    sep = "| " + " | ".join("-" * w for w in widths) + " |"
    lines = [fmt_row(headers), sep]
    for row in rows:
        lines.append(fmt_row(row))
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--exe", type=Path, help="Path to openoutwars executable")
    ap.add_argument("--game-dir", type=Path, help="Path to read-only Outwars game directory")
    ap.add_argument(
        "--traces-dir",
        type=Path,
        default=DEFAULT_TRACES_DIR,
        help="Directory containing recorded .owtr traces (default: traces/original)",
    )
    ap.add_argument("--pos-tol", type=int, default=0, help="Player pos tolerance (default: 0)")
    ap.add_argument("--angle-tol", type=int, default=0, help="4096-step angle tolerance (default: 0)")
    ap.add_argument("--stat-tol", type=int, default=0, help="HP/armour/fuel tolerance (default: 0)")
    ap.add_argument("--unit-tol", type=int, default=0, help="Unit pos tolerance (default: 0)")
    ap.add_argument("--no-vel", action="store_true", help="Ignore player velocity field")
    stream = ap.add_mutually_exclusive_group()
    stream.add_argument("--continuous", action="store_true",
                        help="Use only the first update's recorded random seed and check later boundaries")
    stream.add_argument("--free-run", action="store_true",
                        help="Leave out all recorded per-tick rand() states, including the initial seed")
    ap.add_argument("--emulated", action="store_true",
                    help="Accept frame diagnostics from emulate_game.py record for unchanged missions")
    ap.add_argument("--validate-only", action="store_true", help="Validate OWTR files only (no game data needed)")
    ap.add_argument("--json", action="store_true", help="Print JSON array instead of table")
    args = ap.parse_args(argv)

    traces = discover_traces(args.traces_dir)
    if not traces:
        print(f"No .owtr trace files found in {args.traces_dir}", file=sys.stderr)
        return 1

    validated = []
    for tp in traces:
        try:
            meta = validate_owtr_file(tp, emulated=args.emulated)
        except (OSError, ValueError) as exc:
            print(f"Invalid OWTR file: {exc}", file=sys.stderr)
            return 1
        meta["trace_file"] = tp.name
        validated.append(meta)

    if args.validate_only:
        if args.json:
            print(json.dumps(validated, indent=2))
        else:
            for m in validated:
                h = m["header"]
                print(
                    f"VALID {m['trace_file']}: mission={h['mission']} "
                    f"original_sim={h['original_sim']} ticks={m['tick_count']} "
                    f"driver={h['driver']}"
                )
        return 0

    if not args.exe or not args.game_dir:
        ap.error("--exe and --game-dir are required unless --validate-only is specified")

    if args.free_run:
        with tempfile.TemporaryDirectory(prefix="owtr-free-run-") as d:
            copies = [Path(d) / tp.name for tp in traces]
            for tp, copy in zip(traces, copies):
                copy.write_text(free_run_text(tp.read_text(encoding="ascii")), encoding="ascii")
            return _replay_all(args, copies, validated)
    return _replay_all(args, traces, validated)


def _replay_all(args: argparse.Namespace, traces: list[Path], validated: list[dict[str, Any]]) -> int:
    results = []
    for tp, meta in zip(traces, validated):
        try:
            res = replay_one(
                args.exe,
                args.game_dir,
                tp,
                pos_tol=args.pos_tol,
                angle_tol=args.angle_tol,
                stat_tol=args.stat_tol,
                unit_tol=args.unit_tol,
                no_vel=args.no_vel,
                continuous=args.continuous,
            )
        except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as exc:
            print(f"Replay failed for {tp.name}: {exc}", file=sys.stderr)
            return 1
        # A partial comparison cannot establish a match for the recording.
        if (res.get("mission") != meta["header"]["mission"]
                or type(res.get("original_sim")) is not int
                or res.get("original_sim") != meta["header"]["original_sim"]
                or type(res.get("ticks_compared")) is not int
                or res.get("ticks_compared") != meta["tick_count"]
                or not isinstance(res.get("matched"), bool)
                or type(res.get("first_div_tick")) is not int
                or not -1 <= res["first_div_tick"] <= 0x7FFFFFFF
                or res["matched"] != (res["first_div_tick"] == -1)):
            print(f"Incomplete or inconsistent replay report for {tp.name}", file=sys.stderr)
            return 1
        if args.continuous or "frame_rng" in res:
            frame = res.get("frame_rng")
            starts = int(meta["first_rng"]) if args.continuous else meta["rng_ticks"]
            pairs = meta["rng_boundaries"]
            if args.free_run:
                starts = pairs = 0
            if (not isinstance(frame, dict) or frame.get("continuous") is not args.continuous
                    or any(type(frame.get(k)) is not int
                           for k in ("synchronized_ticks", "compared", "alike", "first_div"))
                    or frame["synchronized_ticks"] != starts or frame["compared"] != pairs
                    or not 0 <= frame["alike"] <= pairs
                    or (frame["first_div"] != -2 if pairs == 0 else
                        frame["first_div"] != -1 if frame["alike"] == pairs else frame["first_div"] < 0)):
                print(f"Incomplete or inconsistent frame RNG report for {tp.name}", file=sys.stderr)
                return 1
        results.append(res)

    if args.json:
        print(json.dumps(results, indent=2))
    else:
        print(format_summary_table(results))
        print()
        for r in results:
            cat = r.get("category_first_div", {})
            unit_flags = f"unit_flags={cat['unit_flags']} " if "unit_flags" in cat else ""
            detail = r.get("first_div_detail", "")
            print(
                f"- {r['trace_file']} ({r['mission']}): "
                f"first_div={r['first_div_tick']} "
                f"[pos={cat.get('pos', -1)} hdg={cat.get('heading', -1)} "
                f"vel={cat.get('vel', -1)} hp={cat.get('hp', -1)} "
                f"armour={cat.get('armour', -1)} fuel={cat.get('fuel', -1)} "
                f"weap={cat.get('weapon', -1)} gnd={cat.get('grounded', -1)} "
                f"mode={cat.get('mode', -1)} trig={cat.get('triggers', -1)} unit={cat.get('units', -1)} "
                f"{unit_flags}res={cat.get('result', -1)}] "
                f"max_pos_err={r['max_pos_err']:.1f}@{r['max_pos_err_tick']}"
            )
            load = r.get("load")
            if load:
                print(f"    load: {load.get('draws', 0)} draws, rng {load.get('rng', 'absent')}")
            draws = r.get("draws")
            if draws and draws.get("first_div", -2) != -2:
                print(f"    draws: {draws.get('alike', 0)} tick end states match, "
                      f"first that does not: {draws.get('first_div', -1)}")
            frame = r.get("frame_rng")
            if frame:
                print(f"    Frame RNG {frame['alike']}/{frame['compared']} matching boundaries, "
                      f"{frame['synchronized_ticks']} synchronized starts, "
                      f"first difference {frame['first_div']}")
            if detail:
                print(f"    detail: {detail}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
