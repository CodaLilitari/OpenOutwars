#!/usr/bin/env python3
"""Play missions of the original in an emulator, record them, and compare.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/win32_emulator.py. Otherwise Python 3 standard library.
The game's folder is only read.

Usage:
    emulate_game.py record GAME_DIR OUT_DIR [MISSION...] [--updates N]
                    [--keys PLAN] [--seed N] [--step US|vary] [--mouse]
                    [--man | --woman] [--no-keyboard] [--whole] [--detail low|medium|high] [--jobs N]
                    [--rng-at-load N] [--rng-at-spawn N]
                    [--mission-file FILE.mis --name NAME]
    emulate_game.py compare GAME_DIR ENGINE TRACE...
    emulate_game.py again GAME_DIR TRACE... [--only NAME] [--out DIR]
    emulate_game.py small TRACE... > traces/emulated/NAME.txt

record runs the whole program, from its start (0x50BD48) through the loading
of a mission to its frames, and writes a recording like those of the recorder
in the real game (src/hook/trace.c): a line for each update, with the player,
what the script did, every squad, and the state of the random numbers. Without
a MISSION it takes all of the campaign. Six fields are new: e= is the state of
the random numbers as the update ended, p= the one after the picture has come
by all that moves by itself, v= how that picture's view is turned (pitch, roll
and yaw) and where it is seen from, s= what has been asked of the sounds during
the update, f= what in the frame after it, and m= what that frame does with the
music. 41.0*67@1,2,3 is sound 0x41 of number 0, 67 loud, at that place; > or /
before it says that it goes along there, or ends, and only if it had begun;
"cmders/h_o1a" is a file below voices, and "" stops it. For the music, c is the
disc, w a piece from a file and a what is around him: w3 begins the mission's
piece 3, w*0 is how loud it is then (0 to 127, the disc 0 to 65535), w/ ends it,
and c3-f200303 plays the disc from one place to another: track, second, minute
and frame, a byte each, the track last. --mission-file is for a changed copy of
that mission's file (tools/mis_tool.py makes them), which lets him start beside
a door, or the script play an effect at once. The recording then says in a
comment what is changed, so the others need the game's own file only. --whole
gives him back his hit points and his armour before each update, for as long as
he lives, so that he goes on for longer. --detail has him press the key for one
of the three levels of detail before the first picture. What is drawn takes
random numbers, so each level is a play of its own, and the recording says which
it is (detail= in its header, from 0). Without it there is as much as can be.

compare plays such recordings in this repository's engine (ENGINE is the
program openoutwars) and says what differs, which should be nothing. Among it
is how many random numbers the engine has drawn from one update to the next, for
the picture, the instruments and the sounds.

again checks the emulator itself: it plays recordings of the real program
(traces/original) with their keys and clock and says what comes out another
way. The random numbers of an update start where they did in the recording,
because what the real program drew between two updates depends on its machine.
It takes small recordings (.txt) as well, and --out writes the whole ones that
they come from.

small makes the text from which tests/phase4/test_recordings.c plays: the
keys, how many random numbers there are from one update to the next and how
many of them the picture's moving parts take, 16 bits of a hash of each line
and of every 30 updates' sounds, and what is changed in the mission's file. When
that test fails, again --out and compare show what is not the same.

What the emulator changes in the program is all in Game._step_in: which
mission it loads, where its random numbers and its clock stand, which keys are
down, that he is whole again, and one thing that depends on the machine. An
angle of a whole turn
backwards makes it read the words beside its sine table (0x4C5440), which are
addresses of the display's objects. Here, as in the engine, it is no turn.

A PLAN is one of idle, ahead, back, walk, fight, lock, jets, wild, aim and light, or
a list like 0x101*200,2*50 of keys held for so many updates (the bits
OW_SIM_ACT_* of src/standalone/ow_sim.h, 0 to 16 and 27 to 54).
"""
from __future__ import annotations

import argparse
import difflib
import itertools
import multiprocessing
import random
import re
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import win32_emulator  # noqa: E402

STEP = 32259                            # microseconds between two frames, about 31 a second
PLANS = ("idle", "ahead", "back", "walk", "fight", "lock", "jets", "wild", "aim", "light")
LCG, ADD = 0x41C64E6D, 0x3039           # rand (0x4C65D9)
HEAD = ("dt_ticks", "dt_us", "actions", "mouse_dx", "mouse_dy", "x", "y", "z", "yaw", "pitch", "roll", "vx", "vy",
        "vz", "hp", "armour", "fuel", "weapon", "grounded", "mode", "result")

START, PLAYER, SQUADS, SQUAD, MEMBERS, MEMBER_COUNT = 0x50BD48, 0x72365C, 0x530010, 0x530014, 0x71B878, 0x71BC60
SQUAD_SIZE, QUEUE, TRIGGERS, TRIGGER_COUNT = 0xE8, 0x9549F0, 0xA026F0, 0xA026EC
KEYS, BINDINGS, POLLED = 0x12B262C, 0x1355BC4, 0x1356468
# What the keys do at first, 74 rows (action, key, mouse, stick, key), what the mouse does, and whether there is one
DEFAULTS, MOUSE_DOES, MOUSE_THERE = 0x527CAC, 0x1355DC8, 0xFA2B45
CLOCK, CLOCK_BEFORE, FRAME_US, FRAME_TICKS, LAST_US = 0xA031A0, 0xA0319C, 0xF8FFF4, 0x52CEC0, 0xF8FFF8
SOUND = 0xFA265C                        # what is asked of the sounds: which, whose, how loud (+0xC), where (+0x28)
VIEW = 0x12D6CD0                        # the camera's node: its angles (+0xE4, three words) and its place (+0xEC)
DISC, DISC_THREAD, DISC_LOOKS = 0x135631C, 0x4F8A98, 0x4F83A0   # who plays the disc, and who looks whether it is over
HEARD = 30                              # so many updates share a hash of their sounds in a small recording
DETAILS = ("low", "medium", "high")     # and where the program has asked for the key of each (0x46D0C2)
DETAIL_KEYS = (0x46D0CE, 0x46D0E3, 0x46D0F8)

# The program's action for each bit of the keys; one for him on foot and one for his wings where they differ.
# Bits 10 and up: 0x49 the view before, 0x30 the wings, 0x32 and 0x33 the next weapon and the one before, 0x61 he
# turns round, 0x40 and 0x41 the target he keeps and the one he lets go, 0x42 to 0x48 where he aims, 0x34 to 0x39
# a weapon in his hand, 0x3A to 0x3F one that he fires, and 0x56 the lantern.
ACTIONS = ((0x22, 0x29), (0x23, 0x28), (0x26, 0x2C), (0x27, 0x2D), (0x24, 0x2A), (0x25, 0x2B), (0x2E,), (0x2F,),
           (0x31,), (0x3B,), (0x49,), (), (0x30,), (), (0x32,), (0x33,), (0x61,), *((),) * 10, (0x40,), (0x41,),
           (0x28,), (0x29,), (0x2A,), (0x2B,), (0x2C,), (0x2D,), *((a,) for a in range(0x42, 0x49)),
           *((a,) for a in range(0x34, 0x40)), (0x56,))
# Key codes that no keyboard sends. Without a registry no action has a key, so each gets one of these.
SPARE = (*range(0x59, 0x64), *range(0x67, 0x70), *range(0x71, 0x79), *range(0x80, 0x8D), 0x7A)


def draw(state: int, count: int = 1) -> int:
    """The state of the random numbers after so many draws"""
    for _ in range(count):
        state = (state * LCG + ADD) & 0xFFFFFFFF
    return state


def draws_between(before: int, after: int, most: int = 100000) -> int | None:
    for n in range(most):
        if before == after:
            return n
        before = draw(before)
    return None


# What is changed in a mission's file: (where in the game's own, how many bytes go, which come)
Change = tuple[int, int, bytes]


def changes(old: bytes, new: bytes) -> list[Change]:
    match = difflib.SequenceMatcher(None, old, new, autojunk=False)
    return [(a, b - a, new[c:d]) for what, a, b, c, d in match.get_opcodes() if what != "equal"]


def changed(old: bytes, change: list[Change]) -> bytes:
    out, at = b"", 0
    for where, count, new in change:
        out, at = out + old[at:where] + new, where + count
    return out + old[at:]


def change_text(change: list[Change]) -> str:
    return " ".join(f"{where}:{count}:{new.hex()}" for where, count, new in change)


def change_parse(text: str) -> list[Change]:
    return [(int(where), int(count), bytes.fromhex(new)) for where, count, new in (c.split(":") for c in text.split())]


def mission_file(game_dir: Path, mission: str) -> Path:
    folders = sorted((p for p in Path(game_dir).iterdir() if p.name.lower() in ("misn", "netmisn")), key=lambda p: p.name.lower())
    return next(p for folder in folders for p in folder.iterdir() if p.name.lower() == mission.lower() + ".mis")


def plan(kind: str, updates: int, seed: int) -> list[tuple[int, int, int]]:
    """What he presses and how he moves the mouse, update by update: (keys, right, down)"""
    r, out = random.Random(seed), []
    if kind[:1].isdigit():
        held = [int(keys, 0) for keys, times in (part.split("*") for part in kind.split(",")) for _ in range(int(times))]
        return [(held[t] if t < len(held) else 0, 0, 0) for t in range(updates)]
    if kind not in PLANS:
        raise ValueError(f"no plan {kind}")
    keys = right = down = left = 0
    for t in range(updates):
        if kind == "idle" or t < 3:
            out.append((0, 0, 0))
        elif kind == "light":
            # Hold L for two updates so an edge and a repeat are distinguishable.
            out.append((1 << 54 if (t - 3) % 60 < 2 else 0, 0, 0))
        elif kind == "ahead":
            out.append((int(t < updates * .4), 0, 0))
        elif kind == "back":
            out.append((1 if t < updates * .3 else 2 if t < updates * .7 else 0, 0, 0))
        else:
            if left <= 0:
                keys, right, down, left = _next_keys(kind, r)
            left -= 1
            out.append((keys, right, down))
    return out


def _next_keys(kind: str, r: random.Random) -> tuple[int, int, int, int]:
    left, keys, right, down = r.randint(3, 45), 0, 0, 0
    if kind == "walk":
        keys |= r.choice((1, 1, 1, 1, 2, 4, 8, 5, 9, 0))
        if r.random() < .35:
            keys |= r.choice((16, 32))
        if r.random() < .1:
            keys |= 64
    elif kind in ("fight", "lock"):
        keys |= r.choice((1, 1, 1, 5, 9, 4, 8, 2, 0))
        for chance, bit in ((.6, 0x100), (.2, 0x200), (.15, 64), (.1, 0x80)):
            if r.random() < chance:
                keys |= bit
        if r.random() < .15:
            keys, left = keys | r.choice((0x4000, 0x8000)), min(left, 6)
        if r.random() < .6:
            right, down = r.randint(-25, 25), r.randint(-8, 8)
        if kind == "lock" and r.random() < .5:
            keys |= r.choice((1 << 27, 1 << 27, 1 << 27, 1 << 28))
    elif kind == "jets":
        keys |= 1
        if r.random() < .6:
            keys |= 64
        if r.random() < .3:
            keys |= r.choice((16, 32, 4, 8))
        if r.random() < .15:
            keys, left = keys | 0x1000, min(left, 8)
        if r.random() < .3:
            keys |= 0x100
        if r.random() < .4:
            right, down = r.randint(-20, 20), r.randint(-10, 10)
    elif kind == "aim":                 # every key that aims, and those that choose a weapon and fire one
        keys |= r.choice((1, 1, 2, 4, 8, 5, 9, 0, 0))
        for chance, bit in ((.4, 0x100), (.2, 64), (.05, 0x80), (.04, 0x1000), (.08, 1 << 16), (.12, 1 << 35),
                            (.12, 1 << 36), (.12, 1 << 37), (.12, 1 << 38), (.06, 1 << 39), (.2, 1 << 40), (.08, 1 << 41)):
            if r.random() < chance:
                keys |= bit
        for first in (42, 48):
            if r.random() < .3:
                keys, left = keys | 1 << r.randint(first, first + 5), min(left, 12)
        if r.random() < .15:
            keys |= r.choice((16, 32, 1 << 27, 1 << 28, 0x4000))
        if r.random() < .7:
            most = r.choice((1, 2, 8, 40, 120))
            right, down = r.randint(-most, most), r.randint(-most, most)
    else:
        for bit in (1, 2, 4, 8, 16, 32, 64, 0x80, 0x100, 0x200, 0x1000, 0x4000, 0x8000):
            if r.random() < (.5 if bit == 1 else .12):
                keys |= bit
        if r.random() < .5:
            right, down = r.randint(-60, 60), r.randint(-30, 30)
    return keys, right, down, left


@dataclass
class Run:
    """How a mission is to be played"""
    mission: str
    keys: list[tuple[int, int, int]]
    steps: list[int]                    # microseconds before each update
    at_load: int                        # the random numbers as the mission loads (0x483258)
    at_spawn: int | None = None         # and as the player comes into it, which is the time (0x42EB0B)
    keyboard: bool = True
    clocks: list[int] = field(default_factory=list)  # the mission's clock after each update, where it is recorded
    states: list[int] = field(default_factory=list)  # and the random numbers before it
    change: list[Change] = field(default_factory=list)
    whole: tuple[int, int] | None = None    # his hit points and armour before each update; (0, 0): what he begins with
    detail: int | None = None               # of DETAILS, chosen before the first picture. None: he presses no key, high

    @classmethod
    def new(cls, mission: str, updates: int, keys: str = "idle", seed: int = 1, step: str = str(STEP),
            mouse: bool = False, woman: bool | None = None, keyboard: bool = True,
            change: list[Change] | None = None, whole: bool = False, *,
            at_load: int | None = None, at_spawn: int | None = None, detail: int | None = None) -> Run:
        r = random.Random(seed * 7919 + 13)
        if at_load is not None and woman is not None:
            raise ValueError("an explicit load state already determines the pilot")
        if at_load is None:
            at_load = (seed * 0x9E3779B1 + 0x1234567) & 0xFFFFFFFF
        if at_spawn is None:
            at_spawn = (seed * 0x85EBCA6B + 77) & 0xFFFFFFFF
        if not (0 <= at_load <= 0xFFFFFFFF and 0 <= at_spawn <= 0xFFFFFFFF):
            raise ValueError("expected unsigned 32-bit load and spawn states")
        if woman is not None:           # that is what the program has drawn just before
            at_load = at_load & ~0x10000 | woman << 16
        steps = [0] + [r.choice((16666, 16667, 20000, STEP, STEP, 33333, 33333, 45000, 60000, 90000))
                       if step == "vary" else int(step) for _ in range(updates)]
        pressed = plan(keys, updates, seed)
        return cls(mission, pressed if mouse else [(k, 0, 0) for k, _, _ in pressed], steps, at_load,
                   at_spawn, keyboard, change=change or [], whole=(0, 0) if whole else None, detail=detail)


class Game(win32_emulator.Windows):
    """The program, playing one mission. A subclass or a caller can watch() more of it."""
    PER_LOOK = 300                      # microseconds that pass from one look at the clock to the next
    me = PLAYER                         # his record: the first of eight

    def __init__(self, game_dir: Path, run: Run) -> None:
        super().__init__(Path(game_dir) / "outwars.exe")
        self.the_run, self.lines, self.ends = run, [], []
        self.pictures: list[int] = []   # the random numbers as each picture's parts have moved on
        self.views: list[str] = []
        self.heard: list[tuple[list[str], list[str]]] = []  # what each update asks of the sounds, and the frame after it
        self.sounding: set[tuple[int, int]] = set()         # what has begun, and whose it is
        self.update, self.in_mission, self.over, self.running = 0, False, False, False
        self.detailed = False
        self.music: list[list[str]] = [[]]                  # what the frame after each update does with the music
        self.playing: dict[str, str] = {}
        self.loud: dict[str, int] = {}
        self.looked: dict[int, int] = {}
        self.seed_at, self.after_load, self.before = 0, 0, 0
        self.fired: list[int] = []
        self.asked, self.codes = 0, {}
        self.elsewhere = 0              # updates whose random numbers did not begin where the recording's did
        self.mission_at = mission_file(game_dir, run.mission)
        self.look = self.alloc(32)      # pushad, eax = DISC, call DISC_LOOKS, popad, ret
        self.mu.mem_write(self.look, b"\x60\xb8" + struct.pack("<I", DISC) + b"\xe8" +
                          struct.pack("<i", DISC_LOOKS - (self.look + 11)) + b"\x61\xc3")
        self._step_in()

    def contents(self, path: Path) -> bytes:
        data = super().contents(path)
        return changed(data, self.the_run.change) if path == self.mission_at else data

    def w_QueryPerformanceCounter(self, at):
        self.us += self.PER_LOOK
        return super().w_QueryPerformanceCounter(at)

    def _go_in(self) -> None:
        """How the program comes to the mission: the command line says it"""
        name = self.string(self.the_run.mission.encode())
        self.watch(0x48C084, lambda: self.set_reg("esi", name))
        self.watch(0x48C36D, self._loaded)
        self.watch(0x48C326, lambda: self.set_reg("eax", self.the_run.at_load >> 16 & 1))    # a man or a woman

    def _step_in(self) -> None:
        run = self.the_run
        self._go_in()
        self.watch(0x4C65D8, self._see_seed)                        # rand_seed_ptr
        self.watch(0x483258, lambda: self.w32(self.seed_at, run.at_load))
        if run.at_spawn is not None:
            self.watch(0x42EB10, lambda: self.set_reg("eax", run.at_spawn))
        if not run.keyboard:                                        # binding_first_key: none is there
            self.watch(0x4F37FB, lambda: self.set_reg("eax", 0))
        if run.detail is not None:
            self.watch(DETAIL_KEYS[run.detail], self._detail)
        self.watch(0x47916C, self._begins)
        self.watch(0x47ABE4, self._leaves)
        self.watch(0x4CC38C, self._frame_clock)
        self.watch(0x4843FC, self._mission_clock)
        self.watch(0x433F70, self._before)                          # mission_sim_tick
        self.watch(0x47A81B, self._after)
        self.watch(0x47A833, self._seen)                            # after render_collect
        self.watch(0x485B20, self._trigger_fires)
        self.watch(0x485B98, self._trigger_asked)
        for at in (0x484D2B, 0x484E1F, 0x4855E7, 0x4856D2, 0x485E52, 0x486051):  # after each call of that
            self.watch(at, self._trigger_answers)
        self.watch(0x4AE6B4, self._sound)                           # sound_play
        self.watch(0x4CD044, self._sound_ends)                      # sound_stop_request
        self.watch(0x4B631C, self._speaks)                          # sound_play_named
        self.watch(0x4D34F0, lambda: self._says('""'))              # snd_stop
        self.watch(0x4AE960, self._disc_thread)                     # sound_frame
        self.watch(0x4B34E4, self._music_begins)                    # sound_set_fields
        self.watch(0x4F966C, lambda: self._plays(f"c{self.reg('edx'):x}-{self.reg('ebx'):x}"))     # cd_music_play
        self.watch(0x4F968C, lambda: self._plays("c/"))             # cd_music_pause
        self.watch(0x4F96A0, lambda: self._plays("c/"))             # cd_music_stop
        self.watch(0x4FF408, lambda: self._loud("c", self.i32_of("edx")))   # mixer_set_cd_volume
        self.watch(0x4D24E0, lambda: self._wave("w"))               # qmix_music_play
        self.watch(0x4D2770, lambda: self._loud("w", self.i32_of("edx")))   # qmix_music_set_vol
        self.watch(0x4D288C, lambda: self._plays("w/"))             # qmix_music_stop
        self.watch(0x4D2B3C, lambda: self._wave("a"))               # qmix_ambient_play
        self.watch(0x4D2CAC, lambda: self._loud("a", self.i32_of("edx")))   # qmix_ambient_set_vol
        self.watch(0x4D2D78, lambda: self._plays("a/"))             # qmix_ambient_stop
        for at in (0x4C5457, 0x4C51D9, 0x4C5245):                   # a whole turn backwards
            self.watch(at, lambda: self.set_reg("eax", 0) if self.reg("eax") == 0x1000 else None)

    # ---- the random numbers and the clocks ----

    def _see_seed(self) -> None:
        self.seed_at = self.reg("eax")

    def state(self) -> int:
        return self.r32(self.seed_at)

    def _loaded(self) -> None:
        self.after_load = self.state()

    def _begins(self) -> None:
        self.in_mission, self.update = True, 0
        self.mu.mem_write(MOUSE_THERE, b"\1")               # without a registry it does nothing
        for row in range(DEFAULTS, DEFAULTS + 5 * 74, 5):
            self.mu.mem_write(MOUSE_DOES + self.r8(row), bytes([self.r8(row + 2)]))

    def _detail(self) -> None:
        """He presses the key for it once, before the first picture"""
        if self.in_mission and not self.detailed:
            self.detailed = True
            self.set_reg("eax", 1)

    def c_Device_GetDeviceState(self, this: int, size: int, at: int) -> int:
        """The program looks at the mouse (16 bytes) before each update"""
        moved = self.the_run.keys[self.update][1:] if self.in_mission and self.update < len(self.the_run.keys) else (0, 0)
        self.mu.mem_write(at, struct.pack("<2i8x", *moved) if size == 16 else bytes(size))
        return 0

    def _leaves(self) -> None:
        """mission_run is out of its loop. What stops now is not the mission's any more."""
        self.over = True

    def _frame_clock(self) -> None:
        """frame_clock_update looks at the time: it is one step later"""
        if self.in_mission and self.update:
            steps = self.the_run.steps
            step = steps[self.update] if self.update < len(steps) else STEP
            self.us = self.r32(LAST_US) + step - self.PER_LOOK

    def _mission_clock(self) -> None:
        clocks = self.the_run.clocks
        if self.update < len(clocks):
            passed = clocks[self.update] - (clocks[self.update - 1] if self.update else 0)
            self.us = self.r32(CLOCK_BEFORE) + passed - self.PER_LOOK

    # ---- an update ----

    def _press(self, action: int) -> None:
        at = BINDINGS + 2 * action
        if not self.r8(at):
            if action not in self.codes:
                self.codes[action] = SPARE[len(self.codes)]
            self.mu.mem_write(at, bytes([self.codes[action]]))
        self.mu.mem_write(KEYS + self.r8(at), b"\1")

    def _before(self) -> None:
        run = self.the_run
        if self.update >= len(run.keys):
            self.mu.emu_stop()
            return
        self.heard.append(([], []))
        if self.lines:                  # what the mission begins with belongs to the first
            self.music.append([])
        if self.update < len(run.states) and self.state() != run.states[self.update]:
            self.elsewhere += self.update > 0
            self.w32(self.seed_at, run.states[self.update])
        if run.whole and self.i16(self.me + 0x20) > 0:
            if run.whole == (0, 0):
                run.whole = self.i16(self.me + 0x20), self.i16(self.me + 0x4604)
            self.mu.mem_write(self.me + 0x20, struct.pack("<h", run.whole[0]))
            self.mu.mem_write(self.me + 0x4604, struct.pack("<h", run.whole[1]))
        self.before, self.fired, self.running = self.state(), [], True
        self.w32(POLLED, 1)
        self.keys = run.keys[self.update]
        self.mu.mem_write(KEYS, bytes(256))
        for bit, actions in enumerate(ACTIONS):
            if self.keys[0] >> bit & 1:     # both of a pair: this very update may open or fold his wings
                for action in actions:
                    self._press(action)

    def _trigger_fires(self) -> None:
        if self.running:
            self.fired.append(self.reg("eax"))

    def _trigger_asked(self) -> None:
        self.asked = self.reg("eax")

    def _trigger_answers(self) -> None:
        index, rest = divmod(self.asked - TRIGGERS, 0x14)
        if self.running and self.reg("eax") and not rest and 0 <= index < self.i32(TRIGGER_COUNT):
            self.fired.append(index)

    def _after(self) -> None:
        if not self.running:
            return
        self.running = False
        self.lines.append(self.line())
        self.ends.append(self.state())
        self.update += 1

    def _seen(self) -> None:
        if len(self.pictures) < len(self.lines):
            self.pictures.append(self.state())
            node = self.r32(VIEW)
            turned, at = (struct.unpack(form, self.mu.mem_read(node + where, size))
                          for form, where, size in (("<3h", 0xE4, 6), ("<3i", 0xEC, 12)))
            self.views.append(f"{','.join(map(str, turned))}@{','.join(map(str, at))}")

    # ---- what is heard ----

    def _says(self, text: str) -> None:
        if self.heard:
            self.heard[-1][not self.running].append(text)

    def _sound(self) -> None:
        """With AL set it only takes one along that has begun"""
        number, whose, loud, at = (self.i32(SOUND + k) for k in (0, 4, 0xC, 0x28))
        goes = self.reg("eax") & 0xFF
        if number < 0 or (goes and (number, whose) not in self.sounding):
            return
        self.sounding.add((number, whose))
        self._says(f"{'>' if goes else ''}{number:x}{f'.{whose}' if whose != -1 else ''}"
                   f"{f'*{loud}' if loud != -1 and not goes else ''}"
                   f"{'@' + ','.join(str(self.i32(at + 4 * k)) for k in range(3)) if at else ''}")

    def _sound_ends(self) -> None:
        """Nobody's (-1) ends it for everybody"""
        number, whose = self.i32(SOUND), self.i32(SOUND + 4)
        ends = {s for s in self.sounding if s[0] == number and whose in (-1, s[1])}
        if ends:
            self.sounding -= ends
            self._says(f"/{number:x}{f'.{whose}' if whose != -1 else ''}")

    def _speaks(self) -> None:
        name = self.text(self.reg("edx")).lower().replace("\\", "/")
        self._says(f'"{name.removeprefix("voices/").removesuffix(".wav")}"')

    # ---- the music and the ambience ----

    def i32_of(self, name: str) -> int:
        value = self.reg(name)
        return value - ((value & 0x80000000) << 1)

    def _music_begins(self) -> None:
        """The mission's. The loading screen has had its own."""
        self.music, self.playing, self.loud = [[]], {}, {}

    def _plays(self, text: str) -> None:
        """What begins on the disc (c), or as music (w) or ambience (a) from a file, and what ends (/)"""
        kind = text[0]
        if text[1:] == "/":
            if kind not in self.playing:
                return
            del self.playing[kind]
        else:
            self.playing[kind] = text
        if not self.over:
            self.music[-1].append(text)

    def _wave(self, kind: str) -> None:
        self._plays(f"{kind}{self.reg('edx')}")
        self._loud(kind, self.i32_of("ebx"))

    def _loud(self, kind: str, volume: int) -> None:
        if self.loud.get(kind) != volume and not self.over:
            self.loud[kind] = volume
            self.music[-1].append(f"{kind}*{volume}")

    def _disc_thread(self) -> None:
        """The program has a thread that looks every half a second whether the disc has come to the end
        of what it plays. It looks here, before the sounds of a frame."""
        for handle, (at, _) in self.threads.items():
            now = self.r32(LAST_US)
            if at != DISC_THREAD or now - self.looked.setdefault(handle, now) < 500_000:
                continue
            self.looked[handle] = now
            esp = self.reg("esp") - 4
            self.w32(esp, 0x4AE960)
            self.set_reg("esp", esp)
            self.set_reg("eip", self.look)
            return

    # ---- the recorder's line ----

    def line(self) -> str:
        """The recorder's line for this update (ow_trace_write_line in src/hook/trace.c)"""
        p = bytes(self.mu.mem_read(self.me, 0x4640))

        def i16(at: int) -> int:
            return struct.unpack_from("<h", p, at)[0]

        def i32(at: int) -> int:
            return struct.unpack_from("<i", p, at)[0]

        slot = struct.unpack_from("<b", p, 0x55C)[0]
        weapon = i32(0x40C + 0x38 * slot) if 0 <= slot < 7 else -1
        queued = self.i32(QUEUE + 0x30) > 0
        down = i16(0x20) <= 0 or i16(0x4610) > 0 or i16(0x4612) > 0 or p[0x4630]
        mode = sum(1 << i for i, on in enumerate((p[0x49], p[0x5C], p[0x4B], down, queued)) if on)
        result = self.r8(QUEUE + 0x34) or (self.r8(QUEUE + 0x14) if queued else 0)
        head = (self.update, self.i16(FRAME_TICKS), self.r32(FRAME_US), hex(self.keys[0]), *self.keys[1:],
                i32(0x24), i32(0x28), i32(0x2C), i16(0x34), i16(0x30), i16(0x32), i32(0xB4), i32(0xB8), i32(0xBC),
                i16(0x20), i16(0x4604), i16(0x9C), weapon, 0 if p[0x5D] else 1, hex(mode), result)
        squads = sorted(self._squad(i, i32) for i in range(min(self.i32(SQUADS), 64)))
        return (f"T {' '.join(map(str, head))} | {','.join(map(str, sorted(set(self.fired)))) or '-'} | "
                f"{';'.join(','.join(map(str, s[1:])) for s in squads) or '-'} | r={self.before:#x} c={self.i32(CLOCK)}")

    def _squad(self, i: int, player) -> tuple:
        s = bytes(self.mu.mem_read(SQUAD + SQUAD_SIZE * i, SQUAD_SIZE))
        number, alive, size = (struct.unpack_from("<b", s, at)[0] for at in (0x20, 0x3B, 0x39))
        first, his = struct.unpack_from("<h", s, 0x3C)[0], s[0xA5]
        flags = (1 if s[0x40] else 0) | (2 if alive > 0 else 0) | (4 if s[0x3F] else 0) | (8 if his else 0)
        points, there = 0, self.i32(MEMBER_COUNT)
        for k in range(first, first + size):
            member = self.r32(MEMBERS + 4 * k) if 0 <= k < there else 0
            points += max(0, self.i16(member + 0x20)) if member else 0
        if his and size <= 0:           # he is alone in it
            place, points = (player(0x24), player(0x28), player(0x2C)), self.i16(self.me + 0x20)
        else:
            place = struct.unpack_from("<3i", s, 0x54 if his and alive > 0 else 0x48)
        return (number, number, *place, points, hex(flags))

    # ---- all of it ----

    def play(self, seconds: float = 1200) -> str | None:
        """Plays until the last update or the mission's end. Returns why it stopped, if not for that."""
        try:
            self.run(START, seconds)
        except RuntimeError as e:
            if str(e).endswith("it ends with 2") and self.lines:    # the mission is over
                return None
            return str(e)
        return None

    def recording(self, comment: str, driver: int, seed: int) -> str:
        run, last = self.the_run, self.lines[-1].split()
        lines = [f"# {comment}", *([f"# change {change_text(run.change)}"] if run.change else []),
                 f"OWTR 1 mission={run.mission} original_sim=1 tick_rate=60 seed={seed} driver={driver} "
                 f"rng_at_load={run.at_load:#x} rng_after_load={self.after_load:#x}" +
                 (f" whole={run.whole[0]},{run.whole[1]}" if run.whole else "") +
                 (f" detail={run.detail}" if run.detail is not None else "")]
        lines += [f"{line} e={end:#x}{f' p={self.pictures[i]:#x} v={self.views[i]}' if i < len(self.pictures) else ''}" +
                  "".join(f" {part}={';'.join(said)}" for part, said in zip("sfm", (*self.heard[i], self.music[i])) if said)
                  for i, (line, end) in enumerate(zip(self.lines, self.ends))]
        lines.append(f"E ticks={len(self.lines)} final_result={last[22]} final_pos={last[7]},{last[8]},{last[9]} "
                     f"final_hp={last[16]} final_armour={last[17]}")
        return "\n".join(lines) + "\n"


# ---- recordings ---------------------------------------------------------------

@dataclass
class Trace:
    header: dict[str, str]
    lines: list[str]
    change: list[Change] = field(default_factory=list)
    comment: str = ""

    @classmethod
    def read(cls, path: Path) -> Trace:
        header, lines, change, comment = {}, [], [], ""
        for line in Path(path).read_text(encoding="utf-8").splitlines():
            if line.startswith("# change "):
                change = change_parse(line[9:])
            elif line.startswith("# "):
                comment = line[2:]
            elif line.startswith("OWTR"):
                header = dict(f.split("=", 1) for f in line.split()[2:] if "=" in f)
            elif line.startswith("T "):
                lines.append(line)
        return cls(header, lines, change, comment)


@dataclass
class Update:
    """A line of a recording, taken apart"""
    tick: int
    head: tuple[str, ...]
    fired: str
    squads: dict[int, tuple[str, ...]]  # number: x, y, z, hit points, flags
    more: dict[str, str]                # r, c, e, p, v, s, f and m

    @classmethod
    def parse(cls, line: str) -> Update:
        head, fired, squads, *more = line.split("|")
        words = head.split()[1:]
        units = [u.split(",") for u in squads.strip().split(";")] if squads.strip() != "-" else []
        return cls(int(words[0]), tuple(words[1:]), fired.strip(), {int(u[0]): tuple(u[1:]) for u in units},
                   dict(f.split("=", 1) for f in more[0].split()) if more else {})

    def sounds(self, when: str) -> list[str]:
        """What is asked of them in the update (s) or in the frame after it (f)"""
        return [t for t in self.more.get(when, "").split(";") if t]


def of_the_game(said: str) -> str:
    """Of the messages of a network game those that have to do with it, and not with the rooms before it or with
    whether something has arrived"""
    def is_it(m: str) -> bool:
        kind, sort = bytes.fromhex(m.partition(".")[2])[:2]
        return kind == 0x22 or (kind == 0x11 and (5 <= sort <= 0x1D or sort in (0x22, 0x23)))
    return ";".join(m for m in said.split(";") if m and is_it(m))


NET_FIELDS = (("q", "the others"), ("b", "the points"), ("g", "the flags or the ball"), ("o", "what it tells the others"))


def differences(theirs: list[str], ours: list[str]) -> list[str]:
    """What is not the same in two recordings, in the order in which it begins"""
    first: dict[str, tuple[int, str]] = {}
    count: dict[str, int] = {}
    hears = any(" s=" in line or " f=" in line for line in theirs)  # the recorder in the real game does not write them down
    plays = any(" m=" in line for line in theirs)
    net = any(" g=" in line for line in theirs)

    def note(what: str, tick: int, a, b) -> None:
        first.setdefault(what, (tick, f"{a}, here {b}"))
        count[what] = count.get(what, 0) + 1

    for line_a, line_b in zip(theirs, ours):
        a, b = Update.parse(line_a), Update.parse(line_b)
        for name, x, y in zip(HEAD, a.head, b.head):
            if x != y:
                note(name, a.tick, x, y)
        if a.fired != b.fired:
            note("the script", a.tick, a.fired, b.fired)
        for number, squad in a.squads.items():
            other = b.squads.get(number)
            if other is None:
                note("a squad is missing", a.tick, number, "nothing")
                continue
            for name, part in (("a squad's place", slice(3)), ("its hit points", slice(3, 4)), ("its state", slice(4, 5))):
                if squad[part] != other[part]:
                    note(name, a.tick, f"{number}: {' '.join(squad[part])}", " ".join(other[part]))
        if a.more.get("c") != b.more.get("c"):
            note("the clock", a.tick, a.more.get("c"), b.more.get("c"))
        if "e" in a.more and a.more["e"] != b.more.get("e"):
            note("the random numbers", a.tick, a.more["e"], b.more.get("e"))
        elif "p" in a.more and a.more["p"] != b.more.get("p"):
            note("what the picture draws", a.tick, *(draws_between(int(u.more["e"], 16), int(u.more.get("p", "0"), 16), 1000)
                                                     for u in (a, b)))
        if "v" in a.more and a.more["v"] != b.more.get("v"):
            note("the view", a.tick, a.more["v"], b.more.get("v"))
        for when, what in (("s", "what is heard"), ("f", "what is heard after it"), ("m", "the music")):
            if (plays if when == "m" else hears) and a.sounds(when) != b.sounds(when):
                pairs = itertools.zip_longest(a.sounds(when), b.sounds(when), fillvalue="nothing")
                note(what, a.tick, *next(p for p in pairs if p[0] != p[1]))
        for field, what in NET_FIELDS if net else ():
            both = [(of_the_game(u.more.get(field, "")) if field == "o" else u.more.get(field, "")).split(";") for u in (a, b)]
            if both[0] != both[1]:
                note(what, a.tick, *next(p for p in itertools.zip_longest(*both, fillvalue="nothing") if p[0] != p[1]))
    if len(theirs) != len(ours):
        note("the length", min(len(theirs), len(ours)), len(theirs), len(ours))
    return [f"{what} from update {tick} ({count[what]} times): {said}"
            for what, (tick, said) in sorted(first.items(), key=lambda item: item[1][0])]


def whole_frames(said: str) -> list[str]:
    """What our engine says of the numbers drawn in whole frames, up to the next update: the picture's, the panel's
    and the sounds' as well"""
    line = re.search(r"^FRAME_RNG .*compared=(\d+) alike=(\d+) first_div=(-?\d+)", said, re.MULTILINE)
    compared, alike, first = map(int, line.groups()) if line else (0, 0, 0)
    return [f"the numbers of the whole frame from update {first} ({compared - alike} times)"] if alike < compared else []


def report(name: str, theirs: list[str], ours: list[str], more: str = "", frames: list[str] | None = None) -> bool:
    found = differences(theirs, ours) + (frames or [])
    squads = len(Update.parse(theirs[0]).squads) if theirs else 0
    print(f"{name}: {len(theirs)} updates, {squads} squads{more}: " + ("; ".join(found[:4]) if found else "all the same"),
          flush=True)
    return not found


def whole_of(head: dict[str, str]) -> tuple[int, int] | None:
    points, _, armour = head.get("whole", "").partition(",")
    return (int(points), int(armour)) if armour else None


def detail_of(head: dict[str, str]) -> int | None:
    return int(head["detail"]) if "detail" in head else None


# ---- small recordings ---------------------------------------------------------

def fnv(text: str) -> int:
    """16 bits of FNV-1a"""
    h = 0x811C9DC5
    for c in text.encode():
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return (h ^ h >> 16) & 0xFFFF


def line_hash(line: str) -> int:
    """Of the line, without the state before the update and the clock, which the engine is given"""
    first, more = line.rsplit(" | ", 1)
    parts = dict(f.split("=", 1) for f in more.split())
    return fnv(f"{first} e={parts['e']}" + (f" v={parts['v']}" if "v" in parts else ""))


def heard_hashes(ups: list[Update]) -> list[int]:
    """Of the sounds and the music of every 30 updates"""
    return [fnv("".join(" ".join((str(u.tick), *(";".join(u.sounds(when)) for when in "sfm"))) + "\n"
                        for u in ups[i:i + HEARD])) for i in range(0, len(ups), HEARD)]


def moves(u: Update) -> int:
    """How many random numbers the picture after the update took for what moves by itself; -1 where there is none,
    as after the last one of a mission"""
    count = draws_between(int(u.more["e"], 16), int(u.more["p"], 16)) if "p" in u.more else -1
    if count is None:
        raise ValueError(f"update {u.tick}: the picture's random numbers do not follow from the update's")
    return count


def runs(values: list[str]) -> list[str]:
    """a a a b as a*3 b"""
    out: list[list] = []
    for v in values:
        if out and out[-1][0] == v:
            out[-1][1] += 1
        else:
            out.append([v, 1])
    return [v if n == 1 else f"{v}*{n}" for v, n in out]


def wrapped(part: str, words: list[str], between: str) -> list[str]:
    """Lines of at most so many characters, each of which begins with what they are"""
    lines, text = [], ""
    for word in words:
        if text and len(text) + len(between) + len(word) > 108:
            lines.append(f"{part} {text}")
            text = ""
        text += (between if text else "") + word
    return lines + ([f"{part} {text}"] if text else [])


def small_times(ups: list[Update]) -> list[tuple[str, list[str], str]]:
    """The keys and the times of a small recording, as wrapped takes them"""
    steps = list(dict.fromkeys(f"{u.head[0]},{u.head[1]}" for u in ups))
    letters = {step: chr(ord("a") + i) for i, step in enumerate(steps)}
    if len(steps) > 26:
        raise ValueError("too many different steps")
    keys = [f"{u.head[2]},{u.head[3]},{u.head[4]}" if u.head[3:5] != ("0", "0") else u.head[2] for u in ups]
    clock = [int(u.more["c"]) - (int(ups[i - 1].more["c"]) if i else 0) - int(u.head[1]) for i, u in enumerate(ups)]
    return [("keys", runs(keys), " "), ("steps", steps, " "),
            ("times", runs([letters[f"{u.head[0]},{u.head[1]}"] for u in ups]), ""),
            ("clock", runs([str(c) for c in clock]), " ")]      # what it has moved besides


def small(trace: Trace, name: str, updates: int | None = None) -> str:
    """One mission of a small recording. draws counts the random numbers from one update to the next, because the
    picture draws some too; the end of the update itself is in the line's hash."""
    ups = [Update.parse(line) for line in trace.lines[:updates]]
    head, states = trace.header, [int(u.more["r"], 16) for u in ups]
    draws = [draws_between(a, b) for a, b in zip(states, states[1:] + [int(ups[-1].more["e"], 16)])]
    if None in draws:
        raise ValueError(f"{head['mission']}: the random numbers do not follow from each other")
    if detail_of(head) is not None:
        raise ValueError(f"{head['mission']}: a small recording has no level of detail")
    lines = [f"mission {head['mission']} {len(ups)} driver {head['driver']} at_load {head['rng_at_load']} "
             f"after_load {head['rng_after_load']} first {states[0]:#x} " +
             (f"whole {head['whole']} " if "whole" in head else "") + f"name {name}"]
    for part, words, between in (("change", change_text(trace.change).split(), " "), *small_times(ups),
                                 ("draws", runs([str(d) for d in draws]), " "),
                                 ("moves", runs([str(moves(u)) for u in ups]), " "),
                                 ("lines", [f"{line_hash(line):04x}" for line in trace.lines[:len(ups)]], ""),
                                 ("heard", [f"{h:04x}" for h in heard_hashes(ups)], "")):
        lines += wrapped(part, words, between)
    return "\n".join(lines) + "\n"


@dataclass
class Small:
    """A mission of a small recording, read again"""
    name: str
    run: Run
    driver: int
    hashes: list[int]
    moves: list[int]
    heard: list[int]
    net: str = ""       # a machine of a network game (emulate_network.py). Its random numbers are free: only the first is known

    @classmethod
    def read(cls, text: str) -> list[Small]:
        out: list[Small] = []
        for block in ("\n" + text).split("\nmission ")[1:]:
            first, *lines = block.splitlines()
            words, parts = first.split(), {}
            for line in lines:
                name, _, rest = line.partition(" ")
                if name and not name.startswith("#"):
                    parts.setdefault(name, []).append(rest)
            head = dict(zip(words[2::2], words[3::2]))

            def values(name: str) -> list[str]:
                return [v for part in " ".join(parts[name]).split() for v, _, n in [part.partition("*")]
                        for _ in range(int(n or 1))]

            steps = [tuple(map(int, step.split(","))) for step in values("steps")]
            times = [steps[ord(letter) - ord("a")] for letter, n in re.findall(r"([a-z])(?:\*(\d+))?", "".join(parts["times"]))
                     for _ in range(int(n or 1))]
            keys = [tuple([int(v, 0) for v in key.split(",")] + [0, 0])[:3] for key in values("keys")]
            states, clocks, net = [int(head["first"], 16)], [], " ".join(parts.get("net", []))
            for draws in values("draws")[:-1] if not net else []:
                states.append(draw(states[-1], int(draws)))
            for besides, (_, us) in zip(values("clock"), times):
                clocks.append((clocks[-1] if clocks else 0) + us + int(besides))
            run = Run(words[0], keys, [us for _, us in times], int(head["at_load"], 16), keyboard=head["driver"] == "99",
                      clocks=clocks, states=states, change=change_parse(" ".join(parts.get("change", []))),
                      whole=whole_of(head))
            hashes = re.findall("....", "".join(parts["lines"]))
            moved = [int(v) for v in values("moves")] if "moves" in parts else [-1] * len(hashes)
            heard = [int(h, 16) for h in re.findall("....", "".join(parts.get("heard", [])))]
            if not len(keys) == len(times) == len(clocks) == len(hashes) == len(moved) == int(words[1]) or \
                    (len(states) != len(keys) and not net) or "heard" in parts and len(heard) != -(-len(keys) // HEARD):
                raise ValueError(f"{head.get('name', words[0])} makes no sense")
            out.append(cls(head["name"], run, int(head["driver"]), [int(h, 16) for h in hashes], moved, heard, net))
        return out


# ---- the commands -------------------------------------------------------------

def campaign(game_dir: Path) -> list[str]:
    folder = next(p for p in Path(game_dir).iterdir() if p.name.lower() == "misn")
    return sorted((p.stem for p in folder.iterdir() if p.suffix.lower() == ".mis"), key=str.lower)


def _record(job: tuple) -> bool:
    game_dir, mission, path, updates, options = job
    name = path.stem
    game = Game(game_dir, Run.new(mission, updates, **options))
    why = game.play()
    if not game.lines:
        print(f"{name}: {why}", flush=True)
        return False
    keys, seed, keyboard = options["keys"], options["seed"], options["keyboard"]
    driver = 99 if keyboard else 0 if keys == "idle" else 2
    comment = (f"recorded under emulation (tools/emulate_game.py): --keys {keys} --seed {seed}" +
               (" --whole" if options["whole"] else "") +
               (f" --detail {DETAILS[options['detail']]}" if options.get("detail") is not None else ""))
    for key in ("at_load", "at_spawn"):
        if options.get(key) is not None:
            comment += f" --rng-{key.replace('_', '-')} {options[key]:#x}"
    Path(path).write_text(game.recording(comment, driver, seed), encoding="utf-8", newline="\n")
    print(f"{name}: {len(game.lines)} updates" + (f", then {why.splitlines()[0]}" if why else ""), flush=True)
    return why is None


def record(a: argparse.Namespace) -> bool:
    a.out.mkdir(parents=True, exist_ok=True)
    options = dict(keys=a.keys, seed=a.seed, step=a.step, mouse=a.mouse, woman=a.woman, keyboard=not a.no_keyboard,
                   whole=a.whole, at_load=a.rng_at_load, at_spawn=a.rng_at_spawn,
                   detail=DETAILS.index(a.detail) if a.detail else None)
    missions = a.mission or campaign(a.game_dir)
    if a.mission_file:
        if len(a.mission) != 1 or not a.name:
            raise SystemExit("--mission-file needs the one MISSION that it changes, and a --name")
        options["change"] = changes(mission_file(a.game_dir, missions[0]).read_bytes(), a.mission_file.read_bytes())
    plan_name = a.keys if a.keys in PLANS else "keys"
    jobs = [(a.game_dir, m, a.out / (f"{a.name}.owtr" if a.name else f"{m}_{plan_name}{a.seed}.owtr"), a.updates, options)
            for m in missions]
    if a.jobs == 1 or len(jobs) == 1:
        return all([_record(job) for job in jobs])
    with multiprocessing.Pool(a.jobs) as pool:
        return all(list(pool.imap_unordered(_record, jobs, 1)))


def compare(a: argparse.Namespace) -> bool:
    good = True
    for path in a.trace:
        trace = Trace.read(path)
        with tempfile.TemporaryDirectory() as folder:
            out, other = Path(folder) / "ours", []
            if trace.change:
                mission = Path(folder) / "changed.mis"
                own = mission_file(a.game_dir, trace.header["mission"]).read_bytes()
                mission.write_bytes(changed(own, trace.change))
                other = ["--mission-file", str(mission)]
            run = subprocess.run([str(a.engine), "--headless", "--renderer", "none", "--game-dir", str(a.game_dir),
                                  "--replay-trace", str(path), "--trace-strict", "--trace-dump", str(out), *other],
                                 capture_output=True, text=True, check=False)
            if not out.is_file():
                print(f"{path.stem}: {run.stderr.strip() or run.stdout.strip()}")
                good = False
                continue
            good &= report(path.stem, trace.lines, Trace.read(out).lines, frames=whole_frames(run.stdout))
    return good


def again(a: argparse.Namespace) -> bool:
    good = True
    for path in a.trace:
        if path.suffix == ".txt":
            good &= all([_again_small(a, path, s) for s in Small.read(path.read_text(encoding="utf-8"))
                         if not a.only or a.only.lower() in s.name.lower()])
            continue
        trace = Trace.read(path)
        ups = [Update.parse(line) for line in trace.lines]
        run = Run(trace.header["mission"], [(int(u.head[2], 16), int(u.head[3]), int(u.head[4])) for u in ups],
                  [int(u.head[1]) for u in ups], int(trace.header["rng_at_load"], 16), keyboard=False,
                  clocks=[int(u.more["c"]) for u in ups], states=[int(u.more["r"], 16) for u in ups],
                  change=trace.change, whole=whole_of(trace.header), detail=detail_of(trace.header))
        game = Game(a.game_dir, run)
        game.watch(0x4EED54, lambda game=game: game.w32(game.reg("eax") + 0x70, 0))     # the recorder's window
        why = game.play()
        if why:
            print(f"{path.stem}: {why.splitlines()[0]}")
        good &= report(path.stem, trace.lines, game.lines,
                       f", {game.elsewhere} of them after another number of draws") and not why
    return good


def _again_small(a: argparse.Namespace, path: Path, s: Small) -> bool:
    if s.net:
        print(f"{s.name}: a network game, which emulate_network.py records")
        return False
    game = Game(a.game_dir, s.run)
    why = game.play()
    if not game.lines:
        print(f"{s.name}: {why}")
        return False
    text = game.recording(f"recorded under emulation from {path.name}", s.driver, 0)
    if a.out:
        a.out.mkdir(parents=True, exist_ok=True)
        (a.out / f"{s.name}.owtr").write_text(text, encoding="utf-8", newline="\n")
    lines = [line for line in text.splitlines() if line.startswith("T ")]
    ups = [Update.parse(line) for line in lines]
    now = [(line_hash(line), moves(u)) for line, u in zip(lines, ups)]
    other = [i for i, (h, m, new) in enumerate(zip(s.hashes, s.moves, now)) if h != new[0] or -1 < m != new[1]]
    other += [i * HEARD for i, (a, b) in enumerate(zip(s.heard, heard_hashes(ups))) if a != b]
    print(f"{s.name}: {len(now)} of {len(s.hashes)} updates, " +
          (f"{len(other)} are not the same, from {min(other)}" if other else "all the same"), flush=True)
    return not other and len(now) == len(s.hashes)


def rng_state(text: str) -> int:
    value = int(text, 0)
    if not 0 <= value <= 0xFFFFFFFF:
        raise argparse.ArgumentTypeError("expected an unsigned 32-bit RNG state")
    return value


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    p = commands.add_parser("record", help="play missions and write recordings")
    p.add_argument("game_dir", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("mission", nargs="*")
    p.add_argument("--updates", type=int, default=600)
    p.add_argument("--keys", default="fight")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--step", default=str(STEP), help="microseconds between two frames, or vary")
    p.add_argument("--mouse", action="store_true", help="the plan moves the mouse too")
    pilot = p.add_mutually_exclusive_group()
    pilot.add_argument("--man", dest="woman", action="store_const", const=False)
    pilot.add_argument("--woman", dest="woman", action="store_const", const=True)
    pilot.add_argument("--rng-at-load", type=rng_state, help="set the load state including the pilot bit (0x483258)")
    p.add_argument("--rng-at-spawn", type=rng_state, help="supply the spawn clock seed (0x42EB0B) once")
    p.add_argument("--no-keyboard", action="store_true", help="the keys come from a script, as in most recordings")
    p.add_argument("--whole", action="store_true", help="he is whole again before each update, for as long as he lives")
    p.add_argument("--detail", choices=DETAILS, help="he chooses that level of detail before the first picture")
    p.add_argument("--mission-file", type=Path, help="a changed copy of MISSION's file")
    p.add_argument("--name", help="the recording's name, for one MISSION")
    p.add_argument("--jobs", type=int, default=1)
    p.set_defaults(call=record)
    p = commands.add_parser("compare", help="play recordings in this repository's engine")
    p.add_argument("game_dir", type=Path)
    p.add_argument("engine", type=Path)
    p.add_argument("trace", type=Path, nargs="+")
    p.set_defaults(call=compare)
    p = commands.add_parser("again", help="play recordings of the real program in the emulator")
    p.add_argument("game_dir", type=Path)
    p.add_argument("trace", type=Path, nargs="+")
    p.add_argument("--only", metavar="NAME", help="of a small recording those with this in their name")
    p.add_argument("--out", type=Path, help="write whole recordings of the small ones")
    p.set_defaults(call=again)
    p = commands.add_parser("small", help="print small recordings")
    p.add_argument("trace", type=Path, nargs="+")
    p.add_argument("--updates", type=int, help="no more than so many of each")
    p.set_defaults(call=lambda a: print("\n".join(small(Trace.read(t), t.stem, a.updates) for t in a.trace), end="") is None)
    args = parser.parse_args(argv)
    if args.command in ("record", "again") and win32_emulator.uc is None:
        parser.error("needs the unicorn Python package")
    return 0 if args.call(args) else 1


if __name__ == "__main__":
    sys.exit(main())
