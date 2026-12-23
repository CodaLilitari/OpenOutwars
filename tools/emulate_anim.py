#!/usr/bin/env python3
"""Let what moves by itself in a model run in outwars.exe under emulation; print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe and sintab.dat read-only.

Usage:
    python3 tools/emulate_anim.py EXE > tests/phase4/anim_golden.h

tests/phase4/test_anim.c builds the same scenes for the port. A scene is a
level and a unit of which two are to be seen, both of nodes put together at
random: groups, levels of detail, switches, zones, turns, scales, and the parts
that move (opcode 3), which have commands for others. Then comes a number of
frames. In each the camera is somewhere else, and the original draws
(render_latch_frame, view_transform and render_collect, 0x4DF30C, 0x4E1750 and
0x4DF338), only without the drawing itself. In between some nodes get a command
(node_command, 0x4DF204), and some of the scene breaks into pieces
(shatter_collect_tris, 0x4DF6CC).

Every row is a hash of what each part and each switch shows, and how long it
waits, of the generator's state, and of the view as the level and the two units
have it (+0x18, +0x54 and +0x84 of a part), after each of the frames.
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

SCENES, FRAMES, ROOM = 160, 24, 0x20000
GROUP, DETAIL, MOVES, SHIFT, TURN, SWITCH, ZONE, SCALE = 1, 2, 3, 4, 5, 9, 11, 12
KINDS = (MOVES, MOVES, MOVES, GROUP, GROUP, DETAIL, SHIFT, TURN, SWITCH, ZONE, SCALE)
HEAD = {GROUP: 0x18, DETAIL: 0x14, MOVES: 0x20, SHIFT: 0x14, TURN: 0x38, SWITCH: 0x10, ZONE: 8, SCALE: 8}
HIDDEN = (2, 1, 4) + (0,) * 13             # the flags of a shift, a turn or a zone: 2 hides it
ALWAYS = (1, 1, 2) + (0,) * 13             # +0x12 of a part that moves: 1, whether it is seen or not
WALK_NAMED, SET_SHIFT, SET_DIVISOR, SHOW_ALL = 0x4DFCE4, 0x4DF84C, 0x4DF874, 0x4DF88C
WALKS_BEGIN, RESTLESS_ON, SET_RANGE, SET_RANGES = 0x4DF75C, 0x4DF9C0, 0x4D4DEC, 0x4DF840
PARTS_BEGIN, PART_NEW, PART_NODE, PART_LINK = 0x4CC9E0, 0x4CC988, 0x4CC9D0, 0x4CC83C
VIEW_SETUP, VIEW, LATCH, COLLECT = 0x4E1498, 0x4E1750, 0x4DF30C, 0x4DF338
COMMAND, PIECES, ANGLES, DRAW = 0x4DF204, 0x4DF6CC, 0x4C5DB0, 0x4D4E58
LEVEL_PART, CAMERA_PART, WIDTH, HEIGHT = 0xF90018, 0x12D6CD0, 0x52D284, 0x52D288


class Picks:
    """The scenes' generator: the game's rand() on a seed of its own (test_anim.c, pick)."""

    def __init__(self, seed: int) -> None:
        self.seed = seed

    def pick(self, n: int) -> int:
        self.seed = (self.seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        return ((self.seed >> 16) & 0x7FFF) % n

    def span(self, n: int) -> int:
        """-n..n"""
        return self.pick(2 * n + 1) - n


class File:
    """A model's file, node by node (test_anim.c, grow)"""

    def __init__(self, emu: eul.Emu, picks: Picks) -> None:
        self.emu, self.p = emu, picks
        self.at, self.raw, self.used = emu.alloc(ROOM), bytearray(ROOM), 0x20
        self.told: list[int] = []   # the nodes that show one of several things
        self.root = self.grow(0)
        self.link()
        emu.mu.mem_write(self.at, bytes(self.raw))

    def put(self, at: int, fmt: str, *v: int) -> None:
        struct.pack_into(fmt, self.raw, at, *v)

    def pointer(self, at: int, to: int) -> None:
        self.put(at, "<I", self.at + to)

    def node(self, size: int) -> int:
        at = self.used
        self.used += size
        if self.used > ROOM:
            raise ValueError("no room for the scene")
        return at

    def place(self, at: int, n: int) -> None:
        for k in range(3):
            self.put(at + 4 * k, "<i", self.p.span(n))

    def matrix(self, at: int) -> None:
        angles, out = self.emu.alloc(8), self.emu.alloc(48)
        self.emu.mu.mem_write(angles, struct.pack("<3h", *(self.p.pick(4096) - 2048 for _ in range(3))))
        self.emu.call(ANGLES, eax=angles, edx=out)
        self.raw[at:at + 36] = self.emu.mu.mem_read(out, 36)

    def volume(self) -> int:
        at = self.node(0x64)
        self.raw[at] = 3 + self.p.pick(4)
        for half in (4, 0x34):
            self.matrix(at + half)
            for k in range(3):
                self.put(at + half + 0x24 + 4 * k, "<i", self.p.span(6000) + 2000)
        return at

    def grow(self, depth: int) -> int:
        pick = self.p.pick
        kind = KINDS[pick(11)] if depth < 5 else MOVES if depth == 5 and pick(3) else 0
        if kind == 0:
            at = self.node(HEAD[GROUP])     # nothing
            self.raw[at], self.raw[at + 0x15] = GROUP, 4
            return at
        count = 2 if kind == ZONE else 1 + pick(4)
        kids: list[int] = []
        for i in range(count):
            kids.append(kids[-1] if i > 0 and pick(6) == 0 else self.grow(depth + 1))
        volumes = [self.volume() for _ in range(1 + pick(2))] if kind == ZONE else []
        at = self.node(HEAD[kind] + 4 * (count + len(volumes)))
        self.raw[at] = kind
        near = 0
        for i, kid in enumerate(kids):
            to = kid
            if kind == DETAIL:
                to, far = self.node(12), near + pick(32768) * 16
                self.put(to, "<2I", far, near)
                self.pointer(to + 8, kid)
                near = far
            self.pointer(at + HEAD[kind] + 4 * i, to)
        for i, volume in enumerate(volumes):
            self.pointer(at + 0x10 + 4 * i, volume)
        self.fill(kind, at, count, len(volumes))
        return at

    def fill(self, kind: int, at: int, count: int, volumes: int) -> None:
        pick, raw = self.p.pick, self.raw
        if kind == GROUP:
            self.place(at + 4, 6000)
            self.put(at + 0x10, "<i", pick(9000))
            raw[at + 0x14], raw[at + 0x15] = count, (0, 0, 0, 0, 1, 8, 2, 4)[pick(8)]
        elif kind == DETAIL:
            self.place(at + 4, 3000)
            self.put(at + 0x10, "<I", count)
        elif kind == MOVES:
            self.told.append(at)
            # There and back (1) takes two pictures, and a start before the last.
            # The two at random divide by the number of pictures less one.
            mode = pick(4) if count > 1 else 0
            first = 0 if mode == 1 else pick(count)
            raw[at + 5], raw[at + 8] = pick(count), first
            raw[at + 9] = count - 1 if mode == 1 else first + pick(count - first)
            raw[at + 0xA], raw[at + 0xB], raw[at + 0xC] = mode, count, pick(count - (mode == 1))
            raw[at + 0x12], raw[at + 0x13] = ALWAYS[pick(16)], pick(4)
            self.put(at + 6, "<H", pick(4))
            for rest in (0x14, 0x18):
                low = pick(6)
                self.put(at + rest, "<2H", low, low + pick(8))
            if pick(8) == 0:                    # one that has long waited, and will again
                self.put(at + 0xE, "<H", 200 + pick(80))
                self.put(at + 6, "<H", 256 + pick(40))
                self.put(at + 0x14, "<2H", 250 + pick(10), 260 + pick(300))
        elif kind == SHIFT:
            self.place(at + 4, 8000)
            raw[at + 0x12], raw[at + 0x13] = count, HIDDEN[pick(16)]
        elif kind == TURN:
            self.matrix(at + 4)
            self.place(at + 0x28, 8000)
            raw[at + 0x36], raw[at + 0x37] = count, HIDDEN[pick(16)]
        elif kind == SWITCH:
            self.told.append(at)
            raw[at + 6], raw[at + 7], raw[at + 8], raw[at + 9] = count, pick(count), pick(4), pick(count)
        elif kind == ZONE:
            raw[at + 4], raw[at + 6] = HIDDEN[pick(16)], volumes
        else:
            self.put(at + 4, "<2H", 3 + pick(4), count)

    def back_and_forth(self, at: int) -> bool:
        """such a part would run off its pictures if a command put it on the first or the last"""
        return self.raw[at] == MOVES and self.raw[at + 0xA] == 1

    def link(self) -> None:
        """Some have a command for one that comes later in the file, so that none goes round."""
        for i, at in enumerate(self.told):
            if i + 1 == len(self.told) or self.p.pick(3) != 0:
                continue
            to = self.told[i + 1 + self.p.pick(len(self.told) - i - 1)]
            if not self.back_and_forth(to):
                self.pointer(at + (0x1C if self.raw[at] == MOVES else 0xC), to)

    def state(self) -> list[int]:
        """what each shows, and of what moves how long it waits and its marks"""
        now, out = bytes(self.emu.mu.mem_read(self.at, self.used)), []
        for at in self.told:
            if now[at] == SWITCH:
                out.append(now[at + 7])
            else:
                out += [now[at + 0xC], now[at + 0xD], *struct.unpack_from("<H", now, at + 0xE),
                        *struct.unpack_from("<H", now, at + 6), now[at + 0x10], now[at + 0x11]]
        return out


class Scene:
    def __init__(self, exe: Path, number: int) -> None:
        self.emu = emu = eul.Emu(exe)
        self.p = picks = Picks(number)
        emu.w32(WIDTH, 640)
        emu.w32(HEIGHT, 480)
        stub(emu, DRAW, 0, 4)
        nobody = eul.STUB_BASE + 0xF000     # the walk's callback
        emu.mu.mem_write(nobody, b"\xc3")
        emu.call(WALKS_BEGIN)
        emu.call(SET_SHIFT, eax=5)
        emu.call(SET_DIVISOR, eax=4095)
        emu.call(PARTS_BEGIN)
        self.files = [File(emu, picks), File(emu, picks)]
        for f in self.files:
            emu.call(WALK_NAMED, eax=f.at + f.root, edx=5, ebx=nobody)
        emu.call(RESTLESS_ON)
        emu.call(SHOW_ALL)
        emu.call(VIEW_SETUP, eax=0, stack=(0, 0, *struct.unpack("<2I", struct.pack("<2f", 1.0, 0.841667)), 70, 35))
        emu.call(PART_NODE, eax=emu.r32(LEVEL_PART), edx=self.files[0].at + self.files[0].root)
        self.units = [emu.call(PART_NEW) for _ in range(2)]
        for part in self.units:
            emu.call(PART_NODE, eax=part, edx=self.files[1].at + self.files[1].root)
            emu.call(PART_LINK, eax=part)
        self.pieces = emu.call(PART_NEW)    # with nothing above it, as at 0x4E4051
        emu.w32(self.pieces + 0x14, emu.call(PART_NEW))
        emu.seed = picks.pick(32768)

    def stand(self, part: int, places: int) -> None:
        """a part somewhere, turned somehow: the camera, or a unit"""
        mu = self.emu.mu
        mu.mem_write(part + 0xEC, struct.pack("<3i", *(self.p.span(places) for _ in range(3))))
        mu.mem_write(part + 0xE4, struct.pack("<3h", *(self.p.pick(4096) - 2048 for _ in range(3))))
        self.emu.call(ANGLES, eax=part + 0xE4, edx=part + 0xB4)

    def view(self, part: int) -> tuple[int, ...]:
        """where it is from the eye, and the planes that bound the view, as it has them"""
        mem = bytes(self.emu.mu.mem_read(part, 0xA8))
        return struct.unpack_from("<3i", mem, 0x18) + struct.unpack_from("<9i", mem, 0x54) + struct.unpack_from("<9i", mem, 0x84)

    def frame(self, number: int) -> list[int]:
        """Returns the views of the level and of the two."""
        emu, pick = self.emu, self.p.pick
        eul.set_frame(emu, number, 1 + pick(5), 16667)
        emu.call(SET_RANGES, eax=100 + pick(400))
        emu.call(SET_RANGE, eax=100 + pick(400))
        self.stand(emu.r32(CAMERA_PART), 12000)
        for part in self.units:
            self.stand(part, 9000)
        emu.call(VIEW, eax=0)
        emu.call(LATCH)
        emu.call(COLLECT, eax=0, edx=0)
        views = [v for part in (emu.r32(LEVEL_PART), *self.units) for v in self.view(part)]
        for _ in range(pick(3)):
            f = self.files[pick(2)]
            if f.told:
                at, command = f.told[pick(len(f.told))], pick(4)
                emu.call(COMMAND, eax=f.at + at, edx=command | f.back_and_forth(at))
        if pick(4) == 0:
            f = self.files[pick(2)]
            pos = [self.p.span(9000) for _ in range(3)]
            if f.raw[f.root] == SHIFT:      # as shatter_spawn (0x4E4B08) does
                pos = [v - s for v, s in zip(pos, struct.unpack_from("<3i", f.raw, f.root + 4))]
            emu.mu.mem_write(self.pieces + 0xEC, struct.pack("<3i", *pos))
            emu.call(PART_NODE, eax=self.pieces, edx=f.at + f.root)
            emu.call(PIECES, eax=self.pieces)
        return views

    def play(self) -> int:
        h = 0
        for number in range(FRAMES):
            views = self.frame(number)
            h = mix(h, *self.files[0].state(), *self.files[1].state(), self.emu.seed, *views)
        return h


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("exe", type=Path)
    args = ap.parse_args()
    exe = eul.checked_exe(args.exe.resolve().parent)
    rows = [Scene(exe, n).play() for n in range(SCENES)]
    print("/* What moves by itself, in scenes put together at random, after "
          f"{FRAMES} frames of each,\n * from outwars.exe under emulation: tools/emulate_anim.py. */")
    print(f"enum {{ ANIM_FRAMES = {FRAMES} }};")
    print("static const uint32_t anim_golden[] = {")
    for i in range(0, len(rows), 6):
        print("    " + " ".join(f"0x{h:08X}u," for h in rows[i:i + 6]))
    print("};")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
