#!/usr/bin/env python3
"""Reference values for test_picture_parts.c, using GOG 1.0 and Unicorn 2.x.

    python tools/emulate_picture_parts.py GAME_DIR > picture_parts_golden.h

Only the executable and its sine table are read. All colours, positions and
motions are synthetic. The C checks run without either file or an emulator.
"""
from __future__ import annotations

import argparse
import struct
from pathlib import Path

import emulate_unit_load as eul
from emulate_marines import mix


def palette(emu: eul.Emu) -> list[int]:
    """Convert a made-up 555 palette to 32 lists in the 565 display mode."""
    src, dst = emu.alloc(512), emu.alloc(32 * 512)
    emu.mu.mem_write(0x1353045, b"\1")
    raw = [(i * 4051) & 0x7FFF for i in range(256)]
    emu.mu.mem_write(src, struct.pack("<256H", *raw))
    thick = struct.unpack("<3I", struct.pack("<3f", 0.75, 1.25, 2.5))
    emu.call(0x4FE838, src, dst, 32, 256, stack=(0x3259BC, 0, *thick, 1))
    return [mix(*struct.unpack("<256H", emu.mu.mem_read(dst + i * 512, 512))) for i in range(32)]


def clouds(emu: eul.Emu) -> list[int]:
    """Exercise rising, growing, cycling and fading pictures, including a reused slot."""
    pool, rows, lamps = 0x6488F8, 0x649BB8, 0x1329050
    point = emu.alloc(12)
    emu.mu.mem_write(point, struct.pack("<3i", -501, 71, 7281))
    for kind, count, loops in ((2, 9, 0), (13, 3, 6), (18, 2, 6), (22, 3, 4)):
        row = rows + 24 * kind
        emu.w32(row + 4, loops)
        emu.mu.mem_write(row + 13, bytes((count, 6)))
        emu.mu.mem_write(row + 22, b"\1")
    emu.call(0x431E54, point, 760, 2, 91)
    vel = emu.alloc(12)
    emu.w32(vel + 8, -7)
    smoke = emu.call(0x431E0C, point, vel, 375, 13)
    emu.mu.mem_write(smoke + 6, struct.pack("<h", 3))
    emu.call(0x431EC8, point, 200, 18)
    emu.call(0x431EC8, point, 100, 22)
    hashes = []
    for frame in range(40):
        if frame == 18:
            emu.call(0x431E54, point, 335, 2, 37)
        emu.call(0x431F88, (0, 1, 2, 3, 6, 4, 12, 7)[frame % 8])
        values = []
        for i in range(100):
            at = pool + i * 0x30
            if not emu.mu.mem_read(at, 1)[0]:
                continue
            data = emu.mu.mem_read(at, 0x30)
            lamp = emu.r32(at + 0x2C)
            values.extend((i, (emu.r32(at + 12) - rows) // 24, *struct.unpack_from("<Hh3B", data, 4)))
            values.extend((*struct.unpack_from("<6i", data, 16), (lamp - lamps) // 0x7C if lamp else -1))
        for i in range(16):
            at = lamps + i * 0x7C
            if emu.r32(at + 4):
                values.extend((i, emu.i32(at + 0x44), emu.i32(at + 0x48)))
        hashes.append(mix(*values))
    return hashes


def bolts(emu: eul.Emu) -> list[int]:
    """A straight, a slack and a noisy bolt across two complete phase cycles."""
    at, dest = emu.alloc(3 * 0xEC), emu.alloc(12)
    for i in range(3):
        bolt = at + i * 0xEC
        emu.w32(bolt, 1)
        emu.w32(bolt + 0xD4, int(i == 1))
        emu.w32(bolt + 0xD8, int(i == 2))
        emu.w32(bolt + 0xDC, dest)
        emu.mu.mem_write(bolt + 0xE0, struct.pack("<3i", 333, -811, 102))
    emu.seed = 0x763519DB
    hashes = []
    for frame in range(32):
        delta = frame * (frame - 17)
        emu.mu.mem_write(dest, struct.pack("<3i", 333 + 37 * delta, -811 - delta, 102 - 7 * delta))
        emu.call(0x4385C4, at, 3)
        values = [emu.seed]
        for i in range(3):
            values.extend(struct.unpack("<52i", emu.mu.mem_read(at + i * 0xEC + 4, 208)))
        hashes.append(mix(*values))
    return hashes


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    args = parser.parse_args()
    emu = eul.Emu(eul.checked_exe(args.game_dir))
    print("/* tools/emulate_picture_parts.py, GOG 1.0. Synthetic inputs only. */")
    for case in (palette, clouds, bolts):
        values = case(emu)
        print(f"static const uint32_t expected_{case.__name__}[] = {{")
        for i in range(0, len(values), 6):
            print("    " + ", ".join(f"0x{x:08X}u" for x in values[i:i + 6]) + ",")
        print("};")


if __name__ == "__main__":
    main()
