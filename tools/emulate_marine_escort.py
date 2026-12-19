#!/usr/bin/env python3
"""Replay the original ANUB03 squadmate tick in isolation. Requires Unicorn 2.x.

The retail executable, mission and sine table are read from the supplied GOG
directory. Only the original player's pose and frame delta drive the marine.
His positions in the recordings are comparison outputs. No game files change.
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import struct

import emulate_unit_load as eul

TRACES = Path(__file__).resolve().parents[1] / "traces" / "original"
EXE_HASH = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"
SIN_HASH = "e62ff1754774e689d4719cdff313deb6c5ec5552da7fd9e569824bd9563f4535"
PLAYER = 0x72365C
MARINE_TICK = 0x49EEC8


def checked_file(folder: Path, name: str, expected: str) -> Path:
    path = folder / name
    if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Expected GOG 1.0 {name}")
    return path


def make_marine(exe: Path) -> tuple[eul.Emu, int, int]:
    data = (exe.parent / "misn" / "ANUB03.mis").read_bytes()
    mates = sum(i >= 0 for i in eul.mis_tool.parse(data)["squadmates"])
    if mates != 1:
        raise ValueError("Expected one ANUB03 squadmate")
    em = eul.Emu(exe)
    buf = em.alloc(len(data) + 16)
    em.mu.mem_write(buf, data)
    em.w32(0x9FF618, buf)
    em.w32(0x9FF61C, len(data))
    em.w32(0xA0462C, mates)
    em.call(eul.LOAD_ENTITIES, limit=3_000_000)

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
        em.mu.mem_write(0x52CEC0, struct.pack("<h", dt))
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


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path)
    root = ap.parse_args().game_dir
    exe = checked_file(root, "outwars.exe", EXE_HASH)
    checked_file(root, "sintab.dat", SIN_HASH)
    run(exe, "ANUB03_death", 346)
    run(exe, "ANUB03_glider", 500)


if __name__ == "__main__":
    main()
