#!/usr/bin/env python3
"""Let outwars.exe choose the music of its missions under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_game.py. Otherwise Python 3 standard library.
Reads the game's files read-only.

Usage:
    python3 tools/emulate_music.py GAME_DIR > tests/phase4/music_golden.h
    python3 tools/emulate_music.py GAME_DIR --row 13

Which music a mission has, and what is to be heard all around him, goes by a
row of a table and by what happens: how many enemies are near and how many of
them see somebody, where he is and how he is, whether he flies, what the script
wants, and what plays already. The menus have a row as well, and say for
themselves what they want of it. The program plays the first update of a mission
here, so that all it needs is there. Then its own functions begin the music of
each row (sound_set_fields, 0x4B34E4) and make the sounds of FRAMES frames
(sound_frame, 0x4AE960) in which all that it goes by has been made up, with a
disc that is made up as well. tests/phase4/test_music.c makes the same scenes
from the same seed for ow_music.c.

A record is what a frame does with the music, as in a recording (m= in
docs/traces.md), how often the three sounds are asked for that go with a change,
how loud those are, and which piece the frame wants (0x4B4A24, or - for none).
The header has a hash for every row. --row prints one row's records.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import emulate_game as eg  # noqa: E402
import win32_emulator  # noqa: E402
from emulate_laborer_rules import ScenePicks  # noqa: E402

ROWS, MENUS, SCENES, FRAMES = 28, 26, 61, 150   # the last row is a network game's
# Microseconds and ticks. The disc has 75 frames a second, and never is one of them over just when somebody looks.
STEPS = ((40007, 2), (20007, 1), (80007, 5), (400007, 24), (1000007, 60), (3000007, 180), (1680007, 100))
LONG = (15, 35, 35, 65, 130)                    # frames
HEALTH = (100, 100, 80, 76, 75, 66, 65, 46, 45, 40, 10, 0)
HIGH = (-53000, -47000, -43500, -42200, -20500, -19500, -18500, -10000, 0, 0x8C00, 0x8F00, 0x9200)
WIDE = (-30000, -24000, -10000, 0, 12000)
EARS = ((0x1CE6, 0x47BB, 0x32FB), (0, 0x9A00, 0x2000), (0, 0xE000, 0x3400), (0, 0xBC00, 0x3000), (0, 0x9470, 0x2A80))
HIGH_EDGES = (-52000, -43000, -42000, -20000, -19000, -18000, 0x8CA0, 0x9150)
EAR_EDGES, EAR_HEIGHTS = (0x9470, 0x9F2E, 0xDEA8, 0xE740), (0x2A7F, 0x2A80, 0x2A81, 0x4127, 0x4128, 0x4129, 0x2000)

BEGINS, ENDS, FRAME, AROUND, SCRIPT, SOUNDS = 0x4B34E4, 0x4B3544, 0x4AE960, 0x4B3BA0, 0x4AEC04, 0xA045A4
WANTS = 0x4B4A24
DISC_STOPS, SWELL, WISH = 0x4F96A0, 0xF89C4C, 0xF8C2D8
EAR, HIS_PLACE, ENEMIES, HIS_HEALTH, WINGS = 0xF8C2B8, 0xF8C2C4, 0xF8C1DC, 0xF8C1EC, 0xF8C2D0
VOLUME = 0x13FAFDC                              # of all sounds, 0 to 65,534
UNDER, STING, GENERATOR, MACHINES, BIG = 0xF8C2D1, 0xF8C23B, 0xF89C73, 0xF89C80, 0xF89C6C


def track_length(track: int) -> int:
    """Of the made-up disc, in frames, 75 a second. The first track has the game, and the others are longer than
    any piece that ends before the track does, which is 2:11 at most."""
    return (140 + track * 37 % 80) * 75 + track if 2 <= track < 32 else 0


class Scene:
    """Whatever the music goes by, frame by frame. The order of the draws is test_music.c's. In every other scene it
    stays as it is now and then, for so long that a piece can begin. The last scene of a row goes along the edges of
    the places that matter to some of them, a second at a time."""

    def __init__(self, g: ScenePicks, row: int, scene: int) -> None:
        self.g = g
        self.missions, self.menu = row != ROWS - 1, row == MENUS
        self.edge = 0 if scene == SCENES - 1 else -1
        self.stays, self.left = scene % 2 == 1, 0
        self.number = row if self.missions else g.pick(40)
        self.crowd = g.of(0, 1, 2, 3, 5, 9)
        self.slow = g.pick(len(STEPS))
        self.wings = self.sting = self.generator = self.under = self.wish = 0
        self.place, self.ear = [0, 0, 0], [0, 0, 0]
        self.goes_elsewhere()

    def goes_elsewhere(self) -> None:
        g = self.g
        self.place = [g.of(*WIDE) + g.span(900), g.span(30000), g.of(*HIGH) + g.span(900)]
        self.ear = [v + g.span(4000) for v in g.of(*EARS)]

    def on_the_edge(self) -> None:
        n = self.edge
        self.step, self.ticks = STEPS[4]
        self.place[0], self.place[2] = n // 24 % 3 - 24001, HIGH_EDGES[n % 24 // 3] + n % 3 - 1
        if n % 4 == 3:                  # so far from where the wind of anub01 is not heard
            self.ear = [EARS[0][0] + (4200, 5300)[n // 4 % 2] + n // 8 % 3 - 1, EARS[0][1], EARS[0][2]]
        else:
            m = n - n // 4
            self.ear = [0, EAR_EDGES[m % 12 // 3] + m % 3 - 1, EAR_HEIGHTS[m // 12 % 7]]
        self.under = int(n >= 112)
        self.edge += 1

    def next(self) -> None:
        g = self.g
        if self.left:
            self.left, self.script = self.left - 1, 0
            return
        if self.stays and g.pick(10) == 0:
            self.left = g.of(*LONG)
        self.step, self.ticks = STEPS[self.slow if g.pick(4) else g.pick(len(STEPS))]
        if g.pick(12) == 0:
            self.crowd = g.of(0, 1, 2, 3, 5, 9)
        self.enemies = [g.pick(self.crowd + 1) if g.pick(3) else 0 for _ in range(4)]
        self.sorts = [int(g.pick(40 if self.stays else 9) == 0) for _ in range(3)]
        self.machines = g.pick(4)
        self.wings ^= g.pick(12) == 0
        self.generator ^= g.pick(20) == 0
        self.under ^= g.pick(15) == 0
        self.sting |= g.pick(60) == 0
        if g.pick(20) == 0:
            self.goes_elsewhere()
        else:
            self.place = [v + g.span(120) for v in self.place]
            self.ear = [v + g.span(120) for v in self.ear]
        self.health = g.of(*HEALTH)
        if self.left:                   # with many of them, or with nobody
            self.enemies, self.health = [9 * g.pick(2)] * 4, 100
        self.script = 1 + g.pick(7) if g.pick(30) == 0 else 0
        if self.menu and g.pick(4) == 0:
            self.wish = g.pick(7)
        if self.edge >= 0:
            self.on_the_edge()


class Music(eg.Game):
    def __init__(self, game_dir: Path) -> None:
        super().__init__(game_dir, eg.Run.new("Mik01", 1))
        self.scene: Scene | None = None
        self.changes = self.volume = 0
        self.wants = "-"
        self.watch(WANTS, self._wants)
        self.watch(AROUND, self._made_up)
        self.watch(0x4AE6B4, self._change)
        why = self.play()
        if why:
            raise RuntimeError(why)
        self.back, self.deep = self.alloc(16), self.reg("esp") - 0x4000
        self.PER_LOOK = 1               # within a frame hardly any time passes

    def track_length(self, track: int) -> int:
        return track_length(track)

    def w_mciSendCommandA(self, device, command, flags, at):
        answer = super().w_mciSendCommandA(device, command, flags, at)
        if command == 0x814 and self.r32(at + 8) == 3:
            self.w32(at + 4, 31)        # how many tracks a real disc has. The player that comes with GOG's says 30
        return answer

    def call(self, at: int, **registers: int) -> None:
        self.w32(self.deep, self.back)
        self.set_reg("esp", self.deep)
        for name, value in registers.items():
            self.set_reg(name, value)
        self.mu.emu_start(at, self.back)
        if self.error:
            raise RuntimeError(self.error)

    def _change(self) -> None:
        if self.scene is not None and self.r32(eg.SOUND) in (0x5D, 0x71, 0x72):
            self.changes, self.volume = self.changes + 1, self.r32(VOLUME)

    def _wants(self) -> None:
        self.wants = str(self.reg("edx"))

    def _made_up(self) -> None:
        """In the middle of a frame: the program has looked at its own mission by now"""
        s = self.scene
        if s is None:
            return
        self.put(EAR, "<3i", *s.ear)
        self.put(HIS_PLACE, "<3i", *s.place)
        self.put(ENEMIES, "<4i", *(self.i32(ENEMIES + 4 * i) + n for i, n in enumerate(s.enemies)))
        self.put(BIG, "<3B", *s.sorts)
        self.w32(MACHINES, s.machines)
        self.w32(HIS_HEALTH, s.health)
        for at, value in ((WINGS, s.wings), (UNDER, s.under), (STING, s.sting), (GENERATOR, s.generator)):
            self.put(at, "<B", value)

    def play_scene(self, s: Scene) -> list[str]:
        sounds = self.r32(SOUNDS)
        clock = 1_000_000               # the program's has 32 bits, enough for 71 minutes
        self.scene, self.over, self.us = s, False, clock
        self.w32(eg.LAST_US, self.us)
        # A mission that follows another has a little left of it: how far the ambience has swelled, and a disc that
        # may still run. Here each is the first one.
        self.call(ENDS, eax=sounds)
        self.call(DISC_STOPS)
        self.disc_from = 0
        self.w32(SWELL, 0)
        self.looked.clear()
        self.call(BEGINS, eax=sounds, edx=int(s.missions), ebx=s.number)
        said = []
        for i in range(FRAMES):
            s.next()
            if i:
                self.music.append([])
            clock += s.step
            self.us = clock
            self.w32(eg.LAST_US, clock)
            self.put(eg.FRAME_TICKS, "<h", s.ticks)
            self.w32(WISH, s.wish)
            self.changes, self.volume, self.wants = 0, 0, "-"
            if s.script:
                self.call(SCRIPT, eax=sounds, edx=s.script)
            self.call(FRAME, eax=sounds)
            said.append(f"{';'.join(self.music[-1])} {self.changes} {self.volume} {self.wants}")
        self.scene = None
        return said


def row_hash(records: list[str]) -> int:
    return eg.fnv("".join(text + "\n" for text in records))


def rows(game_dir: Path, only: int | None = None):
    """Every row's records"""
    game = Music(game_dir)
    for row in range(ROWS) if only is None else (only,):
        g, records = ScenePicks(), []
        g.seed += row
        for i in range(SCENES):
            records += game.play_scene(Scene(g, row, i))
        yield row, records


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("game_dir", type=Path, help="the installed game, GOG 1.00 (read only)")
    ap.add_argument("--row", type=int, metavar="N", help="print every record of one row")
    args = ap.parse_args(argv)
    if win32_emulator.uc is None:
        print("emulate_music: needs the unicorn Python package", file=sys.stderr)
        return 2
    if args.row is not None:
        for row, records in rows(args.game_dir, args.row):
            for i, text in enumerate(records):
                print(row, i // FRAMES, i % FRAMES, text)
        return 0
    hashes = [0] * ROWS
    for row, records in rows(args.game_dir):
        hashes[row] = row_hash(records)
    print("/* Generated by tools/emulate_music.py from GOG 1.00 outwars.exe: for every row of its table")
    print(" * of music the hash of what it does in SCENES scenes of FRAMES frames each. */")
    print(f"#define SCENES {SCENES}\n#define FRAMES {FRAMES}")
    print("static const uint16_t music_golden[] = {")
    for i in range(0, ROWS, 8):
        print("    " + ", ".join(f"0x{h:04X}u" for h in hashes[i:i + 8]) + ",")
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
