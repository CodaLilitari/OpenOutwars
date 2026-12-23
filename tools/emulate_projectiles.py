#!/usr/bin/env python3
"""Launch, fly and end every weapon's shots in outwars.exe under emulation and print goldens.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe and the levels beside it read-only.

Usage:
    python3 tools/emulate_projectiles.py EXE > tests/phase4/projectiles_golden.h
    python3 tools/emulate_projectiles.py EXE --rows KIND [--weapon N]

A weapon slot of an actor is loaded with the weapon (actor_set_weapon,
0x453608) and fired through weapon_launch (0x475628), or through
weapon_launch_guided (0x475418) for the weapons that the game launches at a
target. Five kinds of scene follow, one for the camera and one for the levels;
tests/phase4/test_projectiles.c repeats each from its seed:

flight   One launch. The scene chooses where the carrier is, how it is turned
         and how fast it moves, the muzzle, the launch angles, the frame rate
         and the target. The projectile pool's tick (0x4A9888) then flies what
         the launch has made, for FLIGHT_TICKS frames of different lengths,
         while the target moves on. Some reach the end of their time.
crowd    Up to nine launches of any weapon before each of CROWD_TICKS frames,
         until the pools are full. It shows which launch finds no room, in
         what order the shots draw, and what the decoy grenade (10) diverts.
touch    proj_collide_step (0x4A8D28) for one shot near some of six others, in
         a game alone or on the network: which of them it does not pass through.
landing  The same function for a shot that has reached the ground, a wall or,
         for the decoy grenade, an actor.
blast    proj_detonate (0x4AB374) among eight players, with a clear view.
camera   camera_tick (0x4A690C) for the chase camera in the open, behind a body
         that moves and turns at random. Its angles turn the muzzle of the
         player's own shots.
levels   LEVEL_STEPS steps of a shot near the squads of every mission,
         each with the ground below its end (0x438070), what is between its
         ends (0x4A8C4C), and whether somebody nearby would have a clear view
         of a blast there (0x4C8F38). The world is the level's .dpc alone,
         without its .gpc ramps. This one test needs the game's files.

The header also has a hash of the 40 weapon slots as they are loaded
(--rows slots). KIND is slots or one of the kinds of scene.

In the first two the shots meet nothing: proj_collide_step is a stub that
reports no contact. So are, in the first four, the sounds, the lights and the parts
that only draw; none of them calls rand(). The random numbers are the
emulator's, and each record holds the generator's state, which shows that the
port draws as often and in the same order. The header holds a hash of the
records, for each weapon where it makes sense. --rows prints them.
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
import mis_tool  # noqa: E402
from emulate_laborer_rules import ORDER_SEED, ScenePicks, fnv  # noqa: E402

WEAPONS = tuple(range(40))
GUIDED = (3, 12, 13, 22, 23, 25, 28, 33, 34)  # what 0x4539A0 and the player launch at a target
FLIGHT_SCENES, FLIGHT_TICKS = 16, 50  # long enough for every missile to reach its top speed
CROWDS, CROWD_TICKS, CROWD_LAUNCHES = 6, 24, 9
TOUCHES, PARTY = 4000, 6
LANDINGS, BLASTS, BYSTANDERS = 48, 24, 8
CAMERAS, CAMERA_TICKS = 12, 60
LEVEL_STEPS = 400
LIVE = 4                       # shots in a flight's record
FRAME_US = (14286, 16667, 28571, 33333, 40000, 50000, 71000)
SCALES = (12, 20, 30, 35, 60, 70)
MUZZLES = ((16, 128, 16), (10, 128, 12), (-32, 16, 80), (32, 16, 80), (0, 0, 96))
POOL, STRIDE, POOL_SIZE = 0xF85454, 0x44, 90
# everything the shots own: the pool, their looks, movers, trails and lights
POOLS = ((POOL, STRIDE * POOL_SIZE), (0xF86DA4, 0x2C * 40), (0xF875EC, 0x18 * 40), (0xF879AC, 0x14 * 56),
         (0xF87E0C, 0x3C * 24), (0xF883AC, 0x18 * 8), (0xF8846C, 0x7C * 24), (0xF8900C, 0x14 * 48),
         (0xF893CC, 0x30 * 15), (0xF8969C, 0x20 * 20), (0xF8991C, 0xEC * 3), (0xF87484, 4 * POOL_SIZE))
MISSILE, MINE, SEEKER = 2, 3, 4  # the mover's kind, +0x43
ACTORS = 0x64B1DC
SET_WEAPON, LAUNCH, LAUNCH_GUIDED, POOL_TICK = 0x453608, 0x475628, 0x475418, 0x4A9888
COLLIDE, DETONATE = 0x4A8D28, 0x4AB374
SCALE, FRAMES_60HZ, SECONDS = 0x52CEC4, 0xF8FFE8, 0xF8FFEC
BOLT_ART = 0x657428            # a lightning bolt needs its picture loaded (0x438546)


def f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def i32(x: int) -> int:
    return struct.unpack("<i", struct.pack("<I", x & 0xFFFFFFFF))[0]


def stub(emu: eul.Emu, va: int, ret, drop: int = 0) -> None:
    """ret: what the function returns, or one that says so; drop: the bytes of
    arguments it takes off the stack."""
    value = ret if callable(ret) else lambda: ret
    if va not in emu.stubs:
        emu.mu.hook_add(eul.UC_HOOK_CODE, emu._stub, begin=va, end=va)
    emu.stubs[va] = lambda: emu._ret(value(), drop)


class Shots:
    def __init__(self, exe: Path, collide: bool = False) -> None:
        self.emu = emu = eul.Emu(exe)
        pos, ang = emu.alloc(12), emu.alloc(8)
        emu.call(eul.UNIT_CREATE, eax=3, edx=1070, ebx=1, ecx=0, stack=(1, 0, pos, ang, 0))
        self.actor = emu.r32(ACTORS)
        self.slot = self.actor + 0x58
        self.pos, self.mat, self.ang, self.vel, self.lock, self.target = (emu.alloc(0x40) for _ in range(6))
        self.damage = emu.alloc(16 * POOL_SIZE)  # each shot's own block, +0x1C
        for kind in range(3):
            self.put(BOLT_ART + 8 * kind, "<B", 1)
        # what the stubs return and how many bytes of arguments they drop
        zero, self.spare = emu.alloc(0x200), emu.alloc(0x40)
        for va, ret, drop in ((0x4AE6B4, 0, 0), (0x4B2920, 0, 0), (0x4AE940, 0, 0),  # sounds
                              (0x4E7020, 0, 4), (0x4E71CC, 0, 0), (0x4E71DC, 0, 0),  # lights
                              (0x448E74, 0, 4), (0x437C80, 0, 0),     # looks
                              (0x417274, 0, 8), (0x4902BC, 0, 8), (0x416F0C, 0, 0),  # trails
                              (0x4172FC, 0, 0),
                              (0x431EC8, 0, 0), (0x431E54, 0, 0),     # clouds of smoke
                              (0x433814, 0, 8), (0x433874, 0, 4),     # fires
                              (0x436738, 0, 0), (0x426AFC, 0, 0),     # no actors, no structures
                              (0x4722FC, 0, 0), (0x4E1D00, zero, 0)):  # radar, camera
            self.stub(va, ret, drop)
        if not collide:
            self.stub(COLLIDE, 0, 0)

    def stub(self, va: int, ret, drop: int) -> None:
        stub(self.emu, va, ret, drop)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def clear(self) -> None:
        for base, size in POOLS:
            self.emu.mu.mem_write(base, b"\0" * size)
        for i in range(POOL_SIZE):
            self.put(POOL + i * STRIDE + 0x1C, "<I", self.damage + 16 * i)

    def dress(self) -> None:
        """Give each shot the model and the trail that proj_free empties."""
        for p in self.live():
            for at in (self.emu.r32(p + 0x20) + 4, p + 0x24):
                if not self.emu.r32(at):
                    self.put(at, "<I", self.spare)

    def launch(self, weapon: int, s: dict) -> int:
        """The index of the shot it made, plus one; 0 when it made none."""
        emu = self.emu
        emu.call(SET_WEAPON, eax=self.actor, edx=0, ebx=weapon)
        self.put(self.slot + 0x24, "<3i", *s["muzzle"])
        self.put(self.slot + 0x0E, "<2h", 10, 0)
        self.put(self.pos, "<3i", *s["pos"])
        self.put(self.ang, "<4h", *s["turn"], 0)
        emu.call(0x4C5DB0, eax=self.ang, edx=self.mat)
        self.put(self.ang, "<4h", *s["ang"], 0)
        self.put(self.vel, "<3i", *s["vel"])
        self.put(SCALE, "<i", s["scale"])
        if weapon not in GUIDED:
            return emu.call(LAUNCH, eax=self.slot, edx=self.pos, ebx=self.mat, ecx=self.ang, stack=(self.vel,))
        self.put(self.lock + 8, "<Bxh", 2, 0)
        self.put(self.lock + 0x10, "<I", self.target if s["target"] else 0)
        return emu.call(LAUNCH_GUIDED, eax=self.slot, edx=self.pos, ebx=self.mat, ecx=self.ang,
                        stack=(self.vel, self.lock))

    def tick(self, frame_us: int) -> None:
        frames = f32(frame_us * 0.00006)
        self.put(FRAMES_60HZ, "<f", frames)
        self.put(SECONDS, "<f", f32(frame_us * 0.000001))
        self.emu.call(POOL_TICK, stack=(struct.unpack("<I", struct.pack("<f", frames))[0],))

    def live(self) -> list[int]:
        return [p for p in range(POOL, POOL + STRIDE * POOL_SIZE, STRIDE) if self.get(p + 0x40, "<B")[0]]

    def shot(self, p: int) -> list[int]:
        """Its position, time to live and motion: three angles and the speed of
        a missile, the angles of a seeker, else the velocity's float bits."""
        kind, mover = self.get(p + 0x43, "<B")[0], self.emu.r32(p + 0x28)
        out = [*self.get(p, "<3i"), *self.get(p + 0x30, "<h")]
        if kind == MISSILE:
            return out + [*self.get(mover + 8, "<3h"), *self.get(mover + 0x2A, "<h")]
        if kind == SEEKER:
            return out + [*self.get(mover, "<3h"), 0]
        return out + [*self.get(mover + 4, "<3i"), 0]


def slot_records(exe: Path) -> list[list[int]]:
    """Each weapon's slot: the raw and the least damage, how near its shots
    touch and how far they burst, the cooldown, the ammunition, the range, the
    speed (16 bits of it), the time to live and the recharge."""
    f, out = Shots(exe), []
    for w in WEAPONS:
        f.emu.call(SET_WEAPON, eax=f.actor, edx=0, ebx=w)
        out.append([v for at, fmt in ((0x04, "<h"), (0x06, "<h"), (0x1C, "<h"), (0x1E, "<h"), (0x0A, "<B"),
                                      (0x0C, "<h"), (0x14, "<i"), (0x20, "<i"), (0x1A, "<h"), (0x08, "<h"))
                    for v in f.get(f.slot + at, fmt)])
    return out


# ---- flight ----------------------------------------------------------------

def launch_scene(g: ScenePicks) -> dict:
    """The order of the draws is test_projectiles.c's (launch_scene)."""
    s = {"pos": [g.span(16000) for _ in range(3)]}
    s["turn"] = [g.span(400), g.span(400), g.span(2047)]
    s["muzzle"] = MUZZLES[g.pick(len(MUZZLES))]
    s["vel"] = [g.span(1200) for _ in range(3)]
    s["ang"] = [g.span(900), g.span(300), g.span(2047)]
    s["scale"] = SCALES[g.pick(len(SCALES))]
    s["target"] = g.pick(5) != 0
    return s


def flight_records(exe: Path, weapon: int) -> list[list[int]]:
    """After the launch and after each tick: how many shots fly, the
    generator's state, and the first LIVE of them."""
    f, g, out = Shots(exe), ScenePicks(), []

    def record() -> None:
        live = f.live()
        rec = [len(live), i32(f.emu.seed)]
        for i in range(LIVE):
            rec += f.shot(live[i]) if i < len(live) else [0] * 8
        out.append(rec)

    for _ in range(FLIGHT_SCENES):
        s = launch_scene(g)
        aim = [p + g.span(6000) for p in s["pos"]]
        run = [g.span(60) for _ in range(3)]
        f.emu.seed = g.pick(0x8000) << 16 | g.pick(0x8000)
        f.clear()
        f.put(f.target, "<3i", *aim)
        f.launch(weapon, s)
        f.dress()
        record()
        for i in range(1, FLIGHT_TICKS + 1):
            f.put(f.target, "<3i", *(a + i * r for a, r in zip(aim, run)))
            f.tick(FRAME_US[g.pick(len(FRAME_US))])
            record()
    return out


# ---- crowd -----------------------------------------------------------------

def crowd_records(exe: Path) -> list[list[int]]:
    """After each tick of every crowd: the launches that made a shot, as bits,
    the generator's state, and every live shot with its place and weapon."""
    f, g, out = Shots(exe), ScenePicks(), []
    for _ in range(CROWDS):
        f.emu.seed = g.pick(0x8000) << 16 | g.pick(0x8000)
        f.clear()
        aim = [g.span(9000) for _ in range(3)]
        for _ in range(CROWD_TICKS):
            made = 0
            for i in range(g.pick(CROWD_LAUNCHES + 1)):
                weapon = g.pick(len(WEAPONS))
                s = launch_scene(g)
                s["pos"] = [p // 4 for p in s["pos"]]  # near enough for the decoy
                made |= (f.launch(weapon, s) > 0) << i
            aim = [a + g.span(90) for a in aim]
            f.put(f.target, "<3i", *aim)
            f.tick(FRAME_US[g.pick(4)])
            rec = [made, i32(f.emu.seed)]
            for p in f.live():
                rec += [(p - POOL) // STRIDE, f.emu.i32(p + 0x2C), *f.shot(p)]
            out.append(rec)
    return out


# ---- touch -----------------------------------------------------------------

HUMANS, HYDRANS, VEHICLES = (100, 150, 200, 300, 450), (1020, 1070, 1110, 1070, 1020), (5012, 5060, 5012, 5028, 5060)
LIVES = (1, 1799, 1800, 0xD97, 0xD98, 3601)  # on either side of the ball's and the mines' two seconds


def touch_scene(g: ScenePicks) -> dict:
    """The order of the draws is test_projectiles.c's (test_touch)."""
    s = {"weapon": g.pick(len(WEAPONS)), "network": g.pick(2), "mode": g.pick(6), "ttl": LIVES[g.pick(6)]}
    s["shooter"], s["party"] = g.pick(PARTY), []
    for i in range(PARTY):
        player = i < (3 if s["network"] else 1)  # the players lead the table
        kinds = HUMANS if player else (HUMANS, HYDRANS, VEHICLES)[g.pick(3)]
        s["party"].append({"player": player, "type": kinds[g.pick(5)], "side": g.pick(2), "near": g.pick(2)})
    if not s["network"]:
        s["party"][0]["side"] = 0  # 0x472C21
    return s


def touch_records(exe: Path) -> list[list[int]]:
    """The place of the one it touches (-1: nobody; -2: somebody, for the decoy
    grenade, which bounces off without a word), and whether it goes off."""
    f, g, out = Shots(exe, collide=True), ScenePicks(), []
    emu, r = f.emu, f.emu.mu.reg_read
    actors, looks, bounds = ([emu.alloc(0x200) for _ in range(PARTY)] for _ in range(3))
    table, vtable, nothing = emu.alloc(4 * PARTY), emu.alloc(0x40), emu.alloc(0x20)
    damage, notice = emu.alloc(16), emu.alloc(16)
    s: dict = {}
    met: list[int] = []
    f.put(table, f"<{PARTY}I", *actors)
    f.put(vtable, "<4I", 0, 0, damage, notice)
    f.put(nothing + 4, "<i", -320000)
    for a, look, bound in zip(actors, looks, bounds):
        f.put(a + 4, "<I", look)
        f.put(a + 0x3C, "<I", vtable)
        f.put(look + 0x160, "<I", bound)

    def nearest() -> int:
        """actor_segment_hit, for the actors from the one in EAX on"""
        first = (r(eul.UC_X86_REG_EAX) - table) // 4
        return next((i - first for i in range(first, PARTY) if s["party"][i]["near"]), -1)

    f.stub(0x436754, table, 0)
    f.stub(0x436738, PARTY, 0)
    f.stub(0x477AA0, nearest, 8)
    f.stub(0x455578, lambda: s["network"], 0)
    f.stub(0x4556F8, lambda: s["mode"], 0)
    f.stub(0x438070, nothing, 0)       # no ground
    f.stub(0x4A8C4C, 0, 0)             # and no wall
    f.stub(notice, lambda: met.append(actors.index(r(eul.UC_X86_REG_EAX))), 0)
    f.stub(damage, lambda: met.append(actors.index(r(eul.UC_X86_REG_EAX))), 4)
    f.stub(0x472728, lambda: met.append(r(eul.UC_X86_REG_EAX)), 12)  # a player on the network, by his number
    for _ in range(TOUCHES):
        s = touch_scene(g)
        f.clear()
        if not f.launch(s["weapon"], {**launch_scene(ScenePicks()), "target": False}):
            continue
        for i, (a, p) in enumerate(zip(actors, s["party"])):
            f.put(a, "<I", min(i, 1) if p["player"] else 2)
            f.put(a + 0x0C, "<I", i)
            f.put(a + 0x18, "<I", p["side"])
            f.put(bounds[i] + 2, "<H", p["type"])
        f.put(POOL, "<i", emu.i32(POOL + 0x0C) + 100)
        f.put(POOL + 0x30, "<3h", s["ttl"], s["party"][s["shooter"]]["type"], s["shooter"])
        met.clear()
        off = emu.call(COLLIDE, eax=POOL) & 0xFF
        bounced = s["weapon"] == 10 and f.get(POOL, "<i") == f.get(POOL + 0x0C, "<i")
        out.append([s["weapon"], met[0] if met else -2 if bounced else -1, off])
    return out


# ---- landing ---------------------------------------------------------------

GROUND, WALL, ACTOR = 1, 2, 3


def landing_records(exe: Path) -> list[list[int]]:
    """What the shot met, whether it goes off, and where it is and how it moves then."""
    f, g, out = Shots(exe, collide=True), ScenePicks(), []
    emu = f.emu
    met = {"kind": 0, "z": 0, "under": 0}
    ground, under = emu.alloc(0x20), emu.alloc(0x20)
    actors = [emu.alloc(0x200) for _ in range(2)]
    table, look, bounds = emu.alloc(8), emu.alloc(0x200), emu.alloc(0x40)
    f.put(table, "<2I", *actors)
    for side, a in enumerate(actors):
        f.put(a, "<2I", 0, look)
        f.put(a + 0x18, "<I", side)
    f.put(look + 0x160, "<I", bounds)

    def surface(at: int, z: int) -> int:
        f.put(at + 4, "<i", z)
        return at

    f.stub(0x436754, table, 0)
    f.stub(0x436738, 2, 0)
    f.stub(0x477AA0, lambda: 1 if met["kind"] == ACTOR else -1, 8)
    f.stub(0x438070, lambda: surface(ground, met["z"] if met["kind"] == GROUND else -320000), 0)
    f.stub(0x437F04, lambda: surface(under, met["under"]), 0)

    def ray() -> int:
        f.put(emu.mu.reg_read(eul.UC_X86_REG_EDX), "<i", 2)  # no structure
        return int(met["kind"] == WALL)

    f.stub(0x4A8C4C, ray, 0)
    for i in range(LANDINGS * len(WEAPONS)):
        weapon = WEAPONS[i % len(WEAPONS)]
        s = launch_scene(g)
        s["target"] = False
        speed = [g.span(4000) / 4 for _ in range(3)]
        step = [g.span(200) for _ in range(3)]
        met["kind"] = 1 + g.pick(3 if weapon == 10 else 2)
        deep, met["under"] = g.pick(90), g.span(300)
        f.clear()
        if not f.launch(weapon, s):
            continue
        prev = f.get(POOL, "<3i")
        now = [p + d for p, d in zip(prev, step)]
        met["z"] = now[2] + deep
        met["under"] += now[2]
        f.put(POOL, "<6i", *now, *prev)
        kind, mover = f.get(POOL + 0x43, "<B")[0], emu.r32(POOL + 0x28)
        slides = kind not in (MISSILE, SEEKER)
        if slides:
            f.put(mover + 4, "<3f", *speed)
        f.put(POOL + 0x32, "<2h", 100, 0)  # shot by a human, actor 0
        off = emu.call(COLLIDE, eax=POOL)
        out.append([weapon, met["kind"], off & 0xFF, *f.get(POOL, "<3i"),
                    *(f.get(mover + 4, "<3i") if slides else (0, 0, 0)),
                    f.get(mover + 3, "<B")[0] if kind == MINE else 0])
    return out


# ---- blast -----------------------------------------------------------------

def blast_records(exe: Path, weapon: int) -> list[list[int]]:
    """The generator's state after each blast, its height (a mine's climbs by
    0x20 for everyone near enough), whom it hurt (as bits) with the raw and the
    least damage, and every shot that flies on from it."""
    f, g, out = Shots(exe, collide=True), ScenePicks(), []
    emu = f.emu
    hurt: list[int] = []
    vtable, clear_view = emu.alloc(0x40), emu.alloc(0x40)
    alive, damage = emu.alloc(16), emu.alloc(16)
    f.put(vtable, "<4I", 0, alive, damage, 0)

    def hit() -> int:
        r = emu.mu.reg_read
        hurt[0] |= 1 << actors.index(r(eul.UC_X86_REG_EAX))
        hurt[1:] = [i32(r(eul.UC_X86_REG_EBX)), i32(r(eul.UC_X86_REG_ECX))]
        return 0

    f.stub(alive, 1, 0)
    f.stub(damage, hit, 4)
    actors = [emu.alloc(0x200) for _ in range(BYSTANDERS)]
    table = emu.alloc(4 * BYSTANDERS)
    f.put(table, f"<{BYSTANDERS}I", *actors)
    for a in actors:
        f.put(a + 0x10, "<I", 1)
        f.put(a + 0x3C, "<I", vtable)
    f.stub(0x436754, table, 0)
    f.stub(0x436738, BYSTANDERS, 0)
    f.stub(0x4C8F38, clear_view, 8)    # the ray between them
    for _ in range(BLASTS):
        s = launch_scene(g)
        s["target"] = False
        reach = 200 + 200 * g.pick(10)
        near = [[g.span(reach) for _ in range(3)] for _ in actors]
        f.clear()
        emu.seed = g.pick(0x8000) << 16 | g.pick(0x8000)
        if not f.launch(weapon, s):
            continue
        at = f.get(POOL, "<3i")
        f.put(POOL + 0x0C, "<3i", *at)
        f.dress()
        for a, d in zip(actors, near):
            f.put(a + 0x24, "<3i", *(p + q for p, q in zip(at, d)))
        hurt[:] = [0, 0, 0]
        emu.call(DETONATE, edx=0)
        rec = [i32(emu.seed), emu.i32(POOL + 8), *hurt]
        for p in f.live():
            block = emu.r32(p + 0x1C)
            rec += [emu.i32(p + 0x2C), *f.shot(p), *f.get(p + 0x0C, "<3i"),
                    *f.get(p + 0x38, "<2h"), *f.get(block, "<2h")]
        out.append(rec)
    return out


# ---- camera ----------------------------------------------------------------

CAMERA_INIT, CAMERA_TICK, FRAME_COUNT = 0x4A881C, 0x4A690C, 0xF8FFF0


def camera_records(exe: Path) -> list[list[int]]:
    """After each tick: the camera's angles and position, how fast it follows
    (+0x388, +0x38C) and its height behind the body (+0x314)."""
    f, g, out = Shots(exe), ScenePicks(), []
    emu = f.emu
    for va in (0x4CDC84, 0x4E1B78, 0x4E1BD0):  # the keys, the view
        f.stub(va, 0, 0)
    f.stub(0x4A8458, 0, 0)  # no wall behind the body
    p = emu.alloc(0x400)
    for _ in range(CAMERAS):
        emu.mu.mem_write(p, b"\0" * 0x400)
        emu.call(CAMERA_INIT, eax=p)
        pos = [g.span(20000) for _ in range(3)]
        ang = [g.span(900), 0, g.span(2047)]
        f.put(p + 0x364, "<3i", *pos)
        f.put(p + 0x35C, "<3h", *ang)
        turn, end = [0, 0], 30 + g.pick(60)
        for t in range(CAMERA_TICKS):
            if g.pick(6) == 0:
                turn = [g.span(60), g.span(200)]
            pos = [v + g.span(120) for v in pos]
            ang = [max(-1000, min(1000, ang[0] + turn[0])), g.span(700), (ang[2] + turn[1] + 2047) % 4095 - 2047]
            f.put(p + 0x254, "<3i", *pos)
            f.put(p + 0x260, "<3h", *ang)
            f.put(p + 0x268, "<3h", *ang)            # the aim: nobody looks around
            f.put(p + 0x05, "<B", g.pick(5) == 0)    # on the wings
            f.put(p + 0x2A, "<B", g.pick(9) == 0)    # in a quick turn
            f.put(p + 0x32, "<B", t >= end)          # dead
            f.put(p + 0x19, "<B", g.pick(2))
            f.put(p + 0x21, "<B", g.pick(8) == 0)
            f.put(p + 0x1F, "<B", g.pick(8) == 0)
            f.put(p + 0x4B, "<2B", g.pick(6) == 0, g.pick(6) == 0)  # the keys to roll
            f.put(p + 0x2EC, "<i", g.pick(700))
            if g.pick(12) == 0:
                f.put(p + 0x394, "<i", -0x32)  # a heavy hit (0x471F5E)
            f.put(SCALE, "<i", SCALES[g.pick(len(SCALES))])
            f.put(FRAME_COUNT, "<I", t)
            emu.call(CAMERA_TICK, eax=p)
            out.append([*f.get(p + 0x35C, "<3h"), *f.get(p + 0x364, "<3i"),
                        *f.get(p + 0x388, "<2i"), *f.get(p + 0x314, "<i")])
    return out


# ---- levels ----------------------------------------------------------------

WALK_NAMED, PROBE_INIT, GROUND_BELOW, LEVEL_CONTACT, VIEW = 0x4DFCE4, 0x438244, 0x438070, 0x4A8C4C, 0x4C8F38
SOLID = 1                      # the id of the level's solid part (0x420BE0)
GRID_SET, GRID_SINCE = 0x4DFA10, 0x33847421   # the table of empty cells, and the levels that have one


def level_emu(exe: Path, dpc: bytes) -> eul.Emu:
    """The level, at its own address, as the only part of the world."""
    emu = eul.Emu(exe)
    base, shift, table = struct.unpack_from("<3I", dpc, 12)
    page = base & ~4095
    emu.mu.mem_map(page, (base + len(dpc) - page + 4095) & ~4095)
    emu.mu.mem_write(base, dpc)
    for stack, size in ((0x12D6C74, 0x8000), (0x12D6C7C, 0x8000), (0x135304C, 0x8000)):
        emu.w32(stack, emu.alloc(size))
    emu.w32(0x52D2B8, shift)
    emu.w32(0x52D218, shift)
    solid: list[int] = []
    found, r = emu.alloc(16), emu.mu.reg_read

    def visit() -> int:
        if r(eul.UC_X86_REG_EAX) == SOLID:
            solid.append(r(eul.UC_X86_REG_EDX))
        return 0

    stub(emu, found, visit)
    stub(emu, 0x4E59C8, 0)     # a mesh's pictures
    for i in range(emu.r32(table)):
        emu.call(WALK_NAMED, eax=emu.r32(table + 4 + 4 * i), edx=shift, ebx=found, limit=20_000_000)
    world = emu.alloc(0x200)
    emu.w32(world + 0x160, solid[0])
    emu.mu.mem_write(world + 0xB4, struct.pack("<9i", 4096, 0, 0, 0, 4096, 0, 0, 0, 4096))
    emu.w32(0xF90018, world)
    emu.mu.mem_write(0x1353850, struct.pack("<9i", 4095, 0, 0, 0, 4095, 0, 0, 0, 4095))  # the shot's own part
    emu.call(PROBE_INIT)
    stamp, grid = struct.unpack_from("<i", dpc, 8)[0], struct.unpack_from("<I", dpc, 0x1C)[0]
    emu.call(GRID_SET, eax=grid if stamp > GRID_SINCE else 0)    # as environment_dpc_setup does (0x4209A0)
    stub(emu, 0x4EBFB4, 0)     # the ramps: none
    return emu


def missions(exe: Path) -> list[Path]:
    return sorted((p for d in ("misn", "netmisn") for p in (exe.parent / d).iterdir() if p.suffix.lower() == ".mis"),
                  key=lambda p: p.stem.lower())


def level_records(exe: Path, mission: Path) -> list[list[int]]:
    """For each step: the ground's height below its end, the id of what it
    meets (0: nothing), and whether the blast would be in view."""
    m = mis_tool.parse(mission.read_bytes())
    name = Path(m["environment_file"].lower()).stem + ".dpc"
    dpc = next(p for p in (exe.parent / "structs").iterdir() if p.name.lower() == name)
    squads = [[32 * v for v in u["pos"]] for u in m["body"]["units"]]
    emu, g, out = level_emu(exe, dpc.read_bytes()), ScenePicks(), []
    shot, who, oid, sid = (emu.alloc(32) for _ in range(4))
    for _ in range(LEVEL_STEPS):
        near = squads[g.pick(len(squads))]
        step = 20 + g.pick(280)
        prev = [near[0] + g.span(800), near[1] + g.span(800), near[2] - 96 + g.pick(260)]
        now = [v + g.span(step) for v in prev]
        eye = [now[0] + g.span(400), now[1] + g.span(400), near[2] + g.pick(200)]
        emu.mu.mem_write(shot, struct.pack("<6i", *now, *prev))
        emu.mu.mem_write(who, struct.pack("<3i", *eye))
        ground = emu.i32(emu.call(GROUND_BELOW, eax=shot, limit=5_000_000) + 4)
        hit = emu.call(LEVEL_CONTACT, eax=shot, edx=oid, ebx=sid, limit=5_000_000)
        view = emu.call(VIEW, ebx=who, ecx=shot, stack=(0, 1), limit=5_000_000)
        out.append([ground, emu.i32(oid) if hit else 0, int(emu.r32(view) == 0)])
    return out


# ---- output ----------------------------------------------------------------

def flat(recs: list[list[int]]) -> list[int]:
    return [v for r in recs for v in r]


def flight_row(exe: Path, weapon: int) -> str:
    fly, burst = flight_records(exe, weapon), blast_records(exe, weapon)
    return f"    {{{weapon}, {fly[0][0]}, 0x{fnv(flat(fly)):08X}u, 0x{fnv(flat(burst)):08X}u}},"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("--rows", choices=("slots", "flight", "crowd", "touch", "landing", "blast", "camera", "levels"),
                    metavar="KIND", help="print every record of one kind: %(choices)s")
    ap.add_argument("--weapon", type=int, action="append", help="with --rows: only this weapon (may be repeated)")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_projectiles: needs the unicorn Python package", file=sys.stderr)
        return 2
    if args.rows in ("flight", "blast"):
        run = flight_records if args.rows == "flight" else blast_records
        for w in args.weapon or WEAPONS:
            for i, rec in enumerate(run(args.exe, w)):
                print(args.rows, w, i, *rec)
        return 0
    if args.rows == "levels":
        for m in missions(args.exe):
            for i, rec in enumerate(level_records(args.exe, m)):
                print(args.rows, m.stem, i, *rec)
        return 0
    if args.rows:
        run = {"slots": slot_records, "crowd": crowd_records, "touch": touch_records,
               "landing": landing_records, "camera": camera_records}[args.rows]
        for i, rec in enumerate(run(args.exe)):
            if args.rows not in ("touch", "landing") or not args.weapon or rec[0] in args.weapon:
                print(args.rows, i, *rec)
        return 0
    print("/* Generated by tools/emulate_projectiles.py from GOG 1.00 outwars.exe. By weapon: how")
    print(" * many shots one launch makes and the hashes of its flight and blast records; and the")
    print(" * hashes of the slots, the crowd's records, the touches', the landings', the camera's")
    print(" * and, by mission, the levels'. */")
    print(f"#define SCENE_SEED {ORDER_SEED:#x}u")
    for name, value in (("FLIGHT_SCENES", FLIGHT_SCENES), ("FLIGHT_TICKS", FLIGHT_TICKS), ("FLIGHT_LIVE", LIVE),
                        ("CROWDS", CROWDS), ("CROWD_TICKS", CROWD_TICKS), ("CROWD_LAUNCHES", CROWD_LAUNCHES),
                        ("TOUCHES", TOUCHES), ("PARTY", PARTY), ("LANDINGS", LANDINGS), ("BLASTS", BLASTS), ("BYSTANDERS", BYSTANDERS),
                        ("CAMERAS", CAMERAS), ("CAMERA_TICKS", CAMERA_TICKS), ("LEVEL_STEPS", LEVEL_STEPS)):
        print(f"#define {name} {value}")
    print("static const struct { int32_t weapon, made; uint32_t flight, blast; } shot_golden[] = {")
    for w in WEAPONS:
        print(flight_row(args.exe, w))
    print("};")
    print(f"static const uint32_t slot_golden = 0x{fnv(flat(slot_records(args.exe))):08X}u;")
    print(f"static const uint32_t crowd_golden = 0x{fnv(flat(crowd_records(args.exe))):08X}u;")
    print(f"static const uint32_t touch_golden = 0x{fnv(flat(touch_records(args.exe))):08X}u;")
    print(f"static const uint32_t landing_golden = 0x{fnv(flat(landing_records(args.exe))):08X}u;")
    print(f"static const uint32_t camera_golden = 0x{fnv(flat(camera_records(args.exe))):08X}u;")
    print("static const struct { const char *mission; uint32_t want; } level_golden[] = {")
    for m in missions(args.exe):
        print(f'    {{"{m.stem}", 0x{fnv(flat(level_records(args.exe, m))):08X}u}},')
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
