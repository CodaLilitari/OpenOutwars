#!/usr/bin/env python3
"""Let squads die and come back in outwars.exe under emulation; print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_squad_ends.py EXE > tests/phase4/squad_ends_golden.h

tests/phase4/test_unit_actors.c does the same with the port's squads:

ends     Two members of one squad of each of the 36 classes die (vtable
         +0x30). For the second one all slots for fragments are taken.
hits     The classes whose members are hit one by one, through the damage
         slot (vtable +0x08): some hits, two deadly ones, one on the dead.
returns  The script kills a squad (unit_kill, 0x414364) and calls it back
         (unit_activate, 0x4143E0) after it has moved and turned.

Every row holds the generator's state afterwards, which shows that the port
draws as often and in the same order, and a hash of what is heard and seen.
The sounds, the bursts, the triggers and the parts that only draw are stubs;
none of them calls rand().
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
from emulate_marines import mix  # noqa: E402
from emulate_projectiles import stub  # noqa: E402

UNIT = 3                        # the .MIS unit that the squad belongs to
SQUAD, MEMBERS = 0x530014, 0x71B878
VISUALS, OWNERS = 0x533A14, 0x533AD4
MATERIALIZE, KILL, ACTIVATE, ANGLES = 0x41230C, 0x414364, 0x4143E0, 0x4C5DB0
SHATTERS, SHATTER_BYTES = 0x12D7784, 0x2B0
HOME = (1000, 2000, 3000)
QUEENS = (1170, 1270)
HIT_CLASSES = (100, 350, 1020, 1030, 1060, 1070, 1080, 1090, 1110, 1150, 1160, 1190, 1210, 1230, 5012)
HITS = ((3, 0), (9, 0), (4, 1), (9999, 1), (9999, 0))  # the shot's damage and whom it meets
RETURNS = ((1030, 3, 5, 300), (1040, 2, 1, -900), (1020, 5, 6, 2000), (300, 1, 0, 40), (1060, 4, 3, 77))


class Ends:
    """One squad, with visuals that the player can see."""

    def __init__(self, exe: Path, kind: int, members: int, formation: int = 0) -> None:
        self.emu = emu = eul.Emu(exe)
        self.members = members
        self.sounds: list[int] = []
        self.bursts: list[int] = []
        self.events: list[int] = []
        pos, ang = emu.alloc(12), emu.alloc(8)
        self.put(pos, "<3i", *HOME)
        emu.call(eul.UNIT_CREATE, eax=UNIT, edx=kind, ebx=members, ecx=0, stack=(1, formation, pos, ang, 0))
        emu.w32(SQUAD - 4, 1)
        self.put(OWNERS, "<48s", b"\xff" * 48)
        for i in range(members):
            emu.w32(VISUALS + 4 * i, emu.alloc(0x500))
        for va, ret in ((0x4AE6B4, self.sound), (0x431E54, self.burst), (0x485E2C, self.event),
                        (0x4DF6CC, 0), (0x433DC0, 0), (0x433DF4, 0), (0x438B00, 0),
                        # the queens burst without the light of the others, and one part of them breaks
                        (0x431EC8, self.burst if kind in QUEENS else 0), (0x4CCBA8, emu.alloc(0x300))):
            stub(emu, va, ret)
        emu.w32(0x12D7780, emu.alloc(0x300))
        emu.w32(0x12D777C, emu.alloc(0x300))
        emu.call(MATERIALIZE, 0)
        first = self.get(SQUAD + 0x3C, "<h")[0]
        self.actors = [emu.r32(MEMBERS + 4 * (first + m)) for m in range(members)]
        for a in self.actors:
            visual = emu.r32(a + 4)
            emu.w32(visual + 12, 1)
            emu.w32(visual + 0x160, emu.alloc(0x300))

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def sound(self) -> int:
        self.sounds += [self.emu.r32(0xFA265C), *self.get(self.emu.r32(0xFA2684), "<3i")]
        return 0

    def burst(self) -> int:
        mu = self.emu.mu
        self.bursts += [mu.reg_read(eul.UC_X86_REG_EDX), *self.get(mu.reg_read(eul.UC_X86_REG_EAX), "<3i")]
        return 0

    def event(self) -> int:
        kind, unit, what = self.get(self.emu.mu.reg_read(eul.UC_X86_REG_EAX), "<B3xii")
        if (kind, unit) != (1, UNIT):
            raise ValueError(f"unexpected event {kind} of {unit}")
        self.events.append(what)
        return 0

    def slot(self, m: int, offset: int, **regs) -> None:
        vtable = self.emu.r32(self.actors[m] + 0x3C)
        self.emu.call(self.emu.r32(vtable + offset), eax=self.actors[m], **regs)

    def member(self, m: int) -> tuple:
        """hit points and place"""
        return self.get(self.actors[m] + 0x20, "<h") + self.get(self.actors[m] + 0x24, "<3i")

    def heard(self) -> int:
        """what has been heard and seen since the last time: the sounds, then the bursts"""
        h = mix(*self.sounds, len(self.sounds) // 4, *self.bursts)
        self.sounds.clear()
        self.bursts.clear()
        return h


def end(exe: Path, kind: int) -> list[int]:
    """Two of a squad die; for the second no fragments are to be had."""
    s = Ends(exe, kind, 2)
    row = [kind]
    for m in range(2):
        for i in range(4 * m):
            s.emu.w32(SHATTERS + SHATTER_BYTES * i, 1)
        s.emu.seed = 7 + m
        s.slot(m, 0x30)
        hp, _, _, z = s.member(m)
        if hp != 0:
            raise ValueError(f"class {kind} has {hp} hit points left")
        row += [z - HOME[2], s.emu.seed]
    if s.events != ([] if kind == 5012 else [3]):
        raise ValueError(f"class {kind} posts {s.events}")
    return [*row, s.heard()]


def hits(exe: Path, kind: int) -> list[int]:
    s = Ends(exe, kind, 2)
    out = [kind]
    s.emu.seed = 99
    for raw, m in HITS:
        s.slot(m, 8, edx=0, ebx=raw, ecx=1, stack=(s.emu.alloc(8),))
        hp, _, _, z = s.member(m)
        out += [hp, z - HOME[2]]
    return [*out, int("".join(map(str, s.events))), s.emu.seed, s.heard()]


def comes_back(exe: Path, kind: int, members: int, formation: int, yaw: int) -> list[int]:
    """The script kills the squad and calls it back. In between it has turned."""
    s = Ends(exe, kind, members, formation)
    s.emu.seed = 1
    s.emu.call(KILL, UNIT)
    out = [kind, members, formation, yaw, s.emu.seed, s.heard()]
    if s.events != [3] or s.get(SQUAD + 0x3B, "<b") != (0,) or s.get(SQUAD + 0x40, "<B") != (1,):
        raise ValueError(f"class {kind}: events {s.events} after the kill")
    s.put(SQUAD + 0x48, "<3i", 1, 2, 3)
    s.put(SQUAD + 0x60, "<3h", 0, 0, yaw)
    s.emu.call(ANGLES, SQUAD + 0x60, SQUAD + 0x68)
    s.emu.draws.clear()
    s.emu.call(ACTIVATE, UNIT)
    # no event comes of it, and nobody has a visual any more
    if s.events != [3] or s.emu.draws or s.get(SQUAD + 0x3B, "<b") != (members,) or \
            s.get(SQUAD + 0x3F, "<BxxH") != (0, 90) or s.get(SQUAD + 0x48, "<3i") != HOME or \
            any(s.emu.r32(a + 4) for a in s.actors):
        raise ValueError(f"class {kind} does not come back as expected")
    places = [s.member(m) for m in range(members)]
    if len({p[0] for p in places}) != 1:
        raise ValueError(f"class {kind}: hit points {places}")
    return [*out, places[0][0], mix(*(v for p in places for v in p[1:])), s.heard()]


def rows(exe: Path) -> tuple[list, list, list]:
    kinds = sorted(row["type"] for row in eul.class_rows(exe))
    return ([end(exe, k) for k in kinds], [hits(exe, k) for k in HIT_CLASSES],
            [comes_back(exe, *r) for r in RETURNS])


def hexed(v: int) -> str:
    return f"0x{v & 0xFFFFFFFF:08X}u"


def header(exe: Path) -> str:
    ends, hit, back = rows(exe)
    lines = ["/* Generated by tools/emulate_squad_ends.py from GOG 1.00 outwars.exe: how squads",
             " * end and come back. */",
             f"static const struct {{ int32_t type, rise[2]; uint32_t seed[2], heard; }} k_ends[{len(ends)}] = {{"]
    lines += [f"    {{{k}, {{{a}, {c}}}, {{{hexed(b)}, {hexed(d)}}}, {hexed(h)}}}," for k, a, b, c, d, h in ends]
    lines += ["};", "", f"#define HITS {len(HITS)}",
              "static const struct { int32_t raw; int member; } k_shots[HITS] = {"]
    lines += [f"    {{{raw}, {m}}}," for raw, m in HITS]
    lines += ["};", "/* the events of each scene are the digits of a number: 2 a hit, 3 the end of the squad */",
              "static const struct { int32_t type, left[HITS][2], events; uint32_t seed, heard; } "
              f"k_hits[{len(hit)}] = {{"]
    for k, *v, events, seed, h in hit:
        pairs = ", ".join(f"{{{v[2 * i]}, {v[2 * i + 1]}}}" for i in range(len(HITS)))
        lines.append(f"    {{{k}, {{{pairs}}}, {events}, {hexed(seed)}, {hexed(h)}}},")
    lines += ["};", "", "static const struct {",
              "    int32_t type, members, formation, yaw;", "    uint32_t seed, killed;",
              "    int32_t hp;", "    uint32_t places, heard;", f"}} k_returns[{len(back)}] = {{"]
    lines += [f"    {{{k}, {n}, {f}, {y}, {hexed(s)}, {hexed(a)}, {hp}, {hexed(p)}, {hexed(h)}}},"
              for k, n, f, y, s, a, hp, p, h in back]
    return "\n".join([*lines, "};", ""])


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_squad_ends: needs the unicorn Python package", file=sys.stderr)
        return 2
    sys.stdout.write(header(args.exe))
    return 0


if __name__ == "__main__":
    sys.exit(main())
