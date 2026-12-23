#!/usr/bin/env python3
"""Run what stops a player's body in outwars.exe under emulation and print a golden.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/emulate_unit_load.py. Otherwise Python 3 standard
library. Reads the exe, and units.ff, motion.ff, the levels and the missions
beside it, read-only.

Usage:
    python3 tools/emulate_player_body.py EXE > tests/phase4/player_body_golden.h
    python3 tools/emulate_player_body.py EXE --rows others|levels|motions

A player's body has six points that nothing solid may enter. part_collide_world
(0x4EAFF0) looks for them in the level and then in the visuals of all actors,
the one that was made last first. tests/phase4/test_player_body.c makes the same
scenes from the same seed.

others   Up to four of the suits and the units, in the models that the game's
         own loader (0x422170) makes, around a player on foot or in his glider,
         without a level: turned and tilted, a suit bent, a queen shut, open,
         burning or gone, and some hidden.
levels   LEVEL_STEPS places near the squads of every mission, in its level and
         without anybody else.
motions  Joint 1 of a suit, by which it is solid: every motion of the men and
         the women, as the game's own loader (motion_load, 0x414F30) has them,
         at every time and at four rates (motion_advance, 0x41580C).

A record has which of the six points are stopped and, for each of these, the
surface's normal, how deep the point is in it, the special id, the instance and
the material. The levels' have 0 for the instance: the game numbers the parts of
a level when it sets it up, which is left out here. A record of a motion has the
joint's angles and its place, and the time that they are for. Its place on the
way back from the last frame is left out where that way divides evenly: the
original adds two parts of a whole number there, each of them rounded to 64 bits,
and now and then ends just below it. The header holds the hash of the others'
records, one for each mission, and that of the motions. --rows prints them.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import dpc_tool  # noqa: E402
import emulate_unit_load as eul  # noqa: E402
import ff_tool  # noqa: E402
import mis_tool  # noqa: E402
from emulate_laborer_rules import ScenePicks, fnv  # noqa: E402
from emulate_projectiles import flat, level_emu, missions, stub  # noqa: E402

SCENES, OTHERS, POINTS, LEVEL_STEPS = 20000, 4, 6, 600
HIT, INSTANCE = 7, 6             # how many numbers a stopped point has, and the place of its first instance

# Whose model it is. The queens come last: they have the most to show.
MODELS = (
    ("inf_ma", 100), ("inf_fa", 150), ("scout_ma", 100), ("scout_fa", 150), ("scout_mj", 100), ("combat_ma", 200),
    ("combat_fa", 250), ("combat_mj", 200), ("assault_ma", 300), ("assault_fa", 350), ("assault_mj", 300),
    ("dread_ma", 400), ("dread_fa", 450),
    ("master", 1000), ("laborer", 1020), ("defenderwmortar", 1030), ("flyingberzerker", 1040),
    ("flyingassassin", 1060), ("walkingassassin", 1070), ("walkingbabyassassin", 1080), ("defenderwmissile", 1090),
    ("turret1", 1100), ("turret2", 1100), ("defendersmall", 1110), ("rail1", 1140), ("walkberzerker", 1150),
    ("walkingsmallberzerker", 1160), ("spawn", 1190), ("hdrop", 1200), ("walkingmicroassassin", 1210),
    ("hopperfiresupport", 1230), ("hopperinfighting", 1240), ("shredder", 1250), ("royalguard", 1260),
    ("hstrike", 1300), ("dropship", 5012), ("strikecraft", 5028), ("strikedrone", 5028), ("truck01", 5040),
    ("launcher", 5050), ("bigtank", 5060), ("queen", 1170), ("queen_jug", 1270))
QUEENS = {1170: (6, 4), 1270: (0x22, 5)}        # their rows in the selectors, and how many looks they have
SUIT_BOUND = 373                                # of the root of every suit's model, and so of the player's own
RATES = (8, 11, 5, 4)                           # of a motion: as it was recorded, sideways, and these two in water

MODEL_SETUP, SELECTORS_RESET, SELECTOR_SET, PARTS_RESET = 0x422170, 0x4CCB20, 0x4CCBC4, 0x4CC9E0
PLAYER_POINTS, COLLIDE, TO_MATRIX = 0x431A60, 0x4EAFF0, 0x4C5DB0
LOADED_AT, SELECTORS = 0x12B3970, 0xFA1CFC
STACKS = ((0x12D6C74, 0x18 * 4000), (0x12D6C7C, 0x30 * 4000), (0x135304C, 0x8000))
FIRST_VISUAL, WORLD, MATRIX, PLACE, NEXT = 0xF90014, 0xF90018, 0xB4, 0xEC, 0x164
MOTION_LOAD, MOTIONS, MOTION_ADVANCE = 0x414F30, 0x533B0C, 0x41580C
FF_INIT, FF_OPEN, FF_OPEN_ENTRY, FF_READ = 0x4CD2DC, 0x4CD344, 0x4CD5E8, 0x4CD760
FF_CLOSE_ENTRY, FF_CLOSE, FF_CLOSE_WRAP = 0x4CD6CC, 0x4CD534, 0x4CD338


# ---- the scenes ------------------------------------------------------------

def someone(g: ScenePicks, bounds: list[int]) -> dict:
    """The order of the draws is test_player_body.c's (pick_someone)."""
    m = g.pick(len(MODELS) + 8)
    if m >= len(MODELS):
        m = len(MODELS) - 1 - m % 2
    typ = MODELS[m][1]
    reach = g.of(60, 120, 240) if typ < 1000 else bounds[m] * g.of(1, 2, 3, 4) // 4 + 60
    lean, bend = g.of(0, 0, 200, 2047), g.of(60, 400, 2047)
    w = {"model": m, "shown": int(g.pick(12) != 0), "solid": int(g.pick(12) != 0),
         "at": [g.span(reach) for _ in range(3)], "ang": [g.span(lean), g.span(lean), g.span(2047)],
         "joint": [g.span(800) for _ in range(3)], "bent": [g.span(bend) for _ in range(3)],
         "look": g.pick(QUEENS.get(typ, (0, 4))[1]), "frame": g.pick(10),
         "gun": [0x400 + g.span(300), g.span(100), g.span(2047)]}
    if g.pick(2):               # her shell is all open
        w["frame"] = 9
    return w


def body(g: ScenePicks, pos: list[int]) -> dict:
    """How he stands there, and how and where he stood before (pick_body)"""
    s = {"glide": int(g.pick(3) == 0), "pos": pos}
    tip, far = 600 if s["glide"] else 150, g.of(20, 100, 400)
    s["ang"] = [g.span(tip), g.span(tip), g.span(2047)]
    s["old_ang"] = [a + g.span(40) for a in s["ang"]]
    s["old_pos"] = [p + g.span(far) for p in pos]
    return s


def scene(g: ScenePicks, bounds: list[int]) -> dict:
    s = body(g, [g.span(16000), g.span(16000), g.span(4000)])
    s["others"] = [someone(g, bounds) for _ in range(1 + g.pick(OTHERS))]
    return s


# ---- the original ----------------------------------------------------------

class Player:
    """His part, which is all that part_collide_world needs of him"""

    def __init__(self, emu: eul.Emu) -> None:
        self.emu = emu
        self.part, self.body, self.root = emu.alloc(0x200), emu.alloc(0x400), emu.alloc(0x40)
        self.hits, self.old, self.old_mat, self.angles = (emu.alloc(0x200) for _ in range(4))
        emu.w32(self.body + 0xF8, self.part)
        self.put(self.root, "<B15xi", 1, SUIT_BOUND)
        emu.w32(self.part + 0x160, self.root)

    def put(self, va: int, fmt: str, *v) -> None:
        self.emu.mu.mem_write(va, struct.pack(fmt, *v))

    def get(self, va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.emu.mu.mem_read(va, struct.calcsize(fmt)))

    def turn(self, ang: list[int], mat: int) -> None:
        self.put(self.angles, "<3h", *ang)
        self.emu.call(TO_MATRIX, eax=self.angles, edx=mat)

    def meet(self, s: dict) -> list[int]:
        emu = self.emu
        self.put(self.part + 0xC, "<2I", 1, 1)
        self.put(self.part + PLACE, "<3i", *s["pos"])
        self.turn(s["ang"], self.part + MATRIX)
        self.turn(s["old_ang"], self.old_mat)
        self.put(self.old, "<3i", *s["old_pos"])
        self.put(self.body + 5, "<B", s["glide"])
        emu.call(PLAYER_POINTS, eax=self.body)
        emu.mu.mem_write(self.hits, b"\0" * (32 * POINTS))
        emu.call(COLLIDE, eax=self.part, edx=self.hits, ebx=1, ecx=self.old_mat, stack=(self.old,), limit=5_000_000)
        stopped, out = 0, []
        for i in range(POINTS):
            at = self.hits + 32 * i
            if emu.r32(at + 4):
                stopped |= 1 << i
                out += [*self.get(at + 8, "<4i"), *self.get(at + 0x22, "<h"), *self.get(at + 0x20, "<H"),
                        *self.get(at + 0x1C, "<H")]
        return [stopped] + out


class Crowd(Player):
    """The models, and the visuals that show them"""

    def __init__(self, exe: Path) -> None:
        super().__init__(eul.Emu(exe))
        emu = self.emu
        for at, size in STACKS:
            emu.w32(at, emu.alloc(size))
        emu.call(SELECTORS_RESET)
        emu.call(PARTS_RESET)
        data = (exe.parent / "units.ff").read_bytes()
        files = {name.lower(): data[at:at + size] for name, at, size in ff_tool.read_table(data)}
        self.roots, self.joints = [], []
        for name, typ in MODELS:
            self.load(files[name + ".dpc"], typ)
        self.bounds = [emu.i32(root + 0x10) for root in self.roots]
        self.visuals = [emu.alloc(0x200) for _ in range(OTHERS)]
        emu.w32(WORLD, emu.alloc(0x200))                # no level

    def load(self, raw: bytes, typ: int) -> None:
        emu, model = self.emu, dpc_tool.Dpc(raw)
        at = emu.alloc(len(raw))
        emu.mu.mem_write(at, raw)
        emu.w32(LOADED_AT, at)
        emu.call(MODEL_SETUP, eax=at, edx=0)
        parents = [emu.r32(SELECTORS + 60 * row + 4) for row in range(40)]
        self.roots.append(next(p for p in parents if at <= p < at + len(raw)))
        turning = [o for o, op in model.nodes.items() if op == 5]
        if typ < 1000:      # joint 1 of a suit, and what a queen's gun turns in
            turning = [o for o in turning if struct.unpack_from("<H", raw, o + 0x34)[0] == 1]
        else:
            turning = [o for o in turning if typ in QUEENS and model.special_id(o) in (typ + 3, typ + 8)]
        self.joints.append([at + o for o in turning])

    def dress(self, visual: int, w: dict, near: list[int]) -> None:
        typ = MODELS[w["model"]][1]
        self.emu.w32(visual + 0x160, self.roots[w["model"]])
        self.put(visual + 0xC, "<2I", w["shown"], w["solid"])
        self.put(visual + PLACE, "<3i", *(p + v for p, v in zip(near, w["at"])))
        self.turn(w["ang"], visual + MATRIX)
        for joint in self.joints[w["model"]]:
            if typ < 1000:
                self.turn(w["bent"], joint + 4)
                self.put(joint + 0x28, "<3i", *w["joint"])
            else:
                self.turn(w["gun"], joint + 4)
        if typ in QUEENS:
            for slot, child in ((1, w["look"]), (3, w["frame"]), (4, w["frame"])):
                self.emu.call(SELECTOR_SET, eax=QUEENS[typ][0], edx=slot, ebx=child)

    def among(self, s: dict) -> list[int]:
        # A model is the same for all who have it, so the last one to be drawn
        # decides how they all stand. Here everybody has his own.
        others = [w for i, w in enumerate(s["others"]) if w["model"] not in [v["model"] for v in s["others"][:i]]]
        visuals = self.visuals[:len(others)]
        for visual, w in zip(visuals, others):
            self.dress(visual, w, s["pos"])
        order = visuals[:1] + [self.part] + visuals[1:]         # he is in the list himself
        self.emu.w32(FIRST_VISUAL, order[0])
        for a, b in zip(order, order[1:] + [0]):
            self.emu.w32(a + NEXT, b)
        return self.meet(s)


def other_records(m: Crowd) -> list[list[int]]:
    g = ScenePicks()
    return [m.among(scene(g, m.bounds)) for _ in range(SCENES)]


def level_records(exe: Path, mission: Path) -> list[list[int]]:
    m = mis_tool.parse(mission.read_bytes())
    name = Path(m["environment_file"].lower()).stem + ".dpc"
    dpc = next(p for p in (exe.parent / "structs").iterdir() if p.name.lower() == name)
    squads = [[32 * v for v in u["pos"]] for u in m["body"]["units"]]
    player, g, out = Player(level_emu(exe, dpc.read_bytes())), ScenePicks(), []
    for _ in range(LEVEL_STEPS):
        near = squads[g.pick(len(squads))]
        wide = g.of(200, 1000, 3000)
        rec = player.meet(body(g, [near[0] + g.span(wide), near[1] + g.span(wide), near[2] - 100 + g.pick(400)]))
        rec[INSTANCE::HIT] = [0] * (len(rec) // HIT)
        out.append(rec)
    return out


def load_motions(exe: Path) -> eul.Emu:
    """The motions of the men and the women, by the game's own loader, which only
    gets the files' bytes from here"""
    emu, reg = eul.Emu(exe), {r: getattr(eul, f"UC_X86_REG_{r}") for r in ("EDX", "EBX", "ECX")}
    data = (exe.parent / "motion.ff").read_bytes()
    files = {name.lower(): data[at:at + size] for name, at, size in ff_tool.read_table(data)}
    left = [b""]

    def opens() -> int:
        name = bytes(emu.mu.mem_read(emu.mu.reg_read(reg["EDX"]), 16)).split(b"\0")[0]
        left[0] = files[name.decode("ascii").lower()]
        return 1

    def reads() -> int:
        size = emu.mu.reg_read(reg["ECX"])
        emu.mu.mem_write(emu.mu.reg_read(reg["EBX"]), left[0][:size])
        left[0] = left[0][size:]
        return size

    for va, ret in ((FF_INIT, 1), (FF_OPEN, 1), (FF_OPEN_ENTRY, opens), (FF_READ, reads), (FF_CLOSE_ENTRY, 1),
                    (FF_CLOSE, 1), (FF_CLOSE_WRAP, 1)):
        stub(emu, va, ret)
    emu.call(MOTION_LOAD)
    return emu


def motion_records(exe: Path) -> list[list[int]]:
    emu, g, records = load_motions(exe), ScenePicks(), []
    his = emu.alloc(0x200)

    def get(va: int, fmt: str) -> tuple:
        return struct.unpack(fmt, emu.mu.mem_read(va, struct.calcsize(fmt)))

    for motion in [MOTIONS + sex * 0x184 + i * 0x308 for sex in range(2) for i in range(30)]:
        frames, vectors = get(motion, "<I")[0], get(motion + 0x174, "<I")[0]
        ways = [a - b for a, b in zip(get(vectors, "<3h"), get(vectors + (frames - 1) * 19 * 8, "<3h"))]
        for rate in RATES:
            period = (frames * 2 - 1) * 8 // rate
            for time in range(-9, period + 4):
                before = [g.span(700) for _ in range(6)]
                emu.mu.mem_write(his + 4, struct.pack("<3h", *before[:3]))
                emu.mu.mem_write(his + 0x120, struct.pack("<3h", *before[3:]))
                emu.mu.mem_write(his + 0x134, struct.pack("<Iii", motion, time, rate))
                emu.call(MOTION_ADVANCE, eax=his, edx=0)
                angles, place, now = get(his + 4, "<3h"), get(his + 0x120, "<3h"), get(his + 0x138, "<i")[0]
                if now > 0 and now % 2 and now // (16 // rate) >= frames - 1 and period > 4:
                    place = tuple(0 if way % (period - 2) == 0 else at for way, at in zip(ways, place))
                records.append([*angles, *place, now])
    return records


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only), with the game's files beside it")
    ap.add_argument("--rows", choices=("others", "levels", "motions"), metavar="KIND",
                    help="print every record of one kind: %(choices)s")
    args = ap.parse_args(argv)
    if eul.Uc is None:
        print("emulate_player_body: needs the unicorn Python package", file=sys.stderr)
        return 2
    if args.rows == "others":
        for i, rec in enumerate(other_records(Crowd(args.exe))):
            print("others", i, *rec)
        return 0
    if args.rows == "motions":
        for i, rec in enumerate(motion_records(args.exe)):
            print("motions", i, *rec)
        return 0
    if args.rows:
        for m in missions(args.exe):
            for i, rec in enumerate(level_records(args.exe, m)):
                print("levels", m.stem, i, *rec)
        return 0
    print("/* Generated by tools/emulate_player_body.py from GOG 1.00 outwars.exe and its files: the")
    print(" * hashes of the records of what stops a player's body, among the others and, by mission,")
    print(" * in the levels, and of where the suits' motions put their joint 1. */")
    for name in ("SCENES", "OTHERS", "POINTS", "LEVEL_STEPS"):
        print(f"#define {name} {globals()[name]}")
    print(f"static const uint32_t others_golden = 0x{fnv(flat(other_records(Crowd(args.exe)))):08X}u;")
    print("static const struct { const char *mission; uint32_t want; } level_golden[] = {")
    for m in missions(args.exe):
        print(f'    {{"{m.stem}", 0x{fnv(flat(level_records(args.exe, m))):08X}u}},')
    print("};")
    print(f"static const uint32_t motions_golden = 0x{fnv(flat(motion_records(args.exe))):08X}u;")
    return 0


if __name__ == "__main__":
    sys.exit(main())
