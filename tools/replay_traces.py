#!/usr/bin/env python3
"""One-command original-trace replayer & diff summary for OpenOutwars.

Python 3 standard library only.

Usage:
    python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG>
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
from pathlib import Path
from typing import Any


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_TRACES_DIR = ROOT / "traces" / "original"

HEADER_RE = re.compile(
    r"^OWTR 1 mission=([A-Za-z0-9_-]+) original_sim=([01]) "
    r"tick_rate=(\d+) seed=(\d+) driver=(-?\d+)"
    # optional: the rand() state on either side of mission_load_entities
    r"(?: rng_at_load=(0x[0-9a-fA-F]{1,8}))?"
    r"(?: rng_after_load=(0x[0-9a-fA-F]{1,8}))?$"
)
INT_RE = re.compile(r"^-?\d+$")
HEX_RE = re.compile(r"^0x[0-9a-fA-F]+$")
RNG_RE = re.compile(r"^r=0x[0-9a-fA-F]{1,8}$")
RNG_END_RE = re.compile(r"^e=0x[0-9a-fA-F]{1,8}$")
CLOCK_RE = re.compile(r"^c=-?\d{1,10}$")
FOOTER_RE = re.compile(
    r"^E ticks=(\d+) final_result=(-?\d+) final_pos=(-?\d+),(-?\d+),(-?\d+) "
    r"final_hp=(-?\d+) final_armour=(-?\d+)$"
)


def validate_owtr_text(text: str, label: str = "<memory>") -> dict[str, Any]:
    """Validate that an OWTR v1 trace is strictly well-formed and numeric-only."""
    header: dict[str, Any] | None = None
    footer: dict[str, Any] | None = None
    prev_tick = -1
    tick_count = 0
    rng_ticks = 0
    clock_ticks = 0
    rng_end_ticks = 0

    for lineno, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue

        if header is None:
            m = HEADER_RE.match(line)
            if not m:
                raise ValueError(f"{label}:{lineno}: invalid OWTR v1 header: {line!r}")
            header = {
                "schema_version": 1,
                "mission": m.group(1),
                "original_sim": int(m.group(2)),
                "tick_rate": int(m.group(3)),
                "seed": int(m.group(4)),
                "driver": int(m.group(5)),
                "rng_at_load": int(m.group(6), 16) if m.group(6) else None,
                "rng_after_load": int(m.group(7), 16) if m.group(7) else None,
            }
            continue

        if line.startswith("E "):
            m = FOOTER_RE.match(line)
            if not m:
                raise ValueError(f"{label}:{lineno}: invalid OWTR footer: {line!r}")
            footer = {
                "ticks": int(m.group(1)),
                "final_result": int(m.group(2)),
                "final_pos": [int(m.group(3)), int(m.group(4)), int(m.group(5))],
                "final_hp": int(m.group(6)),
                "final_armour": int(m.group(7)),
            }
            continue

        if not line.startswith("T "):
            raise ValueError(f"{label}:{lineno}: unexpected record prefix: {line[:32]!r}")

        parts = line.split("|")
        if len(parts) not in (3, 4):
            raise ValueError(f"{label}:{lineno}: expected 3 or 4 pipe-separated sections")
        if len(parts) == 4:
            # Optional tokens, in order: starting RNG, mission clock, ending RNG.
            # Only standalone replay dumps write the ending state.
            toks = parts[3].split()
            ok = 1 <= len(toks) <= 3
            if ok and RNG_RE.match(toks[0]):
                rng_ticks += 1
                toks = toks[1:]
            if ok and toks and CLOCK_RE.match(toks[0]):
                clock_ticks += 1
                toks = toks[1:]
            if ok and toks and not header["original_sim"] and RNG_END_RE.match(toks[0]):
                rng_end_ticks += 1
                toks = toks[1:]
            if not ok or toks:
                raise ValueError(
                    f"{label}:{lineno}: expected r=, c=, e= (dumps only) in order: "
                    f"{parts[3].strip()!r}"
                )

        cols = parts[0].strip().split()
        if len(cols) != 23 or cols[0] != "T":
            raise ValueError(f"{label}:{lineno}: expected 22 tick fields, got {len(cols) - 1}")

        # Columns: T tick dt_ticks dt_us actions_hex mdx mdy px py pz yaw pitch roll
        #          vx vy vz hp armour fuel weapon grounded mode_hex result
        hex_indices = {4, 21}
        for idx in range(1, 23):
            tok = cols[idx]
            if idx in hex_indices:
                if not HEX_RE.match(tok):
                    raise ValueError(f"{label}:{lineno}: col {idx} not hex: {tok!r}")
            else:
                if not INT_RE.match(tok):
                    raise ValueError(f"{label}:{lineno}: col {idx} not integer: {tok!r}")

        tick = int(cols[1])
        if tick <= prev_tick:
            raise ValueError(f"{label}:{lineno}: non-monotonic tick {tick} after {prev_tick}")
        prev_tick = tick
        tick_count += 1

        trig_sec = parts[1].strip()
        if trig_sec != "-":
            for ttok in trig_sec.split(","):
                if not INT_RE.match(ttok):
                    raise ValueError(f"{label}:{lineno}: non-numeric trigger id {ttok!r}")

        unit_sec = parts[2].strip()
        if unit_sec != "-":
            prev_uid = -1
            for utok in unit_sec.split(";"):
                uf = utok.split(",")
                if len(uf) != 6:
                    raise ValueError(f"{label}:{lineno}: unit tuple needs 6 fields: {utok!r}")
                for ui in range(5):
                    if not INT_RE.match(uf[ui]):
                        raise ValueError(f"{label}:{lineno}: non-numeric unit field {uf[ui]!r}")
                if not HEX_RE.match(uf[5]):
                    raise ValueError(f"{label}:{lineno}: unit flags not hex: {uf[5]!r}")
                uid = int(uf[0])
                if uid < prev_uid:
                    raise ValueError(f"{label}:{lineno}: units not sorted by unit_id")
                prev_uid = uid

    if header is None or tick_count == 0:
        raise ValueError(f"{label}: empty or missing OWTR header/ticks")

    return {
        "header": header,
        "tick_count": tick_count,
        "rng_ticks": rng_ticks,
        "clock_ticks": clock_ticks,
        "rng_end_ticks": rng_end_ticks,
        "footer": footer,
    }


def validate_owtr_file(path: Path) -> dict[str, Any]:
    return validate_owtr_text(path.read_text(encoding="ascii"), label=path.name)


def discover_traces(traces_dir: Path) -> list[Path]:
    if not traces_dir.is_dir():
        return []
    return sorted(traces_dir.glob("*.owtr"), key=lambda p: p.name.lower())


def replay_one(
    exe: Path,
    game_dir: Path,
    trace_path: Path,
    pos_tol: int = 0,
    angle_tol: int = 0,
    stat_tol: int = 0,
    unit_tol: int = 0,
    no_vel: bool = False,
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
    ap.add_argument("--validate-only", action="store_true", help="Validate OWTR files only (no game data needed)")
    ap.add_argument("--json", action="store_true", help="Print JSON array instead of table")
    args = ap.parse_args(argv)

    traces = discover_traces(args.traces_dir)
    if not traces:
        print(f"No .owtr trace files found in {args.traces_dir}", file=sys.stderr)
        return 1

    validated = []
    for tp in traces:
        meta = validate_owtr_file(tp)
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

    results = []
    for tp in traces:
        res = replay_one(
            args.exe,
            args.game_dir,
            tp,
            pos_tol=args.pos_tol,
            angle_tol=args.angle_tol,
            stat_tol=args.stat_tol,
            unit_tol=args.unit_tol,
            no_vel=args.no_vel,
        )
        results.append(res)

    if args.json:
        print(json.dumps(results, indent=2))
    else:
        print(format_summary_table(results))
        print()
        for r in results:
            cat = r.get("category_first_div", {})
            detail = r.get("first_div_detail", "")
            print(
                f"- {r['trace_file']} ({r['mission']}): "
                f"first_div={r['first_div_tick']} "
                f"[pos={cat.get('pos', -1)} hdg={cat.get('heading', -1)} "
                f"vel={cat.get('vel', -1)} hp={cat.get('hp', -1)} "
                f"armour={cat.get('armour', -1)} fuel={cat.get('fuel', -1)} "
                f"weap={cat.get('weapon', -1)} gnd={cat.get('grounded', -1)} "
                f"trig={cat.get('triggers', -1)} unit={cat.get('units', -1)} "
                f"res={cat.get('result', -1)}] max_pos_err={r['max_pos_err']:.1f}@{r['max_pos_err_tick']}"
            )
            load = r.get("load")
            if load:
                print(f"    load: {load.get('draws', 0)} draws, rng {load.get('rng', 'absent')}")
            draws = r.get("draws")
            if draws and draws.get("first_div", -2) != -2:
                print(f"    draws: {draws.get('alike', 0)} ticks end on the next recorded state, "
                      f"first that does not: {draws.get('first_div', -1)}")
            if detail:
                print(f"    detail: {detail}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
