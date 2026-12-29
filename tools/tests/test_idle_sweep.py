"""Check the retail idle criteria independently of a game installation."""
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import idle_sweep  # noqa: E402


class IdleSweepTests(unittest.TestCase):
    def check(self, name, *, start=0, hp=50, result=0, grounded=True, glider=False, z=300, vz=0, frames=900):
        env = {"mission_start": start, "bounds": [{"value": n} for n in (0, 0, 0, 0, 200, -200)]}
        player = {"hp": hp, "grounded": grounded, "glider_active": glider, "pos": [0, 0, z], "vel": [0, 0, vz]}
        with patch.object(idle_sweep.mis_tool, "parse", return_value={"environment": env}):
            return idle_sweep.check_mission_outcome(
                name, Path(__file__), {"player": player, "mission_result": result}, frames
            )

    def test_glider_starts(self):
        self.assertEqual(self.check("rag05", start=2, grounded=False, glider=True), [])
        self.assertTrue(self.check("rag05", start=2, grounded=False))
        self.assertTrue(self.check("rag05", start=2, grounded=True, glider=False))
        self.assertEqual(self.check("jug03", start=2, grounded=True), [])
        self.assertTrue(self.check("jug03", start=2, grounded=False, glider=True))
        self.assertTrue(self.check("rag05", start=2, grounded=False, glider=True, vz=-1800))
        self.assertTrue(self.check("rag05", start=2, grounded=False, glider=True, z=-8000))
        self.assertTrue(self.check("rag05", start=2, hp=0, result=1))
        self.assertTrue(self.check("rag05", start=2, result=4))
        self.assertTrue(self.check("ANUB03", start=0))
        self.assertTrue(self.check("Mik01", grounded=False, glider=True))

    def test_stationary_player_in_the_free_for_all(self):
        self.assertEqual(self.check("Oasis3", hp=-1, result=1), [])
        self.assertTrue(self.check("OASIS3", hp=-1, result=1, grounded=False))
        self.assertTrue(self.check("Oasis3", hp=0, result=4))
        self.assertTrue(self.check("Oasis3", hp=0, result=0))
        self.assertTrue(self.check("Oasis3", hp=50, result=1))
        self.assertTrue(self.check("Oasis3", hp=50, result=0))
        self.assertEqual(self.check("Oasis3", frames=1), [])
        self.assertTrue(self.check("Jug01", hp=-1, result=1))


if __name__ == "__main__":
    unittest.main()
