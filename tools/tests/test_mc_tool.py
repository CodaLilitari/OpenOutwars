import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from mc_tool import Motion, VECTORS, write_bvh


class BvhRotationTests(unittest.TestCase):
    def test_crossings_and_half_turns(self):
        # The last frame returns to the first orientation. The two
        # consecutive half turns about Z must keep turning the same way.
        rotations = [(2047, -2047, 0), (-2048, 2048, 2048), (2047, -2047, 0)]
        data = bytearray(struct.pack("<I", len(rotations)))
        for rotation in rotations:
            vectors = [(10, 580, 20), rotation, (256, -512, 1024)]
            vectors.extend([(0, 0, 0)] * (VECTORS - len(vectors)))
            for vector in vectors:
                data.extend(struct.pack("<3h2x", *vector))

        bones = [(1, 0, (0, 0, 0)), (2, 1, (0, 1, 0))]
        bvh = write_bvh(Motion(data), bones).splitlines()
        keys = [list(map(float, line.split())) for line in bvh[bvh.index("MOTION") + 3:]]

        # BVH rotation channels are Z, X, Y with reversed signs. Convert
        # back to 1/4096 turns to compare the actual exported curve.
        expected = [(0, -2047, 2047), (2048, -2048, 2048), (4096, -2047, 2047)]
        self.assertEqual(len(keys), len(expected))
        for key, rotation in zip(keys, expected):
            self.assertEqual(key[:3], [10, 1, 20])
            self.assertEqual(tuple(round(a * 4096 / 360) for a in key[3:6]), rotation)
            self.assertEqual(key[6:], [-90, -22.5, 45])


if __name__ == "__main__":
    unittest.main()
