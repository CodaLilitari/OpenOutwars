#!/usr/bin/env python3
"""Check two rag02 marine contacts in the GOG 1.0 collision code using Unicorn 2.x.

Isolate one live part with a supplied pose. The full game can update shared
joints between frames. These probes do not simulate the animation scheduler.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

import emulate_unit_load as eul
from emulate_player_posture import MOTION_HASH
import ff_tool


UNITS_HASH = "43409802f6f4651cd122c2a493c4b41f8c1960fd20a5706d24f3422333f323d5"
TRACE = Path(__file__).resolve().parents[1] / "traces" / "original" / "rag02_idle.owtr"
WALK_PROBES = ((0, 0, 128), (-96, -32, 0), (96, -32, 0), (0, 96, 32),
               (0, 0, -96), (0, 0, -192))


def member(data: bytes, key: str) -> bytes:
    for name, start, length in ff_tool.read_table(data):
        if name == key:
            return data[start:start + length]
    raise ValueError(f"Missing {key}")


def contact(em: eul.Emu, dpc: bytes, motion: bytes | None, tick: int, yaw: int) -> list:
    """Run part_collide_world with one marine and no terrain, using the previous OWTR row."""
    def words(address, *values):
        em.mu.mem_write(address, struct.pack(f"<{len(values)}i", *values))

    def matrix(angles, dst):
        em.mu.mem_write(scratch, struct.pack("<4h", *angles, 0))
        em.call(0x4C5DB0, scratch, dst, limit=10_000)

    rows = [row for row in TRACE.read_text().splitlines() if row.startswith("T ")]
    head, _, units, *_ = rows[tick - 1].split("|")
    fields = head.split()
    x, y, z, player_yaw, pitch, roll = map(int, fields[7:13])
    mate = units.strip().split(";", 1)[0].split(",")
    if int(fields[1]) != tick - 1 or mate[0] != "0":
        raise ValueError("Expected the previous player and wingman positions")

    # Map the verified model at its authored base so its node links remain valid.
    base, shift, table = struct.unpack_from("<3I", dpc, 12)
    lo = base & ~4095
    em.mu.mem_map(lo, (base + len(dpc) - lo + 4095) & ~4095)
    em.mu.mem_write(base, dpc)
    root = em.r32(table + 4)
    node = root
    for op, off in ((1, 24), (12, 8), (1, 28), (5, 56)):
        if em.r32(node) & 255 != op:
            raise ValueError("Unexpected assault suit hierarchy")
        node = em.r32(node + off)
    if em.r32(node) & 255 != 5 or em.r32(node + 52) & 65535 != 1:
        raise ValueError("Expected rotation joint 1")

    part, marine, hits = (em.alloc(1024) for _ in range(3))
    previous, scratch = em.alloc(64), em.alloc(64)
    em.w32(0x52D2B8, shift)
    em.w32(0x135304C, em.alloc(0x8000))  # hierarchy stack
    em.w32(0xF90014, marine)
    em.w32(0xF90018, em.alloc(512))  # empty world
    words(marine + 12, 1, 1)
    em.w32(marine + 0x160, root)
    words(marine + 0xEC, *map(int, mate[1:4]))
    matrix((0, 0, yaw), marine + 0xB4)
    if motion is None:
        matrix((0, 0, 0), node + 4)
        words(node + 40, 0, 0, 0)
    else:
        rx, ry, rz = struct.unpack_from("<3h", motion, 4)
        matrix(struct.unpack_from("<3h", motion, 12), node + 4)
        words(node + 40, rx, int(ry - 578.56), rz)

    words(part + 0xEC, x, y, z, len(WALK_PROBES))
    words(previous, x, y, z + 32)
    matrix((pitch, roll, player_yaw), part + 0xB4)
    for index, probe in enumerate(WALK_PROBES):
        em.mu.mem_write(part + 0xFC + index * 8, struct.pack("<3h", *probe))
    em.call(0x4EAFF0, part, hits, 0, part + 0xB4, stack=(previous,), limit=150_000)
    # Run the original walking contact filter separately, with its hit
    # array at ESP. Preserve the raw records to check rejected normals too.
    filtered = em.alloc(1024)
    em.mu.mem_write(filtered, bytes(em.mu.mem_read(hits, len(WALK_PROBES) * 32)))
    em.mu.reg_write(eul.UC_X86_REG_ESP, filtered)
    em.mu.reg_write(eul.UC_X86_REG_EBP, part)  # byte +5 = walking
    em.mu.emu_start(0x4306C1, 0x43073D, count=100)
    if em.mu.reg_read(eul.UC_X86_REG_EIP) != 0x43073D:
        raise RuntimeError("Player normal filter did not finish")
    result = []
    for idx in range(len(WALK_PROBES)):
        address = hits + idx * 32
        if em.r32(address + 4):
            em.call(0x431734, scratch, hits, idx, limit=500)
            push = struct.unpack("<3i", em.mu.mem_read(scratch, 12))
            nz, depth = struct.unpack("<2i", em.mu.mem_read(address + 16, 8))
            kept = bool(em.r32(filtered + idx * 32 + 4))
            result.append((idx, nz, depth, push, kept))
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    game = parser.parse_args().game_dir
    exe = eul.checked_exe(game)
    suit = member(eul.checked_file(game, "units.ff", UNITS_HASH).read_bytes(), "assault_fa.dpc")
    motions = eul.checked_file(game, "motion.ff", MOTION_HASH).read_bytes()
    # Previous visual yaw from the GOG observer. The model root uses a
    # different orientation from the actor after turning during movement.
    print("Each raw contact lists probe, normal Z, depth, push and whether it survives filtering.")
    positions = [tuple(map(int, row.split()[7:9])) for row in TRACE.read_text().splitlines()
                 if row.startswith("T ")]
    for tick, yaw, name, expected in (
        (1, -1707, None, [(4, 0, 23, (-12, -20, 0), True)]),
        (1, -1707, "fwait7.mc", [(4, 1452, 2, (0, 1, -1), False)]),
        (1, -1707, "fstand1.mc", [(4, 1452, 2, (0, 1, -1), False)]),
        (5, -1515, "frun2.mc", [(2, 1359, 17, (-2, -16, -6), True)]),
    ):
        motion = member(motions, name) if name else None
        got = contact(eul.Emu(exe), suit, motion, tick, yaw)
        if got != expected:
            raise ValueError(f"Isolated tick {tick} {name} got {got}, expected {expected}")
        print(f"Isolated tick {tick} {name or 'identity'} contacts {got}")
        # mission.c walking probes 0..3 apply both the separation and
        # an arithmetic shift of the push in the same update. Feet only
        # separate. The alternate shared player root is a negative control.
        probe, _, _, push, kept = got[0]
        if kept:
            xy = tuple(x + (x >> 8 if probe < 4 else 0) for x in push[:2])
            delta = tuple(x - y for x, y in zip(positions[tick], positions[tick - 1]))
            if xy != delta:
                raise ValueError(f"Tick {tick} player XY delta {xy} differs from {delta}")
            print(f"Tick {tick} separation plus impulse matches player XY change {xy}")


if __name__ == "__main__":
    main()
