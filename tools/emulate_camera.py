#!/usr/bin/env python3
"""Run the player's camera in outwars.exe under emulation and print a golden.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe, and the levels and the missions beside it, read-only.

Usage:
    python3 tools/emulate_camera.py EXE > tests/phase4/camera_golden.h
    python3 tools/emulate_camera.py EXE --rows views|levels|keys

camera_tick (0x4A690C) moves the camera after every tick, in one of the five
views of the game's reference card: first person (0x0A), near and far third
person (0x0B, 0x0C), helicopter mode (0x0D) and drop camera (0x0E). In marked
places it is right behind him instead (0x0F). tests/phase4/test_camera.c makes the
same scenes from the same seed.

views    A body that moves and turns at random in the open, on foot and on the
         wings, turns quickly, is hit and turned by somebody else, and dies in the
         end, while the view changes now and then.
levels   Walks near the squads of every mission, through walls and all, in its
         level: the camera comes nearer when something is between it and the
         body (camera_wall_clip, 0x4A8458).
keys     What changes the view: the part of mission_sim_tick that looks at the
         keys for the views and for the wings (0x433FE1 to 0x434722), and the
         part of player_physics_collide that looks at the place the player is in
         (0x42F940 to 0x42FBF9 or 0x430296), turn about, for a player who presses
         keys and goes through places at random, and dies in the end.

A record of the first two kinds has the camera's angles and place, its two rates
(+0x388, +0x38C), its heights above the body (+0x314, +0x320, +0x344), and for how
many ticks something has been in between (+0x390). One of the third has the
view, the view before the close one, whether a key for a view is down, the first
two heights, the first rate, how far fog and picture reach, whether the wings
are out, and what the wings' key does to the body. The header holds the hashes of
the records, for the levels one for each mission. --rows prints them. The keys
that turn the camera about the body (0x50 to 0x55) are never down.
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
from emulate_laborer_rules import ScenePicks, fnv  # noqa: E402
from emulate_projectiles import FRAME_COUNT, SCALE, SCALES, flat, level_emu, missions, stub  # noqa: E402

CAMERA_INIT, CAMERA_TICK, WALL_CLIP = 0x4A881C, 0x4A690C, 0x4A8458
FIRST, NEAR, VIEWS = 0x0A, 0x0B, 6
SCENES, TICKS = 40, 90
WALKS, WALK_TICKS = 12, 50
KEY_SCENES, KEY_TICKS = 60, 100
KEYS_BEGIN, KEYS_END = 0x433FE1, 0x434722       # in mission_sim_tick
PLACE_BEGIN, PLACE_END, NO_PLACE_END = 0x42F940, 0x42FBF9, 0x430296  # in player_physics_collide
VIEW_KEYS, WINGS_KEY = range(0x49, 0x50), 0x30  # by their numbers in the original
VIEW_LATCH, WINGS_LATCH, VIEW_OUTSIDE = 0x527C3C, 0x527C34, 0x6488E8
COMPARE_NAMES = 0x14106D4      # the import lstrcmpA
CLOSE, WATER, ACID, OTHER = 0x1645, 0x1644, 0x1648, 0x1646  # a place's id
HEAVY_HIT = -0x32              # 0x471F5E


class Camera:
    """The body's camera (+0x300 to +0x398), and what it looks at in the body"""

    def __init__(self, emu: eul.Emu) -> None:
        self.emu, self.body = emu, emu.alloc(0x400)
        self.visual = emu.alloc(0x200)
        for va in (0x4CDC84, 0x4E1B78, 0x4E1BD0):  # the keys, the view
            stub(emu, va, 0)

    def put(self, at: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(self.body + at, struct.pack(fmt, *v))

    def get(self, at: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(self.body + at, struct.calcsize(fmt)))

    def begin(self, pos: list[int], ang: list[int]) -> None:
        self.emu.mu.mem_write(self.body, b"\0" * 0x400)
        self.emu.call(CAMERA_INIT, eax=self.body)
        self.put(0xF8, "<I", self.visual)
        self.put(0x364, "<3i", *pos)
        self.put(0x35C, "<3h", *ang)

    def tick(self, t: int, b: dict) -> list[int]:
        self.put(0x03, "<B", b["view"])
        self.put(0x254, "<3i", *b["pos"])
        self.put(0x260, "<3h", *b["ang"])
        self.put(0x268, "<3h", *b["aim"])
        for at, name in ((0x05, "wings"), (0x2A, "quick"), (0x32, "dead"), (0x19, "airborne"), (0x21, "roll_lock"),
                         (0x1F, "flip"), (0x4B, "roll_left"), (0x4C, "roll_right"), (0x0C, "touches")):
            self.put(at, "<B", b[name])
        self.put(0x2EC, "<i", b["clearance"])
        if b["hit"]:
            self.put(0x394, "<i", HEAVY_HIT)
        self.emu.mu.mem_write(SCALE, struct.pack("<i", b["scale"]))
        self.emu.mu.mem_write(FRAME_COUNT, struct.pack("<I", t))
        self.emu.call(CAMERA_TICK, eax=self.body, limit=5_000_000)
        return [*self.get(0x35C, "<3h"), *self.get(0x364, "<3i"), *self.get(0x388, "<2i"), *self.get(0x314, "<i"),
                *self.get(0x320, "<i"), *self.get(0x344, "<i"), *self.get(0x390, "<i")]


class Keys(Camera):
    """The same body, and what the player's keys and his place do to his view"""

    def __init__(self, emu: eul.Emu) -> None:
        super().__init__(emu)
        self.world, self.differs = emu.alloc(0x4000), emu.alloc(4)
        self.down: set[int] = set()
        self.fog = self.reach = 0
        same = emu.alloc(16)                       # mov eax, [differs]; ret 8
        emu.mu.mem_write(same, b"\xA1" + struct.pack("<I", self.differs) + b"\xC2\x08\x00")
        emu.w32(COMPARE_NAMES, same)
        reg = emu.mu.reg_read
        stub(emu, 0x46E4C0, self.body)             # player_body
        stub(emu, 0x4CDC84, lambda: int(reg(eul.UC_X86_REG_EAX) in self.down))
        stub(emu, 0x4843D4, self.world)            # world_get, the mission
        for va in (0x455578, 0x420254, 0x431A60, 0x433E28):  # no network game, no cheat; his six points, a splash
            stub(emu, va, 0)
        stub(emu, eul.RAND, 0x7FFF)                # the acid does not hurt
        stub(emu, 0x4E7EA8, self.set_fog, 4)
        stub(emu, 0x4D4DEC, self.set_reach)

    def set_fog(self) -> int:
        esp = self.emu.mu.reg_read(eul.UC_X86_REG_ESP)
        self.fog = int(struct.unpack("<f", self.emu.mu.mem_read(esp + 4, 4))[0])
        return 0

    def set_reach(self) -> int:
        self.reach = self.emu.mu.reg_read(eul.UC_X86_REG_EAX)
        return 0

    def part(self, begin: int, end: int, stack: dict[int, int]) -> None:
        mu, esp = self.emu.mu, eul.STACK_TOP - 0x2000
        for at, v in stack.items():
            self.emu.w32(esp + at, v)
        for reg, v in ((eul.UC_X86_REG_ESP, esp), (eul.UC_X86_REG_EBP, self.body), (eul.UC_X86_REG_ECX, 0)):
            mu.reg_write(reg, v)
        mu.emu_start(begin, end, count=100_000)
        if mu.reg_read(eul.UC_X86_REG_EIP) != end:
            raise RuntimeError(f"the part from {begin:#x} did not come to {end:#x}")

    def mission(self, wings: int, hazy: int) -> None:
        self.begin([0, 0, 0], [0, 0, 0])
        self.put(0x03, "<B", NEAR)
        self.emu.mu.mem_write(self.world + 0x30B4, bytes([wings]))
        self.emu.w32(self.differs, int(not hazy))
        self.emu.mu.mem_write(VIEW_LATCH, b"\1")
        self.emu.mu.mem_write(WINGS_LATCH, b"\1\0")
        self.emu.mu.mem_write(VIEW_OUTSIDE, b"\0")
        self.fog = self.reach = 0

    def key_tick(self, b: dict) -> list[int]:
        self.down = {k for i, k in enumerate(VIEW_KEYS) if b["keys"] >> i & 1} | ({WINGS_KEY} if b["wings_key"] else set())
        self.put(0x260, "<3h", *b["ang"])
        for at, name in ((0x32, "dead"), (0x1F, "flip"), (0x20, "inverted"), (0x21, "roll_lock"), (0x22, "stalled"),
                         (0x19, "airborne")):
            self.put(at, "<B", b[name])
        self.put(0x5E, "<2h", b["unfolded"], b["air_frames"])
        self.part(KEYS_BEGIN, KEYS_END, {0x1A8: 0})
        tags = [t for t in b["places"] if t]
        first, second = [*tags, 0, 0][:2]
        self.part(PLACE_BEGIN, PLACE_END if tags else NO_PLACE_END,
                  {0x204: len(tags), 0x208: first, 0x210: second, 0x32C: self.visual})
        latch, = self.emu.mu.mem_read(VIEW_LATCH, 1)
        outside, = self.emu.mu.mem_read(VIEW_OUTSIDE, 1)
        return [*self.get(0x03, "<B"), outside, 1 - latch, *self.get(0x314, "<i"), *self.get(0x320, "<i"),
                *self.get(0x388, "<i"), self.fog, self.reach, *self.get(0x05, "<B"), *self.get(0x19, "<B"),
                *self.get(0x22, "<B"), *self.get(0x5E, "<2h"), *self.get(0x270, "<3h")]


# ---- the scenes ------------------------------------------------------------

def moment(g: ScenePicks, dead: bool) -> dict:
    """What else there is to a tick. The order of the draws is test_camera.c's
    (pick_moment)."""
    b = {"wings": int(g.pick(5) == 0), "quick": int(g.pick(9) == 0), "dead": int(dead), "airborne": g.pick(2),
         "roll_lock": int(g.pick(8) == 0), "flip": int(g.pick(8) == 0), "roll_left": int(g.pick(6) == 0),
         "roll_right": int(g.pick(6) == 0), "clearance": g.pick(700), "hit": int(g.pick(12) == 0),
         "touches": int(g.pick(5) == 0)}
    b["scale"] = SCALES[g.pick(len(SCALES))]
    return b


def clamp(v: int, most: int) -> int:
    return max(-most, min(most, v))


def walk(cam: Camera, g: ScenePicks, pos: list[int], tilt: int, far: int, change: int, ticks: int, end: int) -> list[list[int]]:
    """One body and its camera. From tick END on he is dead, which ends the view
    from his eyes (0x434007)."""
    ang = [g.span(tilt), 0, g.span(2047)]
    cam.begin(pos, ang)
    step, turn, view, out = [0, 0, 0], [0, 0], NEAR, []
    for t in range(ticks):
        if g.pick(6) == 0:
            turn = [g.span(60), g.span(200)]
        if g.pick(6) == 0:
            step = [g.span(far), g.span(far), g.span(far // 3)]
        if g.pick(change) == 0:
            view = FIRST + g.pick(VIEWS)
        pos = [p + s for p, s in zip(pos, step)]
        ang = [clamp(ang[0] + turn[0], 1000), g.span(700), (ang[2] + turn[1] + 2047) % 4095 - 2047]
        b = moment(g, t >= end)
        if b["dead"] and view == FIRST:
            view = NEAR
        if t == 0 or g.pick(5) != 0:            # else somebody else has turned him, and he aims as before
            aim = ang
        b.update(pos=pos, ang=ang, aim=aim, view=view)
        out.append(cam.tick(t, b))
    return out


def view_records(exe: Path) -> list[list[int]]:
    g, out, emu = ScenePicks(), [], eul.Emu(exe)
    cam = Camera(emu)
    stub(emu, WALL_CLIP, 0)
    for _ in range(SCENES):
        pos = [g.span(20000) for _ in range(3)]
        out += walk(cam, g, pos, 900, 120, 15, TICKS, 40 + g.pick(80))
    return out


def level_records(exe: Path, mission: Path) -> list[list[int]]:
    m = mis_tool.parse(mission.read_bytes())
    name = Path(m["environment_file"].lower()).stem + ".dpc"
    dpc = next(p for p in (exe.parent / "structs").iterdir() if p.name.lower() == name)
    squads = [[32 * v for v in u["pos"]] for u in m["body"]["units"]]
    g, out, emu = ScenePicks(), [], level_emu(exe, dpc.read_bytes())
    cam = Camera(emu)
    for _ in range(WALKS):
        near = squads[g.pick(len(squads))]
        pos = [near[0] + g.span(800), near[1] + g.span(800), near[2] - 96 + g.pick(260)]
        out += walk(cam, g, pos, 300, 60, 25, WALK_TICKS, 30 + g.pick(60))
    return out


def key_records(exe: Path) -> list[list[int]]:
    """The order of the draws is test_camera.c's (test_what_changes_the_view)."""
    g, out, player = ScenePicks(), [], Keys(eul.Emu(exe))
    marks = (0, 0, CLOSE, CLOSE, WATER, ACID, OTHER)
    for _ in range(KEY_SCENES):
        player.mission(int(g.pick(3) > 0), g.pick(2))
        end, keys, wings_key, places = 60 + g.pick(80), 0, 0, [0, 0]
        for t in range(KEY_TICKS):
            if g.pick(3) == 0:
                keys = 1 << g.pick(7) if g.pick(3) else 0
                if g.pick(5) == 0:
                    keys |= 1 << g.pick(7)
            if g.pick(4) == 0:
                wings_key ^= 1
            if g.pick(6) == 0:
                places = [marks[g.pick(len(marks))] for _ in range(2)]
            b = {name: int(g.pick(8) == 0) for name in ("flip", "inverted", "roll_lock", "stalled")}
            b.update(airborne=g.pick(2), unfolded=g.pick(9), air_frames=g.pick(100),
                     ang=[g.span(1000), g.span(700), g.span(2047)])
            b.update(keys=keys, wings_key=wings_key, places=places, dead=int(t >= end))
            out.append(player.key_tick(b))
    return out


# ---- output ----------------------------------------------------------------

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("exe", type=Path)
    ap.add_argument("--rows", choices=("views", "levels", "keys"))
    ap.add_argument("--mission", help="only this one (with --rows levels)")
    args = ap.parse_args()
    if args.rows == "views":
        for i, r in enumerate(view_records(args.exe)):
            print(f"scene {i // TICKS} {i % TICKS}:", *r)
        return 0
    if args.rows == "keys":
        for i, r in enumerate(key_records(args.exe)):
            print(f"keys {i // KEY_TICKS} {i % KEY_TICKS}:", *r)
        return 0
    if args.rows == "levels":
        for m in missions(args.exe):
            if args.mission and args.mission.lower() != m.stem.lower():
                continue
            for i, r in enumerate(level_records(args.exe, m)):
                print(f"{m.stem.lower()} {i // WALK_TICKS} {i % WALK_TICKS}:", *r)
        return 0
    print("/* Generated by tools/emulate_camera.py from the GOG 1.00 outwars.exe: the player's")
    print(" * camera in its six views in the open, and near the squads of every mission, in")
    print(" * its level; and what changes the view. Do not edit. */")
    print(f"#define CAMERA_SCENES {SCENES}")
    print(f"#define CAMERA_TICKS {TICKS}")
    print(f"#define CAMERA_WALKS {WALKS}")
    print(f"#define CAMERA_WALK_TICKS {WALK_TICKS}")
    print(f"#define CAMERA_KEY_SCENES {KEY_SCENES}")
    print(f"#define CAMERA_KEY_TICKS {KEY_TICKS}")
    print(f"static const uint32_t views_golden = 0x{fnv(flat(view_records(args.exe))):08X}u;")
    print(f"static const uint32_t keys_golden = 0x{fnv(flat(key_records(args.exe))):08X}u;")
    print("static const struct { const char *mission; uint32_t hash; } camera_levels_golden[] = {")
    for m in missions(args.exe):
        print(f'    {{"{m.stem.lower()}", 0x{fnv(flat(level_records(args.exe, m))):08X}u}},')
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
