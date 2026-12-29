"""The original's player picture for a network update. Needs GOG 1.0 and Unicorn."""
import os
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))


@unittest.skipUnless(w32.uc is not None and (GAME / "outwars.exe").is_file(),
                     "needs Unicorn and OW_TEST_GAME_DIR with the game")
class NetworkPictureTests(unittest.TestCase):
    def test_remote_death(self):
        # Enter just after the record copy. Particle and sound requests
        # precede the new position at 0x467635. The mixer is not running.
        exe = w32.Windows(GAME / "outwars.exe")
        slot = 3
        row = 0x72365C + slot * 0x48E4
        pos = struct.pack("<3i", 36, -41, 123)
        cloud = 0x6488F8
        blast = 0x649BB8 + 2 * 0x18
        exe.mu.mem_write(row + 0x298, pos)
        exe.put(blast + 0x16, "B", 1)
        for before, hp in ((50, 0), (1, 0), (0, 0), (-1, 0), (50, 1), (0, 50)):
            with self.subTest(before=before, hp=hp):
                exe.set_reg("esp", w32.STACK_TOP - 64)
                exe.set_reg("edx", row)
                exe.set_reg("ebx", slot * 0x24C)
                exe.put(row + 0x20, "h", before)
                exe.put(0x71F398 + slot * 0x24C, "B", hp)
                exe.mu.mem_write(cloud, bytes(0x30))
                exe.w32(0xFA265C, 0xFFFFFFFF)
                exe.mu.emu_start(0x46754C, 0x4675BD, count=400)
                self.assertEqual(exe.reg("eip"), 0x4675BD)
                died = before > 0 and hp == 0
                self.assertEqual(exe.r8(cloud), int(died))
                self.assertEqual(exe.r32(0xFA265C), 0x4F if died else 0xFFFFFFFF)
                if died:
                    self.assertEqual(exe.r32(cloud + 0xC), blast)
                    self.assertEqual(exe.r32(cloud + 4), 0x80)
                    self.assertEqual(exe.mu.mem_read(cloud + 0x10, 12), pos)
                    self.assertEqual(exe.mu.mem_read(exe.r32(0xFA2684), 12), pos)


if __name__ == "__main__":
    unittest.main()
