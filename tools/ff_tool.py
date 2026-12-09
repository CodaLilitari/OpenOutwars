#!/usr/bin/env python3
"""List or extract Outwars .ff archives (units.ff, motion.ff, shelldb/*.ff).

    python tools/ff_tool.py list    path/to/units.ff
    python tools/ff_tool.py extract path/to/units.ff OUTDIR

Format, as read by ff_open (0x4CD344) and ff_open_entry (0x4CD5E8) in the GOG exe:

    u32 count                      number of table entries, including a final sentinel
    count x { u32 offset;          absolute offset of the entry's data
              char name[40]; }     zero-padded; entries sorted case-insensitively by name
    data...

The last entry is a sentinel with an empty name whose offset equals the file size,
so each entry's size is the next entry's offset minus its own.

Standard library only. Never modifies the archive; extract writes copies to OUTDIR.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

ENTRY = struct.Struct("<I40s")


def read_table(data: bytes) -> list[tuple[str, int, int]]:
    if len(data) < 4:
        raise ValueError("too small to be an .ff archive")
    count = struct.unpack_from("<I", data, 0)[0]
    table_end = 4 + ENTRY.size * count
    if count < 1 or table_end > len(data):
        raise ValueError(f"implausible entry count {count}")
    raw = [ENTRY.unpack_from(data, 4 + ENTRY.size * i) for i in range(count)]
    entries = []
    for i, (offset, name) in enumerate(raw[:-1]):
        end = raw[i + 1][0]
        if not (table_end <= offset <= end <= len(data)):
            raise ValueError(f"entry {i} has bad bounds {offset}..{end}")
        entries.append((name.split(b"\0", 1)[0].decode("latin-1"), offset, end - offset))
    sentinel_offset, sentinel_name = raw[-1]
    if sentinel_name.strip(b"\0") or sentinel_offset != len(data):
        print("warning: last entry is not the expected sentinel", file=sys.stderr)
    return entries


def main(argv: list[str]) -> int:
    if len(argv) < 3 or argv[1] not in ("list", "extract") or (argv[1] == "extract" and len(argv) < 4):
        print(__doc__)
        return 2
    path = Path(argv[2])
    data = path.read_bytes()
    entries = read_table(data)
    if argv[1] == "list":
        for name, offset, size in entries:
            print(f"{offset:10d} {size:10d}  {name}")
        print(f"{len(entries)} entries, {len(data)} bytes")
        return 0
    out = Path(argv[3])
    out.mkdir(parents=True, exist_ok=True)
    for name, offset, size in entries:
        target = out / Path(name).name  # names are flat; never allow path components
        target.write_bytes(data[offset:offset + size])
    print(f"extracted {len(entries)} entries to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
