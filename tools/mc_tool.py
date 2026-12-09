#!/usr/bin/env python3
"""Read .mc motion files, the marine animations in motion.ff.

    python tools/mc_tool.py path/to/mwalk1.mc [more.mc ...]      summary per file
    python tools/mc_tool.py --frames path/to/mwalk1.mc           every frame as CSV
    python tools/mc_tool.py --sets path/to/outwars.exe           the game's 30 motion sets

Layout, after the game's loader (motion_read_named, 0x415CD8 in outwars.exe):

  * a u32 frame count;
  * per frame, 19 vectors of three i16 and 2 padding bytes (always F7 BF,
    leftover memory from the Windows 95 tool that wrote them).

Vector 0 is the root's position. The game subtracts 578.56 from its y as it
loads, truncating toward zero. Vectors 1-18 are rotations in 4096ths of a
turn. The one .prn file in motion.ff is the source of fwait7.mc: the motion
part of a BioVision file, 57 numbers a frame, the root's position and then 18
rotations in degrees, each given as Z, X, Y. Each .mc rotation is
(-X, -Y, -Z) of the .prn's, and the root's height is 21.3 times the .prn's.
Which model node each rotation drives is not known yet.

Standard library only; read-only.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

VECTORS = 19
ROOT_Y_OFFSET = -578.56       # added to the root's y on load (the double at 0x520690)


class Motion:
    def __init__(self, data: bytes):
        if len(data) < 4:
            raise ValueError("too short for a .mc file")
        self.frame_count = struct.unpack_from("<I", data, 0)[0]
        expected = 4 + self.frame_count * VECTORS * 8
        if len(data) < expected:
            raise ValueError(f"{self.frame_count} frames need {expected} bytes, the file has {len(data)}")
        # The game reads only the frames the count names; fstand2.mc carries one more.
        self.extra_bytes = len(data) - expected
        self.frames = []
        for f in range(self.frame_count):
            base = 4 + f * VECTORS * 8
            self.frames.append([struct.unpack_from("<3h", data, base + 8 * i) for i in range(VECTORS)])

    def root(self, f: int) -> tuple[int, int, int]:
        """The root's position in frame f, as the game holds it after loading."""
        x, y, z = self.frames[f][0]
        return x, int(y + ROOT_Y_OFFSET), z

    def degrees(self, f: int, channel: int) -> tuple[float, float, float]:
        """Rotation channel 1-18 of frame f, in degrees."""
        return tuple(v * 360 / 4096 for v in self.frames[f][channel])


def motion_sets(exe: bytes) -> list[tuple[str, str]]:
    """The 30 (male, female) motion names from the GOG 1.0 exe's tables at 0x5278E0 and 0x527958."""
    import pefile                                            # only needed here
    pe = pefile.PE(data=exe)
    image_base = pe.OPTIONAL_HEADER.ImageBase

    def string_at(va: int) -> str:
        raw = pe.get_data(va - image_base, 64)
        return raw[:raw.index(b"\0")].decode("latin-1").replace("motion\\", "")

    tables = [struct.unpack_from("<30I", pe.get_data(t - image_base, 120)) for t in (0x5278E0, 0x527958)]
    return [(string_at(m), string_at(f)) for m, f in zip(*tables)]


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--sets"] and len(args) == 2:
        for i, (male, female) in enumerate(motion_sets(Path(args[1]).read_bytes())):
            print(f"  {i:2d}  {male:12s} {female}")
        return 0
    if args[:1] == ["--frames"] and len(args) == 2:
        m = Motion(Path(args[1]).read_bytes())
        print("frame,root_x,root_y,root_z," + ",".join(f"r{c}_x,r{c}_y,r{c}_z" for c in range(1, VECTORS)))
        for f in range(m.frame_count):
            cells = list(m.root(f)) + [v for c in range(1, VECTORS) for v in m.frames[f][c]]
            print(f"{f}," + ",".join(str(v) for v in cells))
        return 0
    if not args or args[0].startswith("--"):
        print(__doc__)
        return 2
    status = 0
    for p in args:
        try:
            m = Motion(Path(p).read_bytes())
        except (ValueError, struct.error) as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        ys = [m.root(f)[1] for f in range(m.frame_count)]
        moves = any(m.frames[f][0][0] or m.frames[f][0][2] for f in range(m.frame_count))
        extra = f", {m.extra_bytes} bytes after the last frame" if m.extra_bytes else ""
        print(f"{Path(p).name}: {m.frame_count} frames, root height {min(ys)} to {max(ys)}"
              + (", root moves sideways" if moves else "") + extra)
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
