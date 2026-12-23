#!/usr/bin/env python3
"""Run the Hydran steering object of outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_steering.py EXE [--rows]

The steering object (actor +0x18C, docs/reverse-engineering.md#the-steering)
is built as hydran_setup builds the laborer's: its constructor (0x417FE8)
on a body, its vtable's init (0x418138), the margin 0x80 (0x418230), and
turned on (+0x2C). Then a scripted run of SEGMENTS: each tick sets the mode
(0x4182AC), the target (+0x34), the frame's 70 Hz ticks (0x52CEC0), the
body's position, angles and saved position, what the probe ray (0x4C8F64)
and the ground test (0x437F04) answer, calls the tick (vtable +0xC,
0x4182D8) and the heading (vtable +8, 0x418240), and records the object.

The script draws its inputs from its own generator (SCRIPT_SEED, the
classic x * 1103515245 + 12345), not from the game's rand(), which only
the object draws from (seed STEER_SEED). tests/phase4/test_hy_steer.c runs
the same script on the port; this tool prints what it must give: a hash of
every tick's record and the whole record every SNAP_EVERY ticks. --rows
prints every tick's record instead, for finding where a change diverges.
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

STEER_SEED = 0x2468ACE1
SCRIPT_SEED = 0x00C0FFEE
SNAP_EVERY = 25
TARGETS = ((16000, 26000, 500), (16000 + 0x9000, 26000 + 0x9000, 500))
START = (10000, 20000, 500)

# ticks, mode, target (0 none, 1 near, 2 far), ray, ground, move, speed,
# dt set, saved (0 near, 1 far), poke
RAY_CLEAR, RAY_WALL, RAY_FLOOR, RAY_HF, RAY_MIX = range(5)
GR_FLAT, GR_DROP, GR_STEEP, GR_EDGE = range(4)
MV_STILL, MV_JITTER, MV_TARGET, MV_WANDER = range(4)
PK_NONE, PK_CLIFF, PK_RESET, PK_OFF = range(4)
SEGMENTS = (
    (40, 0, 1, RAY_CLEAR, GR_FLAT, MV_TARGET, 24, 0, 0, PK_NONE),
    (70, 0, 1, RAY_MIX, GR_FLAT, MV_TARGET, 24, 0, 0, PK_NONE),
    (140, 0, 1, RAY_WALL, GR_FLAT, MV_STILL, 0, 0, 0, PK_NONE),
    (110, 0, 1, RAY_WALL, GR_FLAT, MV_STILL, 0, 0, 0, PK_NONE),
    (40, 0, 1, RAY_CLEAR, GR_DROP, MV_JITTER, 0, 0, 0, PK_CLIFF),
    (30, 0, 1, RAY_CLEAR, GR_STEEP, MV_JITTER, 0, 0, 0, PK_NONE),
    (20, 0, 1, RAY_CLEAR, GR_EDGE, MV_JITTER, 0, 0, 0, PK_NONE),
    (15, 0, 1, RAY_CLEAR, GR_DROP, MV_JITTER, 0, 0, 1, PK_NONE),
    (30, 0, 1, RAY_FLOOR, GR_FLAT, MV_TARGET, 24, 0, 0, PK_NONE),
    (30, 0, 1, RAY_HF, GR_FLAT, MV_TARGET, 24, 0, 0, PK_NONE),
    (20, 0, 2, RAY_CLEAR, GR_FLAT, MV_TARGET, 24, 0, 0, PK_NONE),
    (200, 1, 0, RAY_MIX, GR_FLAT, MV_WANDER, 64, 1, 0, PK_NONE),
    (200, 2, 1, RAY_MIX, GR_FLAT, MV_WANDER, 48, 1, 0, PK_NONE),
    (200, 3, 1, RAY_MIX, GR_FLAT, MV_WANDER, 64, 1, 0, PK_NONE),
    (10, 0, 1, RAY_CLEAR, GR_FLAT, MV_TARGET, 24, 0, 0, PK_OFF),
    (40, 0, 1, RAY_CLEAR, GR_FLAT, MV_TARGET, 200, 0, 0, PK_RESET),
)
DT_SETS = ((1, 1, 2, 2, 3, 4), (2, 5, 10, 20, 25, 30))


class Script:
    """The script's own generator, as tests/phase4/test_hy_steer.c has it."""

    def __init__(self) -> None:
        self.x = SCRIPT_SEED

    def r(self, n: int) -> int:
        self.x = (self.x * 1103515245 + 12345) & 0xFFFFFFFF
        return ((self.x >> 16) & 0x7FFF) % n


def wrap16(v: int) -> int:
    return ((v + 0x8000) & 0xFFFF) - 0x8000


def step_inputs(sc: Script, seg: tuple, i: int, st: dict, wander: tuple[int, int, int]) -> dict:
    """One tick's inputs; st carries pos and yaw from tick to tick."""
    _, _, tgt, ray, ground, move, speed, dts, saved, _ = seg
    dt = DT_SETS[dts][sc.r(len(DT_SETS[dts]))]
    pos = st["pos"]
    if move == MV_JITTER:
        pos[0] += sc.r(41) - 20
        pos[1] += sc.r(41) - 20
        pos[2] += sc.r(7) - 3
    elif move in (MV_TARGET, MV_WANDER):
        aim = TARGETS[tgt - 1] if move == MV_TARGET else wander
        for k in (0, 1):
            pos[k] += max(-speed, min(speed, aim[k] - pos[k]))
        pos[2] += sc.r(7) - 3
    st["yaw"] = wrap16(st["yaw"] + sc.r(121) - 60)
    ang = (sc.r(81) - 40, 0, st["yaw"])
    if saved == 0:
        sv = (pos[0] + sc.r(0x801) - 0x400, pos[1] + sc.r(0x801) - 0x400, pos[2])
    else:
        sv = (pos[0] + 0x2000, pos[1], pos[2])
    kind = ray
    k = 0
    if kind == RAY_MIX:
        k = sc.r(100)
        kind = RAY_WALL if k < 30 else RAY_HF if k < 40 else RAY_FLOOR if k < 50 else RAY_CLEAR
    if kind == RAY_WALL:
        rr = (1, (sc.r(8193) - 4096, sc.r(8193) - 4096, -sc.r(0xB01)), (pos[0] + 300, pos[1] + 300, pos[2]))
    elif kind == RAY_FLOOR:
        rr = (1, (0, 0, -0xF00), (pos[0], pos[1] + 100, pos[2]))
    elif kind == RAY_HF:
        odd = (k if ray == RAY_MIX else i) % 2
        rr = (5, (0, 0, -0x500 if odd else -0x300), (pos[0] + 200, pos[1], pos[2]))
    else:
        rr = (0, (0, 0, 0), (0, 0, 0))
    if ground == GR_FLAT:
        gg = (pos[2] - sc.r(0x401), (0, 0, -4096), sc.r(2))
    elif ground == GR_DROP:
        gg = (pos[2] - 0x2600, (0, 0, -4096), 0)
    elif ground == GR_STEEP:
        hf, nz = ((0, -0x500), (1, -0x500), (1, -0x300))[i % 3]
        gg = (pos[2] - 0x100, (0, 0, nz), hf)
    else:
        gg = (pos[2] - (0x257F if i % 2 else 0x2580), (0, 0, -4096), 0)
    return {"dt": dt, "pos": tuple(pos), "ang": ang, "saved": sv, "ray": rr, "ground": gg}


class Steer:
    """The object in the emulated exe, with the probe and the ground test stubbed."""

    def __init__(self, exe: Path) -> None:
        self.emu = emu = eul.Emu(exe)
        self.mu = mu = emu.mu
        self.obj = emu.alloc(0x98)
        self.body = emu.alloc(0x100)
        self.pos = emu.alloc(16)
        self.ang = emu.alloc(8)
        self.tgt = emu.alloc(16)
        self.rayres = emu.alloc(0x40)
        self.gres = emu.alloc(0x20)
        self.ray_end = None
        self.cur = None
        for addr, fn in ((0x4C8F64, self._ray), (0x437F04, self._ground)):
            emu.stubs[addr] = fn
            mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=addr, end=addr)
        emu.call(0x417FE8, self.obj, self.body)
        emu.call(0x418138, self.obj)
        emu.call(0x418230, self.obj, 0x80)
        self.w(self.body + 0x0C, "<I", self.pos)
        self.w(self.body + 0x10, "<I", self.ang)
        self.w(self.obj + 0x2C, "<B", 1)
        emu.seed = STEER_SEED

    def w(self, va: int, fmt: str, *v) -> None:
        self.mu.mem_write(va, struct.pack(fmt, *v))

    def i32(self, off: int) -> int:
        return self.emu.i32(self.obj + off)

    def _ray(self) -> None:
        mu, emu = self.mu, self.emu
        self.ray_end = struct.unpack("<3i", mu.mem_read(mu.reg_read(eul.UC_X86_REG_ECX), 12))
        flags, n, p = self.cur["ray"]
        mu.mem_write(self.rayres, b"\0" * 0x40)
        self.w(self.rayres, "<B", flags)
        self.w(self.rayres + 0x14, "<3i", *n)
        self.w(self.rayres + 0x24, "<3i", *p)
        emu._ret(self.rayres, 12)

    def _ground(self) -> None:
        z, n, hf = self.cur["ground"]
        self.mu.mem_write(self.gres, b"\0" * 0x20)
        self.w(self.gres + 4, "<i", z)
        self.w(self.gres + 8, "<3h", *n)
        self.w(self.gres + 0x10, "<i", hf)
        # It looks down with a ray of its own, whose answer goes where the
        # probe's was (0xF8D360), and the tick reads that again (0x418E9E).
        self.mu.mem_write(self.rayres, b"\0" * 0x40)
        self.w(self.rayres, "<I", 5 if hf else 1)
        self.w(self.rayres + 0x14, "<3i", *n)
        at = struct.unpack("<2i", self.mu.mem_read(self.mu.reg_read(eul.UC_X86_REG_EAX), 8))
        self.w(self.rayres + 0x24, "<3i", *at, z)
        self.emu._ret(self.gres)

    def wander(self) -> tuple[int, int, int]:
        return (self.i32(0x48), self.i32(0x4C), self.i32(0x50))

    def poke(self, kind: int) -> None:
        if kind == PK_CLIFF:
            self.w(self.obj + 0x0C, "<i", 0x15)
            self.w(self.obj + 0x08, "<i", 0xF00)
            self.w(self.obj + 0x00, "<i", 0x100)
        elif kind == PK_RESET:
            self.emu.call(0x4180C4, self.obj)
            self.w(self.obj + 0x2C, "<B", 1)
        elif kind == PK_OFF:
            self.w(self.obj + 0x2C, "<B", 0)

    def tick(self, mode: int, tgt: int, inp: dict) -> list[int]:
        emu, obj = self.emu, self.obj
        self.cur = inp
        emu.call(0x4182AC, obj, mode)
        if tgt:
            self.w(self.tgt, "<3i", *TARGETS[tgt - 1])
        self.w(obj + 0x34, "<I", self.tgt if tgt else 0)
        self.w(0x52CEC0, "<h", inp["dt"])
        self.w(self.pos, "<3i", *inp["pos"])
        self.w(self.ang, "<3h", *inp["ang"])
        self.w(self.body + 0x6C, "<3i", *inp["saved"])
        self.w(self.body + 0x50, "<i", 7)
        self.ray_end = None
        d0 = len(emu.draws)
        emu.call(0x4182D8, obj)
        hd = struct.unpack("<3h", self.mu.mem_read(emu.call(0x418240, obj), 6))
        return record(self, len(emu.draws) - d0, self.ray_end or (0, 0, 0), hd)


def record(s: Steer, draws: int, end, hd) -> list[int]:
    """draws, the probe's end, the object's fields, the actor's mode, the heading."""
    mu, obj = s.mu, s.obj
    r = s.i32
    b8 = lambda o: struct.unpack("<b", mu.mem_read(obj + o, 1))[0]  # noqa: E731
    h = struct.unpack("<3h", mu.mem_read(obj + 0x12, 6))
    return [draws, *end,
            r(0x00), r(0x04), r(0x08), r(0x0C), b8(0x10), h[0], h[1], h[2],
            r(0x1C), r(0x20), r(0x24), r(0x28), mu.mem_read(obj + 0x2C, 1)[0], b8(0x3C),
            r(0x40), r(0x44), r(0x48), r(0x4C), r(0x50), r(0x58), r(0x5C), r(0x60), r(0x64),
            mu.mem_read(obj + 0x68, 1)[0], r(0x6C), r(0x70), r(0x74), r(0x78), r(0x7C), r(0x80),
            r(0x84), r(0x88), r(0x8C), r(0x90), s.emu.i32(s.body + 0x50), *hd]


def fnv(vals: list[int]) -> int:
    h = 0x811C9DC5
    for b in struct.pack(f"<{len(vals)}i", *vals):
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def run(exe: Path) -> list[list[int]]:
    s = Steer(exe)
    sc = Script()
    st = {"pos": list(START), "yaw": 0}
    rows = []
    for seg in SEGMENTS:
        s.poke(seg[9])
        for i in range(seg[0]):
            inp = step_inputs(sc, seg, i, st, s.wander())
            rows.append(s.tick(seg[1], seg[2], inp))
        if seg[9] == PK_OFF:
            s.w(s.obj + 0x2C, "<B", 1)
    return rows


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", action="store_true", help="print every tick's record")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_steering: needs the unicorn Python package", file=sys.stderr)
        return 2
    rows = run(args.exe)
    if args.rows:
        for t, row in enumerate(rows):
            print(t, " ".join(str(v) for v in row))
        return 0
    print("/* Generated by tools/emulate_steering.py from GOG 1.00 outwars.exe. */")
    print(f"#define STEER_TICKS {len(rows)}")
    print(f"#define STEER_RECORD {len(rows[0])}")
    print("static const uint32_t steer_hash[STEER_TICKS] = {")
    hs = [f"0x{fnv(r):08X}u" for r in rows]
    for i in range(0, len(hs), 8):
        print("    " + ", ".join(hs[i:i + 8]) + ",")
    print("};")
    print(f"static const int32_t steer_snap[][STEER_RECORD] = {{ /* every {SNAP_EVERY}th tick */")
    for t in range(0, len(rows), SNAP_EVERY):
        print("    {" + ", ".join(str(v) for v in rows[t]) + "},")
    print("};")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
