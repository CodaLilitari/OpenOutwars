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


def attached(exe: Path, mission: str, unit: int, member: int = 0) -> tuple[eul.Emu, int]:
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
    return em, em.r32(0x71B878 + (first + member) * 4)


def escort_slots(exe: Path) -> None:
    """Check the first escort's weapon assignments from the real entity loader."""
    for mission, slots in (("rag02", (0, 4, 5, -1)), ("oasis6", (0, 1, -1, -1)),
                           ("Anub01", (0, 16, 5, -1)), ("ANUB03", (0, 1, 3, -1))):
        em, mates = eul.load_mission(exe, exe.parent / "misn" / (mission + ".mis"),
                                     1, limit=5_000_000, direct_loadout=True)
        expected = [(weapon, slot) for slot, weapon in enumerate(slots)]
        assert mates and em.weapon_calls[:4] == expected, (mission, em.weapon_calls[:4])
        print(mission, "escort weapons", slots)


def rifles(exe: Path, hold: bool = False) -> None:
    em, actor = attached(exe, "Mik01.mis", 2) if hold else attached(exe, "oasis6.mis", 0)
    visual = em.r32(actor + 4)
    target = em.alloc(12)
    em.w32(actor + 0x158, target)
    aim = (-4000, -1000, 96) if hold else (0, 4000, 96)
    em.mu.mem_write(target, struct.pack("<3i", *aim))
    em.mu.mem_write(actor + 0x24, struct.pack("<3i3h", 0, 0, 96, 0, 0, -1036 if hold else 0))
    em.call(0x4C5DB0, actor + 0x30, visual + 0xB4, limit=5000)
    if hold:
        em.mu.mem_write(actor + 0x34, struct.pack("<h", -1084))
    em.call(0x49DF20, actor + 0x194, actor + 36, target, limit=5000)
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
    if hold:
        checks = ((0x9362BF2F, (0, (-129, 13, 112), (-7561, -2602, -75)), 115, 6, 0xB5880A41, None),)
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
        if after_motion is None:
            print("Matched Hold marine pulse shot with pre-turn muzzle orientation")
            return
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


def primary_slots(exe: Path) -> None:
    """Isolate the +0x24 weapon slot. Intercept the projectile pool insertion."""
    cases = (
        ("Mik01.mis", 16, 0, 11200, 12, 15),
        ("Mik01.mis", 15, 21, 12800, 12, 30),
        ("Mik01.mis", 7, 27, 32000, 3, 90),
        ("Mik01.mis", 13, 20, 12800, 12, 90),
        ("ANUB03.mis", 10, 25, 32000, 1, 224),
        ("ANUB03.mis", 11, 23, 22400, 2, 240),
        ("ANUB03.mis", 13, 26, 32000, 4, 180),
    )
    for mission, unit, weapon, reach, capacity, cd in cases:
        em, actor = attached(exe, mission, unit)
        visual, target = em.r32(actor + 4), em.alloc(12)
        if (em.r32(actor + 0x58), em.r32(actor + 0x64) & 0xffff) != (weapon, capacity):
            raise ValueError(f"Unexpected primary slot on {mission} squad {unit}")
        slot = em.r32(em.r32(actor + 0x3C) + 0x24)
        em.mu.mem_write(actor + 36, struct.pack("<3i3h", 0, 0, 0, 0, 0, 2048))
        em.call(0x4C5DB0, actor + 0x30, visual + 0xB4, limit=5000)
        em.w32(actor + 0x158, target)
        em.w32(actor + (0x1AC if weapon in (0, 21) else 0x1D4), 1)
        if weapon:
            em.w32(actor + (0x198 if weapon == 21 else 0x19C), 1)
        shots = []

        def record() -> None:
            p = em.mu.reg_read(UC_X86_REG_EAX)
            shots.append((em.r32(p + 44) & 0xffff, struct.unpack("<6i", em.mu.mem_read(p + 4, 24))))
            em._ret(0xffffffff if reject else 0, 0)

        em.stubs[0x4AA084] = record
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=0x4AA084, end=0x4AA084)
        for distance, reject in ((reach + 1, False), (reach, False),
                                 (reach - 1, False), (reach - 1, True)):
            em.mu.mem_write(target, struct.pack("<3i", 0, distance, 0))
            em.mu.mem_write(actor + 0x66, struct.pack("<hh", capacity, 0))
            em.w32(actor + 0x160, 0)
            em.seed = 1
            em.draws.clear()
            shots.clear()
            em.call(slot, actor, 2, limit=10_000)
            fires = distance < reach or (weapon == 21 and distance == reach)
            spread = (30, 0, -63) if weapon else (-26, 0, 62)
            accepted = fires and not reject
            expected = ([(weapon, (0, 0, 96, *spread))] if fires else [],
                        (capacity - int(accepted), cd if accepted else 0),
                        int(bool(weapon)) + 2 * int(fires), 300 if fires else 0)
            got = (shots, struct.unpack("<hh", em.mu.mem_read(actor + 0x66, 4)),
                   len(em.draws), em.r32(actor + 0x160) & 0xffff)
            if got != expected:
                raise ValueError(f"Primary {weapon=} {distance=} {reject=} produced {got}")
    print("Matched 21 primary range checks and seven pool rejections including radar and cooldown")


def abstract_hit(exe: Path) -> None:
    """Supply target and RNG at entry to 0x4119C4, leaving damage and particles live."""
    em, _ = eul.load_mission(exe, exe.parent / "misn" / "Mik01.mis", 0xE8117FF6, limit=3_000_000)
    squads = {em.r32(p + 32) & 255: p for p in
              (0x530014 + i * 232 for i in range(em.r32(0x530010) & 255))}
    shooter, victim = squads[16], squads[15]
    index = em.r32(victim + 60) & 0xffff
    actor = em.r32(0x71B878 + 4 * index)
    em.mu.mem_write(victim + 0x48, struct.pack("<3i", 4288, 30363, 9021))
    em.mu.mem_write(victim + 0x3F, b"\x01")
    em.mu.mem_write(shooter + 0x48, struct.pack("<3i", 7768, 36520, 5472))
    em.mu.mem_write(shooter + 0xDA, struct.pack("<BxH", 1, index))
    for va in (0x438B00, 0x485E2C, 0x4AE6B4):
        em.stubs[va] = lambda: em._ret(0, 0)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    em.mu.mem_write(victim + 0xE0, struct.pack("<h", 30))
    em.seed = 0x4D7A8732
    em.draws.clear()
    em.call(0x4119C4, shooter, limit=10_000)
    got = em.r32(actor + 32) & 0xffff, len(em.draws), em.seed, em.r32(shooter + 0xE4)
    if struct.unpack("<h", em.mu.mem_read(victim + 0xE0, 2))[0] != 0:
        raise ValueError("Abstract hit did not reset the target scan")
    if got != (20, 10, 0x0C892D18, 317):
        raise ValueError(f"Abstract hit produced {got}")
    print("Matched flyer armor, impact draws and post-hit cooldown")


def damage_scan(exe: Path) -> None:
    """Mik01 tick 136 entry seed and the struck member, without projectile travel."""
    em, actor = attached(exe, "Mik01.mis", 3, 3)
    squad = 0x530014 + 232 * em.r32(actor + 0x14C)
    for va in (0x438B00, 0x485E2C, 0x4AE6B4):
        em.stubs[va] = lambda: em._ret(0, 0)
        em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
    em.mu.mem_write(squad + 0xE0, struct.pack("<h", 30))
    em.seed = 0xE5DEA51E
    em.call(em.r32(em.r32(actor + 0x3C) + 8), actor, 0, 3, 1, stack=[em.alloc(8)], limit=50_000)
    got = (em.r32(actor + 32) & 0xffff, len(em.draws), em.seed, em.r32(squad + 0xE0) & 0xffff)
    if got != (5, 7, 0x44C55691, 0):
        raise ValueError(f"Laborer hit produced {got}")
    print("Matched laborer hit, seven draws and squad scan reset")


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


def floor_checks(exe: Path) -> None:
    """Isolate the incoming floor gate, then the actual damage and shatter draws."""
    vectors = (6, 30, 13, 6, -30, 23, -6, 30, 23, -6, -30, 39,
               2, 27, 32, 2, -27, 34, -2, 27, 41, -2, -27, 43)
    for z, mode, model, hp, draws, end in (
        (-3200, 2, False, 8, 0, 1),
        (-3436, 1, False, 8, 0, 1),
        (-3436, 2, False, 0, 1, 0x41C67EA6),
        (-3436, 2, True, 0, 13, 0x237C228A),
    ):
        em, actor = attached(exe, "Mik01.mis", 27, 1)
        visual = em.r32(actor + 4)
        eul.set_frame(em, 55, 2, 33333)
        em.w32(0x9FF620 + 0x3BA0, (-100) & 0xFFFFFFFF)
        em.mu.mem_write(0x9FF620 + 0x3BA9, bytes([mode]))
        em.w32(actor + 0x2C, z & 0xFFFFFFFF)
        em.w32(actor + 0x1A0, 8)
        em.w32(visual + 12, 1)
        if model:
            em.w32(visual + 0x160, em.alloc(0x300))
            em.w32(0x12D7780, em.alloc(0x300))
            em.w32(0x12D777C, em.alloc(0x300))
        # Suppress geometry collection, world lookup, audio output and
        # the three living-actor callbacks following the floor test.
        vtable = em.r32(actor + 0x3C)
        callbacks = {em.r32(vtable + off) for off in (0x18, 0x20, 0x24)}
        for va in callbacks | {0x4DF6CC, 0x4E32A0, 0x4AE6B4}:
            em.stubs[va] = lambda: em._ret(0, 0)
            em.mu.hook_add(eul.UC_HOOK_CODE, em._stub, begin=va, end=va)
        em.seed = 1
        em.call(0x448740, actor, 2, limit=150_000)
        got = em.r32(actor + 32) & 0xFFFF, len(em.draws), em.seed
        if got != (hp, draws, end) or (hp and em.i32(actor + 44) != -3200):
            raise ValueError(f"Floor {z} mode {mode}, model {model} produced {got}")
        if not hp and em.draws[-1][0] != 0x4487F9:
            raise ValueError("Expected the final HP loss roll after death")
        if model and struct.unpack("<24i", em.mu.mem_read(0x12D7794, 96)) != vectors:
            raise ValueError("Unexpected shatter velocities")
    print("Matched four floor cases, eight fragment velocities and the HP loss roll")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path)
    exe = eul.checked_exe(ap.parse_args().game_dir)
    escort_slots(exe)
    rifles(exe)
    rifles(exe, hold=True)
    primary_slots(exe)
    abstract_hit(exe)
    floor_checks(exe)
    ricochets(exe)
    damage(exe)
    damage_scan(exe)


if __name__ == "__main__":
    main()
