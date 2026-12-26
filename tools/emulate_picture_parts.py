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


def meshes(emu: eul.Emu) -> list[int]:
    """Project coloured and textured faces through the 640 x 404 software view."""
    from emulate_projectiles import stub

    owner, pose, seen, mesh = emu.alloc(0x180), emu.alloc(48), emu.alloc(32), emu.alloc(512)
    renderer, heads, packets = emu.alloc(0x8010), emu.alloc(4096 * 4), emu.alloc(16384)
    emu.w32(renderer, heads)
    # Software projection and frame constants for the identity view.
    emu.w32(0x12D7334, 0)
    emu.w32(0x12D6DA4, 5849)
    emu.w32(0x12D6DAC, 9420)
    emu.mu.mem_write(0x1353045, b"\1")
    emu.mu.mem_write(0xF8D350, struct.pack("<4f", 10752, 6976, 10239.5, 6463.5))
    emu.mu.mem_write(0x52D1D8, struct.pack("<f", 750.0))
    emu.mu.mem_write(0x52D414, struct.pack("<f", 680.0))
    emu.w32(0x52D1EC, 101)
    emu.w32(0x52D1DC, 0)
    emu.w32(0x52D2A0, 0)
    emu.w32(0x52D2AC, 0x345789)
    emu.w32(0x12888F8, emu.alloc(64 * 64))
    emu.w32(0x1288904, emu.alloc(512))
    emu.w32(0x1288908, 1)
    stub(emu, 0x4CC318, 1313131)  # freeze the water angles
    emu.mu.mem_write(pose, struct.pack("<9i", 4096, 0, 0, 0, 4096, 0, 0, 0, 4096))
    vertices = [(-790, -450, -17), (681, -529, 82), (731, 699, 143), (-591, 438, 44)]
    for i, point in enumerate(vertices):
        emu.mu.mem_write(mesh + 64 + 8 * i, struct.pack("<3h", *point))
    emu.mu.mem_write(mesh, struct.pack("<5I", 0, mesh + 64, 4, mesh + 96, 3))
    for i, (count, tex, normal) in enumerate(((3, 0, -4096), (4, 4, -4096), (3, 0, 4096))):
        poly = mesh + 96 + 48 * i
        emu.mu.mem_write(poly, struct.pack("<3Bx4H3hBBII", tex, 1, 12, 0, 1, 2, 3, 0, 0, normal, count, 16,
                                          0x306 if tex else 4, 0x2062A514))
        emu.mu.mem_write(poly + 28, struct.pack("<9H", 1, 0, 62, 0, 62, 63, 1, 63, 0x4000))
    result = []
    depths = (87, 414, 753, 1181, 9834, 23995, 26012, 1300, 710, 21865, 103, 4055, 610, 21835,
              5016, 5017, 5018, 7516, 7517, 7518)
    for n, z in enumerate(depths):
        # Closest corner is z - 17. Sample just below, at and just
        # above both texture cutoffs (0x4D593D).
        if n >= 14:
            emu.w32(0x52D1DC, 1)
            emu.mu.mem_write(0x52D1E0, struct.pack("<f", 5000 if n < 17 else 7500))
            emu.mu.mem_write(0x52D1D8, struct.pack("<f", 9000))
            emu.mu.mem_write(0x52D414, struct.pack("<f", 16000))
            emu.mu.mem_write(emu.r32(0x12888F8) + 0x62, bytes([9]))
            emu.mu.mem_write(emu.r32(0x1288904) + 18, struct.pack("<H", 0x75D4))
        emu.w32(mesh, (0x1C84 if 8 <= n < 12 else 0x1C89 if 12 <= n < 14 else 0) << 16)
        emu.w32(0x52D410, n & 1)
        emu.mu.mem_write(seen, struct.pack("<I4iI", mesh, 70, -33, z, 5 if n < 14 else 0, owner))
        emu.w32(renderer + 0x8008, packets)
        emu.call(0x4F31A8, renderer, 4096)
        emu.call(0x4D4EA4, renderer, seen, 1, pose, (0,))
        # Each chain ends at the following head. Hash packet fields,
        # excluding pointers and the draw routine selector bit.
        links = struct.unpack("<4096I", emu.mu.mem_read(heads, 4096 * 4))
        values = []
        for depth, p in enumerate(links[:-1]):
            seen_at_depth = set()
            while p != heads + 4 * (depth + 1):
                if not packets <= p < packets + 16384 or p in seen_at_depth:
                    raise ValueError(f"bad bucket {depth} link {p:#x}")
                seen_at_depth.add(p)
                flags, count, kind = struct.unpack("<HBB", emu.mu.mem_read(p + 4, 4))
                values.extend((depth, flags, count, kind & 0xFD))
                if kind & 0xFD == 0xA0:
                    values.extend((emu.r32(p + 12) & 511, emu.r32(p + 16)))
                    values.extend(struct.unpack("<4I", emu.mu.mem_read(p + 0x68, 16)))
                    for offset in (0x4C, 0x14, 0x30):
                        for field in (0, 1, 6):
                            values.append(emu.r32(p + offset + 4 * field))
                    xy = p + 0x78
                elif kind & 0xFD == 0xB0:
                    xy = p + 8
                else:
                    raise ValueError(f"unexpected polygon {kind:#x}")
                coords = struct.unpack(f"<{2 * count}i", emu.mu.mem_read(xy, 8 * count))
                values.extend(coords)
                p = emu.r32(p)
        result.append(mix(*values))
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    args = parser.parse_args()
    emu = eul.Emu(eul.checked_exe(args.game_dir))
    print("/* tools/emulate_picture_parts.py, GOG 1.0. Synthetic inputs only. */")
    for case in (palette, clouds, bolts, meshes):
        values = case(emu)
        print(f"static const uint32_t expected_{case.__name__}[] = {{")
        for i in range(0, len(values), 6):
            print("    " + ", ".join(f"0x{x:08X}u" for x in values[i:i + 6]) + ",")
        print("};")


if __name__ == "__main__":
    main()
