#!/usr/bin/env python3
"""Run marine squads in outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe, motion.ff and the levels beside it read-only.

Usage:
    python3 tools/emulate_marines.py EXE > tests/phase4/marines_golden.h
    python3 tools/emulate_marines.py EXE --rows KIND

unit_create (0x412CC0) makes a squad of marines and one of Hydrans, and the
squads' tick (units_update_tick, 0x411E78) runs the marines in a world made
of arithmetic: whether something is in the way of a look, and how high the
ground is, follow from the coordinates. tests/phase4/test_marines.c makes the
same scenes from the same seed. The kinds of scene:

orders   For each of the 13 orders, squads of every type, the player's and
         others, on foot, with jets and in gliders. Their targets come and
         go, they are shot at, some die, and at times the order changes.
mutiny   The player shoots at his squadmates until they turn on him.
rest     A squad that has nothing to do, for as long as its idle motions
         take to come round.
commands The player's squad, to which he gives his commands
         (player_squad_command, 0x486394).

A record has what a marine keeps from one tick to the next: his place, his
angles and those of his visual, his order's goal and the search for a way to
it, his weapons, his motion and what he has said, and it has the sounds and
lines that the original would have played. It leaves out where a dead
marine wants to look: nothing reads that. The random numbers are the
emulator's, and each record holds the generator's state, which shows that the
port draws as often and in the same order. The header holds hashes of the
records. --rows prints them.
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
import ff_tool  # noqa: E402
from emulate_laborer_rules import ORDER_SEED, ScenePicks, fnv  # noqa: E402
from emulate_projectiles import flat, i32, stub  # noqa: E402

ORDERS = ("patrol and evade", "patrol and defend", "search and destroy", "attack", "defend", "hold", "freeze",
          "exit", "hide behind", "escort", "fire on", "hunt", "flee")
SCENES, TICKS = 24, 130         # of each order; the search for a way starts over after 99 ticks
MUTINIES, MUTINY_TICKS = 24, 50
RESTS, REST_TICKS = 6, 900
PARADES, PARADE_TICKS = 48, 150
NAVS, FOES = 6, 3
TYPES = (100, 150, 200, 250, 300, 350, 400, 450)
NEAR = (200, 1500, 9000)
DTS = (0, 1, 2, 2, 3, 4, 7)
RISES = (0, 40, 130, 500)       # between one step of the ground and the next
COVERS = (0, 0, 2, 5, 8)        # looks in eight that something is in the way of
HOLES = (0, 0, 3, 9)            # squares in sixteen without ground
DEPTHS = (150, 4000, 20000, 20000)  # where the world ends; whoever falls further dies or stands (1)
OWN, OTHER, FOE, NOBODY = 2, 8, 5, 9  # .MIS units: the player's, another's, the Hydrans', none

ACTORS, LIVE, SQUAD, PLAYER = 0x64B1DC, 0x71B878, 0x530014, 0x72365C
WORLD_ORDER, CEASE_FIRE, PLAYER_UNIT, GLIDER = 0xA026DC, 0xA026E8, 0xA026D2, 0xA026D4
NAV, BOTTOM = 0xA01AC0, 0xA031C0
ROSTER = 0xA04634
MATERIALIZE, SQUADS_TICK, VOICE_TICK, IMPACT_STEP = 0x41230C, 0x411E78, 0x4A2AEC, 0x433BE8
TURN, TURN_TICKS, LINE, ELAPSED, SPEAKER, SOURCE, VARIANT = (
    0xF852AC, 0x52BBC8, 0xF852B8, 0xF852BC, 0x52BBCC, 0x52BBD0, 0xF852C0)
SLOTS = (0x58, 0x90, 0x278, 0x2B0)
SOUND, SOUND_FROM = 0xFA265C, 0xFA2684
COMMAND, WOMAN = 0x486394, 0x46         # the player's command to his squad; his record's sex
WHO_ANSWERS = 0x48639F                  # there it knows who of his squad answers, by his place among the actors
LIVE_UNIT_AT, WHOM_TO_ATTACK = 0x453450, 0x486457   # and where it goes on when it has looked up the target
LEFT = eul.STACK_TOP - 0x104 - 0x208    # marine_steer's [esp+0x100], from the squads' tick on
STAY = 0x411FFC
NO_GROUND = -320000


def mix(*values: int) -> int:
    """The scenes' world: a number from some others (test_marines.c, mix)."""
    h = 0x811C9DC5
    for v in values:
        h = ((h ^ (v & 0xFFFFFFFF)) * 0x01000193) & 0xFFFFFFFF
        h ^= h >> 15
    return h


def load_motions(emu: eul.Emu, exe: Path) -> None:
    """motion_load (0x414F30), with the archive's functions replaced"""
    data = (exe.parent / "motion.ff").read_bytes()
    table = {name.lower(): (at, size) for name, at, size in ff_tool.read_table(data)}
    r, at = emu.mu.reg_read, [0]

    def entry() -> int:
        name = bytes(emu.mu.mem_read(r(eul.UC_X86_REG_EDX), 32)).split(b"\0")[0].decode("latin1").lower()
        at[0] = table[name][0]
        return 1

    def read() -> int:
        size = r(eul.UC_X86_REG_ECX)
        emu.mu.mem_write(r(eul.UC_X86_REG_EBX), data[at[0]:at[0] + size])
        at[0] += size
        return size

    for va, ret in ((0x4CD2DC, 0), (0x4CD344, 1), (0x4CD534, 0), (0x4CD338, 0), (0x4CD6CC, 0),
                    (0x4CD5E8, entry), (0x4CD760, read)):
        stub(emu, va, ret)
    emu.call(0x414F30)


# ---- the scenes ------------------------------------------------------------

def order(g: ScenePicks, command: int) -> dict:
    """The order of the draws is test_marines.c's (pick_order)."""
    target = g.of(2, 3) if command <= 2 else g.of(0, 0, 1, 2) if command in (3, 4, 8) else g.of(0, 2, 5)
    unit = g.of(OWN, FOE, FOE, NOBODY)
    navs = [g.pick(NAVS) for _ in range(4)]
    if target != 2 and command not in (0, 1, 2, 10):
        navs[0] = unit
    return {"command": command, "target": target, "navs": navs}


def scene(g: ScenePicks, kind: str, command: int) -> dict:
    """The order of the draws is test_marines.c's (pick_scene)."""
    s = {"mine": kind in ("mutiny", "commands") or g.pick(3) == 0}
    s["glider"] = s["mine"] and g.pick(2) == 0
    s["cease"] = g.pick(4) == 0
    s["suit"] = g.pick(5)
    s["mates"] = [g.pick(8) for _ in range(3)]
    s["weapons"] = [g.pick(5) - 1 for _ in range(5)]
    s["type"] = TYPES[g.pick(8)]
    s["members"] = 1 + g.pick(3 if s["mine"] else 5)
    s["formation"] = g.pick(8)
    s["side"] = 0 if s["mine"] else g.pick(3)
    s["pos"] = pos = [g.span(16000), g.span(16000), g.span(2000)]
    s["heading"] = g.pick(360)
    near = NEAR[g.pick(3)]
    s["navs"] = [[pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(300)] for _ in range(NAVS)]
    below = 1500 * (g.pick(2) == 0)
    s["foes"] = [[pos[0] + g.span(near), pos[1] + g.span(near), pos[2] - below + g.span(300)] for _ in range(FOES)]
    s["living"] = g.pick(FOES + 1)
    near = NEAR[g.pick(3)]
    s["player"] = [pos[0] + g.span(near), pos[1] + g.span(near), pos[2] + g.span(200)]
    s["salt"] = g.pick(0x8000)
    s["cover"], s["holes"] = COVERS[g.pick(5)], HOLES[g.pick(4)]
    s["rise"], s["level"] = RISES[g.pick(4)], pos[2] - 96 - g.pick(3) * 400
    s["bottom"] = ((pos[2] - DEPTHS[g.pick(4)]) >> 5, 1 + g.pick(2))
    s["order"] = order(g, command)
    s["seed"] = g.pick(0x8000) << 16 | g.pick(0x8000)
    s["turn"], s["turn_ticks"] = g.pick(6), g.pick(40) - 2
    s["quiet"] = [5380 + g.pick(60) if g.pick(3) == 0 else g.pick(2000) for _ in range(5)]
    s["unhurt"] = [g.pick(900) if g.pick(3) == 0 else 900 for _ in range(5)]
    if kind == "rest":
        s["cover"], s["holes"], s["rise"], s["level"] = 0, 0, 0, pos[2] - 96
    s["parade"] = kind == "commands"
    s["woman"] = s["parade"] and g.pick(2)
    s["units"] = (OWN, FOE)
    if s["parade"]:                     # as a mission begins
        s["order"] = {"command": 9, "target": 0, "navs": [0] * 4}
        s["units"] = (0, 1)             # a command names a unit by its squad's place, which the game has the same
    s["others"] = g.of(0, 9, 10, 30) if s["parade"] else 0  # so many actors are before them when he gives one
    return s


def changes(g: ScenePicks, s: dict, kind: str) -> dict:
    """What happens before a tick, drawn as test_marines.c does (pick_changes)."""
    c = {"dt": DTS[g.pick(len(DTS))], "turn": g.span(60)}
    c["run"] = [g.span(50), g.span(50), g.span(8)] if g.pick(8) == 0 else None
    c["foe_run"] = [g.span(40), g.span(40), g.span(6)] if g.pick(8) == 0 else None
    c["target"] = (int(g.pick(4) != 0), g.pick(FOES + 1)) if g.pick(10) == 0 and kind != "rest" else None
    c["step"] = g.pick(4) if g.pick(12) == 0 else None
    c["arrived"] = g.pick(32) if g.pick(15) == 0 else None
    c["order"] = order(g, g.pick(len(ORDERS))) if kind == "orders" and g.pick(25) == 0 else None
    c["hit"] = None
    if kind != "rest" and g.pick(2 if kind == "mutiny" else 9) == 0:
        c["hit"] = {"who": g.pick(s["members"]), "by": 0 if kind == "mutiny" or g.pick(3) == 0 else 1 + g.pick(FOES),
                    "weapon": g.pick(20), "damage": g.pick(4 if kind == "mutiny" else 16), "least": g.pick(3)}
        if kind != "mutiny" and g.pick(6) == 0:
            c["hit"]["damage"] += 24            # worth a cry
    # one of his commands, 8 for his squad's fire, and whom to attack: nobody (-1), or one of the others
    c["command"] = (g.of(3, 3, 5, 8, 9, 11, 12), g.pick(FOES + 1) - 1) if kind == "commands" and g.pick(12) == 0 else None
    return c


# ---- the original ----------------------------------------------------------

class Marines:
    def __init__(self, exe: Path) -> None:
        self.emu = emu = eul.Emu(exe)
        self.r = emu.mu.reg_read
        self.pos, self.ang = emu.alloc(12), emu.alloc(8)
        self.looks = [emu.alloc(0x500) for _ in range(48)]
        self.look = emu.alloc(0x500)          # the player's own visual
        self.hit, self.ground = emu.alloc(256), emu.alloc(64)
        self.calls: list[int] = []
        self.noises: list[int] = []
        self.s: dict = {}
        for va, ret, drop in ((0x4CCB58, 0, 0), (0x412760, 0, 0), (0x411B7C, 0, 0), (0x4119C4, 0, 0),
                              (0x411808, 0, 0), (0x413FE0, 0, 0),     # the squads' passes tested elsewhere
                              (0x47247C, 0, 4), (0x441754, self.name, 0), (0x4722FC, 0, 0), (0x438B00, 0, 0),
                              (0x4A2518, self.line, 0), (0x4AE6B4, self.sound, 0), (0x431E54, 0, 0),
                              (0x485E2C, 0, 0),
                              (0x4CDC84, 0, 0), (0x415578, 0, 0), (0x415134, 0, 0), (0x433A14, 0, 0),
                              (0x4D9BB4, 0, 0)):
            stub(emu, va, ret, drop)
        load_motions(emu, exe)
        stub(emu, 0x4C8F38, self.ray, 8)
        stub(emu, 0x437F04, self.ground_test)
        stub(emu, 0x4E32A0, self.point_query)
        stub(emu, 0x475628, self.launch, 4)
        # an order to leave takes the squad out after one tick (0x411FFC); here it stays
        emu.stubs[STAY] = lambda: emu.mu.reg_write(eul.UC_X86_REG_EIP, 0x4120FE)
        self.others = 0
        emu.stubs[WHO_ANSWERS] = lambda: self.shift(self.others)
        emu.stubs[LIVE_UNIT_AT] = lambda: self.shift(-self.others)
        for va in (STAY, WHO_ANSWERS, LIVE_UNIT_AT):
            emu.mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=va, end=va)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def shift(self, by: int) -> None:
        """The places of his squad while he commands it, as if others stood before it"""
        place = self.r(eul.UC_X86_REG_EAX)
        if by and -by <= place < 0x80000000 and self.emu.r32(self.r(eul.UC_X86_REG_ESP)) != WHOM_TO_ATTACK:
            self.emu.mu.reg_write(eul.UC_X86_REG_EAX, place + by)

    def name(self) -> int:
        """The end of a squadmate's tick has the display show his name and how he
        is, which leaves an address in the stack (0x441385) where the next
        jet's sidestep looks (LEFT)."""
        self.put(LEFT, "<I", 0x01A00000)
        return 0

    # what there is to hear
    def line(self) -> int:
        """the line that has just begun: its string"""
        self.noises += [20000 + 1000 * self.get(SPEAKER, "<i")[0] + 10 * self.get(LINE, "<b")[0]
                        + self.get(VARIANT, "<i")[0], 0, 0, 0]
        return 0

    def sound(self) -> int:
        """sound_play: the sound and where it comes from"""
        self.noises += [self.emu.r32(SOUND), *self.get(self.emu.r32(SOUND_FROM), "<3i")]
        return 0

    # what the world answers
    def ray(self) -> int:
        a, b = self.get(self.r(eul.UC_X86_REG_EBX), "<3i"), self.get(self.r(eul.UC_X86_REG_ECX), "<3i")
        h = mix(*a, *b, self.s["salt"])
        self.calls += [1, h]
        self.put(self.hit, "<I", int(h % 8 < self.s["cover"]))
        return self.hit

    def ground_test(self) -> int:
        p = self.get(self.r(eul.UC_X86_REG_EAX), "<3i")
        up, down = i32(self.r(eul.UC_X86_REG_EDX)), i32(self.r(eul.UC_X86_REG_EBX))
        self.calls += [2, mix(*p, up, down)]
        square = mix(p[0] >> 9, p[1] >> 9, self.s["salt"])
        z = self.s["level"] + ((square >> 8) % 5 - 2) * self.s["rise"]
        if square % 16 < self.s["holes"] or not p[2] - 32 * down <= z <= p[2] + 32 * up:
            z = NO_GROUND
        self.put(self.ground + 4, "<i", z)
        return self.ground

    def point_query(self) -> int:
        """world_point_query: nothing special is there. In a quarter of all
        places it meets a node that turns what is under it, whose address then
        stays in its frame at +0xDC."""
        p = self.get(self.r(eul.UC_X86_REG_EAX), "<3i")
        self.put(self.r(eul.UC_X86_REG_EDX), "<I", 0)
        if mix(*p, self.s["salt"], 5) % 4 == 0:
            self.put(self.r(eul.UC_X86_REG_ESP) + 4 - 52, "<I", 0x01A00000)
        return 0

    def launch(self) -> int:
        """weapon_launch: seven times in eight there is room for the shot"""
        slot, at, mat, ang = (self.r(x) for x in (eul.UC_X86_REG_EAX, eul.UC_X86_REG_EDX, eul.UC_X86_REG_EBX,
                                                  eul.UC_X86_REG_ECX))
        weapon, m, off = self.emu.i32(slot), self.get(mat, "<9i"), self.get(slot + 0x24, "<3i")
        start = [p + (sum(m[k + 3 * j] * off[j] for j in range(3)) >> 12) for k, p in enumerate(self.get(at, "<3i"))]
        h = mix(weapon, *start, *self.get(ang, "<3h"))
        self.calls += [3, h]
        if h % 8 == 0:
            return 0
        for _ in range(h >> 8 & 3):
            self.emu.seed = (self.emu.seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        ammo, = self.get(slot + 0x0E, "<h")
        wait, = self.get(slot + 0x0A, "<h")
        self.put(slot + 0x0E, "<2h", ammo - 1, wait)
        self.put(slot + 0x18, "<h", 0)
        return 1

    # one scene
    def begin(self, s: dict) -> None:
        emu, self.s, n = self.emu, s, s["members"]
        emu.mu.mem_write(SQUAD, b"\0" * 0xE8 * 3)
        for va in (0x530010, 0x71BC60, 0x64B5E8):
            emu.w32(va, 0)
        self.put(0x533AD4, "<48b", *[-1] * 48)
        for i, look in enumerate(self.looks):
            emu.w32(0x533A14 + 4 * i, look)
            emu.mu.mem_write(look, b"\0" * 0x200)
        emu.call(0x433B18)                      # no impacts
        emu.mu.mem_write(ROSTER, b"\0" * 28 * 6)
        for i, mate in enumerate([-1, *s["mates"]]):
            values = [mate, int(mate in (2, 4)), max(1, s["suit"]), *s["weapons"]]
            emu.mu.mem_write(ROSTER + 28 * i, bytes(v & 255 for v in values))
        own, foe = s["units"]
        self.put(PLAYER_UNIT, "<h", own)
        self.put(GLIDER, "<B", s["glider"])
        self.put(CEASE_FIRE, "<B", s["cease"])
        for i, nav in enumerate(s["navs"]):
            self.put(NAV + 24 * i, "<3i", *nav)
        self.put(BOTTOM, "<i5xB", *s["bottom"])
        emu.seed = s["seed"]
        self.put(self.pos, "<3i", *s["pos"])
        self.put(self.ang, "<4h", 0, 0, s["heading"] * 4096 // 360, 0)
        mine = s["mine"]
        emu.call(eul.UNIT_CREATE, eax=own if mine else OTHER, edx=100 if mine else s["type"], ebx=n, ecx=int(mine),
                 stack=(s["side"], s["formation"], self.pos, self.ang, 0))
        self.put(self.pos, "<3i", *s["foes"][0])
        emu.call(eul.UNIT_CREATE, eax=foe, edx=1020, ebx=FOES, ecx=0, stack=(1, 0, self.pos, self.ang, 0))
        self.put(SQUAD + 0xE8 + 0x3B, "<B", s["living"])
        self.actors = [emu.r32(LIVE + 4 * i) for i in range(n)]
        self.foes = [emu.r32(LIVE + 4 * (n + i)) for i in range(FOES)]
        emu.w32(ACTORS + 4 * (n + FOES), PLAYER)
        emu.w32(0x64B5E8, n + FOES + 1)
        emu.mu.mem_write(PLAYER, b"\0" * 0x48)
        self.put(PLAYER + WOMAN, "<B", s["woman"])
        emu.w32(PLAYER + 4, self.look)
        self.player, self.heading = list(s["player"]), 0
        self.run, self.foe_run = [0, 0, 0], [0, 0, 0]
        self.foe_at = [list(p) for p in s["foes"]]
        emu.call(MATERIALIZE, 0)
        self.set_order(s["order"])
        self.put(SQUAD + 0x98, "<i", 0)
        self.put(SQUAD + 0xDA, "<Bxh", 0, 0)
        self.put(TURN, "<i", s["turn"])
        self.put(TURN_TICKS, "<i", s["turn_ticks"])
        emu.call(0x4A2CD8)                      # nobody has spoken
        self.put(VARIANT, "<i", 0)
        for a, quiet, unhurt in zip(self.actors, s["quiet"], s["unhurt"]):
            self.put(a + 0x4AC, "<2i", quiet, unhurt)

    def set_order(self, o: dict) -> None:
        self.put(SQUAD + 0xAC, "<7B", o["command"], o["target"], len(o["navs"]), *o["navs"])
        self.put(WORLD_ORDER, "<4B", o["command"], o["target"], len(o["navs"]), o["navs"][0])

    def tick(self, c: dict) -> list[int]:
        emu, s = self.emu, self.s
        self.calls, self.noises = [], []
        self.put(0x52CEC0, "<h", c["dt"])
        self.run = c["run"] or self.run
        self.foe_run = c["foe_run"] or self.foe_run
        self.player = [p + v for p, v in zip(self.player, self.run)]
        self.heading += c["turn"]
        self.put(PLAYER + 0x24, "<3i4h", *self.player, 0, 0, self.heading, 0)
        emu.call(0x4C5DB0, PLAYER + 0x30, self.look + 0xB4)
        for a, at in zip(self.foes, self.foe_at):
            at[:] = [p + v for p, v in zip(at, self.foe_run)]
            self.put(a + 0x24, "<3i", *at)
        self.put(SQUAD + 0xE8 + 0x48, "<3i", *self.foe_at[0])
        if c["target"]:
            self.put(SQUAD + 0xDA, "<Bxh", c["target"][0], s["members"] + c["target"][1])
        if c["step"] is not None:
            self.put(SQUAD + 0x98, "<i", c["step"])
        if c["arrived"] is not None:
            for i, a in enumerate(self.actors):
                self.put(a + 0x46, "<B", c["arrived"] >> i & 1)
        if c["order"] and self.get(SQUAD + 0x44, "<b")[0] == s["side"]:
            self.set_order(c["order"])
        if c["command"]:
            command, whom = c["command"]
            self.others = s["others"]
            emu.call(COMMAND, eax=command, edx=s["members"] + whom if whom >= 0 else -1)
            self.others = 0
        if c["hit"]:
            h = c["hit"]
            a = self.actors[h["who"]]
            table = emu.r32(a + 0x3C)
            by = s["members"] + (h["by"] - 1 if h["by"] else FOES)
            emu.call(emu.r32(table + 0x0C), eax=a, edx=by, ebx=h["weapon"])
            emu.call(emu.r32(table + 0x08), eax=a, edx=0, ebx=h["damage"], ecx=h["least"], stack=(0,))
        self.put(SQUAD + 0xE0, "<h", 0x7000)    # no scan
        self.put(SQUAD + 0xE8 + 0xE0, "<h", 0x7000)
        # what a frame's earlier code leaves where a jet's sidestep finds it (0x4A1124)
        self.put(LEFT, "<i", 0)
        emu.call(SQUADS_TICK, limit=5_000_000)
        emu.call(VOICE_TICK)
        emu.call(IMPACT_STEP)
        return self.record()

    def record(self) -> list[int]:
        """test_marines.c lays its records out alike (put_squad)."""
        get, sq = self.get, SQUAD
        out = [i32(self.emu.seed), i32(mix(*self.calls)), len(self.calls) // 2]
        out += [i32(mix(*self.noises)), len(self.noises) // 4]
        out += [*get(sq + 0x3B, "<b"), *get(sq + 0xA5, "<B"), *get(sq + 0x44, "<b")]
        out += [*get(sq + 0xAC, "<2B"), *get(TURN, "<i"), *get(TURN_TICKS, "<i")]
        out += [*get(LINE, "<b"), *get(ELAPSED, "<i"), *get(SPEAKER, "<i"), *get(SOURCE, "<i"), *get(VARIANT, "<i")]
        for a in self.actors:
            out += self.member(a)
        if self.s["parade"]:
            out += [*get(WORLD_ORDER, "<4B"), *get(CEASE_FIRE, "<B")]
        return out

    def member(self, a: int) -> list[int]:
        get, look = self.get, self.emu.r32(a + 4)
        mark = self.emu.r32(a + 0x158)
        table = [self.emu.r32(ACTORS + 4 * i) + 0x24 for i in range(self.emu.r32(0x64B5E8))]
        walk, jet, glide = get(a + 0x248, "<i") + get(a + 0x240, "<2i")
        out = [*get(a + 0x20, "<h"), *get(a + 0x150, "<i"), *get(a + 0x12, "<h"), *get(a + 0x24, "<3i3h")]
        out += [*get(a + 0x188, "<3i"), *get(a + 0x1BC, "<4i"), *get(a + 0x35C, "<i")]
        out += get(a + 0x194, "<3h") if out[0] >= 1 else (0, 0, 0)
        out += [int(mark != 0), table.index(mark) if mark in table else -1]
        out += [*get(a + 0x1B0, "<3i"), *get(a + 0x1AC, "<i"), *get(a + 0x1D8, "<3i"), *get(a + 0x1E4, "<3i")]
        out += [(walk, jet, glide).index(1), *get(a + 0x24C, "<i"), *get(a + 0x170, "<i"), *get(a + 0x358, "<b")]
        for slot in SLOTS:
            out += [*get(slot + a + 0x0E, "<2h"), *get(slot + a + 0x18, "<h")]
        out += [*get(a + 0x254, "<i"), *get(a + 0x270, "<i"), *get(a + 0x4A4, "<b"), *get(a + 0x49C, "<i")]
        out += [*get(a + 0x4AC, "<2i"), *get(a + 0x4B8, "<3i"), *get(a + 0x4C4, "<b"), *get(a + 0x4C8, "<i")]
        return out + [*get(look + 0xE4, "<3h"), *get(look + 0xEC, "<3i"), *get(look + 0x0C, "<i")]


def records(m: Marines, kind: str, command: int, scenes: int, ticks: int) -> list[list[int]]:
    g, out = ScenePicks(), []
    g.seed += command                   # other scenes for each order
    for _ in range(scenes):
        s = scene(g, kind, command)
        m.begin(s)
        for _ in range(ticks):
            out.append(m.tick(changes(g, s, kind)))
    return out


KINDS = {"orders": (SCENES, TICKS), "mutiny": (MUTINIES, MUTINY_TICKS), "rest": (RESTS, REST_TICKS),
         "commands": (PARADES, PARADE_TICKS)}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", choices=tuple(KINDS), metavar="KIND", help="print every record of one kind: %(choices)s")
    ap.add_argument("--order", type=int, action="append", help="with --rows orders: only this one (may be repeated)")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_marines: needs the unicorn Python package", file=sys.stderr)
        return 2
    m = Marines(args.exe)
    if args.rows:
        for command in range(len(ORDERS)) if args.rows == "orders" else (5,):
            if args.order and command not in args.order:
                continue
            for i, rec in enumerate(records(m, args.rows, command, *KINDS[args.rows])):
                print(args.rows, command, i, *rec)
        return 0
    print("/* Generated by tools/emulate_marines.py from GOG 1.00 outwars.exe: the hashes of the")
    print(" * records of each order's scenes, of the mutinies, the rests and the commands. */")
    print(f"#define SCENE_SEED {ORDER_SEED:#x}u")
    for name in ("SCENES", "TICKS", "MUTINIES", "MUTINY_TICKS", "RESTS", "REST_TICKS", "PARADES", "PARADE_TICKS",
                 "NAVS", "FOES"):
        print(f"#define {name} {globals()[name]}")
    print("static const struct { const char *name; uint32_t want; } order_golden[] = {")
    for command, name in enumerate(ORDERS):
        print(f'    {{"{name}", 0x{fnv(flat(records(m, "orders", command, SCENES, TICKS))):08X}u}},')
    print("};")
    for kind in ("mutiny", "rest", "commands"):
        h = fnv(flat(records(m, kind, 5, *KINDS[kind])))
        print(f"static const uint32_t {kind}_golden = 0x{h:08X}u;")
    return 0


if __name__ == "__main__":
    sys.exit(main())
