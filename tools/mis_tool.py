#!/usr/bin/env python3
"""Decode and rebuild Outwars .mis mission files.

    python tools/mis_tool.py path/to/Rag01.MIS [more.mis ...]   summary per file
    python tools/mis_tool.py --script path/to/Rag01.MIS        triggers, actions, units
    python tools/mis_tool.py --json path/to/Rag01.MIS          everything, as JSON
    python tools/mis_tool.py --roundtrip path/to/*.mis         decode, rebuild, compare bytes
    python tools/mis_tool.py --build mission.json out.mis      write a mission from JSON

The layout follows two loaders in the GOG exe that walk the file with a byte
pointer:

  * mission_load (0x482C30) reads the header and the environment block, then
    stops;
  * mission_load_entities (0x483258) reads the same header and environment,
    then the body: five text lines, mission flags and counters, triggers,
    actions, nav points, objects, units with their orders, and pickups.

The files were written by SingleTrac's Mission Builder (Builder.exe), which
was later released to players (its zip is dated 1999). The field names come
from the Builder, read statically: its serializer, its dialogs and the
labels of its text export (docs/data-files.md cites the addresses, marked
"builder:"). Where the Builder's name for a table differs from ours, ours
stays: counters are its "accumulators", actions its "events", objects its
"models".

Strings are Pascal-style (a length byte, then that many bytes). Most numbers
are 32-bit little-endian, even where the game keeps only the low byte. Where
it does, the decoded field holds that byte and a "<field>_hi" field keeps the
rest, so nothing is lost. Positions are in file units; the game multiplies
them by 32 (shl 5). Angles are heading, pitch and roll in degrees; the game
keeps the low 16 bits and converts them to 4096 steps per turn.

A file decodes fully when nothing is left over ("trailing bytes: 0"), and the
decoder is lossless when --roundtrip rebuilds every byte. Fields that are
derived for reading ("does", "route", "type_name" of objects, "flag_names",
"item_name") are ignored by --build. Standard library only; --build is the
only command that writes, and only to the path it is given.
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

VERSIONS = ("Mission Builder v1.8", "Mission Builder v1.9")

# Value names from the Builder's dialogs and the tables behind its combo boxes.
GAME_TYPES = ("Free For All", "Assassin", "Smear The Cyborg", "Team War",
              "Capture The Flag", "Battlesuit Rugby")
GAME_OPTIONS = {0x01: "open game", 0x02: "player regeneration", 0x04: "pickup regeneration",
                0x08: "allow radar", 0x10: "allow target IDs"}
# Assigned Marines: the file holds the list index minus 1, so -1 is "<none>".
SQUADMATES = ("Wallace J., GSGT", "Wendigo M.", "Williams N.", "Elkington H.", "Ramirez A.",
              "Kalinsky R.", "Deiter H.", "Menunzo J.", "Miller T.")
SUITS = ("IA-4 Infantry", "PA-9 Scout", "PA-11 Combat", "PAX-15 Assault", "PAX-21 Dreadnaut")
HEAVY_WEAPONS = ("Rocket Pod", "Frag Grenade", "Guided Missile", "Napalm Grenade",
                 "ECM Grenade", "Swarm Missile", "Anti-Jump Missile")
MINES = ("Timed", "Proximity", "Remote")
RIFLE_ATTACHMENTS = ("AutoRifle", "Flame Thrower", "Flechette Cannon", "Plasma Cannon")
CLIMATES = ("jungle", "desert", "arctic")
MISSION_STARTS = ("on surface", "mid-drop", "glider wing")
BOUND_TYPES = ("soft", "hard", "death")       # bounds: north, south, east, west, top, bottom
SIDES = ("friend", "enemy", "neutral")        # the Builder's "Team"
FORMATIONS = ("line abreast left", "line abreast right", "line astern", "wedge left",
              "wedge right", "vee", "star", "cross")
COMMANDS = ("Patrol & Evade", "Patrol & Defend", "Search & Destroy", "Attack", "Defend",
            "Hold", "Freeze", "Exit Db", "Hide Behind", "Escort", "Fire On", "Hunt", "Flee")
TARGETS = ("unit", "model", "point", "point list", "area", "current location")


def name(table, i: int, what: str = "") -> str:
    return table[i] if 0 <= i < len(table) else f"{what}{i}"


# Object type ids that mission_load_entities treats specially (0x483CBD onward).
# Objects only occur in the network missions; the shipped ones use 2802, 2810, 2811.
OBJECT_TYPES = {
    0xAF1: "player_start",   # position copied to 0xA03808, flag 0xA03875 = 1 (unused in shipped files)
    0xAF2: "cyball",         # cyball1.dpc; created by cyball_create (0x422CFC)
    0xAFA: "flag_blue",      # flag_blu.dpc; created by ctf_flag_create (0x422754) with index 0
    0xAFB: "flag_red",       # flag_red.dpc; created by ctf_flag_create with index 1
}

# Unit flags: the Builder's six check boxes, with what mission_load_entities
# does with each (0x48418A onward). Flag actions number them 0 to 5 by bit.
# The Builder keeps them in a bit field and writes the whole byte, so bits
# 0x40 and 0x80 hold leftover memory; the game stores the byte at unit +0x3A.
UNIT_FLAGS = {
    0x01: "active",          # when clear, unit byte +0x40 is zeroed
    0x02: "invulnerable",    # unit_set_invulnerable (0x414620)
    0x04: "unarmed",         # unit_set_unarmed (0x4146F4)
    0x08: "wounded",         # calls 0x414774
    0x10: "striker",         # index stored in 0xA03804; no shipped unit sets it
    0x20: "player",          # the player in a campaign mission; a spawn point (up to 30, by side) in a network one
}

# Item ids, used by pickups and by the "issue supplies" action. The Builder
# asks for the number; the names come from the community's notes on the
# Mission Builder (the RushWorx wiki, 2021). The shipped network missions
# also place 2640, which those notes do not name.
ITEMS = {
    2500: "grenade",
    2510: "mines",
    2520: "rifle",
    2530: "missile",
    2600: "health",
    2610: "armor",
    2630: "cloak",
}

# Trigger kinds and the event codes they share, from the Builder's trigger
# dialog and text export; the game's matcher is trigger_match (0x485B98).
TRIGGER_KINDS = ("model", "unit", "destructible", "flag", "counter", "time", "random")
TRIGGER_EVENTS = ("becomes active", "is attacked", "receives damage", "is destroyed",
                  "reaches nav point", "touches volume", "is set", "is cleared",
                  "==", "<", ">")


def describe_trigger(t: dict) -> str:
    k, (p0, p1, p2, p3) = t["kind"], t["params"]

    def event(e: int, unit: bool = False) -> str:
        if unit and e == 1:
            return "is threatened"             # the unit dialog's label for event 1
        return name(TRIGGER_EVENTS, e, "event ")

    if k == 0:
        return f"model {p0} {event(p1)}"
    if k == 1:
        if p1 == 4:
            return f"unit {p0} reaches nav point {p2}"
        if p1 == 5:
            return f"unit {p0} touches volume {p2} instance {p3}"
        return f"unit {p0} {event(p1, unit=True)}"
    if k == 2:
        return f"destructible {p0} {event(p2)}"
    if k == 3:
        return f"flag {p0} {event(p1)}"
    if k == 4:
        test = {8: "==", 9: "<", 10: ">"}.get(p1, f"test {p1}")
        return f"counter {p0} {test} {p2}"
    if k == 5:
        return ("countdown" if p2 == 1 else "mission time") + f" {p0}:{p1:02d}"
    if k == 6:
        return f"{p0}% chance"
    return f"kind {k} {t['params']}"


# Action kinds (the Builder's event types), from action_run (0x484F30, jump
# table 0x484F10) and the Builder's text export.
ACTION_KINDS = ("multi-media", "model", "unit", "flag", "counter", "switch",
                "end mission", "start countdown")

# Multi-media effect ids (p1 == 2), from the jump table at 0x484EA8 in action_run;
# sound_event is 0x4AEC04 (mode in EDX), sound_play is 0x4AE6B4 (id at 0xFA265C).
EFFECTS = {0: "set nuke flag", 1: "destroy all structures", 2: "sound event 4",
           3: "sound event 6", 4: "sound event 1", 5: "blow tower",
           6: "set bombs flag", 7: "lightning on", 8: "force fields on",
           9: "sound event 2", 10: "take mines", 11: "comets on",
           12: "turn off jets", 13: "sound event 7",
           14: "positional sound 0x9E", 15: "sound event 3",
           16: "sound event 5", 17: "IDU pickup sounds",
           18: "positional sound 0x8C"}


def describe_action(a: dict) -> str:
    k, (p0, p1, p2, p3) = a["kind"], a["params"]
    if k == 0:
        text = f"text line {p0}" if p0 < 10 else f"text string {29990 + p0}"
        if p1 == 1:
            return f"audio clip {p0}"
        if p1 == 2:
            return f"effect {p0}" + (f" ({EFFECTS[p0]})" if p0 in EFFECTS else "") \
                # the Builder's "play animation"; table in docs/data-files.md
        if p1 == 0:
            return f"movie {p0}, which the game shows as {text}"
        return text
    if k == 1:
        what = {0: "initialize", 1: "eliminate"}.get(p1, f"command {p1} for")
        return f"{what} model {p0} (the game ignores model actions)"
    if k == 2:
        if p1 == 0:
            return f"initialize unit {p0}"
        if p1 == 1 or (p1 == 2 and p2 == 0):
            return f"eliminate unit {p0}"      # clearing flag 0 (active) also kills it
        if p1 in (2, 3):
            on = "on" if p1 == 3 else "off"
            flag = {1: "invulnerable", 2: "unarmed"}.get(p2)
            return f"unit {p0} {flag} {on}" if flag else f"unit {p0} flag {p2} {on} (no effect)"
        if p1 == 5:
            item = f" ({ITEMS[p2]})" if p2 in ITEMS else ""
            return f"issue item {p2}{item} to unit {p0}"
        if p1 == 6:
            return f"unit {p0} joins the player"
        return f"unit {p0} command {p1} ({p2})"
    if k == 3:
        return f"flag {p0} " + {3: "set", 2: "clear"}.get(p1, f"op {p1}")
    if k == 4:
        if p1 == 3:
            return f"counter {p0} = {p2}"
        if p1 == 4:
            return f"counter {p0} += {p2}"
        return f"counter {p0} op {p1} ({p2})"
    if k == 5:
        return f"set switch {p0} instance {p1} to {p2}"
    if k == 6:
        return {0: "mission completed", 1: "mission failed",
                2: "bonus reached"}.get(p0, f"end mission {p0}")
    if k == 7:
        return f"start countdown {p0}:{p1:02d}"
    return f"kind {k} {a['params']}"


def describe_order(o: dict) -> str:
    when = "now" if o["trigger"] < 0 else f"on trigger {o['trigger']}"
    what = name(COMMANDS, o["command"], "command ")
    t, p = o["target"], o["params"]
    target = {0: f"unit {p[0]}", 1: f"model {p[0]}", 2: f"nav point {p[1]}",
              3: f"nav points {o.get('route')}", 4: "area",
              5: "current location"}.get(t, "" if t == 255 else f"target {t}")
    return f"{when}: {what}" + (f" {target}" if target else "")


# --- reading ---------------------------------------------------------------

class Reader:
    def __init__(self, data: bytes):
        self.data, self.pos = data, 0

    def take(self, n: int) -> bytes:
        if self.pos + n > len(self.data):
            raise ValueError(f"read past end at {self.pos:#x} (wanted {n} bytes)")
        b = self.data[self.pos:self.pos + n]
        self.pos += n
        return b

    def u8(self) -> int:
        return self.take(1)[0]

    def u16(self) -> int:
        return struct.unpack("<H", self.take(2))[0]

    def i16(self) -> int:
        return struct.unpack("<h", self.take(2))[0]

    def i32(self) -> int:
        return struct.unpack("<i", self.take(4))[0]

    def ints(self, n: int) -> list[int]:
        return [self.i32() for _ in range(n)]

    def pstr(self) -> str:
        return self.take(self.u8()).decode("latin-1")

    def count(self, what: str, limit: int = 10000) -> int:
        n = self.i32()
        if not 0 <= n <= limit:
            raise ValueError(f"implausible {what} count {n} at {self.pos - 4:#x}")
        return n


def put_low(d: dict, key: str, raw: int, bits: int = 8) -> None:
    """Store the bits the game uses under key, and any other bits under key_hi."""
    mask = (1 << bits) - 1
    d[key] = raw & mask
    if raw & ~mask:
        d[key + "_hi"] = raw & ~mask


def get_low(d: dict, key: str) -> int:
    return d.get(key + "_hi", 0) | d[key]


def parse_header(r: Reader, m: dict) -> None:
    """Header: mission_load 0x482C30 and mission_load_entities 0x483258."""
    m["version"] = r.pstr()
    if m["version"] not in VERSIONS:
        raise ValueError(f"unknown header {m['version']!r}")
    m["title"] = r.pstr()                         # "Mission Description" -> 0xA01988
    # The Builder's Multi-Player page.
    m["multiplayer"] = r.i32()                    # 0 or 1 -> 0xA01904
    m["default_codename"] = r.pstr()              # -> 0xA01908
    m["max_players"] = r.i32()                    # -> 0xA01A08
    m["game_type"] = r.i32()                      # GAME_TYPES -> 0xA01A0C
    m["game_options"] = r.u8()                    # GAME_OPTIONS bits -> 0xA01A10
    m["tech_level"] = r.i32()                     # -> 0xA01A14
    # The player's Unit Stats page; mission_load fills arrays its caller passes.
    m["squadmates"] = r.ints(3)                   # SQUADMATES index, -1 for none
    m["suit"] = r.i32()                           # SUITS ("Armor")
    m["weapons"] = r.ints(5)                      # heavy left, heavy right, mines left, mines right, rifle attachment
    # The General page.
    m["environment_file"] = r.pstr()              # "Environment Database", e.g. "rag01.dpc"; extension stripped -> 0x9FF620
    m["environment_id"] = r.u16()                 # special id read from that file (1); skipped by the loader
    m["climate"] = r.i32()                        # CLIMATES ("for assigning camo types"); to the caller
    m["reserved_12"] = r.take(12).hex()           # three ints the Builder sets to zero; skipped by the loader
    # Include files: (file, special id) pairs.
    n = r.count("model file")                     # -> 0x9FF75C; the body's object table reuses it
    m["model_files"] = [[r.pstr(), r.u16()] for _ in range(n)]   # names -> 0x9FF764 + i*0x12C
    n = r.count("unit file")                      # -> 0x9FF760
    m["unit_files"] = [[r.pstr(), r.u16()] for _ in range(n)]    # names -> 0xA000C4 + i*0x12C
    m["time_limit"] = r.i32()                     # "Time Allotted" -> 0xA03904; see docs/data-files.md


def parse_environment(r: Reader, m: dict) -> None:
    """Environment block: the rest of mission_load, after the time limit."""
    env: dict = {}
    env["map_size"] = r.ints(2)                   # "Map Size (+/-)" X, Y; skipped by the loader
    env["mission_start"] = r.i32()                # MISSION_STARTS; byte 0xA026D4 = (low byte == 2)
    # Boundaries north, south, east, west, top, bottom: values -> 0xA031AC + 4*i,
    # type low bytes -> 0xA031C4 + i. The Builder's defaults are +/-32000.
    env["bounds"] = []
    for _ in range(6):
        e = {"value": r.i32()}
        put_low(e, "type", r.i32())               # BOUND_TYPES
        env["bounds"].append(e)
    # The Atmosphere page: a packed 0x30-byte record, copied field by field.
    rec = r.take(0x30)
    atm = {
        "fog_on": struct.unpack_from("<H", rec, 0x00)[0],   # low byte -> 0xA031CA
        "fog_range": struct.unpack_from("<I", rec, 0x02)[0],                 # -> 0xA031D0
        "fog_rgb": list(rec[0x06:0x09]),                                     # -> 0xA031CB
        "fog_power": list(struct.unpack_from("<3f", rec, 0x09)),             # -> 0xA031D4
        "background_rgb": list(rec[0x15:0x18]),                              # -> 0xA031E0
        "clip_range": struct.unpack_from("<I", rec, 0x18)[0],                # -> 0xA031E4
        "sensor_degradation": struct.unpack_from("<I", rec, 0x1C)[0],        # -> 0xA031E8
        "lantern_range": struct.unpack_from("<I", rec, 0x20)[0],             # -> 0xA031EC
        "lantern_intensity": struct.unpack_from("<I", rec, 0x24)[0],         # -> 0xA031F0
    }
    put_low(atm, "sound_use_special_id", struct.unpack_from("<i", rec, 0x28)[0], 16)  # -> 0xA031F4
    put_low(atm, "cd_track", struct.unpack_from("<i", rec, 0x2C)[0], 16)              # -> 0xA031F6
    env["atmosphere"] = atm
    # The Map page.
    env["map_files"] = [r.pstr()]                 # -> 0xA031F8, e.g. "rag01m1.pcx"
    if m["version"].endswith("v1.9"):
        env["map_files"] += [r.pstr() for _ in range(3)]    # -> 0xA03324, 0xA03450, 0xA0357C
        z = r.ints(8)                                       # -> 0xA036A8 .. 0xA036C4
        env["map_z"] = [z[i:i + 2] for i in range(0, 8, 2)]  # minZ, maxZ per map file
    env["map_dimensions"] = r.ints(2)             # -> 0xA036C8, 0xA036CC
    env["map_offset"] = r.ints(2)                 # -> 0xA036D0, 0xA036D4
    env["panorama_file"] = r.pstr()               # -> 0xA036D8; mission_load returns after this
    m["environment"] = env


def parse_orders(r: Reader) -> list[dict]:
    """A unit's orders: unit_orders_parse (0x4829C8), which returns the bytes it used.

    Each order is twelve ints: the trigger that starts it (-1 from the start),
    a command (COMMANDS), a target type (TARGETS) and nine params. The game
    switches on the target (jump table 0x4829B0): units and models copy the
    low byte of params[0], a point copies params[1] (a nav point), a point
    list is a route (params[0] = count, then that many nav point indices),
    an area and the current location copy nothing. The Builder's default
    order is Hold at the current location, and a unit without orders gets
    the same. A target of 255 (-1) means none was chosen.
    """
    n = r.count("order", 64)                      # low byte -> unit byte +0xA6
    orders = []
    for _ in range(n):
        o = {"trigger": r.i32()}                  # -> order +0
        put_low(o, "command", r.i32())            # -> order +4
        put_low(o, "target", r.i32())             # -> order +5
        o["params"] = r.ints(9)
        if o["target"] == 3:
            o["route"] = o["params"][1:1 + min(max(o["params"][0], 0), 8)]
        orders.append(o)
    return orders


def parse_body(r: Reader, m: dict) -> None:
    """Body: mission_load_entities from 0x48383B to its end at 0x4843A6."""
    body: dict = {}
    body["reserved_12"] = r.take(12).hex()        # the Builder writes three zero ints
    body["text_lines"] = [r.pstr() for _ in range(5)]      # "Text Messages" -> 0xA015DC + 0x81*i

    # Mission variables: flags (initial value 0 or 1) are bytes, counters (the
    # Builder's accumulators) ints. The labels are read and dropped.
    n = r.count("flag", 32)                       # count -> 0xA01A38
    body["flags"] = []
    for _ in range(n):
        f = {"label": r.pstr()}
        put_low(f, "value", r.i32())
        body["flags"].append(f)
    n = r.count("counter", 32)                    # count -> 0xA01ABC
    body["counters"] = [{"label": r.pstr(), "value": r.i32()} for _ in range(n)]

    # Triggers: 0x14-byte records at 0xA026F0 (max 50), count -> 0xA026EC.
    n = r.count("trigger", 50)
    body["triggers"] = []
    for _ in range(n):
        t = {"label": r.pstr()}
        v = r.ints(5)
        put_low(t, "kind", v[0])                  # TRIGGER_KINDS
        t["params"] = v[1:]
        t["does"] = describe_trigger(t)
        body["triggers"].append(t)

    # Actions (the Builder's events): 0x18-byte records at 0xA02ADC, count ->
    # 0xA02AD8. "trigger" is an index into the trigger table: when that trigger
    # fires, action_run (0x484F30) runs every action that points at it.
    # Unused params often hold what look like leftover editor pointers.
    n = r.count("action", 200)
    body["actions"] = []
    for _ in range(n):
        a = {"label": r.pstr()}
        v = r.ints(6)
        a["trigger"] = v[0]
        put_low(a, "kind", v[1])                  # ACTION_KINDS
        a["params"] = v[2:]
        a["does"] = describe_action(a)
        body["actions"].append(a)

    # Nav points: labels such as "Column Nav1"; a position and two radii, all
    # scaled by 32, then a flags byte -> 0xA01AC0 + 0x18*i (max 100), count ->
    # 0xA02420. Flag bit 0 is "Invisible"; the Builder writes the whole byte of
    # a one-bit field, so the other bits hold leftover memory.
    n = r.count("nav point", 100)
    body["nav_points"] = []
    for _ in range(n):
        label = r.pstr()
        v = r.ints(5)
        body["nav_points"].append({"label": label, "pos": v[:3], "acceptance_radius": v[3],
                                   "deviation_radius": v[4], "flags": r.u8()})

    # Objects (the Builder's models) -> names 0x9FF764 + 0x12C*i, positions
    # 0xA01864 + 12*i; count -> 0x9FF75C. "type" is the model file's special
    # id from the header's model_files.
    n = r.count("object", 1000)
    body["objects"] = []
    for _ in range(n):
        o = {"label": r.pstr(),                   # read and dropped
             "model": r.pstr(),                   # extension stripped by the loader
             "type": r.i16(),
             "pos": r.ints(3),
             "angles": r.ints(3),
             "reserved_8": r.take(8).hex()}       # the Builder writes two zero ints
        o["type_name"] = OBJECT_TYPES.get(o["type"], "")
        body["objects"].append(o)

    # Units -> created by unit_create (0x412CC0), then their orders. "type" is
    # the unit file's special id from the header's unit_files.
    n = r.count("unit", 1000)
    body["units"] = []
    for _ in range(n):
        u = {"name": r.pstr()}                    # "Designation", copied into the unit (31 chars max)
        put_low(u, "size", r.i32())               # squad size; unit_create EBX
        put_low(u, "formation", r.i32())          # FORMATIONS; unit_create stack argument
        u["unit_file"] = r.pstr()                 # read and dropped
        u["type"] = r.i16()                       # unit_create EDX
        u["side"] = r.i32()                       # SIDES; forced to 2 in some net modes
        u["pos"] = r.ints(3)
        u["angles"] = r.ints(3)
        u["ammunition_type"] = r.i32()            # last stack argument to unit_create
        u["flags"] = r.u8()                       # UNIT_FLAGS
        u["reserved_8"] = r.take(8).hex()         # the Builder writes two zero ints
        u["flag_names"] = [n_ for bit, n_ in UNIT_FLAGS.items() if u["flags"] & bit]
        u["orders"] = parse_orders(r)
        body["units"].append(u)

    # Pickups (the Builder's green diamonds): six ints each, passed to
    # pickup_create (0x46DDA8), which fills up to 64 148-byte records at
    # 0x721158. "item" is the Builder's "Special Id", one of ITEMS. The ranges
    # are scaled by 32; the Builder allows a visible range of -4000 to 4000.
    n = r.count("pickup", 64)
    body["pickups"] = []
    for _ in range(n):
        v = r.ints(6)
        body["pickups"].append({"item": v[0], "visible_range": v[1], "collision_range": v[2],
                                "pos": v[3:], "item_name": ITEMS.get(v[0], "")})
    m["body"] = body


def parse(data: bytes) -> dict:
    r = Reader(data)
    m: dict = {}
    parse_header(r, m)
    parse_environment(r, m)
    parse_body(r, m)
    m["decoded_bytes"] = r.pos
    m["trailing_bytes"] = len(data) - r.pos
    return m


# --- writing ---------------------------------------------------------------

class Writer:
    def __init__(self):
        self.buf = bytearray()

    def raw(self, b: bytes) -> None:
        self.buf += b

    def hexbytes(self, s: str, n: int) -> None:
        b = bytes.fromhex(s)
        if len(b) != n:
            raise ValueError(f"expected {n} bytes, got {len(b)}")
        self.buf += b

    def u8(self, v: int) -> None:
        self.buf += struct.pack("<B", v)

    def u16(self, v: int) -> None:
        self.buf += struct.pack("<H", v)

    def i16(self, v: int) -> None:
        self.buf += struct.pack("<h", v)

    def i32(self, v: int) -> None:
        self.buf += struct.pack("<i", v)

    def ints(self, vs: list[int], n: int) -> None:
        if len(vs) != n:
            raise ValueError(f"expected {n} ints, got {len(vs)}")
        for v in vs:
            self.i32(v)

    def pstr(self, s: str) -> None:
        b = s.encode("latin-1")
        if len(b) > 255:
            raise ValueError(f"string longer than 255 bytes: {s[:40]!r}")
        self.u8(len(b))
        self.buf += b

    def count(self, items: list, limit: int, what: str) -> None:
        if len(items) > limit:
            raise ValueError(f"{len(items)} {what}; the game allows {limit}")
        self.i32(len(items))


def build(m: dict) -> bytes:
    """Write a mission from the structure parse() returns (derived fields ignored)."""
    w = Writer()
    v19 = m["version"].endswith("v1.9")
    w.pstr(m["version"])
    w.pstr(m["title"])
    w.i32(m["multiplayer"])
    w.pstr(m["default_codename"])
    w.i32(m["max_players"])
    w.i32(m["game_type"])
    w.u8(m["game_options"])
    w.i32(m["tech_level"])
    w.ints(m["squadmates"], 3)
    w.i32(m["suit"])
    w.ints(m["weapons"], 5)
    w.pstr(m["environment_file"])
    w.u16(m["environment_id"])
    w.i32(m["climate"])
    w.hexbytes(m["reserved_12"], 12)
    for key in ("model_files", "unit_files"):
        w.count(m[key], 10000, key)
        for file_name, special_id in m[key]:
            w.pstr(file_name)
            w.u16(special_id)
    w.i32(m["time_limit"])

    env = m["environment"]
    w.ints(env["map_size"], 2)
    w.i32(env["mission_start"])
    if len(env["bounds"]) != 6:
        raise ValueError("bounds needs six entries")
    for e in env["bounds"]:
        w.i32(e["value"])
        w.i32(get_low(e, "type"))
    atm = env["atmosphere"]
    rec = bytearray(0x30)
    struct.pack_into("<H", rec, 0x00, atm["fog_on"])
    struct.pack_into("<I", rec, 0x02, atm["fog_range"])
    rec[0x06:0x09] = bytes(atm["fog_rgb"])
    struct.pack_into("<3f", rec, 0x09, *atm["fog_power"])
    rec[0x15:0x18] = bytes(atm["background_rgb"])
    struct.pack_into("<4I", rec, 0x18, atm["clip_range"], atm["sensor_degradation"],
                     atm["lantern_range"], atm["lantern_intensity"])
    struct.pack_into("<i", rec, 0x28, get_low(atm, "sound_use_special_id"))
    struct.pack_into("<i", rec, 0x2C, get_low(atm, "cd_track"))
    w.raw(bytes(rec))
    files = env["map_files"]
    if len(files) != (4 if v19 else 1):
        raise ValueError(f"map_files needs {4 if v19 else 1} entries for {m['version']}")
    for s in files:
        w.pstr(s)
    if v19:
        if len(env["map_z"]) != 4:
            raise ValueError("map_z needs four [minZ, maxZ] pairs")
        for pair in env["map_z"]:
            w.ints(pair, 2)
    w.ints(env["map_dimensions"], 2)
    w.ints(env["map_offset"], 2)
    w.pstr(env["panorama_file"])

    b = m["body"]
    w.hexbytes(b["reserved_12"], 12)
    if len(b["text_lines"]) != 5:
        raise ValueError("text_lines needs five entries")
    for s in b["text_lines"]:
        w.pstr(s)
    w.count(b["flags"], 32, "flags")
    for f in b["flags"]:
        w.pstr(f["label"])
        w.i32(get_low(f, "value"))
    w.count(b["counters"], 32, "counters")
    for c in b["counters"]:
        w.pstr(c["label"])
        w.i32(c["value"])
    w.count(b["triggers"], 50, "triggers")
    for t in b["triggers"]:
        w.pstr(t["label"])
        w.i32(get_low(t, "kind"))
        w.ints(t["params"], 4)
    w.count(b["actions"], 200, "actions")
    for a in b["actions"]:
        w.pstr(a["label"])
        w.i32(a["trigger"])
        w.i32(get_low(a, "kind"))
        w.ints(a["params"], 4)
    w.count(b["nav_points"], 100, "nav points")
    for nav in b["nav_points"]:
        w.pstr(nav["label"])
        w.ints(nav["pos"], 3)
        w.i32(nav["acceptance_radius"])
        w.i32(nav["deviation_radius"])
        w.u8(nav["flags"])
    w.count(b["objects"], 1000, "objects")
    for o in b["objects"]:
        w.pstr(o["label"])
        w.pstr(o["model"])
        w.i16(o["type"])
        w.ints(o["pos"], 3)
        w.ints(o["angles"], 3)
        w.hexbytes(o["reserved_8"], 8)
    w.count(b["units"], 1000, "units")
    for u in b["units"]:
        w.pstr(u["name"])
        w.i32(get_low(u, "size"))
        w.i32(get_low(u, "formation"))
        w.pstr(u["unit_file"])
        w.i16(u["type"])
        w.i32(u["side"])
        w.ints(u["pos"], 3)
        w.ints(u["angles"], 3)
        w.i32(u["ammunition_type"])
        w.u8(u["flags"])
        w.hexbytes(u["reserved_8"], 8)
        w.count(u["orders"], 64, "orders")
        for o in u["orders"]:
            w.i32(o["trigger"])
            w.i32(get_low(o, "command"))
            w.i32(get_low(o, "target"))
            w.ints(o["params"], 9)
    w.count(b["pickups"], 64, "pickups")
    for p in b["pickups"]:
        w.ints([p["item"], p["visible_range"], p["collision_range"], *p["pos"]], 6)
    return bytes(w.buf)


def roundtrip(data: bytes) -> str | None:
    """Decode, pass through JSON, rebuild; return None if every byte matches."""
    m = json.loads(json.dumps(parse(data)))
    out = build(m)
    if out == data:
        return None
    n = next((i for i, (x, y) in enumerate(zip(out, data)) if x != y), min(len(out), len(data)))
    return f"first difference at {n:#x} (rebuilt {len(out)} bytes, original {len(data)})"


# --- output ----------------------------------------------------------------

def summary(m: dict) -> list[str]:
    env, body, atm = m["environment"], m["body"], m["environment"]["atmosphere"]
    out = [f"  {m['version']}: {m['title']!r}"]
    if m["multiplayer"]:
        opts = [n_ for bit, n_ in GAME_OPTIONS.items() if m["game_options"] & bit]
        out.append(f"  network game {m['default_codename']!r}: "
                   f"{name(GAME_TYPES, m['game_type'], 'type ')}, up to {m['max_players']} players, "
                   f"tech level {m['tech_level']}" + (f" ({', '.join(opts)})" if opts else ""))
    w = m["weapons"]
    mates = [name(SQUADMATES, i) for i in m["squadmates"] if i >= 0]
    out.append(f"  player: {name(SUITS, m['suit'], 'suit ')} suit, "
               f"{name(HEAVY_WEAPONS, w[0])} / {name(HEAVY_WEAPONS, w[1])}, "
               f"mines {name(MINES, w[2])} / {name(MINES, w[3])}, {name(RIFLE_ATTACHMENTS, w[4])}"
               + (f"; squadmates {'; '.join(mates)}" if mates else ""))
    out.append(f"  environment {m['environment_file']!r}, {name(CLIMATES, m['climate'], 'climate ')}, "
               f"starts {name(MISSION_STARTS, env['mission_start'], 'mode ')}, "
               f"map size {env['map_size'][0]} x {env['map_size'][1]}"
               + (f", time limit {m['time_limit']}" if m["time_limit"] else ""))
    out.append(f"  map files {[f for f in env['map_files'] if f]}, panorama {env['panorama_file']!r}, "
               f"fog {'on' if atm['fog_on'] & 0xFF else 'off'}, CD track {atm['cd_track']}")
    out.append(f"  include files: {len(m['model_files'])} models, {len(m['unit_files'])} units")
    lines = [t for t in body["text_lines"] if t]
    out.append(f"  text lines: {len(lines)}" + (f" (first: {lines[0][:60]!r})" if lines else ""))
    for key in ("flags", "counters", "triggers", "actions", "nav_points",
                "objects", "units"):
        out.append(f"  {key}: {len(body[key])}")
    kinds: dict[str, int] = {}
    for p in body["pickups"]:
        n_ = p["item_name"] or str(p["item"])
        kinds[n_] = kinds.get(n_, 0) + 1
    out.append(f"  pickups: {len(body['pickups'])}"
               + (" (" + ", ".join(f"{k} {v}" for k, v in kinds.items()) + ")" if kinds else ""))
    orders = sum(len(u["orders"]) for u in body["units"])
    out.append(f"  orders: {orders}")
    out.append(f"  decoded {m['decoded_bytes']} bytes, trailing bytes: {m['trailing_bytes']}")
    return out


def script(m: dict) -> list[str]:
    """Triggers with the actions they run, and units with their orders."""
    body = m["body"]
    out = []
    for i, t in enumerate(body["triggers"]):
        out.append(f"  trigger {i:2} {t['label']!r}: {t['does']}")
        for a in body["actions"]:
            if a["trigger"] == i:
                out.append(f"      -> {a['label']!r}: {a['does']}")
    for i, u in enumerate(body["units"]):
        orders = "; ".join(describe_order(o) for o in u["orders"])
        about = [u["unit_file"] or "no file", name(SIDES, u["side"], "side ")]
        if u["size"] > 1:
            about.append(f"{u['size']} in {name(FORMATIONS, u['formation'], 'formation ')}")
        about += [f for f in u["flag_names"] if f != "active"]
        if "active" not in u["flag_names"]:
            about.append("inactive")
        out.append(f"  unit {i:2} {u['name']!r} ({', '.join(about)})"
                   + (f": {orders}" if orders else ""))
    return out


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--build"]:
        if len(args) != 3:
            print("usage: mis_tool.py --build mission.json out.mis", file=sys.stderr)
            return 2
        data = build(json.loads(Path(args[1]).read_text(encoding="utf-8")))
        Path(args[2]).write_bytes(data)
        print(f"wrote {args[2]} ({len(data)} bytes)")
        return 0
    flags = {"--json", "--script", "--roundtrip"}
    mode = next((a for a in args if a in flags), None)
    paths = [a for a in args if a not in flags]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    results = {}
    for p in paths:
        data = Path(p).read_bytes()
        try:
            if mode == "--roundtrip":
                problem = roundtrip(data)
                print(f"{p}: {'OK' if problem is None else 'FAIL, ' + problem}")
                status |= problem is not None
                continue
            m = parse(data)
        except ValueError as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        if m["trailing_bytes"]:
            status = 1
        if mode == "--json":
            results[p] = m
        else:
            print(f"== {p}")
            print("\n".join(script(m) if mode == "--script" else summary(m)))
    if mode == "--json":
        json.dump(results if len(results) != 1 else next(iter(results.values())),
                  sys.stdout, indent=1)
        print()
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
