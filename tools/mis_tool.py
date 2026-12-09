#!/usr/bin/env python3
"""Decode Outwars .mis mission files.

    python tools/mis_tool.py path/to/Rag01.MIS [more.mis ...]   summary per file
    python tools/mis_tool.py --script path/to/Rag01.MIS        triggers, actions, units
    python tools/mis_tool.py --json path/to/Rag01.MIS          everything, as JSON

The layout follows two loaders in the GOG exe that walk the file with a byte
pointer:

  * mission_load (0x482C30) reads the header and the environment block, then
    stops;
  * mission_load_entities (0x483258) reads the same header and environment,
    then the body: five text lines, mission flags and counters, triggers,
    actions, nav points, objects, units with their orders, and a final table.

Strings are Pascal-style (a length byte, then that many bytes). Most numbers
are 32-bit little-endian, even where the game keeps only the low byte. Field
names that carry an address (for example list_46dda8) are named after the
code or global that uses them, because their meaning is not known yet.
Positions are in file units; the game multiplies them by 32 (shl 5).
Angles are in degrees; the game keeps the low 16 bits and converts them to
4096 steps per turn.

A file decodes fully when nothing is left over at the end ("trailing bytes:
0"). Standard library only; read-only.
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
    0xAF2: "cyball",         # cyball1.dpc; created by sub_422CFC
    0xAFA: "flag_blue",      # flag_blu.dpc; created by sub_422754 with index 0
    0xAFB: "flag_red",       # flag_red.dpc; created by sub_422754 with index 1
}

# Unit flag bits as mission_load_entities uses them (0x48418A onward). The whole
# byte is also stored at unit +0x3A, so other code may read bits 0x40 and 0x80,
# which shipped files set but this loader ignores.
UNIT_FLAGS = {
    0x01: "keep_byte_40",     # when clear, unit byte +0x40 is zeroed
    0x02: "call_414620",
    0x04: "call_4146F4",
    0x08: "call_414774",
    0x10: "player_unit",      # index stored in 0xA03804
    0x20: "spawn_point",      # becomes a type-100 marker; up to 30, grouped by side
    0x40: "bit_40",
    0x80: "bit_80",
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
            return f"give item {p2} to unit {p0}"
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
    m["list_a"] = [(r.pstr(), r.u16()) for _ in range(n)]   # names -> 0x9FF764 + i*0x12C
    n = r.count("list_b")                         # -> 0x9FF760
    m["list_b"] = [(r.pstr(), r.u16()) for _ in range(n)]   # names -> 0xA000C4 + i*0x12C
    m["time_limit"] = r.i32()                     # -> 0xA03904; nonzero enables a timer (x 1,000,000)


def parse_environment(r: Reader, m: dict) -> None:
    """Environment block: the rest of mission_load, after the timer."""
    env: dict = {}
    env["skipped_8"] = r.take(8).hex()
    env["mode"] = r.i32()                         # byte 0xA026D4 = (low byte == 2)
    # Six (value, flag) pairs: values -> 0xA031AC + 4*i, flag low bytes -> 0xA031C4 + i.
    # Unused entries hold +/-32000, so these look like playfield limits.
    env["limits"] = [(r.i32(), r.i32() & 0xFF) for _ in range(6)]
    rec = r.take(0x30)                            # packed record, copied field by field
    env["record"] = {
        "byte_a031ca": rec[0],
        "u32_a031d0": struct.unpack_from("<I", rec, 0x02)[0],
        "rgb_a031cb": list(rec[0x06:0x09]),
        "floats_a031d4": [round(f, 4) for f in struct.unpack_from("<3f", rec, 0x09)],
        "rgb_a031e0": list(rec[0x15:0x18]),
        "u32s_a031e4": list(struct.unpack_from("<4I", rec, 0x18)),
        "u16_a031f4": struct.unpack_from("<i", rec, 0x28)[0] & 0xFFFF,
        "u16_a031f6": struct.unpack_from("<i", rec, 0x2C)[0] & 0xFFFF,
    }
    env["map_image"] = r.pstr()                   # -> 0xA031F8, e.g. "rag01m1.pcx"
    if m["version"].endswith("v1.9"):
        env["strings_v19"] = [r.pstr() for _ in range(3)]   # -> 0xA03324, 0xA03450, 0xA0357C
        env["ints_v19"] = r.ints(8)                         # -> 0xA036A8 .. 0xA036C4
    env["ints_a036c8"] = r.ints(4)                # -> 0xA036C8 .. 0xA036D4
    env["string_a036d8"] = r.pstr()               # mission_load returns after this string
    m["environment"] = env


def parse_orders(r: Reader) -> list[dict]:
    """A unit's orders: sub_4829C8, which returns the number of bytes it used.

    Each order is twelve ints. The loader switches on the kind byte (jump table
    at 0x4829B0): kinds 0 and 1 copy the low byte of params[0] as a target,
    kind 2 copies params[1], kind 3 is a route (params[0] = count, then that
    many nav point indices), kinds 4 and 5 copy nothing. A unit without orders
    gets one of kind 5, so 5 looks like the default behaviour. Shipped files
    also use 255, which the switch ignores.
    """
    n = r.count("order", 64)                      # low byte -> unit byte +0xA6
    orders = []
    for _ in range(n):
        o = {"value": r.i32(),                    # -> order +0
             "byte4": r.i32() & 0xFF,             # -> order +4
             "kind": r.i32() & 0xFF,              # -> order +5
             "params": r.ints(9)}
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
    body["flags"] = [{"label": r.pstr(), "value": r.i32() & 0xFF} for _ in range(n)]
    n = r.count("counter", 32)                    # count -> 0xA01ABC
    body["counters"] = [{"label": r.pstr(), "value": r.i32()} for _ in range(n)]

    # Triggers: 0x14-byte records at 0xA026F0 (max 50), count -> 0xA026EC.
    n = r.count("trigger", 50)
    body["triggers"] = []
    for _ in range(n):
        label = r.pstr()
        v = r.ints(5)
        t = {"label": label, "kind": v[0] & 0xFF, "params": v[1:]}
        t["does"] = describe_trigger(t)
        body["triggers"].append(t)

    # Actions: 0x18-byte records at 0xA02ADC, count -> 0xA02AD8. "trigger" is an
    # index into the trigger table: when that trigger fires, action_run
    # (0x484F30) runs every action that points at it. See describe_action.
    # Unused params often hold what look like leftover editor pointers.
    n = r.count("action", 200)
    body["actions"] = []
    for _ in range(n):
        label = r.pstr()
        v = r.ints(6)
        a = {"label": label, "trigger": v[0], "kind": v[1] & 0xFF, "params": v[2:]}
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

    # Objects -> names 0x9FF764 + 0x12C*i, positions 0xA01864 + 12*i; count -> 0x9FF75C.
    # The header's list_a names the same objects (same count in every shipped file).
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

    # Units -> created by sub_412CC0, then their orders. "type" matches the ids
    # in the header's list_b (unit .dpc files).
    n = r.count("unit", 1000)
    body["units"] = []
    for _ in range(n):
        u = {"name": r.pstr(),                    # copied into the unit (31 chars max)
             "byte_a": r.i32() & 0xFF,            # sub_412CC0 EBX
             "byte_b": r.i32() & 0xFF,            # sub_412CC0 stack argument
             "type_name": r.pstr(),               # read and dropped
             "type": r.i16(),                     # sub_412CC0 EDX
             "side": r.i32(),                     # 0, 1 or 2; forced to 2 in some net modes
             "pos": r.ints(3),
             "angles": r.ints(3),
             "extra": r.i32(),                    # last stack argument to sub_412CC0
             "flags": r.u8(),
             "unknown_8": r.take(8).hex()}
        u["flag_names"] = [name for bit, name in UNIT_FLAGS.items() if u["flags"] & bit]
        u["orders"] = parse_orders(r)
        body["units"].append(u)

    # Final table: six ints each, passed to sub_46DDA8, which fills up to 64
    # 148-byte records at 0x721158. The second value is a distance (scaled by 32;
    # negative means something special); x, y, z are a position. The ids
    # (2520, 2600, ...) share a range with the item that "give item" hands out
    # (2510, mines), so these are probably pickups.
    n = r.count("list_46dda8", 64)
    body["list_46dda8"] = [dict(zip(("id", "dist", "c", "x", "y", "z"), r.ints(6)))
                           for _ in range(n)]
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


def summary(m: dict) -> list[str]:
    env, body = m["environment"], m["body"]
    out = [f"  {m['version']}: {m['title']!r}",
           f"  structs {m['structs_name']!r}, map image {env['map_image']!r}, "
           f"time limit {m['time_limit']}",
           f"  header lists: {len(m['list_a'])} + {len(m['list_b'])}"]
    lines = [t for t in body["text_lines"] if t]
    out.append(f"  text lines: {len(lines)}" + (f" (first: {lines[0][:60]!r})" if lines else ""))
    for key in ("flags", "counters", "triggers", "actions", "nav_points",
                "objects", "units", "list_46dda8"):
        out.append(f"  {key}: {len(body[key])}")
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
    as_json = "--json" in args
    as_script = "--script" in args
    paths = [a for a in args if a not in ("--json", "--script")]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    results = {}
    for p in paths:
        try:
            m = parse(Path(p).read_bytes())
        except ValueError as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        if m["trailing_bytes"]:
            status = 1
        if as_json:
            results[p] = m
        else:
            print(f"== {p}")
            print("\n".join(script(m) if as_script else summary(m)))
    if as_json:
        json.dump(results if len(results) != 1 else next(iter(results.values())),
                  sys.stdout, indent=1)
        print()
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
