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
was later released to players (its zip is dated 1999); its toolbar places
nav points, models (objects), units and pickups, the four placement tables
below.

Strings are Pascal-style (a length byte, then that many bytes). Most numbers
are 32-bit little-endian, even where the game keeps only the low byte. Where
it does, the decoded field holds that byte and a "<field>_hi" field keeps the
rest, so nothing is lost. Field names that carry an address are named after
the code or global that uses them, because their meaning is not known yet.
Positions are in file units; the game multiplies them by 32 (shl 5). Angles
are in degrees; the game keeps the low 16 bits and converts them to 4096 steps
per turn.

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

# Object type ids that mission_load_entities treats specially (0x483CBD onward).
# Objects only occur in the network missions; the shipped ones use 2802, 2810, 2811.
OBJECT_TYPES = {
    0xAF1: "player_start",   # position copied to 0xA03808, flag 0xA03875 = 1 (unused in shipped files)
    0xAF2: "cyball",         # cyball1.dpc; created by cyball_create (0x422CFC)
    0xAFA: "flag_blue",      # flag_blu.dpc; created by ctf_flag_create (0x422754) with index 0
    0xAFB: "flag_red",       # flag_red.dpc; created by ctf_flag_create with index 1
}

# Unit flag bits as mission_load_entities uses them (0x48418A onward). The whole
# byte is also stored at unit +0x3A, so other code may read bits 0x40 and 0x80,
# which shipped files set but this loader ignores.
UNIT_FLAGS = {
    0x01: "keep_byte_40",     # when clear, unit byte +0x40 is zeroed
    0x02: "invulnerable",     # unit_set_invulnerable (0x414620)
    0x04: "dormant",          # unit_set_dormant (0x4146F4), a guess
    0x08: "call_414774",
    0x10: "player_unit",      # index stored in 0xA03804
    0x20: "spawn_point",      # becomes a type-100 marker; up to 30, grouped by side
    0x40: "bit_40",
    0x80: "bit_80",
}

# Item ids, used by pickups and by the "give item" action. The names come from
# the community's notes on the Mission Builder (the RushWorx wiki, 2021). The
# shipped network missions also place 2640, which those notes do not name.
ITEMS = {
    2500: "grenade",
    2510: "mines",
    2520: "rifle",
    2530: "missile",
    2600: "health",
    2610: "armor",
    2630: "cloak",
}

# Trigger kinds, from the matcher trigger_match (0x485B98, jump table 0x485B7C)
# and the shipped data. Kinds 0 and 6 have matcher cases but no shipped uses.
UNIT_EVENTS = {1: "alerted", 2: "damaged", 3: "killed", 4: "at nav point", 5: "event 5"}
STRUCTURE_EVENTS = {2: "damaged", 3: "destroyed"}
COUNTER_TESTS = {8: "==", 9: "<", 10: ">"}


def describe_trigger(t: dict) -> str:
    k, (p0, p1, p2, p3) = t["kind"], t["params"]
    if k == 1:
        what = UNIT_EVENTS.get(p1, f"event {p1}")
        return f"unit {p0} {what}" + (f" {p2}" if p1 == 4 else "")
    if k == 2:
        return f"structure {p0} {STRUCTURE_EVENTS.get(p2, f'event {p2}')}"
    if k == 3:
        return f"flag {p0} " + {6: "set", 7: "cleared"}.get(p1, f"event {p1}")
    if k == 4:
        return f"counter {p0} {COUNTER_TESTS.get(p1, f'test {p1}')} {p2}"
    if k == 5:
        return f"time {p0}:{p1:02d}" + (" (mode 1)" if p2 == 1 else "")
    return f"kind {k} {t['params']}"


# Action kinds, from action_run (0x484F30, jump table 0x484F10).
def describe_action(a: dict) -> str:
    k, (p0, p1, p2, p3) = a["kind"], a["params"]
    if k == 0:
        if p1 == 1:
            return f"voice {p0}"
        if p1 == 2:
            return f"effect {p0}"
        return f"text line {p0}" if p0 < 10 else f"text string {29990 + p0}"
    if k == 1:
        return "nothing"
    if k == 2:
        if p1 == 0:
            return f"activate unit {p0}"
        if p1 == 1 or (p1 == 2 and p2 == 0):
            return f"kill unit {p0}"
        if p1 in (2, 3) and p2 in (1, 2):
            what = "invulnerable" if p2 == 1 else "dormant"
            return f"unit {p0} {what} {'on' if p1 == 3 else 'off'}"
        if p1 == 5:
            name = f" ({ITEMS[p2]})" if p2 in ITEMS else ""
            return f"give item {p2}{name} to unit {p0}"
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
        return f"structure {p0} part {p1} state {p2}"
    if k == 6:
        return "end mission: " + {0: "success", 1: "failure"}.get(p0, f"result {p0}")
    if k == 7:
        return f"start timer {p0}:{p1:02d}"
    return f"kind {k} {a['params']}"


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
    m["title"] = r.pstr()                         # -> 0xA01988
    m["field_a01904"] = r.i32()
    m["string_a01908"] = r.pstr()
    m["field_a01a08"] = r.i32()
    m["field_a01a0c"] = r.i32()
    m["byte_a01a10"] = r.u8()
    m["field_a01a14"] = r.i32()
    m["arg_vec3"] = r.ints(3)                     # caller's 3-int array (first argument)
    m["arg_int"] = r.i32()                        # caller's int (second argument)
    m["arg_vec5"] = r.ints(5)                     # caller's 5-int array (third argument)
    m["structs_name"] = r.pstr()                  # e.g. "rag01.dpc"; extension stripped -> 0x9FF620
    m["structs_u16"] = r.u16()                    # skipped by the loader
    m["arg_int2"] = r.i32()                       # caller's int (fourth argument)
    m["skipped_12"] = r.take(12).hex()            # skipped by the loader
    n = r.count("list_a")                         # -> 0x9FF75C; the body's object table reuses it
    m["list_a"] = [[r.pstr(), r.u16()] for _ in range(n)]   # names -> 0x9FF764 + i*0x12C
    n = r.count("list_b")                         # -> 0x9FF760
    m["list_b"] = [[r.pstr(), r.u16()] for _ in range(n)]   # unit .dpc names -> 0xA000C4 + i*0x12C
    m["time_limit"] = r.i32()                     # -> 0xA03904; nonzero enables a timer (x 1,000,000)


def parse_environment(r: Reader, m: dict) -> None:
    """Environment block: the rest of mission_load, after the timer."""
    env: dict = {}
    env["skipped_8"] = r.take(8).hex()
    env["mode"] = r.i32()                         # byte 0xA026D4 = (low byte == 2)
    # Six (value, flag) pairs: values -> 0xA031AC + 4*i, flag low bytes -> 0xA031C4 + i.
    # Unused entries hold +/-32000, so these look like playfield limits.
    env["limits"] = []
    for _ in range(6):
        e = {"value": r.i32()}
        put_low(e, "flag", r.i32())
        env["limits"].append(e)
    rec = r.take(0x30)                            # packed record, copied field by field
    record = {
        "byte_a031ca": rec[0],
        "byte_01": rec[1],                        # not copied by the loader
        "u32_a031d0": struct.unpack_from("<I", rec, 0x02)[0],
        "rgb_a031cb": list(rec[0x06:0x09]),
        "floats_a031d4": list(struct.unpack_from("<3f", rec, 0x09)),
        "rgb_a031e0": list(rec[0x15:0x18]),
        "u32s_a031e4": list(struct.unpack_from("<4I", rec, 0x18)),
    }
    put_low(record, "u16_a031f4", struct.unpack_from("<i", rec, 0x28)[0], 16)
    put_low(record, "u16_a031f6", struct.unpack_from("<i", rec, 0x2C)[0], 16)
    env["record"] = record
    env["map_image"] = r.pstr()                   # -> 0xA031F8, e.g. "rag01m1.pcx"
    if m["version"].endswith("v1.9"):
        env["strings_v19"] = [r.pstr() for _ in range(3)]   # -> 0xA03324, 0xA03450, 0xA0357C
        env["ints_v19"] = r.ints(8)                         # -> 0xA036A8 .. 0xA036C4
    env["ints_a036c8"] = r.ints(4)                # -> 0xA036C8 .. 0xA036D4
    env["string_a036d8"] = r.pstr()               # mission_load returns after this string
    m["environment"] = env


def parse_orders(r: Reader) -> list[dict]:
    """A unit's orders: unit_orders_parse (0x4829C8), which returns the bytes it used.

    Each order is twelve ints. The loader switches on the kind byte (jump table
    at 0x4829B0): kinds 0 and 1 copy the low byte of params[0] as a target,
    kind 2 copies params[1], kind 3 is a route (params[0] = count, then that
    many nav point indices), kinds 4 and 5 copy nothing. A unit without orders
    gets one of kind 5, so 5 looks like the default behaviour. Shipped files
    also use 255, which the switch ignores. The value is -1 for an order that
    applies from the start, or the trigger index that starts it.
    """
    n = r.count("order", 64)                      # low byte -> unit byte +0xA6
    orders = []
    for _ in range(n):
        o = {"value": r.i32()}                    # -> order +0
        put_low(o, "byte4", r.i32())              # -> order +4
        put_low(o, "kind", r.i32())               # -> order +5
        o["params"] = r.ints(9)
        if o["kind"] == 3:
            o["route"] = o["params"][1:1 + min(max(o["params"][0], 0), 8)]
        orders.append(o)
    return orders


def parse_body(r: Reader, m: dict) -> None:
    """Body: mission_load_entities from 0x48383B to its end at 0x4843A6."""
    body: dict = {}
    body["skipped_12"] = r.take(12).hex()
    body["text_lines"] = [r.pstr() for _ in range(5)]      # -> 0xA015DC + 0x81*i

    # Mission variables, named in the editor: flags are bytes, counters are ints.
    # The labels are read into a stack buffer and dropped.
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
        put_low(t, "kind", v[0])
        t["params"] = v[1:]
        t["does"] = describe_trigger(t)
        body["triggers"].append(t)

    # Actions: 0x18-byte records at 0xA02ADC, count -> 0xA02AD8. "trigger" is an
    # index into the trigger table: when that trigger fires, action_run
    # (0x484F30) runs every action that points at it. See describe_action.
    # Unused params often hold what look like leftover editor pointers.
    n = r.count("action", 200)
    body["actions"] = []
    for _ in range(n):
        a = {"label": r.pstr()}
        v = r.ints(6)
        a["trigger"] = v[0]
        put_low(a, "kind", v[1])
        a["params"] = v[2:]
        a["does"] = describe_action(a)
        body["actions"].append(a)

    # Nav points: labels such as "Column Nav1"; a position and two distances,
    # all scaled by 32, then a byte -> 0xA01AC0 + 0x18*i (max 100), count -> 0xA02420.
    n = r.count("nav point", 100)
    body["nav_points"] = []
    for _ in range(n):
        label = r.pstr()
        v = r.ints(5)
        body["nav_points"].append({"label": label, "pos": v[:3], "size": v[3:],
                                   "byte": r.u8()})

    # Objects ("models" in the Mission Builder) -> names 0x9FF764 + 0x12C*i,
    # positions 0xA01864 + 12*i; count -> 0x9FF75C. The header's list_a names the
    # same objects (same count in every shipped file).
    n = r.count("object", 1000)
    body["objects"] = []
    for _ in range(n):
        o = {"label": r.pstr(),                   # read and dropped
             "model": r.pstr(),                   # extension stripped by the loader
             "type": r.i16(),
             "pos": r.ints(3),
             "angles": r.ints(3),
             "unknown_8": r.take(8).hex()}
        o["type_name"] = OBJECT_TYPES.get(o["type"], "")
        body["objects"].append(o)

    # Units -> created by unit_create (0x412CC0), then their orders. "type"
    # matches the ids in the header's list_b (unit .dpc files).
    n = r.count("unit", 1000)
    body["units"] = []
    for _ in range(n):
        u = {"name": r.pstr()}                    # copied into the unit (31 chars max)
        put_low(u, "byte_a", r.i32())             # unit_create EBX
        put_low(u, "byte_b", r.i32())             # unit_create stack argument
        u["type_name"] = r.pstr()                 # read and dropped
        u["type"] = r.i16()                       # unit_create EDX
        u["side"] = r.i32()                       # 0, 1 or 2; forced to 2 in some net modes
        u["pos"] = r.ints(3)
        u["angles"] = r.ints(3)
        u["extra"] = r.i32()                      # last stack argument to unit_create
        u["flags"] = r.u8()
        u["unknown_8"] = r.take(8).hex()
        u["flag_names"] = [name for bit, name in UNIT_FLAGS.items() if u["flags"] & bit]
        u["orders"] = parse_orders(r)
        body["units"].append(u)

    # Pickups (the Mission Builder's green diamonds): six ints each, passed to
    # pickup_create (0x46DDA8), which fills up to 64 148-byte records at
    # 0x721158. "item" is an id from ITEMS, the same ids that a "give item"
    # action hands out. "dist" is a distance (scaled by 32; negative means
    # something special); x, y, z are a position.
    n = r.count("pickup", 64)
    body["pickups"] = [dict(zip(("item", "dist", "c", "x", "y", "z"), r.ints(6)))
                       for _ in range(n)]
    for p in body["pickups"]:
        p["item_name"] = ITEMS.get(p["item"], "")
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
    w.pstr(m["version"])
    w.pstr(m["title"])
    w.i32(m["field_a01904"])
    w.pstr(m["string_a01908"])
    w.i32(m["field_a01a08"])
    w.i32(m["field_a01a0c"])
    w.u8(m["byte_a01a10"])
    w.i32(m["field_a01a14"])
    w.ints(m["arg_vec3"], 3)
    w.i32(m["arg_int"])
    w.ints(m["arg_vec5"], 5)
    w.pstr(m["structs_name"])
    w.u16(m["structs_u16"])
    w.i32(m["arg_int2"])
    w.hexbytes(m["skipped_12"], 12)
    for key in ("list_a", "list_b"):
        w.count(m[key], 10000, key)
        for name, value in m[key]:
            w.pstr(name)
            w.u16(value)
    w.i32(m["time_limit"])

    env = m["environment"]
    w.hexbytes(env["skipped_8"], 8)
    w.i32(env["mode"])
    if len(env["limits"]) != 6:
        raise ValueError("limits needs six entries")
    for e in env["limits"]:
        w.i32(e["value"])
        w.i32(get_low(e, "flag"))
    rd = env["record"]
    rec = bytearray(0x30)
    rec[0], rec[1] = rd["byte_a031ca"], rd.get("byte_01", 0)
    struct.pack_into("<I", rec, 0x02, rd["u32_a031d0"])
    rec[0x06:0x09] = bytes(rd["rgb_a031cb"])
    struct.pack_into("<3f", rec, 0x09, *rd["floats_a031d4"])
    rec[0x15:0x18] = bytes(rd["rgb_a031e0"])
    struct.pack_into("<4I", rec, 0x18, *rd["u32s_a031e4"])
    struct.pack_into("<i", rec, 0x28, get_low(rd, "u16_a031f4"))
    struct.pack_into("<i", rec, 0x2C, get_low(rd, "u16_a031f6"))
    w.raw(bytes(rec))
    w.pstr(env["map_image"])
    if m["version"].endswith("v1.9"):
        for s in env["strings_v19"]:
            w.pstr(s)
        w.ints(env["ints_v19"], 8)
    w.ints(env["ints_a036c8"], 4)
    w.pstr(env["string_a036d8"])

    b = m["body"]
    w.hexbytes(b["skipped_12"], 12)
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
        w.ints(nav["size"], 2)
        w.u8(nav["byte"])
    w.count(b["objects"], 1000, "objects")
    for o in b["objects"]:
        w.pstr(o["label"])
        w.pstr(o["model"])
        w.i16(o["type"])
        w.ints(o["pos"], 3)
        w.ints(o["angles"], 3)
        w.hexbytes(o["unknown_8"], 8)
    w.count(b["units"], 1000, "units")
    for u in b["units"]:
        w.pstr(u["name"])
        w.i32(get_low(u, "byte_a"))
        w.i32(get_low(u, "byte_b"))
        w.pstr(u["type_name"])
        w.i16(u["type"])
        w.i32(u["side"])
        w.ints(u["pos"], 3)
        w.ints(u["angles"], 3)
        w.i32(u["extra"])
        w.u8(u["flags"])
        w.hexbytes(u["unknown_8"], 8)
        w.count(u["orders"], 64, "orders")
        for o in u["orders"]:
            w.i32(o["value"])
            w.i32(get_low(o, "byte4"))
            w.i32(get_low(o, "kind"))
            w.ints(o["params"], 9)
    w.count(b["pickups"], 64, "pickups")
    for p in b["pickups"]:
        w.ints([p["item"], p["dist"], p["c"], p["x"], p["y"], p["z"]], 6)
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
    env, body = m["environment"], m["body"]
    out = [f"  {m['version']}: {m['title']!r}",
           f"  structs {m['structs_name']!r}, map image {env['map_image']!r}, "
           f"time limit {m['time_limit']}",
           f"  header lists: {len(m['list_a'])} + {len(m['list_b'])}"]
    lines = [t for t in body["text_lines"] if t]
    out.append(f"  text lines: {len(lines)}" + (f" (first: {lines[0][:60]!r})" if lines else ""))
    for key in ("flags", "counters", "triggers", "actions", "nav_points",
                "objects", "units"):
        out.append(f"  {key}: {len(body[key])}")
    kinds: dict[str, int] = {}
    for p in body["pickups"]:
        name = p["item_name"] or str(p["item"])
        kinds[name] = kinds.get(name, 0) + 1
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
        orders = "; ".join(
            ("now" if o["value"] < 0 else f"on trigger {o['value']}") + f": kind {o['kind']}"
            + (f" route {o['route']}" if "route" in o else "")
            for o in u["orders"])
        out.append(f"  unit {i:2} {u['name']!r} ({u['type_name']}, side {u['side']}"
                   f"{', ' + '/'.join(u['flag_names']) if u['flag_names'] else ''})"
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
