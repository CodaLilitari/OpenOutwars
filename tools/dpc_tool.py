#!/usr/bin/env python3
"""Read .dpc model databases (the structs/ environments and the models in units.ff).

    python tools/dpc_tool.py path/to/rag01.dpc [more.dpc ...]     summary per file
    python tools/dpc_tool.py --ids path/to/rag01.dpc              switch and volume ids
    python tools/dpc_tool.py --check Mission.mis path/to/structs  check a mission's ids

The layout follows the Mission Builder's own loader (builder:0x40A230), which
reads a .dpc to learn its special id, and the hierarchy walker it calls
(builder:0x409E30), which fixes up every pointer in the file:

  * +0x00 magic "DCPM", +0x04 version 0x43, +0x08 a Unix timestamp;
  * +0x0C a base address (0x80019C40 in every shipped file). Pointers in the
    file are addresses as if the file were loaded there, so a pointer's file
    offset is (pointer - base) rounded down to 4;
  * +0x14 a pointer to the root list: a u32 count, then pointers to nodes.

Each node starts with an opcode byte (0 to 15; 10 and 14 are invalid) and a
second byte that the Builder overwrites as a "visited" mark. Most nodes keep
a u16 special id at +2. The walker knows where each opcode keeps its count
and its child pointers; LAYOUT below copies that. The first root node is a
group (opcode 1) whose id is the file's special id: 1 for an environment,
2810 for flag_blu.dpc.

Missions name parts of their environment by special id: a destructable
trigger and a switch action name an opcode-9 node, which has child groups;
a unit's "touches volume" trigger names an opcode-13 node. Several nodes can
share an id; the switch action's instance number tells them apart.

Standard library only; read-only.
"""
from __future__ import annotations

import collections
import struct
import sys
from pathlib import Path

# opcode -> (count offset, count size, first pointer offset, how the pointers lead on)
#   "children": the pointers are child nodes
#   "records":  the pointers lead to records whose +8 is a child node
#   "pair":     two child nodes at +8 and +0xC
#   None:       no children
LAYOUT = {
    0: None, 6: None, 7: None, 8: None, 13: None,
    1: (0x14, 1, 0x18, "children"),       # group
    2: (0x10, 4, 0x14, "records"),
    3: (0x0B, 1, 0x20, "children"),
    4: (0x12, 1, 0x14, "children"),
    5: (0x36, 1, 0x38, "children"),
    9: (0x06, 1, 0x10, "children"),       # switch: a destructable or switchable part
    11: (None, None, None, "pair"),
    12: (0x06, 2, 0x08, "children"),
    15: (0x0A, 1, 0x0C, "children"),
}
SWITCH, VOLUME = 9, 13


class Dpc:
    def __init__(self, data: bytes):
        if data[:4] != b"DCPM":
            raise ValueError("not a .dpc file (no DCPM magic)")
        self.data = data
        self.version, self.timestamp, self.base = struct.unpack_from("<III", data, 4)
        roots = self.at(self.u32(0x14))
        self.roots = [self.at(p) for p in struct.unpack_from(f"<{self.u32(roots)}I", data, roots + 4)]
        self.nodes = self.walk()

    def u32(self, o: int) -> int:
        return struct.unpack_from("<I", self.data, o)[0]

    def at(self, pointer: int) -> int:
        o = (pointer - self.base) & ~3
        if not 0 <= o < len(self.data):
            raise ValueError(f"pointer {pointer:#x} is outside the file")
        return o

    def children(self, o: int) -> list[int]:
        op = self.data[o]
        if op not in LAYOUT:
            raise ValueError(f"bad hierarchy opcode {op} at {o:#x}")
        lay = LAYOUT[op]
        if lay is None:
            return []
        count_at, size, first, how = lay
        if how == "pair":
            return [self.at(self.u32(o + 8)), self.at(self.u32(o + 0xC))]
        count = struct.unpack_from({1: "<B", 2: "<H", 4: "<I"}[size], self.data, o + count_at)[0]
        pointers = struct.unpack_from(f"<{count}I", self.data, o + first)
        if how == "records":
            return [self.at(self.u32(self.at(p) + 8)) for p in pointers]
        return [self.at(p) for p in pointers]

    def walk(self) -> dict[int, int]:
        """Every node reachable from the roots, in file order: offset -> opcode."""
        seen: dict[int, int] = {}
        stack = list(reversed(self.roots))
        while stack:
            o = stack.pop()
            if o in seen:
                continue
            seen[o] = self.data[o]
            stack.extend(reversed(self.children(o)))
        return dict(sorted(seen.items()))

    def special_id(self, o: int) -> int:
        return struct.unpack_from("<H", self.data, o + 2)[0]

    def ids(self, opcode: int) -> dict[int, list[int]]:
        """Special id -> offsets of the nodes with that opcode, in file order."""
        out: dict[int, list[int]] = collections.defaultdict(list)
        for o, op in self.nodes.items():
            if op == opcode:
                out[self.special_id(o)].append(o)
        return dict(out)


def summary(path: str, d: Dpc) -> list[str]:
    import datetime
    when = datetime.datetime.fromtimestamp(d.timestamp, datetime.timezone.utc)
    ops = collections.Counter(d.nodes.values())
    return [f"== {path}",
            f"  version {d.version:#x}, built {when:%Y-%m-%d %H:%M} UTC, base {d.base:#x}",
            f"  special id {d.special_id(d.roots[0])}, {len(d.roots)} root nodes, {len(d.nodes)} nodes",
            "  nodes by opcode: " + ", ".join(f"{op}: {n}" for op, n in sorted(ops.items())),
            f"  switch ids: {len(d.ids(SWITCH))}, volume ids: {len(d.ids(VOLUME))}"]


def id_lines(d: Dpc) -> list[str]:
    out = []
    for name, opcode in (("switch", SWITCH), ("volume", VOLUME)):
        for sid, offsets in sorted(d.ids(opcode).items()):
            states = ""
            if opcode == SWITCH:
                states = ", child groups " + "/".join(str(len(d.children(o))) for o in offsets)
            out.append(f"  {name} {sid}: {len(offsets)} node(s) at "
                       + ", ".join(f"{o:#x}" for o in offsets) + states)
    return out


def check(mission: str, structs: str) -> tuple[list[str], int]:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import mis_tool
    m = mis_tool.parse(Path(mission).read_bytes())
    env = m["environment_file"]
    matches = [p for p in Path(structs).iterdir() if p.name.lower() == env.lower()]
    if not matches:
        return [f"{mission}: environment {env!r} not found in {structs}"], 1
    d = Dpc(matches[0].read_bytes())
    switches, volumes = d.ids(SWITCH), d.ids(VOLUME)
    body = m["body"]
    wanted = []
    for t in body["triggers"]:
        if t["kind"] == 2:
            wanted.append((f"trigger {t['label']!r}", "switch", t["params"][0]))
        if t["kind"] == 1 and t["params"][1] == 5:
            wanted.append((f"trigger {t['label']!r}", "volume", t["params"][2]))
    for a in body["actions"]:
        if a["kind"] == 5:
            wanted.append((f"action {a['label']!r}", "switch", a["params"][0]))
    out, bad = [f"== {mission} ({env})"], 0
    for who, kind, sid in wanted:
        found = (switches if kind == "switch" else volumes).get(sid, [])
        if not found:
            bad = 1
        out.append(f"  {who}: {kind} {sid} " + (f"OK, {len(found)} node(s)" if found else "MISSING"))
    if not wanted:
        out.append("  no structure or volume ids")
    return out, bad


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--check"]:
        if len(args) != 3:
            print("usage: dpc_tool.py --check Mission.mis path/to/structs", file=sys.stderr)
            return 2
        lines, status = check(args[1], args[2])
        print("\n".join(lines))
        return status
    show_ids = "--ids" in args
    paths = [a for a in args if a != "--ids"]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    for p in paths:
        try:
            d = Dpc(Path(p).read_bytes())
        except (ValueError, struct.error) as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        print("\n".join(summary(p, d) + (id_lines(d) if show_ids else [])))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
