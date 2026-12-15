"""Offline tests for tools/unit_class_map.py on synthetic code."""
from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import unit_class_map as ucm  # noqa: E402

BASE = 0x1000
REGION = (0x1000, 0x1040)
JOIN = 0x1300


class FakeImage(ucm.Image):
    """An image made of one code blob at BASE plus a vtable area."""

    def __init__(self, code: bytes, data: dict[int, bytes]) -> None:
        self.code = code + b"\x90" * 32
        self.extra = data

    def raw(self, va: int, n: int) -> bytes:
        for start, blob in self.extra.items():
            if start <= va < start + len(blob):
                return blob[va - start:va - start + n]
        off = va - BASE
        if not 0 <= off < len(self.code):
            raise ValueError(f"{va:#x} is not in the image")
        return self.code[off:off + n]


class Asm:
    def __init__(self) -> None:
        self.buf = bytearray()
        self.fix: list[tuple[int, str, str]] = []
        self.labels: dict[str, int] = {}

    def here(self) -> int:
        return BASE + len(self.buf)

    def label(self, name: str) -> None:
        self.labels[name] = self.here()

    def raw(self, b: bytes) -> None:
        self.buf += b

    def rel32(self, op: bytes, target: str | int) -> None:
        self.buf += op
        self.fix.append((len(self.buf), "rel32", target))
        self.buf += b"\0\0\0\0"

    def at(self, va: int) -> None:
        self.buf += b"\x90" * (va - self.here())

    def done(self) -> bytes:
        for pos, _kind, target in self.fix:
            t = self.labels[target] if isinstance(target, str) else target
            struct.pack_into("<i", self.buf, pos, t - (BASE + pos + 4))
        return bytes(self.buf)


def build() -> tuple[FakeImage, dict[str, int]]:
    a = Asm()
    # compare tree at BASE (the region): <0x64 default, ==0x64 A, ==0x200 B
    a.raw(b"\x83\xF8\x64")              # cmp eax, 0x64
    a.rel32(b"\x0F\x82", "default")     # jb
    a.rel32(b"\x0F\x84", "A")           # je
    a.raw(b"\x3D\x00\x02\x00\x00")      # cmp eax, 0x200
    a.rel32(b"\x0F\x84", "B")           # je
    a.rel32(b"\xE9", "default")         # jmp
    a.at(0x1100)
    a.label("A")                        # block A: the block stores its own vtable
    a.raw(b"\xB8\x40\x00\x00\x00")      # mov eax, 0x40
    a.rel32(b"\xE8", ucm.ALLOC)
    a.raw(b"\x85\xC0\x74\x0C")          # test eax, eax; je +12
    a.rel32(b"\xE8", "ctor_a")
    a.raw(b"\xC7\x40\x3C\x00\x50\x00\x00")  # mov [eax+0x3c], 0x5000
    a.rel32(b"\xE9", JOIN)
    a.label("B")                        # block B: the constructor stores it
    a.raw(b"\xB8\x80\x00\x00\x00")      # mov eax, 0x80
    a.rel32(b"\xE8", ucm.ALLOC)
    a.rel32(b"\xE8", "ctor_b")
    a.rel32(b"\xE9", JOIN)
    a.label("default")
    a.raw(b"\xB8\x10\x00\x00\x00")      # mov eax, 0x10
    a.rel32(b"\xE8", ucm.ALLOC)
    a.rel32(b"\xE9", JOIN)
    a.at(0x1200)
    a.label("ctor_a")
    a.raw(b"\x05\x10\x00\x00\x00")      # add eax, 0x10
    a.raw(b"\xC7\x40\x2C\x00\x60\x00\x00")  # mov [eax+0x2c], 0x6000 (object +0x3C)
    a.raw(b"\x2D\x10\x00\x00\x00")      # sub eax, 0x10
    a.raw(b"\xC3")
    a.label("ctor_b")
    a.raw(b"\x83\xC0\x20")              # add eax, 0x20
    a.raw(b"\xC7\x40\x1C\x00\x70\x00\x00")  # mov [eax+0x1c], 0x7000 (object +0x3C)
    a.raw(b"\x83\xE8\x20")              # sub eax, 0x20
    a.raw(b"\xC3")
    a.at(JOIN)
    a.raw(b"\xC3")
    return FakeImage(a.done(), {}), a.labels


class TestUnitClassMap(unittest.TestCase):
    def setUp(self) -> None:
        self.img, self.labels = build()

    def test_compare_tree(self) -> None:
        blk = lambda t: ucm.factory_block(self.img, t, BASE, REGION)  # noqa: E731
        self.assertEqual(blk(0x64), self.labels["A"])
        self.assertEqual(blk(0x200), self.labels["B"])
        self.assertEqual(blk(0x10), self.labels["default"])
        self.assertEqual(blk(0x300), self.labels["default"])

    def test_vtable_from_block_or_constructor(self) -> None:
        size, ctor, vt = ucm.stored_vtable(self.img, self.labels["A"], stop_at=JOIN)
        self.assertEqual((size, ctor, vt), (0x40, self.labels["ctor_a"], 0x5000))
        size, ctor, vt = ucm.stored_vtable(self.img, self.labels["B"], stop_at=JOIN)
        self.assertEqual((size, ctor, vt), (0x80, self.labels["ctor_b"], 0x7000))
        size, ctor, vt = ucm.stored_vtable(self.img, self.labels["default"], stop_at=JOIN)
        self.assertEqual((size, ctor, vt), (0x10, None, None))


if __name__ == "__main__":
    unittest.main()
