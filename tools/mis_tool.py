#!/usr/bin/env python3
"""Dump the decoded header of Outwars .mis mission files.

    python tools/mis_tool.py path/to/Rag01.MIS [more.mis ...]

The layout follows mission_load (0x482C30 in the GOG exe), which walks the
file with a byte pointer. Only the fields decoded so far are read; the rest of
the file is reported as "undecoded". Strings are Pascal-style: a length byte,
then that many bytes. Standard library only; read-only.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path


class Reader:
    def __init__(self, data: bytes):
        self.data, self.pos = data, 0

    def take(self, n: int) -> bytes:
        if self.pos + n > len(self.data):
            raise ValueError(f"read past end at {self.pos:#x}")
        b = self.data[self.pos:self.pos + n]
        self.pos += n
        return b

    def u8(self) -> int:
        return self.take(1)[0]

    def u16(self) -> int:
        return struct.unpack("<H", self.take(2))[0]

    def i32(self) -> int:
        return struct.unpack("<i", self.take(4))[0]

    def pstr(self) -> str:
        return self.take(self.u8()).decode("latin-1")


def parse(data: bytes) -> dict:
    r = Reader(data)
    m: dict = {}
    m["version"] = r.pstr()                       # "Mission Builder v1.8" or "v1.9"
    if m["version"] not in ("Mission Builder v1.8", "Mission Builder v1.9"):
        raise ValueError(f"unknown header {m['version']!r}")
    m["title"] = r.pstr()                         # -> 0xA01988
    m["field_a01904"] = r.i32()
    m["string_a01908"] = r.pstr()
    m["field_a01a08"] = r.i32()
    m["field_a01a0c"] = r.i32()
    m["byte_a01a10"] = r.u8()
    m["field_a01a14"] = r.i32()
    m["arg_vec3"] = [r.i32() for _ in range(3)]   # caller's 3-int array (first argument)
    m["arg_int"] = r.i32()                        # caller's int (second argument)
    m["arg_vec5"] = [r.i32() for _ in range(5)]   # caller's 5-int array (third argument)
    m["structs_name"] = r.pstr()                  # e.g. "rag01.dpc"; extension stripped -> 0x9FF620
    m["structs_u16"] = r.u16()                    # skipped by the loader
    m["arg_int2"] = r.i32()                       # caller's int (fourth argument)
    m["skipped_12"] = r.take(12).hex()            # skipped by the loader
    count_a = r.i32()                             # -> 0x9FF75C
    m["list_a"] = [(r.pstr(), r.u16()) for _ in range(count_a)]   # names -> 0x9FF764 + i*0x12C
    count_b = r.i32()                             # -> 0x9FF760
    m["list_b"] = [(r.pstr(), r.u16()) for _ in range(count_b)]   # names -> 0xA000C4 + i*0x12C
    m["time_limit"] = r.i32()                     # -> 0xA03904; nonzero enables a timer (x 1,000,000)
    m["decoded_bytes"] = r.pos
    m["undecoded_bytes"] = len(data) - r.pos
    return m


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 2
    status = 0
    for p in argv[1:]:
        try:
            m = parse(Path(p).read_bytes())
        except ValueError as e:
            print(f"{p}: ERROR {e}")
            status = 1
            continue
        print(f"== {p}")
        for k, v in m.items():
            print(f"  {k}: {v}")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
