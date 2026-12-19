#!/usr/bin/env python3
"""Check ANUB03 squadmate motion and a rag02 short jet turn. Requires Unicorn 2.x.

The retail executable, mission and sine table are read from the supplied GOG
directory. ANUB03 uses the original player's pose and frame delta. The separate jet
probe begins with the previous rag02 position and observed steering inputs,
then varies only the target kind. No game files change.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

import emulate_unit_load as eul

TRACES = Path(__file__).resolve().parents[1] / "traces" / "original"
PLAYER = 0x72365C
MARINE_TICK = 0x49EEC8


def make_marine(exe: Path) -> tuple[eul.Emu, int, int]:
    em, mates = eul.load_mission(exe, exe.parent / "misn" / "ANUB03.mis", 1, limit=3_000_000)
    if mates != 1:
        raise ValueError("Expected one ANUB03 squadmate")

    # Materialize squad zero with one empty visual. The constructor's
    # original goal and the subsequently attached actor position differ.
    em.mu.mem_write(0x533AD4, b"\xff" * 48)
    em.w32(0x533A14, em.alloc(0x500))
    em.call(0x41230C, 0, limit=20_000)
    actor = em.r32(0x71B878)
    if not actor or not em.r32(actor + 4) or em.r32(em.r32(actor + 0x3C) + 0x28) != MARINE_TICK:
        raise ValueError("First live actor is not an attached marine")
    visual = em.alloc(0x400)
    em.w32(PLAYER + 4, visual)

    # Open air. Use the original order, route, actor tick, movement,
    # mode and gravity code. No weapons or skeletal animation in this test.
    ground = em.alloc(40)
    em.w32(ground + 4, -320000)
    ray = em.alloc(256)
    for va, result, pop in ((0x4C8F38, ray, 8), (0x437F04, ground, 0),
                            (0x4E32A0, 0, 0), (0x49EB14, 0, 0), (0x49E708, 0, 0)):
        em.stubs[va] = lambda r=result, n=pop: em._ret(r, n)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    return em, actor, visual


def run(exe: Path, name: str, expected_ticks: int) -> None:
    em, actor, visual = make_marine(exe)
    ticks = 0
    for line in (TRACES / (name + ".owtr")).read_text().splitlines():
        if not line.startswith("T "):
            continue
        head, _, units, *_ = line.split("|")
        fields = head.split()
        if int(fields[1]) != ticks:
            raise ValueError(f"{name} missing tick {ticks}")
        dt = int(fields[2])
        x, y, z, yaw, pitch, roll = map(int, fields[7:13])
        em.mu.mem_write(PLAYER + 0x24, struct.pack("<3i3h", x, y, z, pitch, roll, yaw))
        em.call(0x4C5DB0, PLAYER + 0x30, visual + 0xB4, limit=10_000)
        eul.set_frame(em, ticks, dt, int(fields[3]))
        em.call(MARINE_TICK, actor, dt, limit=60_000)
        got = struct.unpack("<3i", em.mu.mem_read(actor + 0x24, 12))
        unit = units.strip().split(";", 1)[0].split(",")
        if unit[0] != "0":
            raise ValueError(f"{name} missing squad zero at tick {ticks}")
        expected = tuple(map(int, unit[1:4]))
        if got != expected:
            raise ValueError(f"{name} tick {ticks}: {got} != {expected}")
        ticks += 1
    if ticks != expected_ticks:
        raise ValueError(f"{name} expected {expected_ticks} ticks, got {ticks}")
    print(f"{name} matched {ticks}/{ticks} consecutive marine positions")


def short_jet(exe: Path) -> None:
    """Isolate the sight and move calls dispatched at 0x453D3D and 0x453D47."""
    rows = [r for r in (TRACES / "rag02_idle.owtr").read_text().splitlines() if r.startswith("T ")]

    def position(tick, squad):
        entry = rows[tick].split("|")[2].strip().split(";")[squad].split(",")
        if int(entry[0]) != squad:
            raise ValueError(f"Unexpected squad at {tick}")
        return tuple(map(int, entry[1:4]))

    dt, us = map(int, rows[22].split()[2:4])
    for kind in (0, 1):
        em, actor, _ = make_marine(exe)
        for off, value in ((0x240, 1), (0x244, 0), (0x248, 0), (0x1F4, 9), (0x1F8, 24)):
            em.w32(actor + off, value)
        # Same steering goal, previous local velocity and facing in both cases.
        em.mu.mem_write(actor + 0x24, struct.pack("<3i3h", *position(21, 0), 0, 0, -939))
        em.mu.mem_write(actor + 0x194, struct.pack("<3h", 109, 0, 2383))
        em.mu.mem_write(actor + 0x1B0, struct.pack("<3i", 16232, 8005, 37412))
        em.mu.mem_write(actor + 0x1E4, struct.pack("<3i", 34, 31, 0))
        eul.set_frame(em, 22, dt, us)
        em.w32(0xF852B2, dt << 16)  # 0x49EE2A reads the high word
        squad = em.call(0x4117F0, 0, limit=500)
        em.w32(squad + 0xDA, kind)
        target = em.alloc(0x500)
        em.w32(0x64B5E8, 1)
        em.w32(0x64B1DC, target)
        em.mu.mem_write(target + 0x24, struct.pack("<3i", *position(21, 2)))

        # Both em.call invocations start at the same stack depth. The ray
        # return address aliases the short-step divisor at 0x4A1124.
        slot = eul.STACK_TOP - 0x100 - 52
        em.w32(slot, 0)
        em.call(0x49EA18, actor, limit=50_000)
        divisor = em.r32(slot)
        em.call(0x49EE1C, actor, dt, limit=50_000)
        got = struct.unpack("<3i", em.mu.mem_read(actor + 0x24, 12))
        expected = position(22, 0) if kind else (16203, 8066, 37412)
        if divisor != (0x49EAB4 if kind else 0) or got != expected:
            raise ValueError(f"Jet target kind {kind} divisor {divisor:#x} produced {got}")
        print(f"Jet target kind {kind} divisor {divisor:#x} produced {got}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path)
    root = ap.parse_args().game_dir
    exe = eul.checked_exe(root)
    run(exe, "ANUB03_death", 346)
    run(exe, "ANUB03_glider", 500)
    short_jet(exe)


if __name__ == "__main__":
    main()
