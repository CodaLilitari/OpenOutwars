#!/usr/bin/env python3
"""Run squads of all but the marines in outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe read-only.

Usage:
    python3 tools/emulate_hydrans.py EXE > tests/phase4/hydran_squads_golden.h
    python3 tools/emulate_hydrans.py EXE --rows TYPE
    python3 tools/emulate_hydrans.py EXE --queen-poses

unit_create (0x412CC0) makes a squad of one class, one of the player's and one
of marines, and the squads' tick (units_update_tick, 0x411E78) runs the first
in a world made of arithmetic: what is in the way of a look or of the
steering's probe, and how high and how steep the ground is, follow from the
coordinates. tests/phase4/test_hydran_squads.c makes the same scenes from the
same seed: squads of one to five on the orders that the class has rules for,
which change at times. Their targets come and go and move, they are shot at,
and some of them die.

A record has what a member keeps from one tick to the next: his place and
angles and those of his visual, what his rules remember, his steering, the
stack of his behaviors and his body, his weapons, and the frame that his model
shows and the next one. The random numbers are the emulator's, and each
record holds the generator's state, which shows that the port draws as often
and in the same order. The header holds a hash for each class, what its setup
registers for the states of its brain and for its motions, and a hash of where
those go from any of their frames. --rows prints the records.

What the music goes by is in them as well: how many of the squad are near the
player and have a target, as each class tells it (0x4B5FCC to 0x4B60F0).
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
from emulate_laborer_rules import ORDER_EDGES, ORDER_SEED, ScenePicks, fnv  # noqa: E402
from emulate_marines import mix  # noqa: E402
from emulate_projectiles import flat, i32, stub  # noqa: E402

# each class with the orders that it registers rules for
COMMON = (0, 1, 2, 3, 5, 11, 12)
CLASSES = {
    1020: (*COMMON, 10), 1030: (*COMMON, 6, 10), 1090: (*COMMON, 6, 10), 1110: (*COMMON, 6, 10),
    1070: (*COMMON, 10), 1080: (*COMMON, 10), 1210: (*COMMON, 10),
    1150: (*COMMON, 10), 1160: (*COMMON, 10), 1190: COMMON, 1230: (*COMMON, 10), 1250: (*COMMON, 10),
    1260: (*COMMON, 4, 4, 10),
}
FLYERS = {1040: (0, 3, 3, 5), 1060: (0, 1, 2, 3, 3, 5), 1200: (0, 3, 3, 5, 10), 1300: (0, 1, 3, 3, 5, 10),
          5012: (0, 3, 3, 5, 10), 5028: (0, 1, 2, 3, 3, 5, 10)}
CLASSES.update(FLYERS)
DRIVERS = (5040, 5050, 5060)    # the vehicles, whose tick has a case for each order
PLAIN = {1100: (5,), 1240: (5,), **{t: (0, 1, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12) for t in DRIVERS}}
CLASSES.update(PLAIN)           # and the turrets: no rules, no brain
MASTER, RAIL_CAR, QUEENS = 1000, 1140, (1170, 1270)     # the queens have no orders and no brain either
BOSSES = {MASTER: (0, 0, 5, 6, 12), RAIL_CAR: (0, 1, 1, 3, 3, 5, 12), **{t: (5,) for t in QUEENS}}
CLASSES.update(BOSSES)
LOADED = (1040, 1090, 1150, 1260)   # their first weapon goes by the mission's ammunition
STATES, MOTIONS = 22, 8         # of a brain, and what a model shows of them
ASSASSINS, BERZERKERS, SPAWN, SHREDDER, GUARD = (1070, 1080, 1210), (1150, 1160), 1190, 1250, 1260
SNATCHER, ENGINES = 1040, {5012: 0x200, 5028: 0x1FC}  # the flying berzerker; where two keep their last speed
WINGS = {1040: 0xC, 1060: 5}    # who beats them, and his place in the table of the models' switches
JOLT = 21                       # the state that a shredder's wound pushes
SCENES, TICKS = 96, 120         # of each class,
FLIGHTS, FLIGHT_TICKS = 96, 192 # and of those who fly, whose hunts take longer
SIEGES, SIEGE_TICKS = 96, 320   # and of the bosses: a queen's shell takes that long to open and close
MOVES = 400                     # single steps of each class's motions
NAVS, FOES, MATES = 10, 3, 2    # a unit's number is a nav point's too
NEAR = (300, 2500, 12000)
DTS = (1, 1, 2, 2, 2, 3, 4)        # none: a frame without a tick would divide by 0 (0x42461B)
COVERS = (0, 0, 1, 4)           # looks in eight that something is in the way of
WALLS = (0, 1, 3)               # probes in eight that meet something
RISES = (0, 24, 90)             # between one step of the ground and the next
HOLES = (0, 0, 0, 1, 1, 16)     # squares in sixteen without ground
SLOPES = (0, 2, 6)              # squares in sixteen that are steep
DEPTHS = (2000, 4000, 20000)    # where the world ends; whoever falls further dies or stands (1)
# how far off everybody else is put at times, one more or not, and how far off
# their bearing the member looks: the distances and angles that the rules ask for
REACHES = {
    1020: (0x280, 0x640, 0xC80, 0x12C0, 0x1900, 0x1F40, 0x7080, 0x7D00, 0x8980),
    1030: (0x280, 0x640, 0xC80, 0x3E80, 0x5140, 0x5780, 0x5DC0, 0x7080, 0x7D00, 0x8980),
    1070: (0x500, 0xC80, 0x1900, 0x3E80, 0x4B00, 0x5780, 0x6400, 0x7D00),
    1210: (0x480, 0xC80, 0x1900, 0x3E80, 0x4B00, 0x5780, 0x6400, 0x7D00),
    1150: (0x120, 0x280, 0x3C0, 0xC80, 0x12C0, 0x1900, 0x6400),
    1190: (0x80, 0xE0, 0x100, 0x3C0, 0x640, 0xC80),
    1230: (0x500, 0x640, 0xC80, 0x1680, 0x1900, 0x6400),
    1250: (0x280, 0x3C0, 0xC80, 0x12C0, 0x1900, 0x6400),
    1260: (0xA0, 0x140, 0x480, 0xC80, 0xFA0, 0x12C0, 0x1900, 0x6400),
    1040: (0x1E0, 0x1E0, 0x280, 0x280, 0x1900, 0x7D00, 0xFA00),
    1060: (0x280, 0x500, 0xC80, 0x12C0, 0x1900, 0x2580, 0x2EE0, 0x3200, 0x7080, 0x7D00, 0x8980),
    1200: (0x280, 0x8C0, 0xC80, 0x1900, 0x4B00, 0x7D00, 0xFA00),
    5012: (0x280, 0x5A0, 0xC80, 0x1900, 0x2BC0, 0x7D00, 0xFA00),
    5028: (0x280, 0x640, 0xC80, 0x1900, 0x2BC0, 0x7D00, 0xBB80, 0xFA00),
    1100: (0x280, 0x1900, 0x4B00), 1240: (0x280, 0x1900, 0x2580),
    5040: (0x10, 0x140, 0x280, 0xF00, 0xFA00),
    5050: (0x280, 0xA00, 0xF00, 0x1400, 0x5000, 0x6400, 0xFA00),
    5060: (0x280, 0x320, 0x640, 0xC80, 0xF00, 0x1900, 0x1F40, 0x3200, 0x3E80, 0xFA00),
    MASTER: (0x280, 0x640, 0xC80, 0x7D00),
    RAIL_CAR: (0x280, 0x12C0, 0x1F40, 0x4B00, 0x5780, 0x6400, 0x7D00, 0xC800, 0x12C00, 0x13880, 0x14500, 0x1E780,
               0x1F400, 0x20080, 0x28000, 0x28000),
    1170: (0x280, 0xC80, 0x3E80, 0x3E80, 0x6400, 0x6A10, 0x7080),
}
REACHES.update({1090: REACHES[1030], 1110: REACHES[1030], 1080: REACHES[1070], 1160: REACHES[1150],
                1300: REACHES[1200], 1270: REACHES[1170]})
LINE_UPS = (40, 4, 15)          # one tick in so many, by the scene's pace; at pace 0 nobody runs
EDGES = (*ORDER_EDGES, 0x71, 0x72, -0x71, -0x72, 0x155, 0x156, -0x155, -0x156)
FLY_EDGES = (*EDGES, 0x11C, 0x11D, -0x11C, -0x11D, 0x200, 0x201, -0x200, -0x201)
HEIGHTS = (0, 1000, 5000)       # that much higher the flyers are than the others
DRIVE_EDGES = (*EDGES, 8, 9, -8, -9, 0x10, 0x11, 0x100, 0x101, 0x10C, 0x10D, 0x118, 0x119, -0x118, -0x119,
               0x7FF, 0x800, -0x7FF, -0x800)
LIFTS = (0, 0, 300, -300, 1500, -1500, 4000, 12000)     # everybody else above or below a turret or a boss,
QUEEN_LIFTS = (-1696, -1696, -1696, 0, 300, -3000, 1500, 4000)  # and at the height of a queen's gun
LEFT = (0, 240, 120, 40, 12)    # a boss begins with up to so many hit points, or with all (0)
LEANS = ((0, -90, 90, 25), (0, 0, -90, 40))     # a queen's pitch and roll in degrees
GUNS = ((0, 3), (12, 13), (2, 10), (11, 15), (18, 0), (33, 32))     # what they never have, but their code knows
HYDRANS, OWN, FOE, NOBODY = 8, 2, 5, 9  # .MIS units: these, the player's, the marines, none

ACTORS, LIVE, SQUAD, PLAYER = 0x64B1DC, 0x71B878, 0x530014, 0x72365C
PLAYER_UNIT, NAV, BOTTOM, LISTENER, FRAMES = 0xA026D2, 0xA01AC0, 0xA031C0, 0xF8C2B8, 0xF8FFF0
MATERIALIZE, SQUADS_TICK, IMPACT_STEP, SHATTER_STEP = 0x41230C, 0x411E78, 0x433BE8, 0x4E5008
EVENT, ACTIVATE = 0x485E2C, 0x4143E0
SHATTERS, SHATTER_NODES = 0x12D7784, (0x12D777C, 0x12D7780)
SOUND, SOUND_FROM = 0xFA265C, 0xFA2684
MUSIC = ((0xF8C1DC, "<4i"), (0xF89C6C, "<3B"), (0xF8C23B, "<B"))    # who is near, what sorts, and that it is a last fight
SELECTORS, FRAME_TICKS, NODE_CYCLE, NODE_RANDOM = 0xFA1D04, 0x12D6A58, 0x4DEF30, 0x4DF040
STAY, NO_CAPTIVE = 0x411FFC, 0x41A661
# where the little bursts of a hurt flying assassin, a rail car and the queens
# return to, and the big ones of the queens (0x431EC8)
SMOKE = (0x482125, 0x47C4EA, 0x47636D, 0x47650B, 0x447474, 0x447612)
BLAST = (0x4760C5, 0x4471C9)
ROARED = 0x968E44               # whether the rail car has
# of each queen: whether they have cried, burst, when the next cry comes and
# which, and her place in the table of the models' switches and joints
SHARED = {1170: (0x748520, 0x748524, 0x748528, 0x74852C, 6), 1270: (0x657600, 0x657604, 0x657608, 0x65760C, 0x22)}
SET_WEAPON, TO_MATRIX = 0x453608, 0x4C5DB0
TURN, TURN_WAIT = 0xF853C4, 0x52BBDC    # which vehicle stops to shoot, and for how long
STEP = 0x71                     # of a vehicle's search for a way round
NO_GROUND = -320000


# ---- the scenes ------------------------------------------------------------

def order(g: ScenePicks, typ: int) -> dict:
    """The order of the draws is test_hydran_squads.c's (pick_order)."""
    command = g.of(*CLASSES[typ])
    if typ in DRIVERS and command in (3, 4, 8):
        # an order to hide behind a list of points or an area reads its place
        # through the ticks (0x4A5982), and the game would crash
        target = g.of(0, 0, 2, 1 if command == 8 else 3)
    else:
        target = g.of(2, 3) if command <= 2 else g.of(0, 0, 0, 2) if command == 3 else g.of(2, 5, 5, 0)
    unit = g.of(OWN, FOE, FOE, NOBODY)
    navs = [g.pick(NAVS) for _ in range(4)]
    length = 1 + g.pick(4)
    if command in (3, 4, 8, 9):
        navs[0] = unit
    return {"command": command, "target": target, "navs": navs[:length]}


def scene(g: ScenePicks, typ: int) -> dict:
    """The order of the draws is test_hydran_squads.c's (pick_scene)."""
    s = {"type": typ, "members": 1 + g.pick(5), "formation": g.pick(8), "side": g.of(1, 1, 1, 0, 2)}
    s["pos"] = pos = [g.span(16000), g.span(16000), g.span(2000)]
    s["heading"] = g.pick(360)
    near = NEAR[g.pick(3)]
    s["navs"] = [([pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(300)],
                  100 + g.pick(2000), 100 + g.pick(4000)) for _ in range(NAVS)]
    s["foes"] = [[pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(300)] for _ in range(FOES)]
    s["living"] = g.pick(FOES + 1)
    near = NEAR[g.pick(3)]
    s["mates"] = g.pick(MATES + 1)
    s["mate"] = [pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(200)]
    near = NEAR[g.pick(3)]
    s["player"] = [pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(200)]
    # which way the player, his marines, the others and their squad look
    s["faces"] = [[g.span(300), g.span(300), g.span(2047)] for _ in range(4)]
    s["salt"] = g.pick(0x8000)
    s["cover"], s["walls"] = COVERS[g.pick(4)], WALLS[g.pick(3)]
    s["rise"], s["holes"], s["slopes"] = RISES[g.pick(3)], HOLES[g.pick(6)], SLOPES[g.pick(3)]
    s["level"] = pos[2] - 96 - g.pick(2) * 600
    s["bottom"] = ((pos[2] - DEPTHS[g.pick(3)]) >> 5, 1 + g.pick(2))
    s["unarmed"] = g.pick(8) == 0
    s["held"], s["female"], s["dies"] = int(g.pick(8) == 0), g.pick(2), int(g.pick(6) == 0)
    s["recalled"] = g.pick(3) == 0          # a script calls the squad back when the last one has died
    s["order"] = order(g, typ)
    s["seed"] = g.pick(0x8000) << 16 | g.pick(0x8000)
    s["frame"] = g.pick(1000)
    s["pace"] = g.pick(3)
    if typ in FLYERS:                       # on more levels than one
        s["glides"] = int(g.pick(3) == 0)
        s["level"] -= HEIGHTS[g.pick(3)]
        for at in (*(nav[0] for nav in s["navs"]), *s["foes"], s["mate"], s["player"]):
            at[2] += g.span(2500)
        if g.pick(4) == 0:                  # a long way to go
            for nav in s["navs"]:
                nav[0][0] += 4 * g.span(15000)
                nav[0][1] += 4 * g.span(15000)
        if g.pick(4) == 0:                  # and the player is far off
            s["player"][0] += 4 * g.span(15000)
        if g.pick(4) == 0:                  # the world ends where they are
            s["bottom"] = ((pos[2] + g.span(600)) >> 5, s["bottom"][1])
    elif typ in PLAIN:
        for at in (*(nav[0] for nav in s["navs"]), *s["foes"], s["mate"], s["player"]):
            at[2] += g.span(2500)
        if g.pick(4) == 0:
            s["player"][0] += 4 * g.span(15000)
        if g.pick(4) == 0:
            s["bottom"] = ((pos[2] + g.span(600)) >> 5, s["bottom"][1])
        s["guns"] = g.pick(2 * len(GUNS))
    if typ in DRIVERS:                      # some have been looking for a way round for long
        s["sweep"] = g.pick(4) and 1 + g.pick(18)
        s["turn"], s["part"] = g.span(s["sweep"]), g.of(1, -1, 0x781, -0x781)
    if typ in BOSSES:
        for at in (*(nav[0] for nav in s["navs"]), *s["foes"], s["mate"], s["player"]):
            at[2] += g.span(2500)
        if g.pick(4) == 0:
            s["player"][0] += 4 * g.span(15000)
        left = g.of(*LEFT)
        s["left"] = left and 1 + g.pick(left)
        if typ != MASTER:                   # alone, as in the game: two would share what the game keeps of one
            s["members"], s["recalled"] = 1, False
        if typ in QUEENS:                   # one hangs from a wall
            s["lean"] = (g.of(*LEANS[0]), g.of(*LEANS[1]))
    s["ammo"] = g.pick(3) if typ in LOADED else 0
    return s


def changes(g: ScenePicks, s: dict) -> dict:
    """What happens before a tick, drawn as test_hydran_squads.c does (pick_changes)."""
    c = {"dt": DTS[g.pick(len(DTS))]}
    c["run"] = [g.span(50), g.span(50), g.span(4)] if g.pick(8) == 0 else None
    c["foe_run"] = [g.span(40), g.span(40), g.span(4)] if g.pick(8) == 0 else None
    if s["pace"] == 0:
        c["run"] = c["foe_run"] = None
    c["target"] = (int(g.pick(3) != 0), g.pick(MATES + FOES + 1)) if g.pick(10) == 0 else None
    c["order"] = order(g, s["type"]) if g.pick(40) == 0 else None
    # whom the first of the others is after, and what his squad's record says
    c["foe_target"] = (g.pick(MATES + FOES + 2) - 1, g.pick(3), g.pick(MATES + FOES + 1)) if g.pick(20) == 0 else None
    c["line"] = None
    if g.pick(LINE_UPS[s["pace"]]) == 0:
        c["line"] = (g.pick(s["members"]), g.of(*REACHES[s["type"]]) + g.pick(2), 1 - 2 * g.pick(2), g.of(*EDGES))
    c["jet"] = int(g.pick(20) == 0)
    c["hit"] = None
    if g.pick(12) == 0:
        c["hit"] = {"who": g.pick(s["members"]), "damage": g.pick(12), "least": g.pick(3)}
        if g.pick(4) == 0:
            c["hit"]["damage"] += 10 + 10 * g.pick(6)
    c["glider"], c["tilt"] = False, None
    if s["type"] in FLYERS:
        c["glider"] = g.pick(40) == 0       # out, or in again
        if c["line"]:
            c["line"] = (*c["line"][:3], g.of(*FLY_EDGES))
            c["tilt"] = g.of(*FLY_EDGES)
    if s["type"] in PLAIN and c["target"] and g.pick(6) == 0:   # as the rules of other classes leave it
        c["target"] = (2, c["target"][1])
    c["lift"], c["step"], c["there"] = 0, None, None
    if s["type"] in PLAIN and c["line"]:
        c["line"] = (*c["line"][:3], g.of(*DRIVE_EDGES))
        c["lift"] = g.of(*LIFTS)
    if s["type"] in DRIVERS:
        c["step"] = g.pick(4) if g.pick(30) == 0 else None      # the squad goes on to another nav point,
        c["there"] = (g.pick(s["members"]), g.pick(2)) if g.pick(15) == 0 else None     # and one has got there
    if s["type"] in BOSSES and c["line"]:
        c["lift"] = g.of(*(QUEEN_LIFTS if s["type"] in QUEENS else LIFTS))
    return c


# ---- the original ----------------------------------------------------------

class Hydrans:
    def __init__(self, exe: Path) -> None:
        self.emu = emu = eul.Emu(exe)
        self.r = emu.mu.reg_read
        self.pos, self.ang = emu.alloc(12), emu.alloc(8)
        self.looks = [emu.alloc(0x500) for _ in range(48)]
        self.look = emu.alloc(0x500)            # the player's own visual
        self.model = emu.alloc(16)              # what a visual shows, to break up
        self.wings, self.beat, self.glide = emu.alloc(0x40), emu.alloc(0x40), emu.alloc(0x40)
        self.parts = [emu.alloc(0x60) for _ in range(8)]    # of a queen's model
        for va in SHATTER_NODES:
            emu.w32(va, emu.alloc(0x200))
        self.hit, self.ground = emu.alloc(64), emu.alloc(64)
        self.calls: list[int] = []
        self.noises: list[int] = []
        self.s: dict = {}
        for va, ret, drop in ((0x4CCB58, 0, 0), (0x412760, 0, 0), (0x411B7C, 0, 0), (0x4119C4, 0, 0),
                              (0x411808, 0, 0), (0x413FE0, 0, 0),     # the squads' passes tested elsewhere
                              (0x4722FC, 0, 0), (0x4AE6B4, self.sound, 0), (0x4AE940, 0, 0), (0x431E54, self.puff, 0),
                              (0x431EC8, self.blast, 0), (0x4AECC4, 0, 0), (0x4D48D8, 0, 0), (0x4D4C28, 0, 4),
                              (0x4CCBC4, self.select, 0), (0x4E1D20, self.look, 0), (0x4E1D00, self.look, 0),
                              (0x4E0610, 0, 0), (0x4E0630, 0, 0), (0x4E32A0, 0, 0), (0x433A14, 0, 0),
                              (0x4DF6CC, 0, 0), (EVENT, 0, 0),
                              # the nearest of each kind of craft and vehicle, for its sound
                              (0x4AEDCC, 0, 0), (0x4AEE74, 0, 0), (0x4AEEC8, 0, 0), (0x4AEF1C, 0, 0), (0x4AEF70, 0, 0)):
            stub(emu, va, ret, drop)
        emu.stubs[EVENT] = self.event
        stub(emu, 0x4C6290, self.wrap)
        stub(emu, 0x4CDC84, lambda: self.jet)   # whether an action is on: only the jetpack's is asked for
        stub(emu, 0x4C8F38, self.ray, 8)
        stub(emu, 0x4C8F64, self.probe, 12)
        stub(emu, 0x437F04, self.ground_test)
        stub(emu, 0x475628, lambda: self.launch(0), 4)
        stub(emu, 0x475418, lambda: self.launch(1), 8)
        # those who are not Hydrans: alive or not, and hurt by whom
        self.others = emu.alloc(0x40)
        for off, answer in ((0x04, self.alive), (0x08, self.bitten), (0x0C, 0)):
            at = emu.alloc(16)
            emu.mu.mem_write(at, b"\xc3")
            stub(emu, at, answer, 4 if off == 0x08 else 0)
            emu.w32(self.others + off, at)
        # an order to leave takes the squad out after one tick (0x411FFC); here it stays
        self.jump(STAY, 0x4120FE)
        # An assassin that has the player dies while its squad is after somebody
        # else: the game looks for the captive at -1 in the list of actors and
        # writes through what it finds. Here it lets the player go, as the port does.
        self.jump(NO_CAPTIVE, 0x41A644)
        # The flying berzerker does the same (0x41D3A9, 0x41D658), and there the
        # player stays held.
        for at, then in ((0x41D39E, 0x41D3AD), (0x41D64D, 0x41D65C)):
            self.unless(at, then)
        # Whoever is called back in the middle of his tick has no visual, and the
        # sounds of some classes go with that: they read its number (+0x15C) all
        # the same, and the game would crash. Here they find a 0.
        emu.mu.mem_map(0, 0x1000, eul.UC_PROT_READ)

    def jump(self, at: int, to: int) -> None:
        self.emu.stubs[at] = lambda: self.emu.mu.reg_write(eul.UC_X86_REG_EIP, to)
        self.emu.mu.hook_add(eul.UC_HOOK_CODE, self.emu._stub, begin=at, end=at)

    def unless(self, at: int, then: int) -> None:
        """Skips what is done to the one that a flying berzerker has when there
        is none; ESI or EBX is the berzerker, by the place."""
        reg = eul.UC_X86_REG_ESI if at == 0x41D39E else eul.UC_X86_REG_EBX

        def look() -> None:
            if self.emu.i32(self.r(reg) + 0x20C) == -1:
                self.emu.mu.reg_write(eul.UC_X86_REG_EIP, then)
        self.emu.stubs[at] = look
        self.emu.mu.hook_add(eul.UC_HOOK_CODE, self.emu._stub, begin=at, end=at)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def wrap(self) -> int:
        """angles_wrap_i32 (0x4C6290), which goes round and round with the
        third angle that hydran_move leaves to chance (0x44866B)"""
        at = self.r(eul.UC_X86_REG_EAX)
        out = []
        for v in self.get(at, "<3i"):
            if v >= 2047:
                v -= (v - 2046 + 4094) // 4095 * 4095
            if v < -2047:
                v += (-2047 - v + 4094) // 4095 * 4095
            out.append(v)
        self.put(at, "<3i", *out)
        return at

    # what the world answers
    def ray(self) -> int:
        """world_raycast: whether something is in the way, and what"""
        a, b = self.get(self.r(eul.UC_X86_REG_EBX), "<3i"), self.get(self.r(eul.UC_X86_REG_ECX), "<3i")
        h = mix(*a, *b, self.s["salt"])
        self.calls += [1, h]
        self.put(self.hit, "<2IhH", int(h % 8 < self.s["cover"]), 0, 0, (0, 0, 4321, 77)[h >> 4 & 3])
        return self.hit

    def probe(self) -> int:
        """the steering's (0x4C8F64): what it meets, how steep, and where"""
        a, b = self.get(self.r(eul.UC_X86_REG_EBX), "<3i"), self.get(self.r(eul.UC_X86_REG_ECX), "<3i")
        width, = self.get(self.r(eul.UC_X86_REG_ESP) + 12, "<i")
        h = mix(*a, *b, width, self.s["salt"])
        self.calls += [2, h]
        met = h % 8 < self.s["walls"]
        flags = (1 | 4 * (h >> 4 & 1)) if met else 0
        self.put(self.hit, "<I", flags)
        self.put(self.hit + 0x14, "<3i", *((h >> 5) % 8193 - 4096, (h >> 9) % 8193 - 4096, -((h >> 13) % 4097))
                 if met else (0, 0, 0))
        self.put(self.hit + 0x24, "<3i", *(((p + q) >> 1) for p, q in zip(a, b)) if met else (0, 0, 0))
        return self.hit

    def ground_test(self) -> int:
        p = self.get(self.r(eul.UC_X86_REG_EAX), "<3i")
        up, down = i32(self.r(eul.UC_X86_REG_EDX)), i32(self.r(eul.UC_X86_REG_EBX))
        self.calls += [3, mix(*p, up, down)]
        h = mix(p[0] >> 9, p[1] >> 9, self.s["salt"])
        z = self.s["level"] + ((h >> 8) % 5 - 2) * self.s["rise"]
        # it looks with a ray, whose answer goes where the probe's was, and the
        # steering reads that again (0x418E9E)
        if h % 16 < self.s["holes"] or not p[2] - 32 * down <= z <= p[2] + 32 * up:
            self.put(self.ground, "<i i 3h xx i", 0, NO_GROUND, 0, 0, -4096, 0)
            self.put(self.hit, "<I", 0)
            return self.ground
        steep = 700 if (h >> 12) % 16 < self.s["slopes"] else 3900
        n = ((h >> 16) % 1201 - 600, (h >> 20) % 1201 - 600, -steep)
        self.put(self.hit, "<I", 5 if h >> 28 & 1 else 1)
        self.put(self.hit + 0x14, "<3i", *n)
        self.put(self.hit + 0x24, "<3i", p[0], p[1], z)
        self.put(self.ground, "<i i 3h xx i", 0, z, *n, h >> 28 & 1)
        return self.ground

    def sound(self) -> int:
        """sound_play: one that begins, and where; EAX 1 moves one that plays"""
        if self.r(eul.UC_X86_REG_EAX) == 0:
            self.noises += [self.emu.r32(SOUND), *self.get(self.emu.r32(SOUND_FROM), "<3i")]
        return 0

    def select(self) -> int:
        """selector_set: the model's first switch picks its motion, and the one
        for that motion its frame; the flyers' second one their motion, and a
        queen's what is left of her, her third or fourth the frame"""
        if self.s["type"] in QUEENS:
            self.shown[0][self.r(eul.UC_X86_REG_EDX) != 1] = self.r(eul.UC_X86_REG_EBX)
        elif self.drawn is not None:
            self.shown[self.drawn][self.r(eul.UC_X86_REG_EDX) != 0] = self.r(eul.UC_X86_REG_EBX)
        if self.s["type"] in WINGS:
            self.put(self.wings + 7, "<B", self.r(eul.UC_X86_REG_EBX))
        return 0

    def furl(self) -> None:
        """The switch of flyingberzerker.dpc or flyingassassin.dpc, which all of
        them share: in its second place ten frames of the wings' beat, four
        ticks and the next each, and the assassin's third has four at random."""
        self.emu.mu.mem_write(self.wings, struct.pack("<8B2I3I", 9, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, self.beat, self.glide))
        for node, frames, kind, delay in ((self.beat, 10, 0, 4), (self.glide, 5, 2, 9)):
            self.emu.mu.mem_write(node, struct.pack("<6BH4B2BH4B4HI", 3, 0, 0, 0, 0, 0, delay, 0, frames - 1, kind,
                                                    frames, 0, 0, 0, 0, 0, 1, 0, delay, delay + 1, delay,
                                                    delay + 1, 0))
        self.emu.w32(SELECTORS + 60 * WINGS[self.s["type"]] + 4, self.wings)
        self.own = 0

    def flap(self, dt: int) -> list[int]:
        """render_collect (0x4DF338) has the models' animations go on after a
        frame. The assassin's glide draws from the generator then; here it has
        numbers of its own, as in the port."""
        self.put(FRAME_TICKS, "<h", dt)
        self.emu.call(NODE_CYCLE, eax=self.beat)
        if self.s["type"] == 1060:
            seed, self.emu.seed = self.emu.seed, self.own
            self.emu.call(NODE_RANDOM, eax=self.glide)
            self.own, self.emu.seed = self.emu.seed, seed
        return [self.get(node + 0x0C, "<B")[0] for node in (self.beat, self.glide)]

    def event(self) -> None:
        """trigger_event_fire: one of the squad has been seen or hurt, or the
        last one has died; unit_activate then takes its place"""
        what = self.get(self.r(eul.UC_X86_REG_EAX), "<B3x4i")
        self.calls += [4, mix(*what)]
        if what[2] == 3 and self.s["recalled"]:
            self.emu.mu.reg_write(eul.UC_X86_REG_EAX, HYDRANS)
            self.emu.mu.reg_write(eul.UC_X86_REG_EIP, ACTIVATE)
        else:
            self.emu._ret(0)

    def puff(self) -> int:
        """explosion_particle_spawn, of which only those that a hurt flying
        assassin or a boss leaves behind come from its rules"""
        if self.emu.r32(self.r(eul.UC_X86_REG_ESP)) in SMOKE:
            at = self.get(self.r(eul.UC_X86_REG_EAX), "<3i")
            self.calls += [7, mix(*at, i32(self.r(eul.UC_X86_REG_EDX)), self.r(eul.UC_X86_REG_EBX) & 0xFF,
                                  i32(self.r(eul.UC_X86_REG_ECX)))]
        return 0

    def blast(self) -> int:
        """particle_spawn, the same without a light, as a queen bursts"""
        if self.emu.r32(self.r(eul.UC_X86_REG_ESP)) in BLAST:
            at = self.get(self.r(eul.UC_X86_REG_EAX), "<3i")
            self.calls += [7, mix(*at, i32(self.r(eul.UC_X86_REG_EDX)), self.r(eul.UC_X86_REG_EBX) & 0xFF, 0)]
        return 0

    def index(self, at: int) -> int:
        """Whose place that is, by the list of actors; a nav point's is below -9."""
        if NAV <= at < NAV + 24 * NAVS:
            return -10 - (at - NAV) // 24
        table = [self.emu.r32(ACTORS + 4 * i) + 0x24 for i in range(self.emu.r32(0x64B5E8))]
        return table.index(at) if at in table else -2 if at == SQUAD + 0xE8 * 2 + 0x48 else -1

    def launch(self, guided: int) -> int:
        """weapon_launch and its sister for those that steer: seven times in
        eight there is room for the shot"""
        slot, at, mat, ang = (self.r(x) for x in (eul.UC_X86_REG_EAX, eul.UC_X86_REG_EDX, eul.UC_X86_REG_EBX,
                                                  eul.UC_X86_REG_ECX))
        weapon, m, off = self.emu.i32(slot), self.get(mat, "<9i"), self.get(slot + 0x24, "<3i")
        start = [p + (sum(m[k + 3 * j] * off[j] for j in range(3)) >> 12) for k, p in enumerate(self.get(at, "<3i"))]
        whom = 0
        if guided:
            t = self.emu.r32(self.r(eul.UC_X86_REG_ESP) + 8)
            whom = self.index(self.emu.r32(t + 0x10))
        h = mix(weapon, *start, *self.get(ang, "<3h"), whom)
        self.calls += [5, h]
        if h % 8 == 0:
            return 0
        for _ in range(h >> 8 & 3):
            self.emu.seed = (self.emu.seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        ammo, = self.get(slot + 0x0E, "<h")
        wait, = self.get(slot + 0x0A, "<h")
        self.put(slot + 0x0E, "<2h", ammo - 1, wait)
        self.put(slot + 0x18, "<h", 0)
        return 1

    def alive(self) -> int:
        return int(self.get(self.r(eul.UC_X86_REG_EAX) + 0x20, "<h")[0] >= 1)

    def bitten(self) -> int:
        """the damage slot of somebody who is not a Hydran"""
        who = self.index(self.r(eul.UC_X86_REG_EAX) + 0x24)
        self.calls += [6, mix(who, i32(self.r(eul.UC_X86_REG_EBX)), i32(self.r(eul.UC_X86_REG_ECX)))]
        if who == self.crowd:
            self.put(PLAYER + 0x76, "<B", self.s["dies"])
        return 0

    # one scene
    def begin(self, s: dict) -> None:
        emu, self.s, n = self.emu, s, s["members"]
        emu.mu.mem_write(SQUAD, b"\0" * 0xE8 * 4)
        for va in (0x530010, 0x71BC60, 0x64B5E8):
            emu.w32(va, 0)
        self.put(0x533AD4, "<48b", *[-1] * 48)
        for i, look in enumerate(self.looks):
            emu.w32(0x533A14 + 4 * i, look)
            emu.mu.mem_write(look, b"\0" * 0x200)
        emu.mu.mem_write(self.look, b"\0" * 0x200)
        emu.mu.mem_write(SHATTERS, b"\0" * 0x2B0 * 4)
        emu.call(0x433B18)                      # no impacts
        self.put(PLAYER_UNIT, "<h", OWN)
        for i, (nav, radius, spread) in enumerate(s["navs"]):
            self.put(NAV + 24 * i, "<5i", *nav, radius, spread)
        self.put(BOTTOM, "<i5xB", *s["bottom"])
        emu.seed = s["seed"]
        if s["type"] in QUEENS:
            for va in SHARED[s["type"]][:4]:
                emu.w32(va, 0)
            for i, part in enumerate(self.parts):
                emu.mu.mem_write(part, b"\0" * 0x60)
                emu.w32(SELECTORS + 60 * SHARED[s["type"]][4] + 4 * i, part)
        self.put(self.pos, "<3i", *s["pos"])
        pitch, roll = ((a + 360 * (a < 0)) * 4096 // 360 for a in s.get("lean", (0, 0)))    # as the loader has them
        self.put(self.ang, "<4h", pitch, roll, s["heading"] * 4096 // 360, 0)
        emu.call(eul.UNIT_CREATE, eax=HYDRANS, edx=s["type"], ebx=n, ecx=0,
                 stack=(s["side"], s["formation"], self.pos, self.ang, s["ammo"]))
        for unit, size, side, at in ((OWN, MATES, 0, s["mate"]), (FOE, FOES, 0 if s["side"] else 1, s["foes"][0])):
            self.put(self.pos, "<3i", *at)
            emu.call(eul.UNIT_CREATE, eax=unit, edx=100, ebx=size, ecx=0, stack=(side, 0, self.pos, self.ang, 0))
        self.put(SQUAD + 0xE8 + 0xA5, "<B", 1)
        self.put(SQUAD + 0xE8 + 0x3B, "<B", s["mates"])
        self.put(SQUAD + 0xE8 * 2 + 0x3B, "<B", s["living"])
        self.actors = [emu.r32(LIVE + 4 * i) for i in range(n)]
        self.mates = [emu.r32(LIVE + 4 * (n + i)) for i in range(MATES)]
        self.foes = [emu.r32(LIVE + 4 * (n + MATES + i)) for i in range(FOES)]
        for i, a in enumerate(self.mates):
            self.put(a + 0x20, "<h", 50 if i < s["mates"] else 0)
        for i, a in enumerate(self.foes):
            self.put(a + 0x20, "<h", 50 if i < s["living"] else 0)
        self.put(self.foes[0] + 0x158, "<2I", 0, 0)
        self.crowd = n + MATES + FOES           # the player's place in the list
        emu.w32(ACTORS + 4 * self.crowd, PLAYER)
        emu.w32(0x64B5E8, self.crowd + 1)
        emu.mu.mem_write(PLAYER, b"\0" * 0x60)
        emu.w32(PLAYER + 4, self.look)
        self.put(PLAYER + 0x20, "<h", 50)
        self.put(PLAYER + 0x38, "<h", self.crowd)
        for a in (*self.mates, *self.foes, PLAYER):
            emu.w32(a + 0x3C, self.others)
        for a in self.actors:
            self.put(a + 0x45, "<B", s["unarmed"])
            for slot, gun in enumerate(GUNS[s["guns"]] if s.get("guns", len(GUNS)) < len(GUNS) else ()):
                emu.call(SET_WEAPON, eax=a, edx=slot, ebx=gun)
            if s["type"] in DRIVERS:        # which the setup leaves as the memory was
                self.put(a + 0x188, "<3i", *self.get(a + 0x24, "<3i"))
            if s.get("sweep"):
                self.put(a + 0x1AC, "<3i", s["sweep"] * STEP, s["turn"] * STEP, s["part"])
            if s.get("left"):
                self.put(a + 0x20, "<h", min(s["left"], *self.get(a + 0x22, "<h")))
            if s["type"] == RAIL_CAR:       # nor does the setup of this one
                self.put(a + 0x388, "<6B", *[0] * 6)
        emu.w32(TURN, 0)
        emu.w32(TURN_WAIT, 30)
        self.put(PLAYER + 0x46, "<BxB", s["female"], s["held"])
        self.put(PLAYER + 0x76, "<B", 0)
        self.glides = s.get("glides", 0)
        self.player, self.mate = list(s["player"]), list(s["mate"])
        self.run, self.foe_run = [0, 0, 0], [0, 0, 0]
        self.foe_at = [list(p) for p in s["foes"]]
        self.frame = s["frame"]
        self.shown, self.drawn = [[0, 0] for _ in range(n)], None
        self.at = []
        if s["type"] in WINGS:
            self.furl()
        emu.call(MATERIALIZE, 0)
        for look in self.looks:
            emu.w32(look + 0x160, self.model)
        if s["type"] == 1240:
            self.unveil()
        self.set_order(s["order"])
        self.put(SQUAD + 0x98, "<i", 0)
        self.put(SQUAD + 0xDA, "<Bxh", 0, 0)

    def unveil(self) -> None:
        """The game never gives the visual of an infighting hopper a place, nor
        shows it (0x4537B1, 0x453772): nobody sees who is shooting. The port
        shows it where it stands, and so does this."""
        for a in self.actors:
            look = self.emu.r32(a + 4)
            self.put(look + 0xE4, "<3h", *self.get(a + 0x30, "<3h"))
            self.put(look + 0xEC, "<3i", *self.get(a + 0x24, "<3i"))
            self.emu.call(TO_MATRIX, eax=look + 0xE4, edx=look + 0xB4)
            self.put(look + 0x0C, "<i", 1)

    def set_order(self, o: dict) -> None:
        navs = (o["navs"] + [0] * 4)[:4]
        self.put(SQUAD + 0xAC, "<7B", o["command"], o["target"], len(o["navs"]), *navs)

    def tick(self, c: dict) -> list[int]:
        emu, s, n = self.emu, self.s, self.s["members"]
        self.calls, self.noises = [], []
        for at, form in MUSIC:
            self.put(at, form, *[0] * (len(struct.unpack(form, bytes(struct.calcsize(form))))))
        self.put(0x52CEC0, "<h", c["dt"])
        self.frame += 1
        emu.w32(FRAMES, self.frame)
        self.run = c["run"] or self.run
        self.foe_run = c["foe_run"] or self.foe_run
        self.jet = c["jet"]
        if self.get(PLAYER + 0x48, "<B")[0] and not s["held"]:      # an assassin has him
            self.player = list(self.get(PLAYER + 0x298, "<3i"))
        else:
            self.player = [p + v for p, v in zip(self.player, self.run)]
        if c["line"]:
            self.line_up(*c["line"], c["tilt"], c["lift"])
        if c["step"] is not None:
            self.put(SQUAD + 0x98, "<i", c["step"])
        if c["there"]:
            self.put(self.actors[c["there"][0]] + 0x46, "<B", c["there"][1])
        self.put(PLAYER + 0x24, "<3i4h", *self.player, *s["faces"][0], 0)
        self.put(PLAYER + 0x298, "<3i3h", *self.player, 7, 8, 9)
        self.put(PLAYER + 0xB4, "<6i", *range(1, 7))
        self.glides ^= c["glider"]
        self.put(PLAYER + 0x49, "<B", self.glides)
        self.put(LISTENER, "<3i", *self.player)
        for a, at in zip(self.foes, self.foe_at):
            at[:] = [p + v for p, v in zip(at, self.foe_run)]
            if not self.held(a):
                self.put(a + 0x24, "<3i3h", *at, *s["faces"][2])
        for i, a in enumerate(self.mates):
            if not self.held(a):
                self.put(a + 0x24, "<3i3h", self.mate[0] + 300 * i, *self.mate[1:], *s["faces"][1])
        self.put(SQUAD + 0xE8 * 2 + 0x48, "<3i", *self.foe_at[0])
        self.put(SQUAD + 0xE8 * 2 + 0x60, "<3h", *s["faces"][3])
        if c["target"]:
            self.put(SQUAD + 0xDA, "<Bxh", c["target"][0], n + c["target"][1])
        if c["foe_target"]:
            whom, kind, actor = c["foe_target"]
            at = emu.r32(ACTORS + 4 * (n + whom)) + 0x24 if whom >= 0 else 0
            self.put(self.foes[0] + 0x158, "<2I", at, at + 12 if at else 0)
            self.put(SQUAD + 0xE8 * 2 + 0xDA, "<Bxh", kind, n + actor)
        if c["order"]:
            self.set_order(c["order"])
        if c["hit"]:
            h = c["hit"]
            a = self.actors[h["who"]]
            emu.call(emu.r32(emu.r32(a + 0x3C) + 0x08), eax=a, edx=0, ebx=h["damage"], ecx=h["least"], stack=(0,))
        for i in range(3):
            self.put(SQUAD + 0xE8 * i + 0xE0, "<h", 0x7000)     # no scan
        emu.call(SQUADS_TICK, limit=5_000_000)
        for self.drawn, a in enumerate(self.actors):    # who is there to be seen (0x452100)
            look = emu.r32(a + 4)
            if look and emu.r32(look + 0x0C):
                emu.call(emu.r32(emu.r32(a + 0x3C) + 0x1C), eax=a)
        self.drawn = None
        emu.call(IMPACT_STEP)
        emu.call(SHATTER_STEP)
        if s["type"] in WINGS:
            self.at = self.flap(c["dt"])
        return self.record()

    def line_up(self, who: int, reach: int, side: int, off: int, tilt: int | None, lift: int) -> None:
        """Everybody else in one place, due north or south of a member, and
        still. A flyer looks up or down as well."""
        a = self.actors[who]
        x, y, z = self.get(a + 0x24, "<3i")
        self.player = [x, y + side * reach, z + lift]
        self.mate = list(self.player)
        self.foe_at = [list(self.player) for _ in range(FOES)]
        self.run, self.foe_run = [0, 0, 0], [0, 0, 0]
        yaw = (0 if side > 0 else 2047) - off
        self.put(a + 0x34, "<h", yaw - 4096 if yaw > 2047 else yaw + 4096 if yaw < -2048 else yaw)
        if tilt is not None:
            self.put(a + 0x30, "<h", tilt)

    def held(self, a: int) -> int:
        """Whether a flying berzerker has him"""
        return self.get(a + 0x14, "<B")[0]

    def record(self) -> list[int]:
        """test_hydran_squads.c lays its records out alike (put_squad)."""
        out = [i32(self.emu.seed), i32(mix(*self.calls)), len(self.calls) // 2]
        out += [i32(mix(*self.noises)), len(self.noises) // 4]
        out += [v for at, form in MUSIC for v in self.get(at, form)]
        out += [*self.get(SQUAD + 0x3B, "<b"), *self.get(SQUAD + 0xDA, "<Bxh"), *self.at]
        if self.s["type"] in DRIVERS:
            out += [self.emu.i32(TURN), self.emu.i32(TURN_WAIT)]
        for a, shown in zip(self.actors, self.shown):
            out += self.member(a, shown)
        if self.s["type"] == SNATCHER:          # the player's body, and who hangs where
            out += [*self.get(PLAYER + 0x48, "<B"), *self.get(PLAYER + 0x298, "<3i3h"), *self.get(PLAYER + 0xB4, "<6i")]
            for a in (*self.mates, *self.foes, PLAYER):
                out += [self.held(a), *self.get(a + 0x24, "<3i3h")]
        return out

    def member(self, a: int, shown: list[int]) -> list[int]:
        """One who is dead keeps no more than his place and what his class has."""
        if self.s["type"] in PLAIN:
            return self.plain(a)
        if self.s["type"] in QUEENS:
            return self.queen(a, shown)
        get, look, flies = self.get, self.emu.r32(a + 4), self.s["type"] in FLYERS
        brain = self.emu.r32(a + (0x184 if flies else 0x188))
        hp, = get(a + 0x20, "<h")
        out = self.whole(a)
        special = self.craft(a) if flies else self.special(a, brain + 0x174)
        if hp < 1:
            return out + special
        out += (self.flying if flies else self.walking)(a)
        # the brain and the body
        body = a + 0xCC
        count, = get(brain + 4, "<i")
        out.append(count)
        for i in range(count):
            state, = get(brain + 8 + 4 * i, "<i")
            out += [state, *get(brain + 0x1C + 4 * i, "<i"), *get(brain + 0x30 + 4 * i, "<i")]
            entry = get(brain + 0x44 + 0x28 * i, "<5i3h2x3i")
            # a jolt has the way from the player to him, which nothing uses
            out += (0, 0, 0, *entry[3:]) if state == JOLT else entry
        out += [*get(body, "<3i"), *get(body + 0x28, "<i"), *get(body + 0x30, "<3i3h"), *get(body + 0x50, "<i")]
        out += self.guns(a)
        shown = shown[1:] if flies else shown       # the flyers' only switch is the second
        return out + (shown if look else [0] * len(shown)) + special

    def whole(self, a: int) -> list[int]:
        """What all of them have, and what is seen of him"""
        get, look = self.get, self.emu.r32(a + 4)
        out = [*get(a + 0x20, "<h"), *get(a + 0x150, "<i"), *get(a + 0x12, "<h"), *get(a + 0x24, "<3i3h")]
        return out + ([*get(look + 0xE4, "<3h"), *get(look + 0xEC, "<3i"), *get(look + 0x0C, "<i")] if look else [0] * 7)

    def guns(self, a: int) -> list[int]:
        out = []
        for slot in (a + 0x58, a + 0x90):
            armed = self.get(slot, "<i")[0] >= 0
            out += [*self.get(slot + 0x0E, "<2h"), *self.get(slot + 0x18, "<h")] if armed else [0, 0, 0]
        return out

    def plain(self, a: int) -> list[int]:
        """A turret or a vehicle: its target, its weapons and its way"""
        get, at = self.get, self.emu.r32(a + 0x158)
        out = [*self.whole(a), self.index(at) if at else 0x7FFF, *self.guns(a)]
        if self.s["type"] in DRIVERS:
            out += [*get(a + 0x170, "<i"), *get(a + 0x188, "<3i3h"), *get(a + 0x19C, "<4i"), *get(a + 0x1AC, "<5i")]
            out += get(a + 0x1F8, "<i")
        return out

    def queen(self, a: int, shown: list[int]) -> list[int]:
        """Her target, her weapons, her shell and her gun, what all of her class
        share, and what is left of her model"""
        get, at = self.get, self.emu.r32(a + 0x158)
        cried, burst, wait, cry, _ = SHARED[self.s["type"]]
        guns = self.guns(a)[:3 if self.s["type"] == 1170 else 6]    # who never looks at her second one
        out = [*self.whole(a), self.index(at) if at else 0x7FFF, *guns, *get(a + 0x17C, "<i")]
        if out[0] < 1:
            out[2] = 0                      # nobody asks for the signature of the dead
        out += [*get(a + 0x18C, "<i"), *get(a + 0x1C4, "<bB"), *get(a + 0x1A4, "<B"), *get(a + 0x1D4, "<i")]
        out += [*get(a + 0x1A8, "<i"), *get(a + 0x1BC, "<3h"), *get(a + 0x1C8, "<3i"), *get(a + 0x1A0, "<i")]
        for axis in range(2):
            out += get(a + 0x1AC + 8 * axis, "<2Bbx2h")
        return [*out, *get(cried, "<B"), *get(burst, "<B"), *get(wait, "<i"), *get(cry, "<i"),
                *get(self.parts[5] + 0x30, "<i"), *shown]

    def aims(self, a: int, steer: int, goal: int) -> list[int]:
        """What the steering of both kinds has in common"""
        get, at = self.get, self.emu.r32(steer + 0x34)
        out = [*get(steer, "<4i"), *get(steer + 0x10, "<b"), *get(steer + 0x12, "<3h"), *get(steer + 0x1C, "<4i")]
        out += [*get(steer + 0x2C, "<B"), 1 if at == a + goal else self.index(at) if at else 0x7FFF]
        return out + [*get(steer + 0x3C, "<b"), *get(steer + 0x40, "<5i")]

    def walking(self, a: int) -> list[int]:
        get, steer = self.get, self.emu.r32(a + 0x18C)
        rules = [self.get(self.emu.r32(a + off) + 8, "<B")[0] for off in (0x178, 0x17C, 0x180, 0x184)]
        out = [self.index(self.emu.r32(a + 0x158)) if self.emu.r32(a + 0x158) else 0x7FFF, *rules]
        out += [*get(a + 0x168, "<B"), *get(a + 0x16A, "<2b"), *get(a + 0x190, "<3i"), *get(a + 0x19C, "<2i")]
        out += [*get(a + 0x1A4, "<B"), *get(a + 0x1AC, "<3i"), *get(a + 0x1B8, "<B"), *get(a + 0x1D4, "<i")]
        out += [*get(a + 0x1DC, "<3i"), *get(a + 0x1E8, "<2B"), *get(a + 0x120, "<B"), *get(a + 0x11C, "<i")]
        out += [*get(a + 0x1EC, "<2i"), *get(a + 0x124, "<4i"), *self.aims(a, steer, 0x1AC)]
        return out + [*get(steer + 0x58, "<4i"), *get(steer + 0x68, "<B"), *get(steer + 0x74, "<4i")]

    def flying(self, a: int) -> list[int]:
        """The same for those who fly, who have most of it elsewhere"""
        get, steer = self.get, self.emu.r32(a + 0x188)
        rules = [self.get(self.emu.r32(a + off) + 8, "<B")[0] for off in (0x178, 0x17C, 0x180)]
        out = [self.index(self.emu.r32(a + 0x158)) if self.emu.r32(a + 0x158) else 0x7FFF, *rules]
        out += [*get(a + 0x16A, "<2b"), *get(a + 0x18C, "<5i"), *get(a + 0x1A0, "<2B"), *get(a + 0x1AC, "<4i")]
        out += [*get(a + 0x1D4, "<3iB"), *get(a + 0x120, "<B"), *get(a + 0x1F4, "<2B"), self.held(a)]
        for axis in range(3):
            out += get(a + 0x1BC + 8 * axis, "<2Bbx2h")
        return [*out, *self.aims(a, steer, 0x1D4), *get(steer + 0x98, "<i")]

    def craft(self, a: int) -> list[int]:
        """What only some of the flyers keep"""
        typ, get = self.s["type"], self.get
        out = [*get(a + 0x1F8, "<4i")] if typ in WINGS else []
        if typ == SNATCHER:
            out += [*get(a + 0x208, "<Bxxxi")]
        elif typ == 1300:
            out += get(a + 0x214, "<B")
        elif typ in ENGINES:
            out += [*get(a + ENGINES[typ], "<i"), *get(a + ENGINES[typ] + 8, "<B")]
        return out

    def special(self, a: int, clips: int) -> list[int]:
        """What only some classes keep, and the motion and its frame"""
        now, = self.get(clips + 0x14C, "<i")
        typ = self.s["type"]
        if typ == GUARD:
            ward = self.emu.r32(a + 0x1F4)
            out = [self.index(ward) if ward else 0x7FFF, *self.get(a + 0x16C, "<i"), *self.get(a + 0x1FC, "<B")]
            out += self.get(a + 0x200, "<2i")
        elif typ == RAIL_CAR:
            out = [*self.get(a + 0x1F4, "<2i"), *self.get(a + 0x378, "<3i"), *self.get(a + 0x388, "<6B")]
            for i in range(6):
                out += [*self.get(a + 0x224 + 0x38 * i + 0x0E, "<2h"), *self.get(a + 0x224 + 0x38 * i + 0x18, "<h")]
            for axis in range(3):
                out += self.get(a + 0x1FC + 8 * axis, "<2Bbx2h")
            out += self.get(ROARED, "<B")
        else:
            out = [*self.get(a + 0x1F4, "<3i3B" if typ in BERZERKERS else "<i" if typ == SPAWN else
                             "<Bb" if typ == SHREDDER else "<B" if typ == MASTER else "<2i")]
        out += self.get(clips + 0x14C, "<2i")
        out += [self.emu.i32(clips + 8 + 28 * now + 0x10) if now >= 0 else 0]
        if typ in ASSASSINS:
            out += [*self.get(a + 0x210, "<B"), *self.get(a + 0x218, "<5i"), *self.get(PLAYER + 0x48, "<B")]
            out += [*self.get(PLAYER + 0x298, "<3i"), *self.get(PLAYER + 0xB4, "<6i")]
        return out


def moves(emu: eul.Emu, clips: int, typ: int, frames: list[int], paces: list[int]) -> list[int]:
    """Where a motion goes from any of its frames, at any speed (0x416BBC): the
    motion and the frame that the model shows, and what comes next"""
    g, shown, out = ScenePicks(), [], []
    g.seed += typ
    stub(emu, 0x4CCBC4, lambda: shown.append(emu.mu.reg_read(eul.UC_X86_REG_EBX)) or 0)
    body = emu.r32(clips + 0x154)
    for _ in range(MOVES):
        now = g.pick(MOTIONS)
        emu.w32(clips + 0x14C, now)
        emu.w32(clips + 0x150, g.pick(MOTIONS) if g.pick(4) == 0 else -1)
        emu.w32(clips + 8 + 28 * now + 0x10, g.pick(frames[now]))
        emu.w32(body + 4, g.span(3) * paces[now] + g.span(1))
        emu.mu.mem_write(body + 0x40, struct.pack("<h", g.span(2)))
        emu.call(0x416BBC, eax=clips)
        now, then = emu.i32(clips + 0x14C), emu.i32(clips + 0x150)
        out += [*shown[-2:], now, then, emu.i32(clips + 8 + 28 * now + 0x10)]
    return out


def registered(exe: Path, row: dict) -> list[str]:
    """The motion for each state of the brain, -1 where nothing is registered,
    the frames and the pace of each motion, and the hash of moves()"""
    def show(*rows, steps: int = 0) -> list[str]:
        return [*("{" + ", ".join(map(str, v)) + "}" for v in rows), f"0x{steps:08X}u"]
    emu, a = eul.new_actor(exe, row, 1)
    if row["type"] in (*PLAIN, *QUEENS):    # no brain either
        return show([-1] * STATES, [0] * MOTIONS, [0] * MOTIONS)
    if row["type"] in FLYERS:               # whose brain has no motions: 0 where something is registered
        brain = emu.r32(a + 0x184)
        states = [0 if emu.r32(brain + 0x10C + 4 * i) else -1 for i in range(STATES)]
        return show(states, [0] * MOTIONS, [0] * MOTIONS)
    brain = emu.r32(a + 0x188)
    clips = brain + 0x174
    motions = [emu.i32(brain + 0x2D0 + 4 * i) if emu.r32(brain + 0x10C + 4 * i) else -1 for i in range(STATES)]
    frames = [emu.i32(clips + 8 + 28 * i + 0x0C) for i in range(MOTIONS)]
    paces = [emu.i32(clips + 0x120 + 4 * i) for i in range(MOTIONS)]
    return show(motions, frames, paces, steps=fnv(moves(emu, clips, row["type"], frames, paces)))


def length(typ: int) -> tuple[int, int]:
    return (FLIGHTS, FLIGHT_TICKS) if typ in FLYERS else (SIEGES, SIEGE_TICKS) if typ in BOSSES else (SCENES, TICKS)


def records(m: Hydrans, typ: int, scenes: int = 0) -> list[list[int]]:
    g, out = ScenePicks(), []
    ticks = length(typ)[1]
    g.seed += typ                       # other scenes for each class
    for _ in range(scenes or length(typ)[0]):
        s = scene(g, typ)
        m.begin(s)
        for _ in range(ticks):
            out.append(m.tick(changes(g, s)))
    return out


def queen_poses(m: Hydrans, typ: int) -> int:
    """Read the three model transforms separately from the actor record.

    The gun stays where the game last wrote it, even when the shell
    switches to the other gun. The part still visible after the burst
    can both turn and sink. Each synthetic model starts at zero.
    """
    g = ScenePicks()
    g.seed += typ
    h = 0x811C9DC5
    for _ in range(SIEGES):
        s = scene(g, typ)
        m.begin(s)
        for _ in range(SIEGE_TICKS):
            m.tick(changes(g, s))
            for part in (3, 6, 8):
                # Nine matrix entries and the three local coordinates.
                for byte in m.emu.mu.mem_read(m.parts[part - 1] + 4, 48):
                    h = ((h ^ byte) * 0x01000193) & 0xFFFFFFFF
    return h


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--queen-poses", action="store_true", help="print hashes of the model matrices and positions")
    mode.add_argument("--rows", type=int, choices=tuple(CLASSES), metavar="TYPE",
                    help="print every record of one class: %(choices)s")
    ap.add_argument("--scenes", type=int, default=0, help="with --rows: how many scenes")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_hydrans: needs the unicorn Python package", file=sys.stderr)
        return 2
    m = Hydrans(args.exe)
    if args.queen_poses:
        for typ in QUEENS:
            print(f"{typ} 0x{queen_poses(m, typ):08X}u", flush=True)
        return 0
    if args.rows:
        for i, rec in enumerate(records(m, args.rows, args.scenes)):
            print(args.rows, i, *rec)
        return 0
    print("/* Generated by tools/emulate_hydrans.py from GOG 1.00 outwars.exe: the hashes of the")
    print(" * records of each class's scenes. */")
    print(f"#define SCENE_SEED {ORDER_SEED:#x}u")
    for name in ("NAVS", "FOES", "MATES", "STATES", "MOTIONS", "MOVES"):
        print(f"#define {name} {globals()[name]}")
    print(f"static const struct {{\n    int32_t type, scenes, ticks, orders, reaches;\n"
          f"    uint8_t order[{max(map(len, CLASSES.values()))}];\n"
          f"    int32_t reach[{max(map(len, REACHES.values()))}];\n"
          f"    int8_t motion[STATES]; /* of each state of the brain, -1: none */\n"
          f"    uint8_t frames[MOTIONS], pace[MOTIONS];\n    uint32_t moves, want;\n}} squad_golden[] = {{")
    rows = {row["type"]: row for row in eul.class_rows(args.exe)}
    for typ, orders in CLASSES.items():
        reaches = REACHES[typ]
        scenes, ticks = length(typ)
        print(f"    {{{typ}, {scenes}, {ticks}, {len(orders)}, {len(reaches)}, {{{', '.join(map(str, orders))}}},")
        print(f"     {{{', '.join(map(str, reaches))}}},")
        motion, *steps = registered(args.exe, rows[typ])
        print(f"     {motion},")
        print(f"     {', '.join(steps)}, 0x{fnv(flat(records(m, typ))):08X}u}},")
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
