"""Offline checks for the game's shadow signatures. Requires Capstone."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
try:
    import capstone as cs
except ImportError:
    raise unittest.SkipTest("install capstone for the shadow signature checks")

from check_trampolines import SOURCE, check, windows


class ShadowSignatureTests(unittest.TestCase):
    def setUp(self):
        self.decoder = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_32)
        self.decoder.detail = True

    def test_angle_loop_includes_back_edge_and_exit(self):
        rows = {name: (sig, size, pre) for name, sig, size, pre
                in windows(SOURCE.read_text(encoding="utf-8"))}
        for name in ("angles_wrap_i16", "angle_wrap_i16"):
            with self.subTest(name=name):
                sig, size, pre = rows[name]
                self.assertEqual((size, pre), (19, -1))
                self.assertIsNone(check(self.decoder, sig, size, pre))

    def test_copied_loop_and_exit(self):
        # The two-byte instruction starts at 1. The copy ends at 5.
        for offset in ("0xFB", "0xFC", "0x00"):
            with self.subTest(offset=offset):
                sig = "0x90,0x66,0x90,0x75," + offset
                self.assertIsNone(check(self.decoder, sig, 5, -1))

    def test_rejects_invalid_targets_and_truncation(self):
        for offset in ("0xFD", "0x01", "0xFA"):
            with self.subTest(offset=offset):
                sig = "0x90,0x66,0x90,0x75," + offset
                self.assertIsNotNone(check(self.decoder, sig, 5, -1))
        partial = "0x90,0x90,0x66,0x90,0x75,0xFC"
        self.assertIsNotNone(check(self.decoder, partial, 5, -1))

    def test_fixed_buffer_includes_return_jump(self):
        self.assertIsNotNone(check(self.decoder, ",".join(["0x90"] * 28), 28, -1))
