#!/usr/bin/env python3
"""Check flying assassin updates on a local GOG 1.0 installation (Unicorn 2.x).

Only the selected squad runs, in member order, with open air and no target
scan. The load seed, player pose, glider state and delta come from OWTR. Neither
the squad's positions nor the per-tick random states are inputs to the actors.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

import emulate_unit_load as eul

TRACES = Path(__file__).resolve().parents[1] / "traces" / "original"
FLYING_ASSASSIN_TICK = 0x432870
PLAYER = 0x72365C
HP_ROLL = 0x43320A
STEER = [0x4192A3, 0x4192CC, 0x410062, 0x4192FA, 0x410062, 0x419324, 0x410062]


def make_squad(exe: Path, mission: str, index: int, seed: int) -> tuple[eul.Emu, list[int]]:
    em, _ = eul.load_mission(exe, exe.parent / "misn" / (mission + ".mis"), seed, limit=3_000_000)
    slots = range(em.r32(0x530010) & 255)
    slot, = [j for j in slots if em.r32(0x530014 + j * 232 + 0x20) & 255 == index]
    squad = 0x530014 + slot * 232
    count = em.r32(squad + 0x39) & 255
    first = em.r32(squad + 0x3C) & 65535
    if count not in (1, 2) or first + count > em.r32(0x71BC60):
        raise ValueError(f"Unexpected {mission} roster at {index}")
    em.mu.mem_write(0x533AD4, b"\xff" * 48)
    for i in range(count):
        em.w32(0x533A14 + i * 4, em.alloc(0x500))
    em.call(0x41230C, slot, limit=20_000)
    actors = [em.r32(0x71B878 + i * 4) for i in range(first, first + count)]
    for actor in actors:
        if not em.r32(actor + 4) or em.r32(em.r32(actor + 0x3C) + 0x28) != FLYING_ASSASSIN_TICK:
            raise ValueError(f"Expected a materialized flying assassin at {mission} {index}")
        if struct.unpack("<hh", em.mu.mem_read(actor + 0x20, 4)) != (22, 22) or em.i32(actor + 0x19C) != 49:
            raise ValueError(f"Unexpected {mission} HP setup")
    em.w32(PLAYER + 4, em.alloc(0x400))
    ground = em.alloc(40)
    em.w32(ground + 4, -320000)
    for va, result, pop in ((0x4C8F64, em.alloc(256), 12), (0x4C8F38, em.alloc(256), 8),
                            (0x4E32A0, 0, 0), (0x437F04, ground, 0), (0x4AE6B4, 0, 0)):
        em.stubs[va] = lambda r=result, n=pop: em._ret(r, n)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    return em, actors


def check_health(exe: Path) -> None:
    # Vary only remembered HP, current HP and the incoming RNG. Check both
    # sides of each cutoff, no damage, healing, half health and dead actors.
    for previous, hp, sample, flag, remembered, low in (
        (26, 22, 255, 1, 22, 0), (26, 22, 256, 0, 22, 0),
        (27, 22, 895, 1, 22, 0), (27, 22, 896, 0, 22, 0),
        (22, 22, None, 0, 22, 0), (21, 22, None, 0, 21, 0),
        (22, 11, 255, 1, 11, 0), (22, 10, 255, 1, 10, 1),
        (49, 0, None, 0, 49, 0),
    ):
        em, (actor,) = make_squad(exe, "ANUB03", 1, 1)
        em.w32(actor + 0x19C, previous)
        em.mu.mem_write(actor + 0x20, struct.pack("<h", hp))
        em.mu.mem_write(0x52CEC0, struct.pack("<h", 2))
        em.draws.clear()
        if sample is not None:
            em.seed = next(s for s in range(2048)
                           if ((s * 0x41C64E6D + 0x3039) >> 16) & 1023 == sample)
        em.call(FLYING_ASSASSIN_TICK, actor, 2, limit=60_000)
        got = struct.unpack("<iBB", em.mu.mem_read(actor + 0x19C, 6))
        draws = [(va, result & 1023) for va, result in em.draws]
        if got != (remembered, flag, low) or draws != ([] if sample is None else [(HP_ROLL, sample)]):
            raise ValueError(f"HP {previous} -> {hp}, sample {sample}: {got}, {draws}")
    print("Passed nine HP and RNG boundary cases")


def run(exe: Path, name: str, index: int, members: int, depth: int) -> bool:
    lines = (TRACES / (name + ".owtr")).read_text().splitlines()
    header = dict(field.split("=", 1) for field in lines[0].split()[2:])
    mission = name.split("_")[0]
    if header["mission"] != mission:
        raise ValueError(f"Wrong mission in {name}")
    em, actors = make_squad(exe, mission, index, int(header["rng_at_load"], 16))
    if len(actors) != members or em.seed != int(header["rng_after_load"], 16):
        raise ValueError(f"Load mismatch in {name}")
    calls = [[HP_ROLL], [], STEER, [], []]
    if mission == "ANUB03":
        # The second flyer is close enough to pick a flank. Both look at
        # the pilot's wing state, then draw a speed on each hunt update.
        if index == 14:
            calls[2] = [0x481B18, 0x410062, 0x481B64, 0x410062, 0x481BB7, 0x481D34] + STEER
        calls[3:] = [[0x481DBA], [0x481DBA]]
    if mission == "rag02":
        calls = [[HP_ROLL], [], [], [], [0x432F0E]]
    for t in range(depth):
        head, _, units, *_ = lines[t + 1].split("|")
        fields = head.split()
        if fields[:2] != ["T", str(t)]:
            raise ValueError(f"Missing {name} tick {t}")
        dt = int(fields[2])
        x, y, z, yaw, pitch, roll = map(int, fields[7:13])
        em.mu.mem_write(PLAYER + 0x24, struct.pack("<3i3h", x, y, z, pitch, roll, yaw))
        em.mu.mem_write(PLAYER + 0x49, bytes([int(fields[21], 0) & 1]))
        em.call(0x4C5DB0, PLAYER + 0x30, em.r32(PLAYER + 4) + 0xB4, limit=10_000)
        eul.set_frame(em, t, dt, int(fields[3]))
        for actor in actors:
            em.draws.clear()
            em.call(FLYING_ASSASSIN_TICK, actor, dt, limit=60_000)
            if t < len(calls) and [va for va, _ in em.draws] != calls[t]:
                raise ValueError(f"{name} tick {t} draw sites: {em.draws}")
        unit, = [u.split(",") for u in units.strip().split(";") if u.startswith(f"{index},")]
        expected = tuple(map(int, unit[1:4]))
        got = struct.unpack("<3i", em.mu.mem_read(actors[0] + 0x24, 12))
        if got != expected:
            print(f"{name} squad {index} matched {t} ticks, first isolated difference at {t}: {got} != {expected}")
            return False
    print(f"{name} squad {index} matched {depth} ticks")
    return True


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path)
    ap.add_argument("--depth", type=int, default=5, help="compare more ticks until the first difference")
    args = ap.parse_args()
    if not 5 <= args.depth <= 346:
        ap.error("depth must cover the five test ticks and fit the shortest recording (346)")
    exe = eul.checked_exe(args.game_dir)
    check_health(exe)
    matched = True
    for name, index, members in (("ANUB03_death", 1, 1), ("ANUB03_glider", 1, 1),
                                 ("ANUB03_death", 14, 1), ("ANUB03_glider", 14, 1),
                                 ("rag02_idle", 3, 1), ("Mik01_route", 15, 2)):
        if not run(exe, name, index, members, args.depth):
            matched = False
    if not matched:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
