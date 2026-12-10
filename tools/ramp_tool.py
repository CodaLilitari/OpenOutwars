#!/usr/bin/env python3
"""Decode Outwars ramp (.RPC) and group (.GPC) files from STRUCTS\\.

    python tools/ramp_tool.py path/to/structs/rag01      summary (reads rag01.rpc and rag01.gpc)
    python tools/ramp_tool.py --json path/to/structs/rag01

The game's own error messages name the formats: "isn't a valid ramp file" for
.RPC and "isn't a valid group file" for .GPC. world_load_ramps (0x4EC994 in the
GOG exe) reads both into the world struct that 0x656B48 points to:

  * ramps: 40 bytes each, at most 1000, at +0x0000; count at +0xB540
  * groups: 32 bytes each, at most 200, at +0x9C40; count at +0xB548

Both files have a 20-byte header: "CPMR" or "CPMG", then 'C' and three zero
bytes (the game checks this as version 0x43), a u32 Unix timestamp, a u32
that is 5 in every shipped file, and the u32 record count.

The consumers are world_group_at (0x4EC14C) and world_ground_at (0x4EBFEC):
a point's ground height is its group's base height plus the highest ramp
surface under it. A ramp is a rectangle, triangle or annular sector in its
own frame (direction and spans at +0x06/+0x02, corner heights at +0x10,
bilinear when byte +0x01 is set); a group is an axis-aligned (optionally
rotated, optionally end-cut or triangular) run of ramps [first, last] with
its own base height at +0x08, 32000 lower when the +0x1D byte is clear - as
it is in every shipped group, which are also all unrotated rectangles.
Across the 34 shipped pairs the groups tile the ramps exactly. Standard
library only; read-only.
"""
from __future__ import annotations

import json
import math
import struct
import sys
from pathlib import Path

HEADER = struct.Struct("<4s4sIII")
RAMP = struct.Struct("<BB2h2h3h4i2i")      # 40 bytes
GROUP = struct.Struct("<5iHHHHI")          # 32 bytes


def read(path: Path, magic: bytes, size: int, limit: int) -> tuple[dict, bytes]:
    data = path.read_bytes()
    m, ver, ts, five, count = HEADER.unpack_from(data)
    if m != magic or ver != b"C\0\0\0":
        raise ValueError(f"{path.name}: not a {magic.decode()}C file")
    if count > limit:
        raise ValueError(f"{path.name}: {count} records, the game allows {limit}")
    if len(data) != HEADER.size + count * size:
        raise ValueError(f"{path.name}: size {len(data)} does not fit {count} records")
    return {"timestamp": ts, "field_0c": five, "count": count}, data


def parse(base: Path) -> dict:
    rhead, rdata = read(base.with_suffix(".rpc"), b"CPMR", RAMP.size, 1000)
    ghead, gdata = read(base.with_suffix(".gpc"), b"CPMG", GROUP.size, 200)
    ramps = []
    for i in range(rhead["count"]):
        v = RAMP.unpack_from(rdata, HEADER.size + i * RAMP.size)
        ramps.append({"shape": v[0], "bilinear": v[1], "span": list(v[2:4]), "dir": list(v[4:6]),
                      "normal": list(v[6:9]), "heights": list(v[9:13]), "pos": list(v[13:15])})
    groups = []
    for i in range(ghead["count"]):
        v = GROUP.unpack_from(gdata, HEADER.size + i * GROUP.size)
        groups.append({"origin": list(v[0:2]), "base_height": v[2], "size": list(v[3:5]),
                       "rotation_sin_cos": [v[5], v[6]],
                       "first": v[7], "last": v[8], "flags_1c": v[9]})
    runs = sorted((g["first"], g["last"]) for g in groups)
    tiled = bool(runs) and runs[0][0] == 0 and runs[-1][1] == len(ramps) - 1 and all(
        runs[i][1] + 1 == runs[i + 1][0] for i in range(len(runs) - 1))
    unit = sum(1 for r in ramps
               if abs(math.hypot(*r["dir"]) - 4096) < 4
               and abs(math.sqrt(sum(c * c for c in r["normal"])) - 4096) < 4)
    return {"ramp_file": rhead, "group_file": ghead, "same_timestamp": rhead["timestamp"] == ghead["timestamp"],
            "groups_tile_ramps": tiled, "ramps_with_unit_vectors": unit,
            "ramps": ramps, "groups": groups}


def main(argv: list[str]) -> int:
    args = argv[1:]
    as_json = "--json" in args
    paths = [Path(a) for a in args if a != "--json"]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    for base in paths:
        base = base.with_suffix("")
        try:
            w = parse(base)
        except (OSError, ValueError) as e:
            print(f"{base}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        if as_json:
            json.dump(w, sys.stdout, indent=1)
            print()
            continue
        ok = w["groups_tile_ramps"] and w["ramps_with_unit_vectors"] == len(w["ramps"])
        status |= 0 if ok else 1
        print(f"{base.name}: {len(w['ramps'])} ramps in {len(w['groups'])} groups; "
              f"groups tile ramps: {w['groups_tile_ramps']}; "
              f"unit vectors: {w['ramps_with_unit_vectors']}/{len(w['ramps'])}; "
              f"same timestamp: {w['same_timestamp']}")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
