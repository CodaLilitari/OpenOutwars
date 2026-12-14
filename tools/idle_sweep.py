#!/usr/bin/env python3
"""Run every retail .MIS in GAME_DIR headless with no input for FRAMES ticks.

Usage:
    idle_sweep.py OPENOUTWARS GAME_DIR [FRAMES] [--seed N] [--check]

Reproduces and verifies Issue #9 (900-frame idle sweep across all 27 SP + 11 MP
missions in a retail Outwars installation). Never modifies GAME_DIR.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

_TOOLS_DIR = Path(__file__).resolve().parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import mis_tool  # noqa: E402

# Missions with verified non-trivial 900-frame idle outcomes matching
# tests/phase4/test_ai_campaign_all_missions.c:
# - anub03, dead03, anub3m: mission_start == 2 ("Glider Wing": 0x482FA4/0x42EB52/0x42EDAC)
#   high-altitude canyon drops gliding inside canyon at frame 900 (anub3m MP respawns
#   into glider drop after crashing and hitting the canyon killplane).
# - jug01: grounded on op8 floor (-10937); LabGroup1 triggers Lab1TouchesAlarm
#   -> END act[30] (mission_result == 5, player alive).
# - dead04: grounded on Level-1 op8 floor (~188441); shot by nearby L1BaddieA.
# - rag02: grounded on op8 floor (~37411); shot by nearby Assassin1/Defender4.
_GLIDER_HIGH_DROP_MISSIONS = frozenset({"anub03", "dead03", "anub3m"})
_GROUNDED_ALARM_MISSIONS = frozenset({"jug01"})
_GROUNDED_COMBAT_DEATH_FLOORS = {
    "dead04": (188000, 189000),
    "rag02": (37300, 37500),
}


def run_mission(exe: str, game: Path, mission: str, frames: int, seed: int) -> dict:
    proc = subprocess.run(
        [
            exe,
            "--headless",
            "--renderer",
            "none",
            "--game-dir",
            str(game),
            "--mission",
            mission,
            "--seed",
            str(seed),
            "--frames",
            str(frames),
            "--print-state",
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    out = proc.stdout
    start = out.find("{")
    end = out.rfind("}")
    if start < 0 or end < start:
        raise RuntimeError(f"no JSON state printed for {mission!r}: {proc.stderr.strip()}")
    return json.loads(out[start : end + 1])


def discover_missions(game: Path) -> list[tuple[str, Path]]:
    found: dict[str, tuple[str, Path]] = {}
    for sub in ("misn", "netmisn"):
        d = game / sub
        if not d.is_dir():
            continue
        for p in d.iterdir():
            if p.is_file() and p.suffix.lower() == ".mis":
                key = p.stem.lower()
                if key not in found:
                    found[key] = (p.stem, p)
    return [found[k] for k in sorted(found)]


def check_mission_outcome(
    name: str,
    mis_path: Path,
    state: dict,
    frames: int,
) -> list[str]:
    """Validate grounded/alive/bounds/outcome rules (matching test_ai_campaign_all_missions.c)."""
    errs: list[str] = []
    mis = mis_tool.parse(mis_path.read_bytes())
    env = mis["environment"]
    bounds = env["bounds"]
    z_top = int(bounds[4]["value"]) * 32
    z_bot = int(bounds[5]["value"]) * 32
    mission_start = int(env["mission_start"])

    p = state["player"]
    z = int(p["pos"][2])
    vz = float(p["vel"][2]) if "vel" in p and len(p["vel"]) >= 3 else 0.0
    hp = int(p["hp"])
    grounded = bool(p["grounded"])
    glider = bool(p.get("glider_active", False))
    result = int(state["mission_result"])
    key = name.lower()

    if vz <= -1500.0:
        errs.append(f"{name}: falling fast at z={z} vz={vz:.0f}")
    if z_top > z_bot and not (z_bot - 256 <= z <= z_top + 512):
        errs.append(f"{name}: z={z} outside .MIS Z bounds [{z_bot - 256}, {z_top + 512}]")

    if key in _GLIDER_HIGH_DROP_MISSIONS:
        if mission_start != 2:
            errs.append(f"{name}: expected mission_start==2, got {mission_start}")
        if not grounded and not glider:
            errs.append(f"{name}: ungrounded without glider at z={z} vz={vz:.0f}")
        if hp <= 0:
            errs.append(f"{name}: expected alive during glider drop, got hp={hp}")
        if result != 0:
            errs.append(f"{name}: expected result=0, got {result}")
    elif key in _GROUNDED_ALARM_MISSIONS:
        if not grounded:
            errs.append(f"{name}: ungrounded at z={z} vz={vz:.0f}")
        if hp <= 0:
            errs.append(f"{name}: expected alive (alarm-only failure), got hp={hp}")
        if frames >= 900 and result != 5:
            errs.append(f"{name}: expected alarm mission_result=5 at {frames}f, got {result}")
    elif key in _GROUNDED_COMBAT_DEATH_FLOORS:
        z_lo, z_hi = _GROUNDED_COMBAT_DEATH_FLOORS[key]
        if not grounded:
            errs.append(f"{name}: ungrounded at z={z} vz={vz:.0f}")
        if not (z_lo <= z <= z_hi):
            errs.append(f"{name}: expected grounded on floor [{z_lo}, {z_hi}], got z={z}")
    else:
        if not grounded:
            errs.append(f"{name}: ungrounded at z={z} vz={vz:.0f}")
        if hp <= 0:
            errs.append(f"{name}: died while idle (hp={hp}, z={z}, result={result})")
        if result != 0:
            errs.append(f"{name}: unexpected mission_result={result} (hp={hp}, z={z})")

    return errs


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("openoutwars", help="Path to openoutwars executable")
    parser.add_argument("game_dir", type=Path, help="Path to read-only Outwars game directory")
    parser.add_argument("frames", nargs="?", type=int, default=900, help="Frames to step (default: 900)")
    parser.add_argument("--seed", type=int, default=42, help="Deterministic RNG seed (default: 42)")
    parser.add_argument(
        "--check",
        action="store_true",
        help="Exit non-zero if any mission falls, exits .MIS Z bounds, or diverges from expected idle outcome",
    )
    args = parser.parse_args(argv)

    missions = discover_missions(args.game_dir)
    if not missions:
        print(f"error: no .mis files found under {args.game_dir}/misn or netmisn", file=sys.stderr)
        return 2

    failures: list[str] = []
    for name, mis_path in missions:
        a = run_mission(args.openoutwars, args.game_dir, name, 1, args.seed)["player"]
        b = run_mission(args.openoutwars, args.game_dir, name, args.frames, args.seed)
        p = b["player"]
        vz = p["vel"][2] if "vel" in p and len(p["vel"]) >= 3 else 0.0
        glider = bool(p.get("glider_active", False))
        print(
            f"{name} z {a['pos'][2]} -> {p['pos'][2]} "
            f"result {b['mission_result']} hp {p['hp']} "
            f"grounded {p['grounded']} vz {vz:.0f}"
            + (" glider" if glider else "")
        )
        if args.check:
            failures.extend(check_mission_outcome(name, mis_path, b, args.frames))

    if args.check and failures:
        print(f"\nFAIL ({len(failures)}/{len(missions)}):", file=sys.stderr)
        for f in failures:
            print(f"  - {f}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
