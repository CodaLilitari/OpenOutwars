#!/usr/bin/env python3
"""Read .tpc texture files, the companions of the .dpc model databases.

    python tools/tpc_tool.py path/to/rag01.tpc [more.tpc ...]    summary per file
    python tools/tpc_tool.py --list path/to/rag01.tpc            one line per texture
    python tools/tpc_tool.py --png outdir path/to/rag01.tpc      every texture as a PNG

The layout follows the game's loader (sub_4D3BE8 in outwars.exe), which adds
a file's textures to a table of 512 (0x30-byte entries at 0x12888F8):

  * +0x00 magic "TCPM", +0x04 version 0x43, +0x08 the same Unix timestamp as
    the paired .dpc, +0x0C the number of textures;
  * then one record per texture: a u32 byte count of the rest of the record
    (the next record starts after it, rounded down to 4), then a PlayStation
    TIM image whose flags word SingleTrac extended.

The TIM image: u32 id 0x10; u32 flags; then either a palette block (flag
bit 3) or a u32 index of the texture in the same file whose palette this
one shares; then the image block. A block is a u32 length (counting the
length itself), u16 x and y (always 0 here), u16 width in 16-bit units and
u16 height, then the data. Every shipped texture has 8 bits per pixel (flag
bits 0-1 = 1), so the image is width x 2 pixels wide, one palette index per
pixel, row by row; the palette is 256 colours of 16 bits.

Colours keep red in bits 10-14, green in 5-9 and blue in 0-4, unlike the
PlayStation's order: sub_4E813C turns a texel into a 0x00RRGGBB colour from
those bits, and the renderer blends that with the fog colour, whose bits
16-23 the game fills from the mission's fog red (sub_4E7DF0).

Flag bits above the TIM's own:
  0x10  palette index 255 is see-through, for the software renderer and on
        a card (sub_5081B4). It has colour 0x0000 in all of the 5,462 flagged
        textures. In 46 of them other dots have that colour too, and those
        are black. The game's other .tpc loader (sub_48D3A8) sets the same
        table field by looking for the colour.
  0x20  not understood: the loader counts these textures (0x128E8FC) and
        treats their palettes differently.
  0x40  a guess: left at full size by the texture-memory pass (sub_4D4024).
  0x80  drawn without filtering: the Direct3D path sets the magnification
        and minification filters to nearest for it (sub_4F0D8C).

A .dpc polygon names a texture by its index in the paired .tpc; the game
adds the file's first table slot to that index when it loads (sub_4DD9C0).

Standard library only; read-only. PNG output uses zlib.
"""
from __future__ import annotations

import struct
import sys
import zlib
from pathlib import Path

SEE_THROUGH, FLAG_20, FULL_SIZE, NO_FILTER = 0x10, 0x20, 0x40, 0x80
FLAG_NAMES = {SEE_THROUGH: "see-through", FLAG_20: "0x20", FULL_SIZE: "0x40", NO_FILTER: "unfiltered"}


class Texture:
    def __init__(self, index: int, offset: int, flags: int, palette_owner: int,
                 palette_at: int | None, width: int, height: int, pixels_at: int):
        self.index, self.offset, self.flags = index, offset, flags
        self.palette_owner = palette_owner      # the texture whose palette this one uses
        self.palette_at = palette_at            # file offset of its own palette, if it has one
        self.width, self.height, self.pixels_at = width, height, pixels_at


class Tpc:
    def __init__(self, data: bytes):
        if data[:4] != b"TCPM":
            raise ValueError("not a .tpc file (no TCPM magic)")
        self.data = data
        self.version, self.timestamp, count = struct.unpack_from("<III", data, 4)
        if self.version != 0x43:
            raise ValueError(f"unknown .tpc version {self.version:#x}")
        self.textures: list[Texture] = []
        o = 0x10
        for i in range(count):
            size, tim_id, flags = struct.unpack_from("<III", data, o)
            if tim_id != 0x10:
                raise ValueError(f"texture {i} at {o:#x}: TIM id {tim_id:#x}, not 0x10")
            if flags & 3 != 1:
                raise ValueError(f"texture {i} at {o:#x}: {flags & 3} is not the 8-bit pixel mode")
            q = o + 0xC
            if flags & 8:
                length, _x, _y, colours, rows = struct.unpack_from("<IHHHH", data, q)
                if colours * rows < 256:
                    raise ValueError(f"texture {i} at {o:#x}: palette of {colours * rows} colours")
                palette_at, owner = q + 12, i
                q += length
            else:
                palette_at, owner = None, struct.unpack_from("<I", data, q)[0]
                q += 4
            length, _x, _y, width, height = struct.unpack_from("<IHHHH", data, q)
            if length != 12 + width * 2 * height:
                raise ValueError(f"texture {i} at {o:#x}: image block of {length} bytes")
            self.textures.append(Texture(i, o, flags, owner, palette_at, width * 2, height, q + 12))
            o += 4 + (size & ~3)
        if o != len(data):
            raise ValueError(f"records end at {o:#x}, the file at {len(data):#x}")
        for t in self.textures:
            owner = self.textures[t.palette_owner] if t.palette_owner < count else None
            if owner is None or owner.palette_at is None:
                raise ValueError(f"texture {t.index}: palette owner {t.palette_owner} has no palette")

    def palette(self, i: int) -> list[int]:
        t = self.textures[self.textures[i].palette_owner]
        return list(struct.unpack_from("<256H", self.data, t.palette_at))

    def rgba(self, i: int) -> bytes:
        """The texture as width x height RGBA bytes, top row first."""
        t = self.textures[i]
        clear = bool(t.flags & SEE_THROUGH)
        lut = []
        for index, c in enumerate(self.palette(i)):
            r, g, b = (c >> 10) & 31, (c >> 5) & 31, c & 31
            lut.append(bytes((r * 255 // 31, g * 255 // 31, b * 255 // 31, 0 if clear and index == 255 else 255)))
        pixels = self.data[t.pixels_at:t.pixels_at + t.width * t.height]
        return b"".join(lut[p] for p in pixels)


def write_png(path: str | Path, width: int, height: int, rgba: bytes) -> None:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    row = width * 4
    raw = b"".join(b"\0" + rgba[y * row:(y + 1) * row] for y in range(height))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n"
                           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def flag_names(flags: int) -> str:
    return ",".join(name for bit, name in FLAG_NAMES.items() if flags & bit) or "-"


def summary(path: str, t: Tpc) -> list[str]:
    import collections
    import datetime
    when = datetime.datetime.fromtimestamp(t.timestamp, datetime.timezone.utc)
    sizes = collections.Counter(f"{x.width}x{x.height}" for x in t.textures)
    own = sum(1 for x in t.textures if x.palette_at is not None)
    return [f"== {path}",
            f"  built {when:%Y-%m-%d %H:%M} UTC, {len(t.textures)} texture{'' if len(t.textures) == 1 else 's'}, "
            f"{own} with their own palette",
            "  sizes: " + ", ".join(f"{s} x{n}" for s, n in sizes.most_common())]


def list_lines(t: Tpc) -> list[str]:
    out = []
    for x in t.textures:
        pal = "own palette" if x.palette_at is not None else f"palette of {x.palette_owner}"
        out.append(f"  {x.index:3d}  {x.width:3d}x{x.height:<3d}  flags {x.flags:#04x} "
                   f"({flag_names(x.flags)}), {pal}")
    return out


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args[:1] == ["--png"]:
        if len(args) != 3:
            print("usage: tpc_tool.py --png outdir path/to/file.tpc", file=sys.stderr)
            return 2
        out = Path(args[1])
        out.mkdir(parents=True, exist_ok=True)
        t = Tpc(Path(args[2]).read_bytes())
        stem = Path(args[2]).stem.lower()
        for x in t.textures:
            write_png(out / f"{stem}_t{x.index:03d}.png", x.width, x.height, t.rgba(x.index))
        print(f"wrote {len(t.textures)} PNGs to {out}")
        return 0
    show = "--list" in args
    paths = [a for a in args if a != "--list"]
    if not paths:
        print(__doc__)
        return 2
    status = 0
    for p in paths:
        try:
            t = Tpc(Path(p).read_bytes())
        except (ValueError, struct.error) as e:
            print(f"{p}: ERROR {e}", file=sys.stderr)
            status = 1
            continue
        print("\n".join(summary(p, t) + (list_lines(t) if show else [])))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
