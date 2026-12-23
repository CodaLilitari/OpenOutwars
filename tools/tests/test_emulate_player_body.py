"""Tests for tools/emulate_player_body.py.

The emulation itself needs the unicorn module and the game's files; those
tests run when both are present (OW_TEST_GAME_DIR names the game directory)
and are skipped otherwise.
"""
from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_player_body as pb  # noqa: E402
import emulate_unit_load as eul  # noqa: E402

EXE = Path(os.environ.get("OW_TEST_GAME_DIR", "")) / "outwars.exe"
GOLDEN = (ROOT / "tests" / "phase4" / "player_body_golden.h").read_text(encoding="utf-8")
TEST = (ROOT / "tests" / "phase4" / "test_player_body.c").read_text(encoding="utf-8")
COLLIDE = (ROOT / "src" / "standalone" / "ow_collide.h").read_text(encoding="utf-8")


def scenes(count: int = 400) -> list[dict]:
    g = pb.ScenePicks()
    return [pb.scene(g, [500] * len(pb.MODELS)) for _ in range(count)]


class SceneTests(unittest.TestCase):
    def test_the_header_has_the_tools_numbers(self):
        sizes = {name: int(v) for name, v in re.findall(r"^#define (\w+) (\d+)$", GOLDEN, re.M)}
        self.assertEqual(sizes, {name: getattr(pb, name) for name in ("SCENES", "OTHERS", "POINTS", "LEVEL_STEPS")})
        self.assertRegex(GOLDEN, r"\bothers_golden = 0x[0-9A-F]{8}u;")
        self.assertRegex(GOLDEN, r"\bmotions_golden = 0x[0-9A-F]{8}u;")
        self.assertIn(f"rates[4] = {{{', '.join(map(str, pb.RATES))}}};", TEST)
        self.assertEqual(len(re.findall(r'\{"\w+", 0x[0-9A-F]{8}u\}', GOLDEN)), 38)

    def test_the_port_has_the_same_models_and_bound(self):
        named = re.findall(r'\{"(\w+)", (\d+)\}', TEST)
        self.assertEqual([(name, int(typ)) for name, typ in named], list(pb.MODELS))
        self.assertEqual([typ for _, typ in pb.MODELS[-2:]], list(pb.QUEENS))
        self.assertEqual(int(re.search(r"#define OW_COL_SUIT_BOUND (\d+)", COLLIDE)[1]), pb.SUIT_BOUND)

    def test_the_same_scenes_every_time(self):
        self.assertEqual(scenes(20), scenes(20))

    def test_the_scenes_cover_the_rules(self):
        some = scenes()
        others = [w for s in some for w in s["others"]]
        self.assertEqual({s["glide"] for s in some}, {0, 1})
        self.assertEqual({len(s["others"]) for s in some}, set(range(1, pb.OTHERS + 1)))
        self.assertEqual({w["model"] for w in others}, set(range(len(pb.MODELS))))
        self.assertEqual({(w["shown"], w["solid"]) for w in others}, {(0, 0), (0, 1), (1, 0), (1, 1)})
        for typ, (_, looks) in pb.QUEENS.items():
            hers = [w for w in others if pb.MODELS[w["model"]][1] == typ]
            self.assertEqual({w["look"] for w in hers}, set(range(looks)))
            self.assertTrue(any(w["look"] == 0 and w["frame"] == 9 for w in hers))      # all open


def ids(records: list[list[int]]) -> set[int]:
    return {rec[at] for rec in records for at in range(5, len(rec), pb.HIT)}


@unittest.skipUnless(eul.Uc is not None and EXE.is_file() and (EXE.parent / "units.ff").is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR with the game's files")
class EmulationTests(unittest.TestCase):
    def test_the_motions(self):
        records = pb.motion_records(EXE)
        want = re.search(r"\bmotions_golden = 0x([0-9A-F]{8})u;", GOLDEN)[1]
        self.assertEqual(f"{pb.fnv(pb.flat(records)):08X}", want)
        self.assertGreater(len({tuple(rec[:3]) for rec in records}), 10000)     # they do move

    def test_the_others(self):
        """All of them, from the exe and the models again."""
        crowd = pb.Crowd(EXE)
        self.assertEqual({b for b, (_, typ) in zip(crowd.bounds, pb.MODELS) if typ < 1000}, {pb.SUIT_BOUND})
        records = pb.other_records(crowd)
        self.assertEqual(len(records), pb.SCENES)
        want = re.search(r"\bothers_golden = 0x([0-9A-F]{8})u;", GOLDEN)[1]
        self.assertEqual(f"{pb.fnv(pb.flat(records)):08X}", want)
        self.assertGreater(sum(1 for rec in records if rec[0]), pb.SCENES // 4)
        # Everybody stops him somewhere but the craft (5028), which has nothing
        # solid. A queen does with her shell (+2) and her gun (+3, burning +8).
        types = {typ for _, typ in pb.MODELS if typ != 5028 and typ not in pb.QUEENS}
        self.assertEqual(ids(records), types | {typ + k for typ in pb.QUEENS for k in (2, 3, 8)})

    def test_two_levels(self):
        for mission in pb.missions(EXE):
            if mission.stem not in ("Mik01", "oasis6"):
                continue
            records = pb.level_records(EXE, mission)
            want = re.search(rf'"{mission.stem}", 0x([0-9A-F]{{8}})u', GOLDEN)[1]
            self.assertEqual(f"{pb.fnv(pb.flat(records)):08X}", want)
            self.assertGreater(sum(1 for rec in records if rec[0]), pb.LEVEL_STEPS // 4)
            self.assertIn(1, ids(records))      # the ground


if __name__ == "__main__":
    unittest.main()
