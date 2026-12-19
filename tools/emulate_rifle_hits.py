#!/usr/bin/env python3
"""Check rifle decisions and defender damage with GOG 1.0 under Unicorn 2.x.

Read-only. The shooter and target use synthetic coordinates. Projectile pool
insertion and notification callbacks are isolated from the arithmetic tests.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

import emulate_unit_load as eul
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EDX


def attached(exe: Path, mission: str, unit: int) -> tuple[eul.Emu, int]:
    em, _ = eul.load_mission(exe, exe.parent / "misn" / mission, 1, limit=3_000_000)
    squad = 0x530014
    slot, = (i for i in range(em.r32(0x530010) & 255)
             if em.r32(squad + i * 232 + 32) & 255 == unit)
    squad += slot * 232
    first = em.r32(squad + 60) & 0xffff
    em.mu.mem_write(0x533AD4, b"\xff" * 48)
    for i in range(em.r32(squad + 57) & 255):
        em.w32(0x533A14 + 4 * i, em.alloc(0x500))
    em.call(0x41230C, slot, limit=20_000)
    em.draws.clear()
    return em, em.r32(0x71B878 + first * 4)


def rifles(exe: Path) -> None:
    em, actor = attached(exe, "oasis6.mis", 0)
    visual = em.r32(actor + 4)
    target = em.alloc(12)
    em.w32(actor + 0x158, target)
    em.mu.mem_write(target, struct.pack("<3i", 0, 4000, 96))
    em.mu.mem_write(actor + 0x24, struct.pack("<3i3h", 0, 0, 96, 0, 0, 0))
    em.call(0x49DF20, actor + 0x194, actor + 36, target, limit=5000)
    em.call(0x4C5DB0, actor + 0x30, visual + 0xB4, limit=5000)
    shots = []

    def record() -> None:
        p = em.mu.reg_read(UC_X86_REG_EAX)
        shots.append((em.r32(p + 44) & 0xffff, struct.unpack("<6i", em.mu.mem_read(p + 4, 24)),
                      em.r32(p + 66) & 0xffff))
        em._ret(0, 0)

    em.stubs[0x4AA084] = record
    em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=0x4AA084, end=0x4AA084)
    # Give 0x49E708 the preceding pose. No motion files are required for
    # the stationary threshold roll with these short, unexpired clips.
    em.mu.mem_write(actor + 0x174, struct.pack("<3i3h", 0, 0, 96, 0, 0, 0))
    em.mu.mem_write(0xF852B4, struct.pack("<h", 2))
    for va in (0x415ACC, 0x414E88, 0x41580C):
        em.stubs[va] = lambda: em._ret(0, 0)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    angles, matrix, vec, out = (em.alloc(n) for n in (8, 36, 12, 12))
    checks = (
        (0x26952A3B, (0, (16, 128, 112), (-356, 7988, 220)), 92, 5, 0xEB313F04, 0xE6433CED),
        (0xF569C83D, (1, (10, 128, 108), (-491, 6378, -147)), 96, 6, 0xC47B9ADF, 0xB94B132C),
        (0x63B1CD32, None, 94, 2, 0x6ADD5400, 0xE7D4F439),
    )
    for seed, expected, delay, draws, end, after_motion in checks:
        em.seed = seed
        em.draws.clear()
        em.call(0x49EB14, actor, 2, limit=50_000)
        shot = None
        if len(shots) > 1:
            raise ValueError('Unexpected second shot')
        if shots:
            gun, desc, speed = shots.pop()
            em.mu.mem_write(angles, struct.pack("<3h", *desc[3:]))
            em.mu.mem_write(vec, struct.pack("<3i", 0, speed, 0))
            em.call(0x4C5DB0, angles, matrix, limit=5000)
            em.call(0x4C6684, matrix, vec, out, limit=5000)
            shot = gun, desc[:3], struct.unpack("<3i", em.mu.mem_read(out, 12))
        got = shot, em.r32(actor + 0x170), len(em.draws), em.seed
        if got != (expected, delay, draws, end):
            raise ValueError(f"Rifle seed {seed:#x} produced {got}")
        em.call(0x49E708, actor, limit=5000)
        if (len(em.draws) != draws + 1 or em.draws[-1][0] != 0x49E8D0
                or em.seed != after_motion):
            raise ValueError(f"Unexpected motion draws for {seed:#x}: {em.draws}")
    print("Matched pulse, automatic and cooldown, including spread and stationary motion")


def ricochets(exe: Path) -> None:
    """Run 0x4A8D28 with a synthetic contact and intercept the sound request."""
    em = eul.Emu(exe)
    projectile, ground = em.alloc(0x48), em.alloc(32)
    sounds = []

    def sound() -> None:
        sounds.append(em.r32(0xFA265C))
        em._ret(0, 0)

    def ray() -> None:
        em.w32(em.mu.reg_read(UC_X86_REG_EDX), oid)
        em._ret(1, 0)

    em.stubs.update({0x436738: lambda: em._ret(0, 0),  # empty actor list
                     0x438070: lambda: em._ret(ground, 0),
                     0x4A8C4C: ray, 0x426674: lambda: em._ret(0, 0),
                     0x4AE6B4: sound})
    for va in (0x436738, 0x438070, 0x4A8C4C, 0x426674, 0x4AE6B4):
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    for gun in (0, 1):
        em.w32(projectile + 0x2C, gun)
        for oid in (None, 1, 2, 3999, 4000, 4499, 4500):
            em.w32(projectile + 8, 0 if oid is None else 32)
            rolls = oid in (None, 1, 4000, 4499)
            for seed, final in ((18, 0x9FF1B3E3), (8, 0x0E32A3A1)):
                sounds.clear()
                em.draws.clear()
                em.seed = seed
                result = em.call(0x4A8D28, projectile, limit=10_000)
                expected = (1, final if rolls else seed, [80] if rolls and seed == 18 else [])
                if (result, em.seed, sounds) != expected:
                    raise ValueError(f"Unexpected impact for {gun=} {oid=} {seed=}")
    print("Matched 28 rifle impacts including sound rolls and world ID boundaries")


def damage(exe: Path) -> None:
    for seed, z, draws, end in ((1, 3040, 2, 0x967EB0E7), (3, 3072, 10, 0xEE2F92F1),
                                 (5, 2976, 7, 0x46B80214)):
        em, actor = attached(exe, "Mik01.mis", 10)
        for va in (0x438B00, 0x485E2C):
            em.stubs[va] = lambda: em._ret(0, 0)
            em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
        em.seed = seed
        em.call(0x4241A0, actor, 0, 3, 1, stack=[em.alloc(8)], limit=50_000)
        got = em.r32(actor + 32) & 0xffff, em.i32(actor + 44), len(em.draws), em.seed
        if got != (16, z, draws, end):
            raise ValueError(f"Defender seed {seed} produced {got}")
    print("Matched three defender hits with zero, two and one particles")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path)
    exe = eul.checked_exe(ap.parse_args().game_dir)
    rifles(exe)
    ricochets(exe)
    damage(exe)


if __name__ == "__main__":
    main()
