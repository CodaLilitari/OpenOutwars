#!/usr/bin/env python3
"""Run the laborer's Hunt, Hold, Fire On, Search & Destroy, Attack, Flee and cliff rules of outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_laborer_rules.py EXE [--rows] [--assassin | --assassin-hunt | --mortar-hunt]
    python3 tools/emulate_laborer_rules.py EXE --hold > tests/phase4/hy_hold_golden.h
    python3 tools/emulate_laborer_rules.py EXE --orders > tests/phase4/hy_orders_golden.h
    python3 tools/emulate_laborer_rules.py EXE --grab > tests/phase4/hy_grab_golden.h
    python3 tools/emulate_laborer_rules.py EXE --shots > tests/phase4/hy_shots_golden.h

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
it isolates that class's +0x184 rule with the player in sight. --hold runs
one script of cases on every class's Hold, and the defenders' Freeze, and
prints the header that test_hy_rules.c replays them from. --orders runs the
class's own constructor and setup, finds the order rules by the names it
registers them under, and runs each on ORDER_SCENES random scenes of
ORDER_STEPS steps. The scenes come from the game's rand() on a seed of
their own, which the test repeats, so the header holds only a hash for
each class and order. --grab does the same with the direct chase of the
three assassins and its end, on a player's record in the exe's own memory:
the jetpack, the player's damage and the sounds are stubs that answer from
the scene and count. --shots creates an actor of each type with unit_create
(0x412CC0) and calls its class's firing slot (vtable +0x24) with its weapons
in random states; what makes the projectile (0x4AA084) is a stub that keeps
the block it was given. That header also lists the weapons that unit_create
gives every class but the marines.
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


def seed_where_nth(n: int, value: int) -> int:
    """A rand() state whose nth draw from here is value modulo 0x400."""
    seed = seed_where(lambda r: r % 0x400 == value) & 0xFFFFFFFF
    for _ in range(n - 1):  # the generator, stepped back
        seed = ((seed - 0x3039) * 0xEEB9EB65) & 0xFFFFFFFF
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


# --hold: the inputs of a step, in the order of the C table. top puts a
# behavior of that state on the stack first; np is +0x1FC; e17c, e180 and
# e184 are the enabled bytes; h0 and h2 the steering's heading.
HOLD_FIELDS = ("brain_reset", "top", "px", "py", "pz", "a0", "a1", "a2", "tgt", "tx", "ty", "tz",
               "dt", "hk", "np", "hpx", "hpy", "hpz", "ord_t", "ord_nav", "seed", "sst", "h0", "h2",
               "e17c", "e180", "e184")
# class, type, the run; Hold and then Freeze
HOLD_RUNS = (("laborer", 1020, 0x44523C), ("defender", 1030, 0x4250F4), ("assassin", 1070, 0x41A680))
FREEZE_RUNS = (("mortar", 1030), ("missile", 1090), ("small", 1110))
FREEZE_RUN = 0x42423C


def hold_steps() -> list[dict]:
    rng = random.Random(SEED + 1)
    out: list[dict] = []

    def st(**k) -> None:
        out.append(k)

    # nav 1 is at (20000, 20000, 300) with a deviation radius of 1280, so a
    # post is 960 from it. Start inside, the target north and out of the radius.
    st(brain_reset=1, px=20100, py=20000, pz=300, a0=3, a1=-4, a2=500, tgt=1, tx=20000, ty=26000,
       tz=500, dt=2, hk=1, np=1, hpx=0, hpy=0, hpz=0, ord_t=2, ord_nav=1, seed=SEED, sst=0, h0=5,
       h2=900, e17c=0, e180=0, e184=1)                      # a post is drawn, then the walk to it
    st(px=20110, py=20010)                                  # on the way: no other draw of a post
    for seed in range(1, 9):
        st(brain_reset=1, hk=1, np=1, seed=seed * 977)      # both sides of the bearing
    st(brain_reset=1, hk=0, np=1)                           # still walking: none is due
    st(brain_reset=1, hk=2, np=1)                           # only 1 stands on a post
    st(brain_reset=1, hk=0x81, np=1)                        # a signed byte in the original
    # the edges of the post's reach
    st(brain_reset=1, hk=0, np=0, hpx=20000, hpy=20960, hpz=300, px=20000, py=20960 - 0x13F, a2=0)
    st(brain_reset=1, hk=0, py=20960 - 0x140)
    st(brain_reset=1, hk=0, py=20960 - 0x141)
    # on the post: the stand and the turn, both edges, several draws each
    st(brain_reset=1, py=20960)
    for a2 in (0xE3, 0xE4, -0xE3, -0xE4, 2047, -2048):
        for seed in (3, 5, 11, 31):
            st(brain_reset=1, a2=a2, seed=seed * 7919)
    # the idle pose's odds, wherever in the tick its draw comes
    idle = [seed_where_nth(n, v) for n in (2, 3, 4) for v in (63, 64, 65)]
    for seed in idle:
        st(brain_reset=1, a2=0, seed=seed)
    # a quarter turn round the point, seen from it; hk is 1 on the post
    st(brain_reset=1, a2=0, hk=1, tx=26000, ty=20000, tz=300)      # 0x400
    st(brain_reset=1, a2=0, hk=1, np=0, tx=26000, ty=20010)        # just under
    st(brain_reset=1, a2=0, hk=1, np=0, tx=14000, ty=20000)        # -0x400
    st(brain_reset=1, a2=0, hk=1, np=0, tx=14000, ty=20010)
    st(brain_reset=1, a2=0, hk=0, np=0, tx=20000, ty=14000)        # behind, but not on a post yet
    st(brain_reset=1)                                              # now it is, and one is due
    st()                                                           # drawn, and off to it
    st()
    # the steering's heading and state, and what is on the stack
    walk = dict(hk=0, np=0, hpx=20000, hpy=20960, hpz=300, px=20000, py=20100, tx=20000, ty=26000)
    st(brain_reset=1, h0=-1, h2=-1, **walk)
    st(brain_reset=1, h0=-1, h2=0)
    st(brain_reset=1, h0=0, h2=-1)
    for h2 in (0x38, 0x39, -0x38, -0x39, 0):
        st(brain_reset=1, h0=0, h2=h2, a2=0)
    for sst in (0, 1, 2):
        for top in (0, 1, 7, 8, 9, 10, 11):
            st(brain_reset=1, top=top, sst=sst, h2=700)
    # the same walk to the point from outside its radius, 1280 and past it
    st(brain_reset=1, sst=0, px=20000, py=20000 - 1280, hk=1, np=0)
    st(brain_reset=1, py=20000 - 1281, e180=0, e184=1)
    st(brain_reset=1, h0=-1, h2=-1)
    for sst in (0, 2):
        for top in (0, 1, 7, 8, 10, 11):
            st(brain_reset=1, top=top, sst=sst, h0=1, h2=-700)
    # inside with nothing to face: no target, then one past the range
    st(brain_reset=1, py=20000, tgt=0, e180=1, e184=1, hk=1, np=1)
    st(brain_reset=1, tgt=1, tx=20000, ty=20000 + 0x7D01, tz=300)
    st(brain_reset=1, ty=20000 + 0x7D00)
    # both inside the radius: the target's edge, the stand, the turn
    st(brain_reset=1, ty=20000 + 1280, a2=0, e180=1, e184=1)
    st(brain_reset=1, ty=20000 + 1281)
    for a2 in (0xE3, 0xE4, -0xE3, -0xE4):
        for seed in (3, 5, 11, 31):
            st(brain_reset=1, ty=20000 + 600, a2=a2, seed=seed * 7919, e180=1, e184=1)
    for seed in idle:
        st(brain_reset=1, a2=0, seed=seed)
    # the current location
    for a2 in (0xE3, 0xE4, -0xE3, -0xE4):
        for seed in (3, 5, 11, 31):
            st(brain_reset=1, ord_t=5, ord_nav=1, ty=26000, a2=a2, seed=seed * 104729, e180=1, e184=1)
    for seed in idle:
        st(brain_reset=1, a2=0, seed=seed)
    st(brain_reset=1, ty=20000 + 0x7D01)
    st(brain_reset=1, tgt=0)
    # random states, a few ticks each
    for _ in range(60):
        nav = rng.randrange(3)
        (nx, ny, nz), dev, _r = NAVS[nav]
        d, far = rng.choice((dev // 2, dev, 2 * dev)), rng.choice((600, 4000, 20000))
        st(brain_reset=rng.choice((0, 1)), px=nx + rng.randint(-d, d), py=ny + rng.randint(-d, d),
           pz=nz + rng.randint(-100, 100), a0=rng.randint(-60, 60), a1=rng.randint(-60, 60),
           a2=rng.randrange(4096) - 2048, tgt=rng.choice((0, 1, 1, 1, 1)),
           tx=nx + rng.randint(-far, far), ty=ny + rng.randint(-far, far), tz=nz + rng.randint(-300, 300),
           dt=rng.choice((1, 2, 3, 4)), hk=rng.choice((0, 1, 1, 3)), np=rng.choice((0, 1)),
           ord_t=rng.choice((0, 2, 2, 2, 3, 5, 255)), ord_nav=nav, seed=rng.getrandbits(31),
           sst=rng.choice((0, 1, 2)), h0=rng.choice((-1, 0, 40)), h2=rng.choice((-1, rng.randrange(4096) - 2048)),
           e17c=rng.choice((0, 1)), e180=rng.choice((0, 1)), e184=rng.choice((0, 1)))
        for _ in range(3):
            st(px=nx + rng.randint(-d, d), py=ny + rng.randint(-d, d), a2=rng.randrange(4096) - 2048,
               h2=rng.randrange(4096) - 2048)
    return out


class HoldRules(Rules):
    """One class's Hold: its vtable and type over the laborer's layout."""

    def __init__(self, exe: Path, typ: int) -> None:
        super().__init__(exe)
        vtable = next(row["vtable"] for row in eul.class_rows(exe) if row["type"] == typ)
        self.w(self.actor + 0x3C, "<I", vtable)
        self.w(self.actor + 0x14A, "<h", typ)

    def hold_step_state(self, s: dict) -> None:
        """The inputs of a step; a top below 0 leaves the stack as it is."""
        self.apply({k: v for k, v in s.items() if k in FIELDS})
        if s.get("top", -1) >= 0:
            self.emu.call(0x4179EC, self.brain, s["top"], 110, 77, (self.emu.alloc(0x28),))
        for k, off, fmt in (("np", 0x1FC, "<B"), ("f168", 0x168, "<B"), ("facing", 0x19C, "<i")):
            if k in s:
                self.w(self.actor + off, fmt, s[k])
        for k, off in (("h0", 0x12), ("h2", 0x16)):
            if k in s:
                self.w(self.steer + off, "<h", s[k])
        for k, sub in zip(("e17c", "e180", "e184"), self.subs):
            if k in s:
                self.w(sub + 8, "<B", s[k])

    def hold_step(self, s: dict, run: int) -> list[int]:
        self.hold_step_state(s)
        before = len(self.emu.draws)
        ret = self.emu.call(run, self.A, self.B)
        return self.record(ret, len(self.emu.draws) - before) + [self.r(self.actor + 0x1FC, "<B")[0]]


# --orders: the classes whose ground order rules are the shared ones, and
# those rules by the names their setups register them under
ORDER_TYPES = (1020, 1030, 1090, 1110, 1070, 1080, 1210, 1150, 1160, 1190, 1230, 1250, 1260)
ORDER_NAMES = ("patrol and evade", "patrol and defend", "search and destroy", "attack",
               "hold", "fire", "hunt", "flee")
ORDER_SCENES, ORDER_STEPS, ORDER_SEED = 300, 4, 0x2468ACE1
SEEN_AT = 74  # the first of +0x200's three fields in a record
# how far off its goal's bearing an actor in a lined-up scene looks: both
# sides of the two widths at which the rules change what they do
ORDER_EDGES = (0, 1, 0x38, 0x39, -0x38, -0x39, 0xE2, 0xE3, 0xE4, -0xE2, -0xE3, -0xE4)


class ScenePicks:
    """The scenes' generator: the game's rand() on its own seed."""

    def __init__(self) -> None:
        self.seed = ORDER_SEED

    def pick(self, n: int) -> int:
        self.seed = (self.seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        return ((self.seed >> 16) & 0x7FFF) % n

    def span(self, n: int) -> int:
        """-n..n"""
        return self.pick(2 * n + 1) - n

    def of(self, *values: int) -> int:
        return values[self.pick(len(values))]


def order_scene(g: ScenePicks) -> list[dict]:
    """One scene: a full state, then steps that move and turn the actor. In a
    third of them the nav point is due north of the actor and the target due
    north or south, some at the edge of Patrol & Defend's reach or of the
    actor's range. The order of the draws is test_hy_rules.c's (orders_replay)."""
    s = {"brain_reset": g.pick(2), "top": g.of(-1, -1, 0, 1, 7, 8, 9, 10, 11)}
    s["ord_t"] = g.of(2, 3, 5)
    s["ord_len"] = 1 + g.pick(3)
    s["ord_nav"], s["ord_nav1"], s["ord_nav2"] = g.pick(3), g.pick(3), g.pick(3)
    s["rs"] = g.pick(s["ord_len"])
    nav = NAVS[(s["ord_nav"], s["ord_nav1"], s["ord_nav2"])[s["rs"]]][0]
    d = g.of(200, 1500, 9000)
    s["px"], s["py"] = nav[0] + g.span(d), nav[1] + g.span(d)
    s["pz"] = nav[2] + g.span(100)
    s["a0"], s["a1"], s["a2"] = g.span(60), g.span(60), g.span(2047)
    s["tgt"] = min(g.pick(4), 1)
    d, k = g.of(700, 5000, 16000), 1 + g.pick(3)
    s["tx"], s["ty"] = s["px"] + k * g.span(d), s["py"] + k * g.span(d)
    s["tz"] = s["pz"] + g.span(300)
    s["thr"], s["dt"], s["hk"], s["np"] = g.pick(2), 1 + g.pick(4), g.of(0, 1, 1, 3), g.pick(2)
    for key, i in (("hpx", 0), ("hpy", 1), ("hpz", 2)):
        s[key] = nav[i] + g.span(1200)
    for key, i in (("spx", 0), ("spy", 1), ("spz", 2)):
        s[key] = nav[i] + g.span(3000)
    s["sst"] = g.pick(3)
    lost = g.pick(8) == 0
    s["h0"], s["h2"] = (-1, -1) if lost else (g.span(60), g.span(2047))
    s["e17c"], s["e180"], s["e184"] = g.pick(2), g.pick(2), g.pick(2)
    s["f168"], s["facing"] = g.pick(2), g.pick(2)
    s["seed"] = g.pick(0x8000) << 16 | g.pick(0x8000)
    lined_up = g.pick(3) == 0
    if lined_up:
        s["px"] = s["tx"] = nav[0]
        s["py"] = nav[1] - 400 - g.pick(9000)
        reach = g.of(0xC80, 0xC81, 0x7D00, 0x7D01, 200 + g.pick(20000))
        s["ty"] = s["py"] + (reach if g.pick(2) else -reach)
        s["tz"] = s["pz"]
        s["h0"], s["h2"], s["a2"] = 0, 0, g.of(*ORDER_EDGES)
    out = [s]
    for _ in range(ORDER_STEPS - 1):
        s = dict(s)
        if lined_up:
            s["a2"] = g.of(*ORDER_EDGES)
        else:
            s["a2"] = g.span(2047)
            s["h2"] = -1 if lost else g.span(2047)
            s["px"] += g.span(60)
            s["py"] += g.span(60)
        out.append({k: s[k] for k in ("px", "py", "a2", "h2")})
    return out


class ClassRules(HoldRules):
    """An actor as its class's own constructor and setup leave it, with the
    order rules looked up by name."""

    def __init__(self, exe: Path, typ: int) -> None:
        row = next(r for r in eul.class_rows(exe) if r["type"] == typ)
        emu, a = eul.new_actor(exe, row, SEED)
        self.emu, self.mu, self.actor = emu, emu.mu, a
        self.size = row["size"]
        self.brain, self.steer = emu.r32(a + 0x188), emu.r32(a + 0x18C)
        self.subs = [emu.r32(a + off) for off in (0x17C, 0x180, 0x184)]
        self.runs = {name: run for name, _c, run, _e in eul.rule_lists(emu, emu.r32(a + 0x178))[1]}
        self.squad, self.tpos = emu.alloc(0x100), emu.alloc(16)
        self.A, self.B = emu.alloc(8), emu.alloc(8)
        self.w(self.A + 4, "<I", self.squad)
        self.w(self.B + 4, "<I", a)
        self.w(a + 0xD8, "<2I", a + 0x24, a + 0x30)  # the body's pointers, set when it is placed
        # the drawn speeds and turn rate, the same for every class
        for off, v in ((0x1BC, F1BC), (0x1C0, F1C0), (0x1C8, F1C8), (0x1CC, F1CC)):
            self.w(a + off, "<i", v)
        for i, (p, dev, acc) in enumerate(NAVS):
            self.w(NAV_BASE + i * 24, "<3i", *p)
            self.w(NAV_BASE + i * 24 + 0xC, "<2i", acc, dev)


    def record(self, ret: int, draws: int) -> list[int]:
        rec = super().record(ret, draws)
        if self.size < 0x20C:  # no room for the hunt's point: their +0x200 is something else
            rec[SEEN_AT:SEEN_AT + 3] = 0, 0, 0
        return rec


def order_records(exe: Path, typ: int, name: str) -> list[list[int]]:
    """The records of one class's rule on the scenes, from a new actor; none
    when it has no such rule."""
    rules, g = ClassRules(exe, typ), ScenePicks()
    if name not in rules.runs:
        return []
    out = []
    for _ in range(ORDER_SCENES):
        out += [rules.hold_step(s, rules.runs[name]) for s in order_scene(g)]
    return out


def orders_header(exe: Path, rows: bool) -> None:
    if not rows:
        print("/* Generated by tools/emulate_laborer_rules.py --orders from GOG 1.00 outwars.exe:")
        print(" * for each class, the hash of all its records (lr_record and +0x1FC) on the scenes")
        print(" * of orders_replay, one order rule at a time from a new actor. 0: it has no such")
        print(" * rule. */")
        print(f"#define ORDER_SCENES {ORDER_SCENES}")
        print(f"#define ORDER_STEPS {ORDER_STEPS}")
        print(f"#define ORDER_SEED {ORDER_SEED:#x}u")
        print(f"#define ORDER_RULES {len(ORDER_NAMES)}")
        print("static const char *const order_names[ORDER_RULES] = {")
        print("    " + ", ".join(f'"{n}"' for n in ORDER_NAMES) + "};")
        print("static const struct { int32_t type; uint32_t want[ORDER_RULES]; } order_golden[] = {")
    for typ in ORDER_TYPES:
        hashes = []
        for name in ORDER_NAMES:
            recs = order_records(exe, typ, name)
            hashes.append(fnv([v for r in recs for v in r]) if recs else 0)
            if rows:
                for i, rec in enumerate(recs):
                    print(typ, name.replace(" ", "_"), i, *rec)
        if not rows:
            print(f"    {{{typ}, {{" + ", ".join(f"0x{h:08X}u" for h in hashes) + "}},")
    if not rows:
        print("};")


# --grab: the assassins' hunt in kind 2, 0x41B59C and 0x41C58C
GRAB_TYPES = (1070, 1080, 1210)
GRAB_SCENES, GRAB_STEPS = 400, 10
HUNT_RUN, HUNT_END = 0x41B59C, 0x41C58C
PLAYER = 0x72365C            # the local player's record; its body is at +0x44
SQUADS = 0x530014            # squad 0, which unit_get (0x4117F0) returns
HURT_STUB = eul.STUB_BASE + 0xF000


def grab_scene(g: ScenePicks, reach: int) -> tuple[dict, list[dict]]:
    """The scene's state and its steps, drawn in the order of test_hy_rules.c's
    grab_replay. The player stands on one axis from the assassin, at the edge
    of its reach or near it."""
    s = {"brain_reset": g.pick(2), "top": g.of(-1, -1, 0, 1, 7, 8, 9, 10, 11)}
    for k in ("px", "py", "pz"):
        s[k] = 10000 + g.span(3000)
    s["a0"], s["a1"], s["a2"] = g.span(300), g.span(300), g.span(2047)
    s["hp"] = g.of(70, 70, 70, 70, 24, 23)
    s["kind_da"] = 2 if g.pick(8) else 1
    s["held"] = int(g.pick(8) == 0)
    s["female"], s["dies"] = g.pick(2), int(g.pick(8) == 0)
    near, far = g.pick(reach), reach + g.pick(500)
    dist, axis = g.of(reach, reach + 1, near, near, near, far), g.pick(3)
    if g.pick(2):
        dist = -dist
    s["player"] = [s[k] + (dist if i == axis else 0) for i, k in enumerate(("px", "py", "pz"))]
    s["dt"], s["scale"] = 1 + g.pick(4), g.of(12, 20, 30, 35, 70)
    s["hw"] = 100 + g.pick(100)
    s["hf"] = g.of(0, s["hw"] - 3, s["hw"] - 2, g.pick(100))
    s["sst"] = g.pick(3)
    s["h0"], s["h2"] = g.span(60), g.span(2047)
    s["sight"] = g.pick(2)
    s["seed"] = g.pick(0x8000) << 16 | g.pick(0x8000)
    steps = []
    for _ in range(GRAB_STEPS):
        steps.append({"drift": [g.span(40) for _ in range(3)], "jet": int(g.pick(12) == 0),
                      "falling": int(g.pick(30) == 0), "hurt": int(g.pick(40) == 0),
                      "kind": 2 if g.pick(20) else g.pick(6), "edge": g.pick(16)})
    return s, steps


class GrabRules(ClassRules):
    """An assassin, its squad and the player's record where the game has them."""

    def __init__(self, exe: Path, typ: int) -> None:
        super().__init__(exe, typ)
        emu, a = self.emu, self.actor
        self.jet, self.dies = 0, 0
        self.hurts: list[int] = []
        self.sounds: list[int] = []
        self.squad, self.tpos = SQUADS, PLAYER + 0x24
        self.w(self.A + 4, "<I", SQUADS)
        self.w(a + 0x14C, "<i", 0)
        self.w(a + 0x158, "<I", self.tpos)
        self.w(a + 0x15C, "<I", PLAYER + 0x30)
        victim, vtable = emu.alloc(0x40), emu.alloc(0x40)
        self.w(victim + 0x3C, "<I", vtable)
        self.w(vtable + 8, "<I", HURT_STUB)
        self.w(0x64B1DC, "<I", victim)          # the actor table and its count
        self.w(0x64B5E8, "<i", 1)
        self.w(SQUADS + 0xDC, "<h", 0)
        for va, fn in ((0x4CDC84, self._input), (0x4AE6B4, self._sound), (HURT_STUB, self._hurt)):
            emu.stubs[va] = fn
            emu.mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=va, end=va)
        self.reach = self.r(a + 0x154, "<b")[0] * 32 + 0xA0

    def _input(self) -> None:
        action, source = (self.mu.reg_read(r) for r in (eul.UC_X86_REG_EAX, eul.UC_X86_REG_EDX))
        assert (action, source) == (0x2E, 0)
        self.emu._ret(self.jet)

    def _sound(self) -> None:
        at = self.r(0xFA2684, "<I")[0]
        assert self.r(at, "<3i") == self.r(PLAYER + 0x298, "<3i")
        self.sounds.append(self.r(0xFA265C, "<i")[0])
        self.emu._ret(None)

    def _hurt(self) -> None:
        reg = self.mu.reg_read
        way = self.r(reg(eul.UC_X86_REG_ESP) + 4, "<I")[0]
        assert (reg(eul.UC_X86_REG_EDX), way) == (0, 0)
        self.hurts += [reg(eul.UC_X86_REG_EBX), reg(eul.UC_X86_REG_ECX)]
        self.w(PLAYER + 0x76, "<B", self.dies)
        self.emu._ret(None, 4)

    def player(self) -> tuple[int, ...]:
        return (self.r(PLAYER + 0x48, "<B")[0], *self.r(PLAYER + 0x298, "<3i"),
                *self.r(PLAYER + 0xB4, "<6i"))

    def scene(self, s: dict) -> None:
        a = self.actor
        self.hold_step_state(s)
        self.w(a + 0x20, "<2h", s["hp"], 70)
        self.w(a + 0x210, "<B", 0)
        self.w(0x52CEC4, "<i", s["scale"])
        self.dies = s["dies"]
        self.w(PLAYER + 0x48, "<B", s["held"])
        self.w(PLAYER + 0x46, "<B", s["female"])
        self.w(PLAYER + 0x76, "<B", 0)
        self.w(PLAYER + 0x298, "<3i", *s["player"])

    def grab_step(self, step: dict) -> list[int]:
        """The player's tick, as far as the grab sees it, then the rule's run and end."""
        a, d0 = self.actor, len(self.emu.draws)
        at = [p + d for p, d in zip(self.r(PLAYER + 0x298, "<3i"), step["drift"])]
        if self.r(a + 0x210, "<B")[0]:
            # nearly there, or nearly out of time
            if step["edge"] < 2:
                at = list(self.r(a + 0x220, "<3i"))
                at[1] += 0xA0 + step["edge"]
            elif step["edge"] < 4:
                self.w(a + 0x218, "<i", self.r(a + 0x21C, "<i")[0] - (step["edge"] == 2))
        self.w(PLAYER + 0x298, "<3i", *at)
        self.w(PLAYER + 0x24, "<3i", *at)
        self.w(PLAYER + 0xB4, "<6i", *(11 * d for d in step["drift"]), 5, 6, 7)
        self.jet = step["jet"]
        self.hurts, self.sounds = [], []
        self.w(a + 0x1B8, "<B", step["falling"])
        self.w(a + 0x1E8, "<B", step["kind"])
        if step["hurt"]:
            self.w(a + 0x20, "<h", 20)
        self.w(a + 0x11C, "<i", 7)
        ret = self.emu.call(HUNT_RUN, self.A, self.B)
        rec = self.record(ret, len(self.emu.draws) - d0)
        rec += [*self.player(), *self.r(a + 0x210, "<B"), *self.r(a + 0x214, "<6i")]
        rec += (self.hurts + [0, 0])[:2] + (self.sounds + [0, 0])[:2]
        rec += [len(self.hurts) // 2, len(self.sounds)]
        end = self.emu.call(HUNT_END, self.A, self.B)
        return rec + [end, self.r(a + 0x210, "<B")[0], self.r(PLAYER + 0x48, "<B")[0]]


def grab_records(exe: Path, typ: int) -> list[list[int]]:
    rules, g = GrabRules(exe, typ), ScenePicks()
    out = []
    for _ in range(GRAB_SCENES):
        s, steps = grab_scene(g, rules.reach)
        rules.scene(s)
        out += [rules.grab_step(step) for step in steps]
    return out


def grab_row(typ: int, recs: list[list[int]]) -> str:
    seized = sum(1 for r in recs if r[-5] > 0)  # the hurts of the step
    held = sum(1 for r in recs if r[-2] == 1)
    return f"    {{{typ}, 0x{fnv([v for r in recs for v in r]):08X}u, {seized}, {held}}},"


def grab_header(exe: Path, rows: bool) -> None:
    runs = [(typ, grab_records(exe, typ)) for typ in GRAB_TYPES]
    if rows:
        for typ, recs in runs:
            for i, rec in enumerate(recs):
                print(typ, "grab", i, *rec)
        return
    print("/* Generated by tools/emulate_laborer_rules.py --grab from GOG 1.00 outwars.exe:")
    print(" * for each assassin the hash of all its records on the scenes of grab_replay, how often")
    print(" * it seized the player and how many steps ended with the player in its grip. */")
    print(f"#define GRAB_SCENES {GRAB_SCENES}")
    print(f"#define GRAB_STEPS {GRAB_STEPS}")
    print(f"#define GRAB_RECORD {len(runs[0][1][0])}")
    print("static const struct { int32_t type; uint32_t want; int32_t seized, held; } grab_golden[] = {")
    for typ, recs in runs:
        print(grab_row(typ, recs))
    print("};")


# --shots: the classes' firing slots (vtable +0x24), 0x447EB4, 0x41A0A8,
# 0x432EA8 and 0x4284DC, on actors as unit_create leaves them
SHOT_TYPES = (1020, 1030, 1090, 1110, 1260, 1070, 1080, 1210, 1060, 5028, 5012)
SHOT_SCENES, SHOT_STEPS = 400, 8
SHOT_FLYERS = (1060, 5028, 5012)  # their own layout: +0x198 facing, +0x1AC sight
ACTORS = 0x64B1DC                 # the actor table
SPAWN_SHOT = 0x4AA084             # makes a projectile from the block in EAX, or -1
ANGLES_TO_MATRIX = 0x4C5DB0
GUNS = (0x58, 0x90)


def class_guns(exe: Path) -> list[tuple[int, int, int]]:
    """The weapons that unit_create gives each class but the marines, whose
    second one it draws."""
    out = []
    for typ in sorted(row["type"] for row in eul.class_rows(exe)):
        if typ >= 1000:
            emu, a = shot_actor(exe, typ)
            out.append((typ, *(emu.i32(a + off) for off in GUNS)))
    return out


def shot_actor(exe: Path, typ: int) -> tuple[eul.Emu, int]:
    emu = eul.Emu(exe)
    pos, ang = emu.alloc(12), emu.alloc(8)
    emu.seed = SEED
    emu.call(eul.UNIT_CREATE, eax=3, edx=typ, ebx=1, ecx=0, stack=(1, 0, pos, ang, 0))
    return emu, emu.r32(ACTORS)


class ShotRules:
    """A class's actor and its firing slot, with the projectiles kept back."""

    def __init__(self, exe: Path, typ: int) -> None:
        self.emu, self.actor = shot_actor(exe, typ)
        emu, a = self.emu, self.actor
        self.act = emu.r32(emu.r32(a + 0x3C) + 0x24)
        self.facing, self.sight = (0x198, 0x1AC) if typ in SHOT_FLYERS else (0x19C, 0x1D4)
        self.walks = typ not in SHOT_FLYERS
        self.visual, self.target = emu.alloc(0x100), emu.alloc(12)
        self.angles = emu.alloc(8)
        emu.w32(a + 4, self.visual)
        self.put(SQUADS + 0xDA, "<Bxh", 2, 0)
        self.put(0x52CEC4, "<i", 30)
        self.ranges = [emu.i32(a + off + 0x14) for off in GUNS if emu.i32(a + off) >= 0]
        self.shots: list[list[int]] = []
        self.full = 0
        emu.stubs[SPAWN_SHOT] = self._spawn
        emu.mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=SPAWN_SHOT, end=SPAWN_SHOT)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def _spawn(self) -> None:
        block = self.emu.mu.reg_read(eul.UC_X86_REG_EAX)
        self.shots.append([*self.get(block + 0x2C, "<h"), *self.get(block + 4, "<6i")])
        self.emu._ret(0xFFFFFFFF if self.full else 0)

    def gun(self, i: int, magazine: int, cooldown: int, recharge: int) -> None:
        if self.emu.i32(self.actor + GUNS[i]) >= 0:
            self.put(self.actor + GUNS[i] + 0xE, "<2h", magazine, cooldown)
            self.put(self.actor + GUNS[i] + 0x18, "<h", recharge)

    def capacity(self, i: int) -> int:
        return self.get(self.actor + GUNS[i] + 0xC, "<h")[0]

    def step(self, s: dict) -> list[int]:
        """One tick of the slot: the draws, the slot in use, both magazines,
        cooldowns and recharges, the signature, and the shot."""
        emu, a = self.emu, self.actor
        self.put(a + 0x20, "<h", s["hp"])
        self.put(a + 0x24, "<3i", *s["pos"])
        self.put(self.angles, "<3h", *s["ang"])
        emu.call(ANGLES_TO_MATRIX, eax=self.angles, edx=self.visual + 0xB4)
        self.put(self.target, "<3i", *s["target"])
        emu.w32(a + 0x158, self.target if s["tgt"] else 0)
        emu.w32(a + self.facing, s["facing"])
        emu.w32(a + self.sight, s["sight"])
        if self.walks:
            self.put(a + 0x1EA, "<B", s["cover"])
        self.put(a + 0x45, "<B", s["unarmed"])
        self.put(a + 0x160, "<h", 0)
        self.shots, self.full = [], s["full"]
        before = len(emu.draws)
        emu.call(self.act, eax=a, edx=s["dt"])
        assert len(self.shots) < 2
        rec = [len(emu.draws) - before, self.get(a + 0x1E9, "<B")[0] if self.walks else 0]
        for off in GUNS:
            rec += [*self.get(a + off + 0xE, "<2h"), *self.get(a + off + 0x18, "<h")]
        return rec + [*self.get(a + 0x160, "<h"), len(self.shots), *(self.shots or [[0] * 7])[0]]


def shot_scene(g: ScenePicks, rules: ShotRules) -> list[dict]:
    """Both slots in some state, then a few ticks with the target on one axis,
    at the edge of a range, or anywhere in it. The order of the draws is
    test_hy_rules.c's (shots_replay)."""
    if rules.walks:
        rules.put(rules.actor + 0x1E9, "<B", g.pick(2) if len(rules.ranges) > 1 else 0)
    for i in range(2):
        cap = rules.capacity(i)
        rules.gun(i, g.of(0, 1, cap, g.pick(cap + 1)), g.of(0, 0, 1, g.pick(200)), g.pick(300))
    rules.emu.seed = g.pick(0x8000) << 16 | g.pick(0x8000)
    out = []
    for _ in range(SHOT_STEPS):
        s = {"pos": [10000 + g.span(3000) for _ in range(3)],
             "ang": [g.span(300), g.span(300), g.span(2047)]}
        reach = rules.ranges[g.pick(len(rules.ranges))]
        dist, axis = g.of(reach, reach - 1, reach + 1, g.pick(reach)), g.pick(4)
        if g.pick(2):
            dist = -dist
        s["target"] = [p + (dist if i == axis else 0) for i, p in enumerate(s["pos"])]
        if axis == 3:
            s["target"] = [p + g.span(reach // 2) for p in s["pos"]]
        s["tgt"], s["facing"] = min(g.pick(8), 1), min(g.pick(6), 1)
        s["sight"], s["cover"] = min(g.pick(4), 1), g.pick(2)
        s["unarmed"], s["full"] = int(g.pick(12) == 0), int(g.pick(8) == 0)
        s["hp"], s["dt"] = g.of(9, 9, 9, 9, 9, 9, 1, 0), 1 + g.pick(4)
        out.append(s)
    return out


def shot_records(exe: Path, typ: int) -> list[list[int]]:
    rules, g = ShotRules(exe, typ), ScenePicks()
    out = []
    for _ in range(SHOT_SCENES):
        out += [rules.step(s) for s in shot_scene(g, rules)]
    return out


def shot_row(typ: int, recs: list[list[int]]) -> str:
    return f"    {{{typ}, 0x{fnv([v for r in recs for v in r]):08X}u, {sum(r[-8] for r in recs)}}},"


def shots_header(exe: Path, rows: bool) -> None:
    runs = [(typ, shot_records(exe, typ)) for typ in SHOT_TYPES]
    if rows:
        for typ, recs in runs:
            for i, rec in enumerate(recs):
                print(typ, "shots", i, *rec)
        return
    print("/* Generated by tools/emulate_laborer_rules.py --shots from GOG 1.00 outwars.exe:")
    print(" * the weapons that unit_create loads for each class (-1: none), and for the classes with")
    print(" * a ported firing slot the hash of its records on the scenes of shots_replay and how")
    print(" * many shots it fired. */")
    print("static const struct { int32_t type; int primary, secondary; } gun_golden[] = {")
    for typ, first, second in class_guns(exe):
        print(f"    {{{typ}, {first}, {second}}},")
    print("};")
    print(f"#define SHOT_SCENES {SHOT_SCENES}")
    print(f"#define SHOT_STEPS {SHOT_STEPS}")
    print(f"#define SHOT_RECORD {len(runs[0][1][0])}")
    print("static const struct { int32_t type; uint32_t want; int32_t shots; } shot_golden[] = {")
    for typ, recs in runs:
        print(shot_row(typ, recs))
    print("};")


def hold_header(exe: Path, rows: bool) -> None:
    script = hold_steps()
    if not rows:
        print("/* Generated by tools/emulate_laborer_rules.py --hold from GOG 1.00 outwars.exe:")
        print(" * the inputs of each step, then per class the hash of the actor's state after its")
        print(" * Hold ran on them (lr_record and +0x1FC). */")
        print(f"#define HOLD_STEPS {len(script)}")
        print(f"static const int32_t hold_steps[HOLD_STEPS][{len(HOLD_FIELDS)}] = {{")
        print("    /* " + ", ".join(HOLD_FIELDS) + " (K: keep) */")
        for s in script:
            print("    {" + ", ".join("K" if k not in s else str(s[k]) for k in HOLD_FIELDS) + "},")
        print("};")
    for name, typ, run in HOLD_RUNS:
        rules = HoldRules(exe, typ)
        recs = [rules.hold_step(s, run) for s in script]
        if rows:
            for i, rec in enumerate(recs):
                print(name, i, *rec)
            continue
        print(f"static const uint32_t hold_{name}[HOLD_STEPS] = {{ /* 0x{run:X} */")
        for i in range(0, len(recs), 6):
            print("    " + " ".join(f"0x{fnv(r):08X}u," for r in recs[i:i + 6]))
        print("};")
    if rows:
        return
    print("/* The defenders' Freeze: the draws, state, priority, tag, rate and duration it pushes")
    print(" * from each generator state */")
    seeds = [seed_where(lambda r, n=n: r % 0x400 == n) & 0xFFFFFFFF for n in (0, 15, 16, 1023)]
    seeds += [977 * n for n in range(1, 13)]
    print(f"#define FREEZE_SEEDS {len(seeds)}")
    print("static const uint32_t freeze_seeds[FREEZE_SEEDS] = {")
    for i in range(0, len(seeds), 6):
        print("    " + " ".join(f"0x{v:08X}u," for v in seeds[i:i + 6]))
    print("};")
    for name, typ in FREEZE_RUNS:
        print(f"static const int16_t freeze_{name}[FREEZE_SEEDS][6] = {{ /* type {typ} */")
        for seed in seeds:
            rules = HoldRules(exe, typ)
            rec = rules.hold_step({"seed": seed, "brain_reset": 1}, FREEZE_RUN)
            assert rec[0] == 1 and rec[2] == 1 and rec[6:9] == [0, 0, 0] and rec[9] == 0
            print("    {" + ", ".join(str(v) for v in (rec[1], *rec[3:6], rec[10], rec[14])) + "},")
        print("};")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", action="store_true", help="print every step's record")
    fixture = ap.add_mutually_exclusive_group()
    fixture.add_argument("--assassin", action="store_true", help="print the walking assassin route fixture")
    fixture.add_argument("--assassin-hunt", action="store_true", help="print the walking assassin hunt fixture")
    fixture.add_argument("--mortar-hunt", action="store_true", help="print the mortar hunt fixture")
    fixture.add_argument("--hold", action="store_true", help="print tests/phase4/hy_hold_golden.h")
    fixture.add_argument("--orders", action="store_true", help="print tests/phase4/hy_orders_golden.h")
    fixture.add_argument("--grab", action="store_true", help="print tests/phase4/hy_grab_golden.h")
    fixture.add_argument("--shots", action="store_true", help="print tests/phase4/hy_shots_golden.h")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_laborer_rules: needs the unicorn Python package", file=sys.stderr)
        return 2
    for wanted, header in ((args.hold, hold_header), (args.orders, orders_header),
                           (args.grab, grab_header), (args.shots, shots_header)):
        if wanted:
            header(args.exe, args.rows)
            return 0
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
