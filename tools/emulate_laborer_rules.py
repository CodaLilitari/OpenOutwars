#!/usr/bin/env python3
"""Run the laborer's Hunt, Hold, Fire On, Search & Destroy, Attack, Flee and cliff rules of outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_laborer_rules.py EXE [--rows] [--assassin | --assassin-hunt | --mortar-hunt]

The harness builds a laborer as hydran_setup lays it out, as far as these
rules read it: the position (+0x24) and angles (+0x30) with the body's
pointers to them (+0xD8, +0xDC), the target pointer (+0x158), range
(+0x164 = 0x7D00), close range (+0x1A8 = 0x1900), the drawn speeds
(+0x1BC, +0x1C0, +0x1C8) and turn rate (+0x1CC), the brain (+0x188,
hydran_brain_ctor 0x417F04 and behavior_stack_reset 0x417978), the steering
(+0x18C, 0x417FE8, 0x418138, width 0x80) and the three rule sub-objects
whose byte +8 the rules switch (+0x17C, +0x180, +0x184). A is an 8-byte
object whose +4 is the squad record, B one whose +4 is the actor; nav
points go where nav_point_get (0x4843A8) reads them.

Then a scripted run of STEPS: each sets the inputs it names (the rest carry
over from the step before), calls one rule with EAX A and EDX B, and
records the result, the draws, the brain's stack, the actor's fields the
rules write and the steering's. The rules:

    0  the hunt's condition (0x445CBC)     4  Hold's run (0x44523C)
    1  the hunt's run (0x445EE8)           5  avoid the cliff edge (0x47F1BC)
    2  the hunt's end (0x4466EC)           6  Fire On's run (0x47EEF0)
    3  Hunt's run (0x47ECE0)               7  Search & Destroy's run (0x47E140)
    8  Attack's run (0x47EAD0)             9  Flee's run (0x47E8DC)

tests/phase4/test_hy_rules.c runs the same steps on the port's rules (as
laborer_setup registers them) and compares. The tool prints the steps and
a hash of each step's record with its main fields, or with --rows each
record in full. With --assassin it checks the transition from Hold to
Search & Destroy on a walking assassin (1070) instead. With --assassin-hunt
it isolates that class's +0x184 rule with the player in sight.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import emulate_unit_load as eul  # noqa: E402

SEED = 0x13572468
RULES = (0x445CBC, 0x445EE8, 0x4466EC, 0x47ECE0, 0x44523C, 0x47F1BC, 0x47EEF0, 0x47E140,
         0x47EAD0, 0x47E8DC)
NAV_BASE = 0xA01AC0
# the nav points' positions, deviation and acceptance radii, world units
NAVS = (((8000, 30000, 600), 640, 1600), ((20000, 20000, 300), 1280, 800), ((-4000, 9000, 0), 320, 3200))
F1BC, F1C0, F1C8, F1CC = 21, 23, 26, 250
KEEP = -0x80000000
# the inputs of a step, in the order of the C table
FIELDS = ("fn", "brain_reset", "px", "py", "pz", "a0", "a1", "a2", "tgt", "tx", "ty", "tz",
          "kind_da", "sight", "damaged", "falling", "fell_long", "dt",
          "spx", "spy", "spz", "hk", "hpx", "hpy", "hpz", "hf", "hw", "hsx", "hsy", "hsz",
          "ord_t", "ord_nav", "seed", "sst", "thr", "rs", "ord_len", "ord_nav1", "ord_nav2")


def seed_where(test) -> int:
    """A rand() state whose next draw passes test."""
    seed = SEED
    while True:
        seed = (seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        nxt = (seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        if test((nxt >> 16) & 0x7FFF):
            return seed - (1 << 32) if seed >= 0x80000000 else seed


def state9_seed() -> int:
    """The hunt's state 9 comes when rand() % 0x400 is below 0x20."""
    return seed_where(lambda r: r % 0x400 < 0x20)


def steps() -> list[dict]:
    """The script: hand-made cases for each branch, then random ones."""
    rng = random.Random(SEED)
    out: list[dict] = []

    def st(**k) -> None:
        out.append(k)

    pos = dict(px=10000, py=10000, pz=500, a0=0, a1=0, a2=0, dt=2)
    # the hunt's condition: no target; out of range; a unit; the player far,
    # unseen, then close and seen (four draws)
    st(fn=0, brain_reset=1, tgt=0, kind_da=2, sight=0, damaged=0, falling=0, fell_long=0, **pos)
    st(fn=0, tgt=1, tx=10000, ty=10000 + 0x7D00 + 0xC81, tz=500)
    st(fn=0, ty=10000 + 0x7D00 + 0xC80)
    st(fn=0, tx=10000, ty=10000 + 0x7D00, tz=500, kind_da=1)
    st(fn=0, kind_da=2, ty=10000 + 0x1F41)
    st(fn=0, ty=10000 + 0x1F40, sight=0)
    st(fn=0, ty=10000 + 0x1F40, sight=1)
    # the hunt's run for each kind
    st(fn=1, brain_reset=1, hk=0)
    st(fn=1, brain_reset=1, hk=4)
    st(fn=1, brain_reset=1, hk=1, spx=10300, spy=10900, spz=500, sight=0)          # drive to the point, turn
    st(fn=1, brain_reset=1, hk=1, spx=-1, spy=10900, spz=500)                       # no point
    st(fn=1, brain_reset=1, hk=1, spx=10000, spy=10960, spz=500, sight=1, ty=10000 + 0x1800)  # face the target
    st(fn=1, brain_reset=1, hk=1, a2=0, spx=10000, spy=10960, spz=500, sight=0)     # straight on: push_replace
    st(fn=1, brain_reset=1, hk=1, a2=40, spx=10000, spy=10960, spz=500)             # a small turn: drive-turn
    st(fn=1, brain_reset=1, hk=1, a2=-0xE3)                          # the turn's edge: stop-turn
    st(fn=1, brain_reset=1, hk=1, a2=-0xE2)
    st(fn=1, brain_reset=1, hk=2, hpx=10500, hpy=12000, hpz=500, hf=0, hw=50)       # far from the point
    st(fn=1, brain_reset=1, hk=2, hpx=10100, hpy=10100, hpz=500, a2=0)              # at it, facing: stand
    st(fn=1, brain_reset=1, hk=2, a2=1500)                                          # at it, not facing: turn
    st(fn=1, brain_reset=1, hk=3, tx=10300, ty=10300, tz=500, sight=1, a2=0)       # a unit, close, seen
    st(fn=1, brain_reset=1, hk=3, a2=1500)
    st(fn=1, brain_reset=1, hk=3, a2=512)
    st(fn=1, brain_reset=1, hk=3, sight=0)                                          # unseen: steer for it
    st(fn=1, brain_reset=1, hk=3, tx=10000, ty=20000, sight=1)                      # far: steer for it
    st(fn=1, brain_reset=1, hk=3, tx=10300, ty=10300, a2=512, seed=state9_seed())  # state 9
    st(fn=1, brain_reset=1, hk=2, tx=10000, ty=12000, hpx=10000, hpy=10000 + 0x280, hpz=500)
    st(fn=1, brain_reset=1, hk=2, hpy=10000 + 0x281)                 # just past the point's edge
    st(fn=1, tgt=0)                                                  # no target: nothing
    # the hunt's end for each kind
    for hk in range(5):
        st(fn=2, hk=hk, tgt=1, tx=10000, ty=10000 + 0x1000, tz=500, sight=1, damaged=0, falling=0)
    st(fn=2, hk=1, falling=1)
    st(fn=2, hk=1, falling=0, damaged=1)
    st(fn=2, hk=3, damaged=1)
    st(fn=2, hk=0, damaged=0, ty=10000 + 0x7D00 - 0xC80)
    st(fn=2, hk=0, ty=10000 + 0x7D00 - 0xC7F)
    st(fn=2, hk=1, kind_da=1)
    st(fn=2, hk=1, kind_da=2, ty=10000 + 0x1900 - 0x640, sight=1)
    st(fn=2, hk=1, sight=0)
    st(fn=2, hk=2, hf=10, hw=9, sight=0)
    st(fn=2, hk=2, hf=9, hw=9, hsx=10000, hsy=10000 + 0x1000, hsz=500, ty=10000 + 0x1000 + 0x672)
    st(fn=2, hk=2, ty=10000 + 0x1000, hpx=10000, hpy=10000 + 0x281, hpz=500)
    st(fn=2, hk=2, hpy=10000 + 0x280, sight=1)
    st(fn=2, hk=2, sight=0)
    st(fn=2, hk=3, kind_da=1)
    st(fn=2, hk=3, kind_da=2)
    # Hunt's run: with a target, then without (wander, turns by the heading)
    st(fn=3, brain_reset=1, tgt=1, kind_da=2)
    st(fn=3, tgt=0, a2=0, spx=10000, spy=11000, spz=500)
    st(fn=3, a2=-1500)
    st(fn=3, brain_reset=1, a2=-40)
    st(fn=3, brain_reset=1, a2=0)
    st(fn=3, brain_reset=1, a2=-0xE3)                                # the turn's edge: drive-turn
    st(fn=3, brain_reset=1, a2=-0xE4)
    # Hold's run: at a point beyond its radius, the current location
    st(fn=4, brain_reset=1, ord_t=2, ord_nav=0, tgt=1, tx=10000, ty=12000, tz=500, sight=1)
    st(fn=4, ord_t=3, ord_nav=1, a2=1000)
    st(fn=4, brain_reset=1, ord_t=0, ord_nav=2, a2=-2000)
    st(fn=4, brain_reset=1, ord_t=2, ord_nav=1, a2=20, sst=0)       # clear probe: small turn
    st(fn=4, brain_reset=1, a2=-0x38)                                # the turn's edge
    st(fn=4, brain_reset=1, a2=-0x39)
    st(fn=4, brain_reset=1, ord_t=5, ord_nav=0, a2=0)
    st(fn=4, a2=1500)
    st(fn=4, tgt=0)
    # the cliff rule
    st(fn=5, brain_reset=1, falling=0)
    st(fn=5, falling=1, fell_long=1)
    st(fn=5, falling=1, fell_long=0, a2=1800)
    st(fn=5, a2=-300)

    # Fire On: turning to the order's nav point, then facing it exactly
    st(fn=6, brain_reset=1, ord_t=2, ord_nav=0, px=8000, py=10000, pz=500, a0=0, a1=0, a2=300)
    st(fn=6, brain_reset=1, a2=0, seed=seed_where(lambda r: r % 0x400 > 0x200))
    st(fn=6, brain_reset=1, a2=0, seed=seed_where(lambda r: r % 0x400 == 0x200))
    st(fn=6, brain_reset=1, a2=0, seed=seed_where(lambda r: r % 0x400 < 0x200))
    st(fn=6, brain_reset=1, ord_t=2, ord_nav=1, a2=0)
    st(fn=6, ord_t=3, ord_nav=2, a2=-1000)
    st(fn=3, brain_reset=1, tgt=1, tx=8000, ty=12000, tz=500, kind_da=2)

    # Search & Destroy: walking a route of three navs, then threatened
    st(fn=7, brain_reset=1, tgt=0, thr=0, rs=0, ord_t=3, ord_nav=0, ord_len=3, ord_nav1=1,
       ord_nav2=2, px=8000, py=10000, pz=500, a0=0, a1=0, a2=0, sst=2)
    st(fn=7, brain_reset=1, spx=8000, spy=10960, spz=500, a2=0, sst=0)   # facing the heading
    st(fn=7, brain_reset=1, a2=-0x38)
    st(fn=7, brain_reset=1, a2=-0x39)
    st(fn=7, brain_reset=1, px=8000, py=30000 - 1600, pz=0)             # at the radius's edge
    st(fn=7, brain_reset=1, py=30000 - 1599)                             # within: on to nav 1
    st(fn=7, brain_reset=1, rs=2, px=-4000, py=9000 - 3100)              # the last: back to 0
    st(fn=7, brain_reset=1, tgt=1, tx=8000, ty=12000, tz=500, thr=0)
    st(fn=7, brain_reset=1, thr=1)                                       # threatened: the hunt
    st(fn=7, brain_reset=1, thr=2)                                       # only 1 is threatened
    st(fn=7, brain_reset=1, tgt=0, thr=1)

    # Attack: Hunt's run, driving at +0x1C0
    st(fn=8, brain_reset=1, tgt=1, tx=8000, ty=12000, tz=500, kind_da=2, px=10000, py=10000,
       pz=500, a0=0, a1=0, a2=0)
    st(fn=8, brain_reset=1, tgt=0, spx=10000, spy=11000, spz=500, sst=0)  # straight on: drive
    st(fn=8, brain_reset=1, a2=-0xE3)                                    # the turn's edge
    st(fn=8, brain_reset=1, a2=-0xE4)                                    # past it: stop-turn
    st(fn=8, a2=-1500)                                                   # already turning
    st(fn=8, brain_reset=1, spx=10000, spy=10000 + 0x80, a2=40)          # at the point

    # Flee: wandering without a target, steering about one with it. The
    # steering's heading is -1s from the step before, so the turn's edge is
    # at a yaw of -0x39.
    st(fn=9, brain_reset=1, tgt=0, spx=10000, spy=11000, spz=500, a2=0)
    st(fn=9, brain_reset=1, a2=-0x39)
    st(fn=9, brain_reset=1, a2=-0x3A)
    st(fn=9, a2=-1500)                                                   # already turning
    st(fn=9, brain_reset=1, a2=-1)                                       # on the heading
    st(fn=9, brain_reset=1, a2=0)                                        # a drive-turn on top
    st(fn=9, a2=-0x3A)                                                   # so no stop-turn
    st(fn=9, brain_reset=1, tgt=1, tx=8000, ty=12000, tz=500, kind_da=2, a2=0)
    st(fn=9, brain_reset=1, tgt=0)                     # no target: still pointed at the player
    st(fn=6, brain_reset=1, ord_t=2, ord_nav=0, px=8000, py=10000, pz=500, a0=0, a1=0, a2=0)
    st(fn=9, brain_reset=1)                            # Fire On's nav point, faced: Flee from it

    # random runs of the hunt: condition, then run and end until it ends
    for _ in range(12):
        d = rng.choice((0x600, 0x1800, 0x2400, 0x8000, 0x9000))
        ang = rng.randrange(4096)
        tx = 10000 + rng.randint(-d, d)
        ty = 10000 + rng.randint(-d, d)
        st(fn=0, brain_reset=rng.choice((0, 1)), tgt=1, tx=tx, ty=ty, tz=rng.randint(300, 700),
           kind_da=rng.choice((1, 2, 2, 2)), sight=rng.choice((0, 1, 1)), damaged=0, falling=0,
           fell_long=0, px=10000, py=10000, pz=500, a0=rng.randint(-30, 30), a1=0,
           a2=ang - 2048, dt=rng.choice((1, 2, 3, 4)))
        for _ in range(4):
            st(fn=1, spx=10000 + rng.randint(-900, 900), spy=10000 + rng.randint(-900, 900),
               spz=500, a2=rng.randrange(4096) - 2048, sight=rng.choice((0, 1)),
               dt=rng.choice((1, 2, 3)))
            st(fn=2, damaged=rng.choice((0, 0, 0, 1)))
    # Hold at nav 2. The deviation is 320 and target range is 32000.
    st(fn=4, brain_reset=1, ord_t=2, ord_nav=2, px=-3679, py=9000, pz=0,
       a0=-5, a1=8, a2=800, dt=2, tgt=0, sight=0, seed=SEED, sst=2)
    st(fn=4, px=-3680)                             # actor on the boundary, no target
    st(fn=4, brain_reset=1, tgt=1, tx=28321, ty=9000, tz=0)  # out of range by one
    st(fn=4, brain_reset=1, tx=-3680, px=-4000)    # target on the boundary
    st(fn=4, tx=-4100, a2=0)
    st(fn=4, tx=-4000, ty=9250, a2=0)
    st(fn=4, px=-4320, tx=-4000, ty=9300, a2=1024, sight=1)
    st(fn=4, brain_reset=1, tx=-4000, ty=9000, tz=320, a2=400)
    st(fn=4, tgt=0)
    st(fn=4, brain_reset=1, px=-4321, a2=50)
    return out


class Rules:
    """The laborer's rule state in the emulated exe."""

    def __init__(self, exe: Path) -> None:
        self.emu = emu = eul.Emu(exe)
        self.mu = emu.mu
        a = self.actor = emu.alloc(0x220)
        self.body = a + 0xCC
        self.brain = emu.alloc(0x334)
        self.steer = emu.alloc(0x98)
        self.subs = [emu.alloc(0x18) for _ in range(3)]
        self.squad = emu.alloc(0x100)
        self.tpos = emu.alloc(16)
        self.A = emu.alloc(8)
        self.B = emu.alloc(8)
        self.w(self.A + 4, "<I", self.squad)
        self.w(self.B + 4, "<I", a)
        self.w(a + 0xD8, "<I", a + 0x24)
        self.w(a + 0xDC, "<I", a + 0x30)
        emu.call(0x417F04, self.brain, self.body)
        emu.call(0x417978, self.brain)
        emu.call(0x417FE8, self.steer, self.body)
        emu.call(0x418138, self.steer)
        emu.call(0x418230, self.steer, 0x80)
        self.w(a + 0x188, "<I", self.brain)
        self.w(a + 0x18C, "<I", self.steer)
        for off, sub in zip((0x17C, 0x180, 0x184), self.subs):
            self.w(a + off, "<I", sub)
        self.w(a + 0x164, "<i", 0x7D00)
        self.w(a + 0x1A8, "<i", 0x1900)
        self.w(a + 0x1BC, "<i", F1BC)
        self.w(a + 0x1C0, "<i", F1C0)
        self.w(a + 0x1C8, "<i", F1C8)
        self.w(a + 0x1CC, "<i", F1CC)
        self.w(a + 0x1E8, "<B", 1)
        for i, (p, dev, acc) in enumerate(NAVS):
            self.w(NAV_BASE + i * 24, "<3i", *p)
            self.w(NAV_BASE + i * 24 + 0xC, "<i", acc)
            self.w(NAV_BASE + i * 24 + 0x10, "<i", dev)
        emu.seed = SEED

    def w(self, va: int, fmt: str, *v) -> None:
        self.mu.mem_write(va, struct.pack(fmt, *v))

    def r(self, va: int, fmt: str):
        return struct.unpack(fmt, self.mu.mem_read(va, struct.calcsize(fmt)))

    def apply(self, s: dict) -> None:
        a = self.actor

        if s.get("brain_reset"):
            self.emu.call(0x417978, self.brain)
        for i, k in enumerate(("px", "py", "pz")):
            if k in s:
                self.w(a + 0x24 + 4 * i, "<i", s[k])
        for i, k in enumerate(("a0", "a1", "a2")):
            if k in s:
                self.w(a + 0x30 + 2 * i, "<h", s[k])
        if "tgt" in s:
            self.w(a + 0x158, "<I", self.tpos if s["tgt"] else 0)
        for i, k in enumerate(("tx", "ty", "tz")):
            if k in s:
                self.w(self.tpos + 4 * i, "<i", s[k])
        if "kind_da" in s:
            self.w(self.squad + 0xDA, "<B", s["kind_da"])
        for k, off, fmt in (("sight", 0x1D4, "<i"), ("damaged", 0x1A4, "<B"), ("falling", 0x1B8, "<B"),
                            ("fell_long", 0x1F0, "<i"), ("hk", 0x1E8, "<B"), ("hf", 0x1E0, "<i"),
                            ("hw", 0x1E4, "<i")):
            if k in s:
                self.w(a + off, fmt, s[k])
        if "dt" in s:
            self.w(0x52CEC0, "<h", s["dt"])
        for i, k in enumerate(("spx", "spy", "spz")):
            if k in s:
                self.w(self.steer + 0x1C + 4 * i, "<i", s[k])
        for base, ks in ((0x1AC, ("hpx", "hpy", "hpz")), (0x200, ("hsx", "hsy", "hsz"))):
            for i, k in enumerate(ks):
                if k in s:
                    self.w(a + base + 4 * i, "<i", s[k])
        if "seed" in s:
            self.emu.seed = s["seed"] & 0xFFFFFFFF
        if "sst" in s:
            self.w(self.steer + 0x28, "<i", s["sst"])
        if "ord_t" in s:
            self.w(self.squad + 0xA7, "<b", 0)
            self.w(self.squad + 0xAC, "<B", 5)
            self.w(self.squad + 0xAD, "<B", s["ord_t"])
            self.w(self.squad + 0xAF, "<B", s["ord_nav"])
        for k, off in (("ord_len", 0xAE), ("ord_nav1", 0xB0), ("ord_nav2", 0xB1)):
            if k in s:
                self.w(self.squad + off, "<B", s[k])
        if "thr" in s:
            self.w(a + 0x16A, "<B", s["thr"])
        if "rs" in s:
            self.w(a + 0x16B, "<b", s["rs"])
        # the actor's mode, to see the rules clear it
        self.w(a + 0x11C, "<i", 7)

    def record(self, ret: int, draws: int) -> list[int]:
        a, b, st = self.actor, self.brain, self.steer
        i32 = lambda va: self.r(va, "<i")[0]  # noqa: E731
        u8 = lambda va: self.r(va, "<B")[0]  # noqa: E731
        count = i32(b + 4)
        rec = [ret, draws, count]
        for k in range(5):
            if k < count:
                e = b + 0x44 + 0x28 * k
                rec += [i32(b + 8 + 4 * k), i32(b + 0x1C + 4 * k), i32(b + 0x30 + 4 * k),
                        *self.r(e, "<3i"), i32(e + 0xC), i32(e + 0x10), *self.r(e + 0x14, "<3h"),
                        i32(e + 0x20)]
            else:
                rec += [0] * 12
        tt = i32(a + 0x158) & 0xFFFFFFFF
        if tt == 0:
            target_ = (0, 0)
        elif tt == self.tpos:
            target_ = (1, 0)
        elif NAV_BASE <= tt < NAV_BASE + 24 * len(NAVS):
            target_ = (4, (tt - NAV_BASE) // 24)
        else:
            target_ = (5, 0)
        tp = i32(st + 0x34) & 0xFFFFFFFF
        if tp == 0:
            target = (0, 0)
        elif tp == a + 0x1AC:
            target = (1, 0)
        elif NAV_BASE <= tp < NAV_BASE + 24 * len(NAVS):
            target = (2, (tp - NAV_BASE) // 24)
        elif tp == self.tpos:
            target = (3, 1)
        else:
            target = (3, 0)
        rec += [u8(a + 0x168), i32(a + 0x19C), *self.r(a + 0x190, "<3i"), *self.r(a + 0x1AC, "<3i"),
                i32(a + 0x1E0), i32(a + 0x1E4), u8(a + 0x1E8), *self.r(a + 0x200, "<3i"),
                i32(a + 0x11C), *(u8(sub + 8) for sub in self.subs),
                u8(st + 0x2C), self.r(st + 0x3C, "<b")[0], *target, i32(st + 0x40), i32(st + 0x44),
                i32(st + 0x28), i32(st + 8), i32(st + 0xC), self.r(st + 0x10, "<b")[0], i32(st),
                *self.r(st + 0x12, "<3h"), *self.r(st + 0x1C, "<3i"), *target_,
                self.r(a + 0x16B, "<b")[0]]
        return rec

    def step(self, s: dict) -> list[int]:
        self.apply(s)
        d0 = len(self.emu.draws)
        ret = self.emu.call(RULES[s["fn"]], self.A, self.B)
        return self.record(ret - (1 << 32) if ret >= 0x80000000 else ret, len(self.emu.draws) - d0)


def fnv(vals: list[int]) -> int:
    h = 0x811C9DC5
    for b in struct.pack(f"<{len(vals)}i", *vals):
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def assassin_rules(exe: Path) -> Rules:
    """Use the walking assassin's vtable, turning rate, close range and probe."""
    r = Rules(exe)
    vtable = next(row["vtable"] for row in eul.class_rows(exe) if row["type"] == 1070)
    r.w(r.actor + 0x3C, "<I", vtable)
    r.w(r.actor + 0x1CC, "<i", 568)
    r.w(r.actor + 0x1A8, "<i", 0x5780)
    r.emu.call(0x418230, r.steer, 0xA0)
    r.emu.call(0x418228, r.steer, 0x780)
    return r


def assassin_route(exe: Path) -> list[list[int]]:
    """One current Hold, the incoming route, Hold end, steering and Search & Destroy."""
    r = assassin_rules(exe)
    # Clear ray. The saved position stays at zero, beyond the ground-test radius.
    ray = r.emu.alloc(0x40)
    r.emu.stubs[0x4C8F64] = lambda: r.emu._ret(ray, 12)
    r.mu.hook_add(eul.UC_HOOK_CODE, r.emu._stub, begin=0x4C8F64, end=0x4C8F64)
    r.apply(dict(px=10000, py=10000, pz=500, a2=500, dt=2, tx=13000, ty=10000,
                 tz=500, tgt=1, ord_t=5, ord_nav=0))
    records = []
    for i, va in enumerate((0x41A680, 0x41A680, 0x47D47C, 0x4182D8, 0x47D36C, 0x47E140)):
        if i == 1:
            r.apply(dict(ord_t=3, ord_nav=2, ord_len=3))
            r.w(r.squad + 0xAC, "<B", 2)
        before = len(r.emu.draws)
        if va == 0x4182D8:
            r.emu.call(va, r.steer)
            ret = 0  # the steering tick returns void
        else:
            ret = r.emu.call(va, r.A, r.B)
        records.append(r.record(ret, len(r.emu.draws) - before))
    # The same class on point Hold, on the inside boundary and without a target.
    for state in (dict(brain_reset=1, ord_t=2, ord_nav=2, px=-4000, py=9000, pz=0, a2=800,
                       tx=-3680, ty=9000, tz=0, seed=SEED),
                  dict(a2=0), dict(tgt=0), dict(tgt=1, tx=28001)):
        r.apply(state)
        before = len(r.emu.draws)
        ret = r.emu.call(0x41A680, r.A, r.B)
        records.append(r.record(ret, len(r.emu.draws) - before))
    return records


def assassin_hunt(exe: Path) -> list[list[int]]:
    """The assassin's hunt condition, both turns and the wait boundary."""
    r = assassin_rules(exe)
    r.w(r.actor + 0x20, "<2h", 70, 70)
    r.w(r.actor + 0x1BC, "<i", 78)
    r.w(r.steer + 0x12, "<3h", 0, 0, -838)
    r.apply(dict(tgt=1, kind_da=2, sight=1, thr=1, dt=2, sst=0, seed=1576125677,
                 px=-20790, py=16592, pz=-10713, a2=-1902,
                 tx=-15360, ty=3072, tz=-10937))
    records = []

    def check(va: int) -> None:
        before = len(r.emu.draws)
        ret = r.emu.call(va, r.A, r.B)
        records.append(r.record(ret, len(r.emu.draws) - before))

    condition, run, end = 0x41B2A4, 0x41B59C, 0x41C58C
    check(condition)
    check(run)
    check(end)
    # Isolate a smaller turn without completing the previous stop-turn.
    r.apply(dict(brain_reset=1))
    r.w(r.steer + 0x12, "<3h", 0, 0, -2021)
    check(run)
    check(end)
    for frames in (77, 78):
        r.apply(dict(hf=frames))
        check(end)

    # Fresh actor for each branch. Isolate the decision, one run and its
    # end check from the body and the next steering probe.
    # dy, target kind, HP, sight, seed, yaw, probe yaw, already at flank
    for dy, kind, hp, sight, seed, yaw, heading, arrived in (
        (36000, 2, 70, 1, 1, 0, 0, False),
        (25000, 2, 70, 1, 1, 0, 0, False),
        (12000, 2, 70, 0, 1, 0, 171, False),
        (12000, 2, 70, 1, 0, 0, -170, False),
        (12000, 2, 70, 1, 1576125677, 0, 170, False),
        (12000, 2, 70, 1, 1576125677, 0, 200, True),
        (12000, 2, 70, 1, 1576125677, 500, 0, True),
        (12000, 2, 23, 1, 1, 0, 0, False),
        (12000, 1, 70, 1, 1, 0, -171, False),
        (1000, 1, 70, 1, 1, 0, 0, False),
        (1000, 1, 70, 1, 1, 260, 0, False),
    ):
        r = assassin_rules(exe)
        r.w(r.actor + 0x20, "<2h", hp, 70)
        r.w(r.actor + 0x1BC, "<i", 78)
        r.w(r.steer + 0x12, "<3h", 0, 0, heading)
        r.apply(dict(tgt=1, kind_da=kind, sight=sight, thr=1, dt=2, sst=0, seed=seed,
                     px=5000, py=5000, pz=0, a2=yaw, tx=5000, ty=5000 + dy, tz=0))
        check(condition)
        if arrived:
            r.apply(dict(hpx=5000, hpy=5000, hpz=0))
        check(run)
        check(end)
    return records


def mortar_hunt(exe: Path) -> list[list[int]]:
    """Mortar condition, one run and end for each branch and turn boundary."""
    vtable = next(row["vtable"] for row in eul.class_rows(exe) if row["type"] == 1030)
    records = []
    # Change before run: 1 sight lost. Before end: 2 empty, 3 target moved.
    for dy, kind, hp, sight, seed, yaw, heading, rounds, change in (
        (36000, 2, 18, 1, 1, 0, 0, 3, 0),
        (25000, 2, 18, 1, 1, 0, 227, 3, 0),
        (12000, 2, 18, 0, 1, 0, -228, 3, 0),
        (12000, 2, 18, 1, 1, 0, 0, 3, 0),
        (12000, 2, 18, 1, 1, 227, 0, 3, 0),
        (12000, 2, 18, 1, 1, -228, 0, 3, 0),
        (12000, 2, 18, 1, 1, 0, 228, 3, 1),
        (12000, 2, 18, 1, 1, 0, 0, 2, 0),
        (12000, 2, 6, 1, 1, 0, 0, 3, 0),
        (12000, 1, 18, 1, 1, 0, -227, 3, 0),
        (1000, 1, 18, 1, 1, 0, 0, 3, 0),
        (1000, 1, 18, 1, 1, 260, 0, 3, 0),
        (12000, 2, 18, 1, 1, 0, 0, 3, 2),
        (12000, 2, 18, 1, 1, 0, 0, 3, 3),
    ):
        r = Rules(exe)
        r.w(r.actor + 0x3C, "<I", vtable)
        r.w(r.actor + 0x20, "<2h", hp, 18)
        r.w(r.actor + 0x64, "<2h", 3, rounds)
        r.w(r.actor + 0x1CC, "<i", 284)
        r.w(r.actor + 0x1A8, "<i", 0x5780)
        r.emu.call(0x418230, r.steer, 224)
        r.emu.call(0x418228, r.steer, 640)
        r.w(r.steer + 0x12, "<3h", 0, 0, heading)
        r.apply(dict(tgt=1, kind_da=kind, sight=sight, thr=1, dt=2, sst=0, seed=seed,
                     px=5000, py=5000, pz=0, a2=yaw, tx=5000, ty=5000 + dy, tz=0))
        for step, va in enumerate((0x4243E0, 0x424690, 0x424EC8)):
            if step == 1 and change == 1:
                r.apply(dict(sight=0))
            if step == 2 and change == 2:
                r.w(r.actor + 0x66, "<h", 0)
            if step == 2 and change == 3:
                r.apply(dict(ty=5000 + dy + 1650))
            before = len(r.emu.draws)
            ret = r.emu.call(va, r.A, r.B)
            records.append(r.record(ret, len(r.emu.draws) - before))
    return records


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", action="store_true", help="print every step's record")
    fixture = ap.add_mutually_exclusive_group()
    fixture.add_argument("--assassin", action="store_true", help="print the walking assassin route fixture")
    fixture.add_argument("--assassin-hunt", action="store_true", help="print the walking assassin hunt fixture")
    fixture.add_argument("--mortar-hunt", action="store_true", help="print the mortar hunt fixture")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_laborer_rules: needs the unicorn Python package", file=sys.stderr)
        return 2
    if args.assassin or args.assassin_hunt or args.mortar_hunt:
        if args.mortar_hunt:
            records = mortar_hunt(args.exe)
        else:
            records = assassin_hunt(args.exe) if args.assassin_hunt else assassin_route(args.exe)
        for i, rec in enumerate(records):
            if args.rows:
                print(i, *rec)
            else:
                print(f"0x{fnv(rec):08X}u,")
        return 0
    rules = Rules(args.exe)
    script = steps()
    recs = [rules.step(s) for s in script]
    if args.rows:
        for i, (s, r) in enumerate(zip(script, recs)):
            print(i, s.get("fn"), " ".join(str(v) for v in r))
        return 0
    print("/* Generated by tools/emulate_laborer_rules.py from GOG 1.00 outwars.exe. */")
    print(f"#define LR_STEPS {len(script)}")
    print(f"#define LR_RECORD {len(recs[0])}")
    print("static const int32_t lr_steps[LR_STEPS][%d] = {" % len(FIELDS))
    print("    /* " + ", ".join(FIELDS) + " (K: keep) */")
    for s in script:
        vals = ["K" if k not in s else str(s[k]) for k in FIELDS]
        print("    {" + ", ".join(vals) + "},")
    print("};")
    print("/* each step: the record's hash, then the result, the draws, the stack's count and top")
    print(" * state, priority and tag, the hunt's kind, the steering's on, mode and target */")
    print("static const int32_t lr_expect[LR_STEPS][11] = {")
    for r in recs:
        tail = r[3 + 60:]
        key = [r[0], r[1], r[2], r[3], r[4], r[5], tail[10], tail[18], tail[19], tail[20]]
        h = fnv(r)
        print("    {" + ", ".join([f"(int32_t)0x{h:08X}u"] + [str(v) for v in key]) + "},")
    print("};")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
