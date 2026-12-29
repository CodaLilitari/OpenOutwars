"""Synthetic software packets. No game data or emulator required."""
import hashlib
import re
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_polygons as pg  # noqa: E402


class PolygonTests(unittest.TestCase):
    @staticmethod
    def table(slot, key=1, lit=0, dots=b"\x12\x34", colour=123):
        palette = 0xA000
        data = {0x12888F8 + slot * 0x30: struct.pack("<6I", 0x9000, 2, 1, palette, key, lit),
                0x9000: dots, palette - (15 * 512 if lit else 0): bytes([colour]) * (31 * 512 if lit else 512)}

        def read(address, size):
            result = data[address]
            if len(result) != size:
                raise ValueError("wrong texture read")
            return result

        return pg.texture(read, slot)

    def test_identical_textures_need_no_first_match(self):
        a = self.table(10)
        self.assertEqual(a, self.table(34))
        self.assertNotEqual(a, self.table(34, key=0))
        self.assertNotEqual(a, self.table(34, lit=1))
        self.assertNotEqual(a, self.table(34, dots=b"\x34\x12"))
        self.assertNotEqual(a, self.table(34, colour=124))

    def test_bucket_order_and_colour(self):
        begin, a, b = 0x400, 0x9000, 0x9400

        def order(first, last, colour=2):
            heads = bytearray(4095 * 4)
            struct.pack_into("<I", heads, 3 * 4, first)
            data = {begin: heads}
            for address in (a, b):
                next_packet = last if address == first else begin + 4 * 4
                data[address] = struct.pack("<IHBB4i", next_packet, 1 if address == a else colour,
                                            2, 0xB2, 0, 0, 20, 20)
            return pg.buckets(lambda pos, size: data[pos][:size], begin)

        n, result = order(a, b)
        self.assertEqual(n, 2)
        expected = b"".join(struct.pack("<8I", 3, 2, 0, 0, 20, 20, 0, c) for c in (1, 2))
        self.assertEqual(result, hashlib.sha256(expected).hexdigest())
        self.assertNotEqual(order(b, a)[1], result)
        self.assertNotEqual(order(a, b, 3)[1], result)

    def test_perspective_fields_and_texture_alias(self):
        # The plane storage is transposed. U,V and reciprocal depth
        # always matter. X,Y,Z matter only for a lit polygon.
        data = bytearray(0x78 + 24)
        struct.pack_into("<IHBB", data, 0, 0, 1 | pg.DEEP, 3, 0xA0)
        struct.pack_into("<H", data, 12, 10)
        for row, base in enumerate((0x4C, 0x14, 0x30)):
            struct.pack_into("<7I", data, base, *[10 * i + row for i in range(7)])
        aliases = {10: self.table(10), 34: self.table(34)}

        def record():
            return pg.polygon(lambda address, size: data[:size], 0, 85, aliases)[1]

        first = record()
        self.assertEqual(struct.unpack("<9I", first[-36:]), (0, 1, 2, 10, 11, 12, 60, 61, 62))
        struct.pack_into("<H", data, 12, 34)
        data[0x4C + 8] += 1
        self.assertEqual(record(), first)
        struct.pack_into("<H", data, 4, 1 | pg.DEEP | pg.LAMP)
        lit = record()
        data[0x4C + 8] += 1
        self.assertNotEqual(record(), lit)
        self.assertNotEqual(lit, first)

    def test_affine_fog_and_invalid_corner_count(self):
        data = bytearray(0x48 + 24)
        struct.pack_into("<IHBB", data, 0, 0, 1, 3, 0x90)
        aliases = {0: self.table(0)}

        def record():
            return pg.polygon(lambda address, size: data[:size], 0, 1, aliases)[1]

        first = record()
        data[8] = 4
        self.assertEqual(record(), first)
        data[9] = 5
        self.assertNotEqual(record(), first)
        data[4] |= pg.CLEAR
        clear = record()
        data[9] = 0
        self.assertEqual(record(), clear)
        data[6] = 17
        with self.assertRaises(ValueError):
            record()

    def test_reference_schedule(self):
        data = (ROOT / "tests/phase4/polygons_golden.h").read_text(encoding="ascii")
        self.assertTrue(data.startswith(pg.header()))
        plays = re.findall(r'^    \{"(\w+)", (fight|wild), (\d+)u, (\d+)u,', data, re.MULTILINE)
        self.assertEqual(len(plays), 54)
        self.assertEqual(len({name for name, *_ in plays}), 27)
        self.assertEqual(len({(name, keys) for name, keys, *_ in plays}), 54)
        self.assertEqual(sum(int(n) for *_, n in plays), 12263)
        samples = re.findall(r'^        \{(\d+)u, \d+u, (\d+)u, "[0-9a-f]{64}", "[0-9a-f]{64}"\},$',
                             data, re.MULTILINE)
        self.assertEqual(len(samples), 183)
        self.assertEqual(sum(int(count) for _, count in samples), 43873)


if __name__ == "__main__":
    unittest.main()
