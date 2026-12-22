#!/usr/bin/env python3
"""Run the player's lock on a target in outwars.exe under emulation and print a golden.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_target_lock.py EXE > tests/phase4/target_lock_golden.h
    python3 tools/emulate_target_lock.py EXE --rows

A part of player_local_actions_tick (0x46F6AD to 0x46FBB0) keeps the player's
target or finds him another, twice in each frame: with the key for it by
0x436390, and else by itself (auto_target_scan, 0x436554). This runs that part
on scenes of twenty frames. Up to twelve actors stand around him, many of them
near the middle of his view, and move, and so does he. How well each can be
seen, and now and then just barely, whether something is in the way, the
sensors, his keys and his death come and go. tests/phase4/test_target_lock.c
makes the same scenes from the same seed.

A record has whom he has as his target, whether that is by the key, whether his
weapon reaches so far (the colour of the reticle), the sounds, and what was
asked of the world. The header holds the hash of all. --rows prints them.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import emulate_unit_load as eul  # noqa: E402
from emulate_laborer_rules import ScenePicks, fnv  # noqa: E402
from emulate_marines import mix  # noqa: E402
from emulate_projectiles import flat, i32, stub  # noqa: E402

SCENES, FRAMES, ACTORS = 1000, 20, 12
PERCENTS = (100, 100, 100, 50, 25, 200, 1000)   # of the signatures: the mission's
COVERS = (0, 0, 1, 4)                           # looks in eight that something is in the way of
NEAR = (900, 3000, 6000, 12000, 20000, 30000)   # the last is for a scene about the lock's range
RANGES = (300, 2000, 20000, 64000)              # of a weapon

PLAYER, TABLE, COUNT = 0x72365C, 0x64B1DC, 0x64B5E8
FIRST, LAST = 0x46F6AD, 0x4ADD90                # until the reticle's colour is set (reticle_state_set)
SCALE, SOUND = 0x748508, 0xFA265C
TARGET, ACTOR, LOCKED, DEAD, SENSORS = 0x45F4, 0x45F6, 0x460B, 0x4610, 0x4624
LOCK_KEY, UNLOCK_KEY = 0x40, 0x41


# ---- the scenes ------------------------------------------------------------

def place(g: ScenePicks, near: int) -> list[int]:
    """Where an actor is, as he sees it: across, ahead and up. The order of the
    draws is test_target_lock.c's (pick_place)."""
    ahead = g.pick(near) if near != NEAR[-1] else 32 * 2000 + g.span(3000)
    ahead = ahead * g.of(1, 1, 1, -1) + g.pick(4)
    wide = g.of(abs(ahead) // 25 + 2, abs(ahead) // 12 + 2, abs(ahead) // 8 + 2, near)
    across = g.span(wide)
    return [across, ahead, g.span(wide) - (across if g.pick(2) else 0)]


def scene(g: ScenePicks) -> dict:
    s = {"count": g.pick(ACTORS + 1), "percent": g.of(*PERCENTS), "cover": g.of(*COVERS), "salt": g.pick(0x8000)}
    s["from"] = [g.span(16000), g.span(16000), g.span(4000)]
    s["ang"] = [g.span(500), g.span(200), g.span(2047)]
    s["sensors"], s["reach"], s["keys"] = int(g.pick(6) == 0), g.of(*RANGES), int(g.pick(2) == 0)
    near = g.of(*NEAR)
    s["actors"] = [{"there": int(g.pick(10) != 0), "alive": int(g.pick(8) != 0), "side": g.of(1, 1, 1, 1, 0, 2),
                    "signature": g.pick(1200), "turret": int(g.pick(6) == 0), "at": place(g, near)}
                   for _ in range(ACTORS)]
    return s


def changes(g: ScenePicks, s: dict) -> dict:
    """What happens before a frame, drawn as test_target_lock.c does (pick_changes)."""
    c = {"turn": [g.span(5), 0, g.span(g.of(4, 4, 4, 100))], "go": [g.span(60), g.span(60), g.span(20)]}
    c["key"], c["unkey"], c["dead"] = int(g.pick(5) == 0), int(g.pick(4) == 0), int(g.pick(25) == 0)
    if not s["keys"]:                   # in half of the scenes he leaves it to itself
        c["key"] = 0
    c["who"], c["what"], c["signature"] = g.pick(ACTORS), g.pick(8), g.pick(1200)
    c["to"] = [g.span(400), g.span(400), g.span(100)]
    c["sensors"] = g.pick(30) == 0
    return c


# ---- the original ----------------------------------------------------------

class Lock:
    def __init__(self, exe: Path) -> None:
        self.emu = emu = eul.Emu(exe)
        self.r = emu.mu.reg_read
        self.look, self.hit, self.given, self.out = emu.alloc(0x200), emu.alloc(64), emu.alloc(16), emu.alloc(16)
        self.bodies = [emu.alloc(0x200) for _ in range(ACTORS)]
        self.vtable, alive = emu.alloc(0x40), emu.alloc(16)
        emu.mu.mem_write(alive, b"\xc3")
        emu.w32(self.vtable + 4, alive)
        self.calls: list[int] = []
        self.sounds: list[int] = []
        self.reach = 0
        stub(emu, alive, self.alive)
        stub(emu, 0x4C8F38, self.ray, 8)
        stub(emu, 0x4CDC84, self.key)
        stub(emu, 0x4AE6B4, self.sound)
        for va in (0x43E598, 0x441340, 0x474CC0, 0x4556F8):  # the marker, the reticle's place, no network
            stub(emu, va, 0)
        stub(emu, 0x4373F4, 0)
        emu.stubs[LAST] = self.stop
        emu.mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=LAST, end=LAST)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def alive(self) -> int:
        return self.s["actors"][self.bodies.index(self.r(eul.UC_X86_REG_EAX))]["alive"]

    def ray(self) -> int:
        a, b = self.get(self.r(eul.UC_X86_REG_EBX), "<3i"), self.get(self.r(eul.UC_X86_REG_ECX), "<3i")
        h = mix(*a, *b, self.s["salt"])
        self.calls += [1, h]
        self.put(self.hit, "<I", int(h % 8 < self.s["cover"]))
        return self.hit

    def key(self) -> int:
        return {LOCK_KEY: self.c["key"], UNLOCK_KEY: self.c["unkey"]}[self.r(eul.UC_X86_REG_EAX)]

    def sound(self) -> int:
        self.sounds.append(self.emu.r32(SOUND))
        return 0

    def stop(self) -> None:
        self.reach = self.r(eul.UC_X86_REG_EDX) & 255
        self.emu.mu.emu_stop()

    def world(self, at: list[int]) -> list[int]:
        """a place that he sees there"""
        self.put(self.given, "<3i", *at)
        self.emu.call(0x4C6684, eax=self.look + 0xB4, edx=self.given, ebx=self.out)    # mat3_mul_vec_t
        return [p + v for p, v in zip(self.s["from"], self.get(self.out, "<3i"))]

    def turn(self) -> None:
        self.put(self.given, "<3h", *self.s["ang"])
        self.emu.call(0x4C5DB0, eax=self.given, edx=self.look + 0xB4)

    def begin(self, s: dict) -> None:
        self.s, emu = s, self.emu
        emu.mu.mem_write(PLAYER, b"\0" * 0x48E4)
        self.turn()
        for i, a in enumerate(s["actors"]):
            a["pos"] = self.world(a["at"])
            self.put(self.bodies[i], "<I", 2)
            emu.w32(self.bodies[i] + 0x3C, self.vtable)
            emu.w32(TABLE + 4 * i, self.bodies[i])
        emu.w32(COUNT, s["count"])
        emu.w32(SCALE, s["percent"])
        self.put(PLAYER + 0x45F2, "<h", 2000)
        self.put(PLAYER + 0x40C + 0x14, "<i", s["reach"])

    def frame(self, c: dict) -> list[int]:
        s, self.c, emu = self.s, c, self.emu
        self.calls, self.sounds = [], []
        s["ang"] = [a + t for a, t in zip(s["ang"], c["turn"])]
        s["from"] = [p + v for p, v in zip(s["from"], c["go"])]
        s["sensors"] ^= int(c["sensors"])
        self.turn()
        a = s["actors"][c["who"]]
        if c["what"] == 0:
            a["there"] ^= 1
        elif c["what"] == 1:
            a["alive"] ^= 1
        elif c["what"] == 2:
            a["signature"] = c["signature"]
        elif c["what"] == 3:            # he can just be seen, or just not
            away = max(abs(p - v) for p, v in zip(a["pos"], s["from"])) // 32
            a["signature"] = max(min(away, 32000) - c["signature"] % 3, 0)
        else:
            a["pos"] = [p + v for p, v in zip(a["pos"], c["to"])]
        for body, a in zip(self.bodies, s["actors"]):
            self.put(body + 0x10, "<Bxh", a["there"], a["signature"])
            self.put(body + 0x18, "<i", a["side"])
            self.put(body + 0x24, "<3i", *a["pos"])
            self.put(body + 0x14A, "<H", 0x44C if a["turret"] else 1020)
        self.put(PLAYER + 0x298, "<3i", *s["from"])
        self.put(PLAYER + SENSORS, "<i", 100 * s["sensors"])
        self.put(PLAYER + DEAD, "<h", 60 * c["dead"])
        base = eul.STACK_TOP - 0x2000
        self.put(base + 0x1A, "<i", 0)          # his slot
        emu.w32(base + 0x32, self.look)
        mu = emu.mu
        for reg, v in ((eul.UC_X86_REG_EBP, base), (eul.UC_X86_REG_ESP, base - 0x400), (eul.UC_X86_REG_ECX, 0),
                       (eul.UC_X86_REG_EDX, PLAYER)):
            mu.reg_write(reg, v)
        self.reach = -1
        mu.emu_start(FIRST, eul.SENTINEL, count=5_000_000)
        if self.reach < 0:
            raise RuntimeError("the lock's part did not come to its end")
        found, actor = self.get(PLAYER + TARGET, "<Bxh")
        out = [found, actor if found else -1, *self.get(PLAYER + LOCKED, "<B"), self.reach]
        return out + [len(self.sounds), i32(mix(*self.sounds)), len(self.calls) // 2, i32(mix(*self.calls))]


def records(m: Lock) -> list[list[int]]:
    g, out = ScenePicks(), []
    for _ in range(SCENES):
        s = scene(g)
        m.begin(s)
        out += [m.frame(changes(g, s)) for _ in range(FRAMES)]
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", action="store_true", help="print every record")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_target_lock: needs the unicorn Python package", file=sys.stderr)
        return 2
    rows = records(Lock(args.exe))
    if args.rows:
        for i, rec in enumerate(rows):
            print("lock", i, *rec)
        return 0
    print("/* Generated by tools/emulate_target_lock.py from GOG 1.00 outwars.exe: the hash of the")
    print(" * records of the player's lock on a target. */")
    for name in ("SCENES", "FRAMES", "ACTORS"):
        print(f"#define {name} {globals()[name]}")
    print(f"static const uint32_t lock_golden = 0x{fnv(flat(rows)):08X}u;")
    return 0


if __name__ == "__main__":
    sys.exit(main())
