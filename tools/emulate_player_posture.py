#!/usr/bin/env python3
"""Check player idle timing and random draws in GOG 1.0 under Unicorn 2.x.

Supply motion.ff frame counts, zero root poses and no keyboard input. The
executable performs the initial motion start, posture selection, loop/end
tests, subsequent starts and motion advances. No rendering or sound output.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

import emulate_unit_load as eul
import ff_tool
import mc_tool

MOTION_HASH = "c243139b2ba93ad8b19f26e564b2081977718209461834ec86b65d2872162aee"


def probe(exe: Path, frames: list[int], sex: int, airborne: bool, clearance: int,
          long_idle: bool = False) -> list[tuple[int, int, int, int]]:
    em = eul.Emu(exe)
    body = em.alloc(0x600)
    pool = em.alloc(max(frames) * 19 * 8)
    for va in (0x4CDC84, 0x487A10):  # no debug key, discard voice playback
        em.stubs[va] = lambda: em._ret(0, 0)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    for slot, count in enumerate(frames):
        motion = 0x533B0C + slot * 0x308 + sex * 0x184
        loop = slot < 15 and slot not in (3, 10, 12)
        em.mu.mem_write(motion + 0x168, struct.pack("<7I", count, 2, 19, pool, 2, loop, 2 * count - 1))
    em.mu.mem_write(body + 2, bytes([sex]))
    em.mu.mem_write(body + 0x19, bytes([airborne]))
    em.mu.mem_write(body + 0x24C, bytes([24, 24]))
    em.w32(body + 0x2EC, clearance)
    em.w32(0x643260, 5 if long_idle else 0)
    em.call(0x414E5C, body + 0x10C, sex, limit=5000)
    results = []
    for tick, (dt_us, seed) in enumerate(((0, 0xC89CFBA1), (39361, 0xEAD68E80), (32259, 0x8D12835B))):
        eul.set_frame(em, tick, 2, dt_us)
        em.seed = seed
        em.draws.clear()
        elapsed = (7198 if long_idle else 2) + 2 * tick
        em.mu.mem_write(body + 0x64, struct.pack("<H", elapsed))
        em.call(0x416434, body, limit=5000)
        results.append((em.r32(body + 0x24C) & 255, em.r32(body + 0x66) & 65535,
                        len(em.draws), em.seed))
        em.call(0x41580C, body + 0x10C, 2, limit=5000)
    return results


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    game = parser.parse_args().game_dir
    exe = eul.checked_exe(game)
    archive = eul.checked_file(game, "motion.ff", MOTION_HASH).read_bytes()
    counts = {name: struct.unpack_from("<I", archive, start)[0]
              for name, start, _ in ff_tool.read_table(archive)}
    motions = mc_tool.motion_sets(exe.read_bytes())
    for sex in (0, 1):
        frames = [counts[names[sex]] for names in motions]
        for air, clearance in ((False, 524), (True, 160), (True, 161), (True, 524)):
            expected = [(24, 0, 0, 0xC89CFBA1), (24, 0, 0, 0xEAD68E80), (24, 0, 0, 0x8D12835B)]
            if air and clearance > 160:
                expected = [(11, 0, 0, 0xC89CFBA1), (22, 647, 3, 0xD5DCE85F), (11, 647, 0, 0x8D12835B)]
            actual = probe(exe, frames, sex, air, clearance)
            if actual != expected:
                raise ValueError(f"set {sex}, airborne {air}, clearance {clearance}: {actual}")
        second = probe(exe, frames, sex, True, 524, long_idle=True)[1]
        if second != ((28, 7843, 3, 0xD5DCE85F) if sex else (28, 7717, 4, 0x365612AC)):
            raise ValueError(f"set {sex}, long idle: {second}")
    print("Matched eight posture sequences and both long-idle voice branches")


if __name__ == "__main__":
    main()
