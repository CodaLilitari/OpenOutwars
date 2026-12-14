"""Checks for the saved Mik01 adapter and comparison traces."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from check_phase2_calls import (
    BOUNDS, CD, CHANNEL, CORNER, D3D, DEVICE, GRADIENTS, PACKET_ENTRIES, RESET, SOFTWARE,
    POINT, SEGMENT, SPRITE_ENTRIES, UV_PAIR, UV_WAVES,
    LOOP_ENTRIES, check_loop, check_software_dispatch, software_mode, software_skips,
    WALK_ENTRIES, check_walk, check_surfaces,
    RULE_ENTRIES, check_rules, check_opening_motion,
    UI_ENTRIES, check_ui, check_ground,
    CLEANUP171_ENTRIES, CLEANUP171_FIXTURE_ONLY, check_cleanup171,
    MISSION172_ENTRIES, MISSION172_FIXTURE_ONLY, check_mission172,
    VIEWMENU173_ENTRIES, VIEWMENU173_FIXTURE_ONLY, check_viewmenu173,
    WORLDFX174_ENTRIES, WORLDFX174_FIXTURE_ONLY, check_worldfx174,
    HUD175_ENTRIES, HUD175_FIXTURE_ONLY, check_hud175,
    AUDIO176_ENTRIES, AUDIO176_FIXTURE_ONLY, check_audio176,
    SIM177_ENTRIES, SIM177_FIXTURE_ONLY, check_sim177,
    UNITS178_ENTRIES, UNITS178_FIXTURE_ONLY, check_units178,
    PROJ179_ENTRIES, PROJ179_FIXTURE_ONLY, check_proj179,
    PLAYER180_ENTRIES, PLAYER180_FIXTURE_ONLY, check_player180,
    CLOSE181_ENTRIES, CLOSE181_CASES, CLOSE181_FIXTURE_ONLY, check_close181,
    COLLECT_ENTRIES, check_collect, check_submit,
    TILE_DRAWS, TILE_ENTRIES, TILE_OBSERVERS, check_draws, check_tiles, tile_mode,
    TRACK_ENTRIES, check_tracks,
    ACTOR, CALLBACK, DISPATCH, NODE, OBJECT, PLAYER, VIEW, check_dispatch,
    QUEUE_ENTRIES, QUEUE_SUBMIT, QUEUE_UPDATE,
    bucket, check_bounds, check_packets, check_queue, check_sprites, control, targets,
)


class OpeningMotionChecks(unittest.TestCase):
    def setUp(self):
        self.lines = []
        z = 3712
        for frame in range(1, 52):
            us = 0 if frame == 1 else 40000
            rate = 20 if frame == 1 else 25
            f60, sec = [struct.pack(">f", us * scale).hex().upper()
                        for scale in (0.00006, 0.000001)]
            speed = -64 if frame == 2 else 0
            delta = -3 if frame == 2 else 0
            end = z + delta + int(frame == 21)
            self.lines.extend([
                f"STEP169 {frame} us={us} ticks=2 rate={rate} f60={f60} sec={sec} qpc=1 "
                f"z={z},{end} pos={z},{end} vz=0,{speed} flags=0000 count=1",
                f"MOVE169 {frame} pos={z} vz={speed} local={delta} world={delta}",
                f"SIM f={frame} ticks={frame * 2} xy=0,0,{end}"])
            z = end

    def test_new_build_requires_ground_samples(self):
        with self.assertRaises(ValueError):
            check_opening_motion(self.lines, ground=True)

    def test_before_additional_changes(self):
        summary = check_opening_motion(self.lines)
        self.assertIn("displacement -3, Z 3709", summary)
        self.assertIn("additional Z change at 21", summary)

    def test_bad_trace(self):
        for old, new in (("us=40000", "us=40001"), ("f60=", "f60=0"),
                         ("local=-3", "local=-4"), ("world=-3", "world=-2"),
                         ("count=1", "count=2"), ("ticks=102", "ticks=101"),
                         ("flags=0000", "flags=0001"), ("MOVE169 42 ", "MOVE169 41 ")):
            with self.assertRaises(ValueError, msg=old):
                check_opening_motion([s.replace(old, new) for s in self.lines])
        with self.assertRaises(ValueError):
            check_opening_motion(self.lines[:-2])


class GroundChecks(unittest.TestCase):
    def test_landing_and_descent(self):
        land = "GROUND170 21 saved=3188,-1280 clearance=-11 floor=3094 smooth=1,3188,3190,3189"
        self.assertEqual(check_ground(21, land, 3179, -1280, 30, 3189, 0), (9, 1))
        down = "GROUND170 22 saved=3189,0 clearance=3 floor=3090 smooth=1,3189,3186,3188"
        self.assertEqual(check_ground(22, down, 3189, 0, 30, 3188, 0), (0, -1))
        for old, new in (("21 ", "22 "), ("saved=3188", "saved=3179"), ("-1280", "-1279"),
                         ("-11", "-10"), ("3094", "3095"), ("3190", "3189"),
                         (",3189", ",3188"), ("smooth=1", "smooth=2")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_ground(21, land.replace(old, new), 3179, -1280, 30, 3189, 0)

    def test_airborne(self):
        line = "GROUND170 20 saved=3230,-1216 clearance=41 floor=3093 smooth=0,0,0,0"
        self.assertIsNone(check_ground(20, line, 3230, -1216, 30, 3230, -1216))
        with self.assertRaises(ValueError):
            check_ground(20, line, 3230, -1216, 30, 3231, -1216)


class UiChecks(unittest.TestCase):
    source = "run170(0); run170(1); UI170 UITEST170 GROUND170 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in UI_ENTRIES.items()}
        self.rows = [f"UI170 {a:06X} original=16 installed=16 calls=16 "
                     f"live={int(a not in (0x44B844, 0x44B964))} errors=0000"
                     for a in UI_ENTRIES] + ["UITEST170 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_ui("", {}, [], {}))
        self.assertIn("160 cases, 8 entries", check_ui(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_ui(self.source, self.hooks, self.rows, {0x44B844: (0, 1, 0)})
        with self.assertRaises(ValueError):
            check_ui(self.source, self.hooks, self.rows, {0x4493E0: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=16", "original=15"), ("installed=16", "installed=15"),
                         ("calls=16", "calls=17"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_ui(self.source, self.hooks, [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_ui(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_ui("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_ui(self.source, {}, self.rows, {})


class Cleanup171Checks(unittest.TestCase):
    source = "run171(0); run171(1); CLEANUP171 CLEANUPTEST171 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in CLEANUP171_ENTRIES.items()}
        self.rows = [
            f"CLEANUP171 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in CLEANUP171_FIXTURE_ONLY)} errors=0000"
            for a in CLEANUP171_ENTRIES
        ] + ["CLEANUPTEST171 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_cleanup171("", {}, [], {}))
        self.assertIn("120 cases, 12 entries",
                      check_cleanup171(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_cleanup171(self.source, self.hooks, self.rows, {0x44DF2C: (0, 1, 0)})
        with self.assertRaises(ValueError):
            check_cleanup171(self.source, self.hooks, self.rows, {0x453408: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_cleanup171(self.source, self.hooks,
                                 [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_cleanup171(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_cleanup171("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_cleanup171(self.source, {}, self.rows, {})


class Mission172Checks(unittest.TestCase):
    source = "run172(0); run172(1); MISSION172 MISSIONTEST172 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in MISSION172_ENTRIES.items()}
        self.rows = [
            f"MISSION172 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in MISSION172_FIXTURE_ONLY)} errors=0000"
            for a in MISSION172_ENTRIES
        ] + ["MISSIONTEST172 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_mission172("", {}, [], {}))
        self.assertIn(f"{8 * len(MISSION172_ENTRIES)} cases, "
                      f"{len(MISSION172_ENTRIES) - len(MISSION172_FIXTURE_ONLY)} entries",
                      check_mission172(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_mission172(self.source, self.hooks, self.rows, {0x4F36FC: (0, 1, 0)})
        with self.assertRaises(ValueError):
            check_mission172(self.source, self.hooks, self.rows, {0x4CE674: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_mission172(self.source, self.hooks,
                                 [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_mission172(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_mission172("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_mission172(self.source, {}, self.rows, {})


class ViewMenu173Checks(unittest.TestCase):
    source = "run173(0); run173(1); VIEWMENU173 VIEWMENUTEST173 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in VIEWMENU173_ENTRIES.items()}
        self.rows = [
            f"VIEWMENU173 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in VIEWMENU173_FIXTURE_ONLY)} errors=0000"
            for a in VIEWMENU173_ENTRIES
        ] + ["VIEWMENUTEST173 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_viewmenu173("", {}, [], {}))
        self.assertIn(f"{8 * len(VIEWMENU173_ENTRIES)} cases, "
                      f"{len(VIEWMENU173_ENTRIES) - len(VIEWMENU173_FIXTURE_ONLY)} entries",
                      check_viewmenu173(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_viewmenu173(self.source, self.hooks, self.rows, {0x4E1498: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_viewmenu173(self.source, self.hooks,
                                  [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_viewmenu173(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_viewmenu173("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_viewmenu173(self.source, {}, self.rows, {})


class WorldFX174Checks(unittest.TestCase):
    source = "run174(0); run174(1); WORLDFX174 WORLDFXTEST174 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in WORLDFX174_ENTRIES.items()}
        self.rows = [
            f"WORLDFX174 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in WORLDFX174_FIXTURE_ONLY)} errors=0000"
            for a in WORLDFX174_ENTRIES
        ] + ["WORLDFXTEST174 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_worldfx174("", {}, [], {}))
        self.assertIn(f"{8 * len(WORLDFX174_ENTRIES)} cases, "
                      f"{len(WORLDFX174_ENTRIES) - len(WORLDFX174_FIXTURE_ONLY)} entries",
                      check_worldfx174(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_worldfx174(self.source, self.hooks, self.rows, {0x4A9F34: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_worldfx174(self.source, self.hooks,
                                 [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_worldfx174(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_worldfx174("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_worldfx174(self.source, {}, self.rows, {})


class Hud175Checks(unittest.TestCase):
    source = "run175(0); run175(1); HUD175 HUDTEST175 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in HUD175_ENTRIES.items()}
        self.rows = [
            f"HUD175 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in HUD175_FIXTURE_ONLY)} errors=0000"
            for a in HUD175_ENTRIES
        ] + ["HUDTEST175 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_hud175("", {}, [], {}))
        self.assertIn(f"{8 * len(HUD175_ENTRIES)} cases, "
                      f"{len(HUD175_ENTRIES) - len(HUD175_FIXTURE_ONLY)} entries",
                      check_hud175(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_hud175(self.source, self.hooks, self.rows, {0x4424E0: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_hud175(self.source, self.hooks,
                             [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_hud175(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_hud175("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_hud175(self.source, {}, self.rows, {})


class Audio176Checks(unittest.TestCase):
    source = "run176(0); run176(1); AUDIO176 AUDIOTEST176 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in AUDIO176_ENTRIES.items()}
        self.rows = [
            f"AUDIO176 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in AUDIO176_FIXTURE_ONLY)} errors=0000"
            for a in AUDIO176_ENTRIES
        ] + ["AUDIOTEST176 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_audio176("", {}, [], {}))
        self.assertIn(f"{8 * len(AUDIO176_ENTRIES)} cases, "
                      f"{len(AUDIO176_ENTRIES) - len(AUDIO176_FIXTURE_ONLY)} entries",
                      check_audio176(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_audio176(self.source, self.hooks, self.rows, {0x4B5008: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_audio176(self.source, self.hooks,
                               [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_audio176(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_audio176("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_audio176(self.source, {}, self.rows, {})


class Sim177Checks(unittest.TestCase):
    source = "run177(0); run177(1); SIM177 SIMTEST177 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in SIM177_ENTRIES.items()}
        self.rows = [
            f"SIM177 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in SIM177_FIXTURE_ONLY)} errors=0000"
            for a in SIM177_ENTRIES
        ] + ["SIMTEST177 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_sim177("", {}, [], {}))
        self.assertIn(f"{8 * len(SIM177_ENTRIES)} cases, "
                      f"{len(SIM177_ENTRIES) - len(SIM177_FIXTURE_ONLY)} entries",
                      check_sim177(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_sim177(self.source, self.hooks, self.rows, {0x4A690C: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_sim177(self.source, self.hooks,
                             [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_sim177(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_sim177("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_sim177(self.source, {}, self.rows, {})


class Units178Checks(unittest.TestCase):
    source = "run178(0); run178(1); UNITS178 UNITSTEST178 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in UNITS178_ENTRIES.items()}
        self.rows = [
            f"UNITS178 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in UNITS178_FIXTURE_ONLY)} errors=0000"
            for a in UNITS178_ENTRIES
        ] + ["UNITSTEST178 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_units178("", {}, [], {}))
        self.assertIn(f"{8 * len(UNITS178_ENTRIES)} cases, "
                      f"{len(UNITS178_ENTRIES) - len(UNITS178_FIXTURE_ONLY)} entries",
                      check_units178(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_units178(self.source, self.hooks, self.rows, {0x411E78: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_units178(self.source, self.hooks,
                               [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_units178(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_units178("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_units178(self.source, {}, self.rows, {})


class Proj179Checks(unittest.TestCase):
    source = "run179(0); run179(1); PROJ179 PROJTEST179 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in PROJ179_ENTRIES.items()}
        self.rows = [
            f"PROJ179 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in PROJ179_FIXTURE_ONLY)} errors=0000"
            for a in PROJ179_ENTRIES
        ] + ["PROJTEST179 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_proj179("", {}, [], {}))
        self.assertIn(f"{8 * len(PROJ179_ENTRIES)} cases, "
                      f"{len(PROJ179_ENTRIES) - len(PROJ179_FIXTURE_ONLY)} entries",
                      check_proj179(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_proj179(self.source, self.hooks, self.rows, {0x4A9888: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_proj179(self.source, self.hooks,
                              [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_proj179(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_proj179("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_proj179(self.source, {}, self.rows, {})


class Player180Checks(unittest.TestCase):
    source = "run180(0); run180(1); PLAYER180 PLAYERTEST180 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in PLAYER180_ENTRIES.items()}
        self.rows = [
            f"PLAYER180 {a:06X} original=8 installed=8 calls=8 "
            f"live={int(a not in PLAYER180_FIXTURE_ONLY)} errors=0000"
            for a in PLAYER180_ENTRIES
        ] + ["PLAYERTEST180 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_player180("", {}, [], {}))
        self.assertIn(f"{8 * len(PLAYER180_ENTRIES)} cases, "
                      f"{len(PLAYER180_ENTRIES) - len(PLAYER180_FIXTURE_ONLY)} entries",
                      check_player180(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_player180(self.source, self.hooks, self.rows, {0x42F8E0: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=8", "original=7"), ("installed=8", "installed=7"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_player180(self.source, self.hooks,
                                [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_player180(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_player180("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_player180(self.source, {}, self.rows, {})


class Close181Checks(unittest.TestCase):
    source = "run181(0); run181(1); CLOSE181 CLOSETEST181 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in CLOSE181_ENTRIES.items()}
        self.rows = [
            f"CLOSE181 {a:06X} original={CLOSE181_CASES[a]} installed={CLOSE181_CASES[a]} "
            f"calls={CLOSE181_CASES[a]} live={int(a not in CLOSE181_FIXTURE_ONLY)} errors=0000"
            for a in CLOSE181_ENTRIES
        ] + ["CLOSETEST181 bad=0 diff=0"]

    def test_outside_fixtures(self):
        self.assertIsNone(check_close181("", {}, [], {}))
        self.assertIn(f"{sum(CLOSE181_CASES.values())} cases, "
                      f"{len(CLOSE181_ENTRIES) - len(CLOSE181_FIXTURE_ONLY)} entries",
                      check_close181(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_close181(self.source, self.hooks, self.rows, {0x433F70: (1, 1, 0)})

    def test_missing_or_different(self):
        for old, new in (("original=48", "original=47"), ("installed=40", "installed=39"),
                         ("calls=8", "calls=9"), ("errors=0000", "errors=0001"),
                         ("live=1", "live=0"), ("diff=0", "diff=1"), ("bad=0", "bad=1")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                check_close181(self.source, self.hooks,
                               [s.replace(old, new) for s in self.rows], {})
        for rows in ([], self.rows[:-1], self.rows[:1] + self.rows):
            with self.assertRaises(ValueError):
                check_close181(self.source, self.hooks, rows, {})
        with self.assertRaises(ValueError):
            check_close181("", self.hooks, self.rows, {})
        with self.assertRaises(ValueError):
            check_close181(self.source, {}, self.rows, {})


class RuleChecks(unittest.TestCase):
    source = "run169(0); run169(1); RULE169 RULES169 "

    def setUp(self):
        self.hooks = {a: (1, name, False) for a, name in RULE_ENTRIES.items()}
        self.rows = [f"RULE169 {a:06X} original=64 installed=64 calls=64 live=0"
                     for a in RULE_ENTRIES] + ["RULES169 bad=0 diff=0"]
        self.rows[0] = self.rows[0].replace("live=0", "live=1")

    def test_separate_fixtures(self):
        self.assertIsNone(check_rules("", {}, [], {}))
        self.assertIn("1152 cases, calls outside fixtures 1", check_rules(self.source, self.hooks, self.rows, {}))
        with self.assertRaises(ValueError):
            check_rules(self.source, self.hooks, [s.replace("live=1", "live=0") for s in self.rows], {})
        measured = {0x4556F8: (1, 0, 1)}
        with self.assertRaises(ValueError):
            check_rules(self.source, self.hooks, self.rows, measured)
        self.rows[0] = self.rows[0].replace("live=1", "live=3")
        self.assertIn("calls outside fixtures 3", check_rules(self.source, self.hooks, self.rows, measured))

    def test_partial_or_mismatched(self):
        for rows in ([], self.rows[:-1], self.rows[1:], self.rows[:1] + self.rows,
                     [self.rows[1]] + self.rows[1:]):
            with self.assertRaises(ValueError):
                check_rules(self.source, self.hooks, rows, {})
        for old, new in (("original=64", "original=0"), ("installed=64", "installed=63"),
                         ("calls=64", "calls=65"), ("bad=0", "bad=2"), ("diff=0", "diff=1")):
            with self.assertRaises(ValueError):
                check_rules(self.source, self.hooks, [s.replace(old, new) for s in self.rows], {})
        with self.assertRaises(ValueError):
            check_rules("RULE169 RULES169 ", self.hooks, self.rows, {})
        self.hooks[0x455790] = self.hooks[0x45577C]
        with self.assertRaises(ValueError):
            check_rules(self.source, self.hooks, self.rows, {})


class SurfaceChecks(unittest.TestCase):
    source = "run168(0); run168(1); SURFACE168 LOCK168 "
    hooks = {0x4EEBCC: (1, "surface_lock", False), 0x4EEC98: (2, "surface_unlock", False)}
    line = "SURFACE168 original=240,30 installed=240,30 diff=0 bad=0 live=7,7"
    detail = "LOCK168 errors=0,0 empty=0 uncleared=0 outputs=0,0,0,7 explicit=5,5 rect=0 addr=0"

    def test_distinct_general_entries(self):
        self.assertIsNone(check_surfaces("", {}, ["BACKBUFFER locks=1 unlocks=1 bad=0"], False))
        soft = [self.line.replace("7", "0"), self.detail.replace("7", "0").replace("5", "0")]
        result = check_surfaces(self.source, self.hooks, soft, False)
        self.assertIn("outside fixtures 0 locks, 0 unlocks", result)
        result = check_surfaces(self.source, self.hooks, [self.line, self.detail], True)
        self.assertIn("outside fixtures 7 locks, 7 unlocks", result)
        with self.assertRaises(ValueError):
            check_surfaces(self.source, self.hooks, soft, True)

    def test_bindings(self):
        rows = [self.line, self.detail]
        for hooks in ({}, {0x4EEBCC: self.hooks[0x4EEBCC]},
                      dict.fromkeys(self.hooks, self.hooks[0x4EEC98])):
            with self.assertRaises(ValueError):
                check_surfaces(self.source, hooks, rows, True)
        for token in ("SURFACE168", "LOCK168", "run168(0);", "run168(1);"):
            with self.assertRaises(ValueError):
                check_surfaces(self.source.replace(token, ""), self.hooks, rows, True)

    def test_missing_or_different(self):
        for rows in ([], [self.line], [self.detail], [self.line, self.line, self.detail],
                     [self.line, self.detail, " LOCK168"]):
            with self.assertRaises(ValueError):
                check_surfaces(self.source, self.hooks, rows, True)
        for old, new in (("original=240", "original=239"), ("installed=240,30", "installed=240,29"),
                         ("diff=0", "diff=1"), ("bad=0", "bad=1"), ("live=7,7", "live=7,6"),
                         ("errors=0,0", "errors=0,1"), ("empty=0", "empty=1"),
                         ("uncleared=0", "uncleared=1"), ("0,0,0,7", "0,0,1,6"),
                         ("explicit=5,5", "explicit=6,5"), ("explicit=5,5", "explicit=0,0"), ("rect=0", "rect=1"),
                         ("addr=0", "addr=8")):
            with self.assertRaises(ValueError, msg=old):
                rows = [s.replace(old, new) for s in (self.line, self.detail)]
                check_surfaces(self.source, self.hooks, rows, True)


class SoftwareDispatcherChecks(unittest.TestCase):
    def setUp(self):
        self.lines = ["EMPTY167 invalid=0", "PKTYPE 1 0 42 1", "PKTYPE 1 1 A0 65",
                      "PKTOTAL sw=66 d3=0 bad=0", "ENTRY packet_draw 1",
                      "TARGET 4F9FC4 0 66 0", "TARGETS 1 0 66 0 outside=0,0,0",
                      "SUBMIT164 ratio=195 prepare=195 scan=195 d3=0 blend=0 entry=0"]
        self.base = {0x4F9FC4: (0, 66, 0)}
        self.live = self.lines + ["DISPATCH167 entry=66 edges=195 pack=1"] + [
            f"TILE165 {i} {n}" for i, n in enumerate((0, 0, 65, 0, 0, 1, 0))]
        self.calls = dict(self.base)
        self.calls.update({addr: (0, n, 0) for addr, n in (
            (0x4FB8B4, 195), (0x510790, 195), (0x4E8000, 1), (0x4FC22C, 65), (0x4FDF0C, 1))})
        self.control = self.lines + [
            "RETURN167 live=3 fixture=704 forced=8",
            "CONTROL167 live=66 prep=6 scan=6 pack=1 done=3 early=0 bad=0 lost=0"]
        for k in (0x20, 0x28, 0x24, 0x2C, 0x74, 0x7C, 0x40, 0xC0, 0x50,
                  0x90, 0xA0, 0xB0, 0xFC):
            n = {0x40: 1, 0xA0: 65}.get(k, 0)
            fixtures = 512 if k == 0xA0 else 64
            self.control.append(f"CASE167 {k:02X} {n} {(n + 63) // 64} {fixtures}")

    def test_replaced_and_original(self):
        self.assertIn("195 edge pairs", check_software_dispatch(self.live, self.calls, False, False))
        self.assertIn("1280 fixtures", check_software_dispatch(self.control, self.base, False, True))

    def test_no_extra_or_missing_targets(self):
        for addr in self.calls:
            broken = dict(self.calls)
            del broken[addr]
            with self.assertRaises(ValueError):
                check_software_dispatch(self.live, broken, False, False)
        with self.assertRaises(ValueError):
            check_software_dispatch(self.control, self.calls, False, True)

    def test_missing_comparisons(self):
        for old, new in (("65 2 512", "65 1 512"), ("bad=0", "bad=1"), ("lost=0", "lost=1"),
                         ("early=0", "early=1"), ("scan=6", "scan=5"), ("pack=1", "pack=2"),
                         ("FC 0 0 64", "FC 0 0 63"), ("done=3", "done=4"),
                         ("forced=8", "forced=0"), ("fixture=704", "fixture=703"),
                         ("prepare=195 scan=195", "prepare=600 scan=600")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_software_dispatch([s.replace(old, new) for s in self.control],
                                        self.base, False, True)
        for extra in ("DIFF167", "CASE167 20 0 0 64", self.live[8]):
            with self.assertRaises(ValueError):
                check_software_dispatch(self.control + [extra], self.base, False, True)

    def test_coverage_exits(self):
        lines = self.live + ["FILL165 wide=0 scalar=0 tiles=0", "SKIP167 A0 1 0"]
        skips, _ = software_skips(lines, False, False)
        with self.assertRaises(ValueError):
            check_tiles(lines, False, False, skips)
        lines = [s.replace("TILE165 2 65", "TILE165 2 64") for s in lines]
        with self.assertRaises(ValueError):
            check_tiles(lines, False, False)
        self.assertIn("64", check_tiles(lines, False, False, skips))
        calls = dict(self.calls)
        calls[0x4FC22C] = (0, 64, 0)
        self.assertIn("1 empty", check_software_dispatch(lines, calls, False, False))
        for broken in ("SKIP167 40 1 0", "SKIP167 A0 66 0", "SKIP167 A0 1 1"):
            with self.assertRaises(ValueError):
                check_software_dispatch([s.replace("SKIP167 A0 1 0", broken) for s in lines],
                                        calls, False, False)
        control = [s.replace("done=3 early=0", "done=2 early=1")
                   .replace("RETURN167 live=3", "RETURN167 live=2") for s in self.control]
        self.assertIn("1 empty", check_software_dispatch(control + ["SKIP167 A0 1 1"],
                                                         self.base, False, True))
        with self.assertRaises(ValueError):
            check_software_dispatch(control + ["SKIP167 A0 1 0"], self.base, False, True)

    def test_kind_bounds(self):
        fixed = [s.replace("1 1 A0", "1 1 2C").replace("A0 65 2 512", "2C 65 2 64")
                 if "2C 0 0" not in s else "CASE167 A0 0 0 512" for s in self.control]
        self.assertIn("6 edge pairs", check_software_dispatch(fixed, self.base, False, True))
        with self.assertRaises(ValueError):
            check_software_dispatch([s.replace("prep=6 scan=6", "prep=8 scan=8") for s in fixed],
                                    self.base, False, True)

    def test_direct3d_zero(self):
        lines = ["EMPTY167 invalid=0", "PKTYPE 1 0 40 1", "PKTYPE 1 1 80 1", "PKTOTAL sw=0 d3=2 bad=0",
                 "ENTRY packet_draw 1", "TARGET 4F15B4 0 2 0", "TARGETS 1 0 2 0 outside=0,0,0",
                 "SUBMIT164 ratio=0 prepare=0 scan=0 d3=2 blend=2 entry=2"]
        ok = lines + ["DISPATCH167 entry=0 edges=0 pack=0"] + [f"TILE165 {i} 0" for i in range(7)]
        self.assertIn("0 software", check_software_dispatch(ok, {}, True, False))
        with self.assertRaises(ValueError):
            check_software_dispatch(ok, {0x4FB8B4: (0, 1, 0)}, True, False)

    def test_roles(self):
        hook = {0x4F9FC4: (6, "packet_submit_software", None)}
        self.assertIsNone(software_mode("", {}))
        self.assertIsNone(check_software_dispatch([], {}, False, None))
        self.assertTrue(software_mode("CONTROL167 ", {}))
        self.assertFalse(software_mode("DISPATCH167 ", hook))
        for source, table in (("CONTROL167 ", hook), ("DISPATCH167 ", {}),
                              ("", {0x4F9FC4: (6, "wrong", None)})):
            with self.assertRaises(ValueError):
                software_mode(source, table)
        for mode in (None, True):
            with self.assertRaises(ValueError):
                check_software_dispatch(self.live, self.calls, False, mode)


class DrawChecks(unittest.TestCase):
    def setUp(self):
        self.control = set(TILE_ENTRIES)
        self.live = self.control.union(TILE_DRAWS)
        self.queues = [f"TILE165 {i} {n}" for i, n in enumerate((0, 64, 65, 2, 6, 0, 0))]
        # Seventy-three perspective queues give 65 lit, six mask-only
        # and two regular draws. Sixty-three extra overlap calls fit.
        self.calls = (65, 63, 6, 1, 64, 0, 1)
        self.tiles = (110, 64, 6, 0, 65, 0, 2)
        self.lines = self.queues + [f"DRAW166 {i} {n} {t}"
                                    for i, (n, t) in enumerate(zip(self.calls, self.tiles))]
        self.tests = [f"DRAWTEST {i} {n} 128 0"
                      for i, n in enumerate((2, 1, 1, 1, 1, 0, 1))]
        self.tests.append("DRAWERR bad=0 lost=0")
        self.counts = {addr: (1, n - 2, 1) if n > 1 else (0, n, 0)
                       for addr, n in zip(TILE_DRAWS, self.calls) if n}

    def test_phase_totals_and_per_draw_sampling(self):
        self.assertIn("200 software draws, 247 input tiles",
                      check_draws(self.lines, self.counts, self.live, False, False))
        result = check_draws(self.lines + self.tests, self.counts, self.control, False, True)
        self.assertIn("7/200 live", result)
        self.assertIn("896 synthetic", result)
        for addr in TILE_DRAWS:
            wrong = dict(self.counts)
            wrong[addr] = (0, 500, 0)
            with self.subTest(addr=addr), self.assertRaises(ValueError):
                check_draws(self.lines, wrong, self.live, False, False)

    def test_draw_hook_membership_and_legacy(self):
        self.assertIsNone(check_draws(self.queues, self.counts, self.control, False, None))
        for a in self.live:
            with self.subTest(absent=a), self.assertRaises(ValueError):
                check_draws(self.lines, self.counts, self.live - {a}, False, False)
            mixed = self.control ^ {a}
            with self.subTest(mixed=a), self.assertRaises(ValueError):
                check_draws(self.lines + self.tests, self.counts, mixed, False, True)
        for tag in ("DRAW166", "DRAWTEST", "DRAWERR", "DIFF166"):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                check_draws([tag], {}, set(), False, None)
        with self.assertRaises(ValueError):
            check_draws(self.queues, {}, self.live, False, None)

    def test_missing_mixed_and_malformed_draw_rows(self):
        for control, installed in ((False, self.live), (True, self.control)):
            lines = self.lines + (self.tests if control else [])
            for i in range(len(lines)):
                with self.subTest(row=i), self.assertRaises(ValueError):
                    check_draws(lines[:i] + lines[i + 1:], self.counts, installed, False, control)
            for extra in ("DIFF166 bad", "DRAW166 2 6 6", "DRAWERR bad=0 lost=0"):
                with self.assertRaises(ValueError):
                    check_draws(lines + [extra], self.counts, installed, False, control)
        for bad in ("DRAW166 4 1 2", "DRAW166 7 1 2", "DRAW166 6 1 -1", "DRAW166 6 1 2 0"):
            with self.assertRaises(ValueError):
                check_draws(self.lines[:-1] + [bad], self.counts, self.live, False, False)

    def test_reject_incomplete_or_failed_comparisons(self):
        for old, new in (("0 2 128", "0 1 128"), ("4 1 128", "4 2 128"),
                         ("5 0 128", "5 1 128"), ("5 0 128", "5 0 0"),
                         ("1 128 0", "1 128 1"), ("bad=0", "bad=1"), ("lost=0", "lost=1")):
            bad = [s.replace(old, new) for s in self.tests]
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_draws(self.lines + bad, self.counts, self.control, False, True)

    def test_queue_bounds_and_empty_textured_draws(self):
        for old, new in (("TILE165 1 64", "TILE165 1 67"), ("TILE165 3 2", "TILE165 3 1"),
                         ("TILE165 2 65", "TILE165 2 64"), ("TILE165 4 6", "TILE165 4 5"),
                         ("0 65 110", "0 65 64"), ("1 63 64", "1 63 62"), ("2 6 6", "2 6 5"),
                         ("4 64 65", "4 64 0"), ("5 0 0", "5 0 1"), ("6 1 2", "6 1 5377")):
            bad = [s.replace(old, new) for s in self.lines]
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_draws(bad, self.counts, self.live, False, False)
        # All 64 empty draws can come from the textured caller.
        valid = [s.replace("4 64 65", "4 64 1").replace("6 1 2", "6 1 5376")
                 for s in self.lines]
        check_draws(valid, self.counts, self.live, False, False)

    def test_direct3d_requires_all_records_without_activity(self):
        lines = ([f"TILE165 {i} 0" for i in range(7)]
                 + [f"DRAW166 {i} 0 0" for i in range(7)])
        tests = [f"DRAWTEST {i} 0 0 0" for i in range(7)] + ["DRAWERR bad=0 lost=0"]
        check_draws(lines, {}, self.live, True, False)
        check_draws(lines + tests, {}, self.control, True, True)
        for old, new in (("DRAWTEST 0 0 0", "DRAWTEST 0 0 128"), ("DRAWTEST 6 0", "DRAWTEST 6 1"),
                         ("DRAW166 4 0 0", "DRAW166 4 0 1"), ("TILE165 5 0", "TILE165 5 1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_draws([s.replace(old, new) for s in lines + tests], {},
                            self.control, True, True)
        with self.assertRaises(ValueError):
            check_draws(self.lines, self.counts, self.live, True, False)


class TileChecks(unittest.TestCase):
    def setUp(self):
        # Pairs and groups include bit 02, every software kind and all three phases.
        self.packets = [
            "ENTRY packet_draw 5", "PKTYPE 0 0 22 1", "PKTYPE 1 0 28 4",
            "PKTYPE 1 1 B2 122", "PKTYPE 1 1 26 2", "PKTYPE 1 1 2C 5",
            "PKTYPE 1 1 74 3", "PKTYPE 1 1 7E 4", "PKTYPE 1 1 90 114",
            "PKTYPE 1 1 A2 387", "PKTYPE 1 1 42 1", "PKTYPE 1 1 50 1",
            "PKTYPE 2 1 C2 1", "PKTOTAL sw=645 d3=0 bad=0",
            "TARGET 4F9FC4 1 643 1", "TARGETS 1 1 643 1 outside=0,0,0",
        ]
        self.device = [
            "ENTRY packet_draw 5", "PKTYPE 1 0 40 5", "PKTYPE 1 1 82 7",
            "PKTOTAL sw=0 d3=12 bad=0", "TARGET 4F15B4 0 12 0",
            "TARGETS 1 0 12 0 outside=0,0,0",
        ]
        self.calls = [f"TILE165 {i} {n}" for i, n in enumerate((127, 128, 129, 1, 257, 2, 1))]
        self.fills = ["FILL165 wide=126 scalar=1 tiles=151"]
        self.tests = [f"TILETEST {i} {n} 0" for i, n in enumerate((1, 1, 2, 1, 3, 1, 1))]
        self.sinks = [f"SINK165 {i} {n}" for i, n in enumerate((100, 107, 230, 126, 1, 1, 0))]
        self.tests.extend(self.sinks)
        self.tests.append("TILEERR bad=0 lost=0")

    def test_software_counts_and_sampling_boundaries(self):
        lines = self.packets + self.calls
        self.assertIn("Replaced 645", check_tiles(lines + self.fills, False, False))
        self.assertIn("Compared 10/645", check_tiles(lines + self.tests, False, True))
        for i, row in enumerate(self.calls):
            for altered in (self.calls[:i] + self.calls[i + 1:], self.calls + [row],
                            self.calls[:i] + [row + "0"] + self.calls[i + 1:]):
                with self.subTest(row=row), self.assertRaises(ValueError):
                    check_tiles(self.packets + altered + self.fills, False, False)

    def test_packet_identity_and_phases(self):
        lines = self.packets + self.calls + self.fills
        # Same overall number, but entries moved between destination groups.
        for old, new in (("1 1 42", "1 1 C2"), ("0 0 22", "1 0 22"),
                         ("1 1 A2", "1 1 90"), ("draw 5", "draw 4")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_tiles([s.replace(old, new) for s in lines], False, False)

    def test_failed_missing_or_excess_comparisons(self):
        lines = self.packets + self.calls + self.tests
        for old, new in (("0 1 0", "0 1 1"), ("TILETEST 1 1", "TILETEST 1 2"),
                         ("TILETEST 2 2", "TILETEST 2 1"), ("TILETEST 6", "TILETEST 0"),
                         ("bad=0 lost", "bad=1 lost"), ("lost=0", "lost=1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_tiles([s.replace(old, new) for s in lines], False, True)
        for changed in (lines[:-1], lines + ["DIFF165 1"], lines + self.fills):
            with self.assertRaises(ValueError):
                check_tiles(changed, False, True)

    def test_draw_callers_and_exclusive_paths(self):
        lines = self.packets + self.calls + self.tests
        for old, new in (("0 100", "0 130"), ("2 230", "2 258"), ("1 107", "1 157"),
                         ("3 126", "3 125"), ("3 126", "3 184"), ("6 0", "4 0")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_tiles([s.replace("SINK165 " + old, "SINK165 " + new) for s in lines],
                            False, True)
        # All lit calls may overlap, even when using the lit-only draw.
        # Mask-only draws preclude both regular and overlap calls.
        full = [f"SINK165 {i} {n}" for i, n in enumerate((129, 129, 257, 129, 0, 0, 0))]
        check_tiles([s for s in lines if not s.startswith("SINK165")] + full, False, True)
        with self.assertRaises(ValueError):
            check_tiles(lines + [self.sinks[0]], False, True)
        with self.assertRaises(ValueError):
            check_tiles([s for s in lines if s != self.sinks[0]], False, True)

    def test_fill_invocations_and_length_bound(self):
        lines = self.packets + self.calls
        check_tiles(lines + [f"FILL165 wide=0 scalar=127 tiles={127 * 5376}"], False, False)
        for bad in ("wide=127 scalar=1 tiles=151", "wide=0 scalar=126 tiles=1",
                    f"wide=127 scalar=0 tiles={127 * 5376 + 1}", "wide=127 scalar=0 tiles=-1"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                check_tiles(lines + ["FILL165 " + bad], False, False)

    def test_zero_software_counts_for_direct3d(self):
        lines = self.device + [f"TILE165 {i} 0" for i in range(7)]
        fills = ["FILL165 wide=0 scalar=0 tiles=0"]
        tests = [f"TILETEST {i} 0 0" for i in range(7)]
        tests.extend(f"SINK165 {i} 0" for i in range(7))
        tests.append("TILEERR bad=0 lost=0")
        check_tiles(lines + fills, True, False)
        check_tiles(lines + tests, True, True)
        for changed, control in ((lines[:-1] + ["TILE165 6 1"] + fills, False),
                                 (lines + ["FILL165 wide=0 scalar=0 tiles=1"], False),
                                 (lines + ["TILETEST 0 1 0"] + tests[1:], True),
                                 (lines + tests[:7] + ["SINK165 0 1"] + tests[8:], True),
                                 (lines + tests, False), (lines + fills, True)):
            with self.assertRaises(ValueError):
                check_tiles(changed, True, control)

    def test_old_build_requires_absence_of_all_markers(self):
        legacy = ["TILES n=1 x=640 y=480", "FILL calls=1 rect=1 bad=0"]
        self.assertIsNone(check_tiles(legacy, False, None))
        for row in self.calls + self.tests + self.fills + ["DIFF165 1"]:
            with self.subTest(row=row), self.assertRaises(ValueError):
                check_tiles(legacy + [row], False, None)
        for control in (True, False):
            with self.assertRaises(ValueError):
                check_tiles(self.packets, False, control)


class TileBuildTests(unittest.TestCase):
    def test_tile_modes(self):
        main = {a: (1, n, False) for a, n in TILE_ENTRIES.items()}
        control = {a: (1, n, False) for a, n in TILE_OBSERVERS.items()}
        self.assertIsNone(tile_mode({}))
        self.assertIs(tile_mode(main), False)
        self.assertIs(tile_mode(control), True)
        for hooks in (main, control):
            for addr in hooks:
                missing = hooks.copy()
                del missing[addr]
                with self.subTest(addr=addr), self.assertRaises(ValueError):
                    tile_mode(missing)
        with self.assertRaises(ValueError):
            tile_mode({**main, **control})


class CallTraceTests(unittest.TestCase):
    def test_totals_are_per_phase(self):
        a = "TARGET 4CC38C 0 7 0"
        b = "TARGET 4CE89C 14 2 1"
        end = "TARGETS 2 14 9 1 outside=0,0,0"
        self.assertEqual(targets([a, "other", b, end])[CD], (14, 2, 1))
        for bad in ([a, end], [a, b], [a, b, end, end], [a, a, b, end],
                    [a, b, end.replace("14 9", "9 14")],
                    [a, b, end.replace("0,0,0", "0,0,1")],
                    [a.replace("4CC38C", "400000"), b, end],
                    [a.replace("4CC38C", "51DA00"), b, end]):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                targets(bad)

    def test_actual_install_wins_over_map(self):
        self.assertEqual(bucket(CD, set(), {CD}, set()), "GOG CD stub")
        self.assertEqual(bucket(CD, {CD}, {CD}, set()), "installed")
        self.assertEqual(bucket(1, set(), {1}, set()), "mapped original")
        self.assertEqual(bucket(1, set(), set(), {1}), "import")
        self.assertEqual(bucket(1, set(), set(), set()), "unresolved")

    def test_visibility_checks_use_per_target_counts(self):
        line = "BOUNDS accepted=7 rejected=2 bypass=1 bad=0 resets=5 queries=3 sound_bad=0"
        counts = {BOUNDS: (0, 9, 0), RESET: (1, 4, 0), DEVICE: (0, 3, 0)}
        self.assertIn("7 accepted", check_bounds([line], counts, set()))
        for old, new in [("bad=0", "bad=1"), ("rejected=2", "rejected=3"),
                         ("bypass=1", "bypass=8"), ("resets=5", "resets=4"),
                         ("queries=3", "queries=5"), ("sound_bad=0", "sound_bad=2")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_bounds([line.replace(old, new)], counts, set())
        with self.assertRaises(ValueError):
            check_bounds([line], counts, {DEVICE})
        entries = ["ENTRY hierarchy_visible 10", "ENTRY sound_request_reset 6",
                   "ENTRY sound_device_state 5", "ENTRY sound_channel_state 12"]
        hooks = {BOUNDS, RESET, DEVICE, CHANNEL}
        self.assertIn("sound_channel_state 12", check_bounds(entries, counts, hooks))
        with self.assertRaises(ValueError):
            check_bounds(["ENTRY hierarchy_visible 8", *entries[1:]], counts, hooks)

    def test_packet_control_needs_complete_matching_results(self):
        counts = {CORNER: (0, 8, 0), GRADIENTS: (0, 3, 0), SOFTWARE: (0, 6, 0)}
        lines = ["PACKETS pass=6 reject=2 grad=3 line=1 affine=1 persp=3 solid=1 d3d=0 skipped=0",
                 "CHANNELS raw=0 inset=0 wrap=0 light=2 reproj=3",
                 *(f"CHECK{i} bad=0" for i in range(4))]
        self.assertIn("6 packets", check_packets(lines, counts, set(), False))
        for old, new in [("pass=6", "pass=7"), ("grad=3", "grad=0"), ("line=1", "line=0"),
                         ("bad=0", "bad=1"), ("skipped=0", "skipped=1"),
                         ("light=2", "light=4"), ("raw=0", "raw=3")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_packets([s.replace(old, new) for s in lines], counts, set(), False)
        counts = {CORNER: (0, 8, 0), D3D: (0, 7, 0)}
        lines[:2] = [
            "PACKETS pass=6 reject=2 grad=0 line=1 affine=0 persp=0 solid=0 d3d=6 skipped=0",
            "CHANNELS raw=1 inset=2 wrap=0 light=0 reproj=0",
        ]
        self.assertIn("3 textured", check_packets(lines, counts, set(), True))
        for missing in (lines[1:], lines[:-1], lines + lines[-1:]):
            with self.assertRaises(ValueError):
                check_packets(missing, counts, set(), True)

    def test_packet_entries_validate_route_and_install_set(self):
        counts = {CORNER: (0, 20, 0), D3D: (0, 7, 0)}
        hooks = set(PACKET_ENTRIES)
        hits = [f"ENTRY {name} {sum(counts.get(a, ()))}" for a, name in PACKET_ENTRIES.items()]
        self.assertIn("packet_d3d 7", check_packets(hits, counts, hooks, True))
        for lines, installed, mode in [(hits[:-1], hooks, True), (hits, hooks, False),
                                       (hits, hooks - {SOFTWARE}, True),
                                       (hits + ["PACKETS pass=3"], hooks, True)]:
            with self.assertRaises(ValueError):
                check_packets(lines, counts, installed, mode)
        with self.assertRaises(ValueError):
            check_packets(hits, {**counts, D3D: (1, 7, 0)}, hooks, True)

    def test_sprite_comparisons_separate_synthetic_uv_inputs(self):
        lines = ["SPRITE point=5 segment=3 near=1 rejected=0 pairs=4096 waves=4096 skipped=0",
                 *(f"SPRITE{i} bad=0" for i in range(4))]
        counts = {POINT: (0, 5, 0), SEGMENT: (0, 3, 0),
                  UV_PAIR: (0, 4096, 0), UV_WAVES: (0, 4096, 0)}
        self.assertIn("synthetic", check_sprites(lines, counts, set()))
        for old, new in [("bad=0", "bad=1"), ("skipped=0", "skipped=1"),
                         ("point=5", "point=4"), ("rejected=0", "rejected=4"),
                         ("pairs=4096", "pairs=4095")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_sprites([s.replace(old, new) for s in lines], counts, set())
        for counts2 in [{**counts, UV_PAIR: (0, 4095, 0)}, {**counts, SEGMENT: (0, 0, 0)}]:
            with self.assertRaises(ValueError):
                check_sprites(lines, counts2, set())
        counts = {POINT: (0, 5, 0), SEGMENT: (0, 3, 0)}
        hits = [f"ENTRY {name} {sum(counts.get(a, ()))}" for a, name in SPRITE_ENTRIES.items()]
        self.assertIn("uv_pair 0", check_sprites(hits, counts, set(SPRITE_ENTRIES)))
        with self.assertRaises(ValueError):
            check_sprites(hits, counts, {POINT})
        with self.assertRaises(ValueError):
            check_sprites(hits + lines, counts, set(SPRITE_ENTRIES))

    def test_queue_control_rejects_missing_or_failed_cases(self):
        counts = {QUEUE_UPDATE: (0, 19, 0), QUEUE_SUBMIT: (1, 4, 0)}
        line = ("QUEUE update=19 submit=5 bad=0 fixtures=2560 errors=0 "
                "alloc=3 taken=2 hits=5 stops=0")
        self.assertIn("muted fixtures", check_queue([line], counts, set()))
        for old, new in [("bad=0", "bad=1"), ("errors=0", "errors=1"),
                         ("fixtures=2560", "fixtures=2559"), ("taken=2", "taken=4"),
                         ("submit=5", "submit=4"), ("update=19", "update=18")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_queue([line.replace(old, new)], counts, set())
        with self.assertRaises(ValueError):
            check_queue([line, "QDIFF error"], counts, set())

    def test_mixer_calls_need_matching_targets_and_channels(self):
        counts = {QUEUE_UPDATE: (0, 19, 0), QUEUE_SUBMIT: (1, 4, 0),
                  0x4D1448: (0, 7, 0), 0x4D0BAC: (1, 2, 0), 0x4D1870: (0, 1, 0),
                  0x4CD280: (0, 1, 0), 0x4D1AA8: (0, 1, 0),
                  0x4CD22C: (0, 2, 0), 0x4D1DD4: (0, 2, 0)}
        hits = [f"ENTRY {name} {sum(counts.get(a, ()))}" for a, name in QUEUE_ENTRIES.items()]
        line = "MIX update=7 alloc=3 accepted=3 stop=1 unknown=0 queries=41 active=2"
        installed = set(QUEUE_ENTRIES)
        self.assertIn("3/3", check_queue(hits + [line], counts, installed))
        for old, new in [("queries=41", "queries=39"), ("accepted=3", "accepted=4"),
                         ("unknown=0", "unknown=1"), ("stop=1", "stop=0")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_queue(hits + [line.replace(old, new)], counts, installed)
        with self.assertRaises(ValueError):
            check_queue(hits + [line], counts, installed - {QUEUE_UPDATE})
        with self.assertRaises(ValueError):
            check_queue(hits + [line, "QUEUE bad=0"], counts, installed)

    def test_original_virtual_calls_match_each_method(self):
        lines = ["INDIRECT 432704 4", "INDIRECT 448730 7",
                 "TRACK track=7 object=4 active=6 pending=2 modes=43 frame=4 "
                 "children=11 sound=2 fixtures=480 bad=0"]
        self.assertIn("2 sound requests", check_tracks(lines, {}, set()))
        for old, new in [("track=7", "track=6"), ("object=4", "object=5"),
                         ("fixtures=480", "fixtures=479"), ("bad=0", "bad=1"),
                         ("sound=2", "sound=0"), ("modes=43", "modes=256"),
                         ("pending=2", "pending=7"), ("children=11", "children=21")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_tracks([s.replace(old, new) for s in lines], {}, set())
        for wrong in ["TRACKDIFF 1", "ENTRY track_step 0"]:
            with self.assertRaises(ValueError):
                check_tracks(lines + [wrong], {}, set())

    def test_virtual_entries_can_exceed_pointer_counts(self):
        hits = {0x432704: 4, 0x448730: 9}
        lines = [f"ENTRY {name} {hits.get(a, 0)}" for a, name in TRACK_ENTRIES.items()]
        lines += ["INDIRECT 432704 4", "INDIRECT 448730 7"]
        installed = set(TRACK_ENTRIES)
        self.assertIn("2 outside counted calls", check_tracks(lines, {}, installed))
        with self.assertRaises(ValueError):
            check_tracks(lines, {0x448730: (0, 3, 0)}, installed)
        with self.assertRaises(ValueError):
            check_tracks(lines, {}, installed - {0x4169B8})
        with self.assertRaises(ValueError):
            check_tracks(lines + ["TRACK bad=0"], {}, installed)

    def collect_trace(self):
        counts = {a: (0, 2, 0) for a in (0x472594, 0x4725CC, 0x4726A0, 0x4ADDCC, 0x4ADFEC,
                                         0x4AE960, 0x4DF338, 0x4E409C, 0x4E6E88)}
        return counts, [f"KIND {k} {int(k < 2)}" for k in range(8)]

    def test_original_collection_requires_register_and_state_comparisons(self):
        counts, lines = self.collect_trace()
        lines.append("COLLECT sprites=2 emitted=1 grad=1 bounds=2 mesh=2 parts=5 "
                     "visible=4 lights=2 mat=4 bad=0")
        self.assertIn("5 transforms", check_collect(lines, counts, set(), 2, False))
        for old, new in [("bad=0", "bad=1"), ("mat=4", "mat=3"), ("mesh=2", "mesh=1"),
                         ("KIND 1 1", "KIND 1 0"), ("grad=1", "grad=0"), ("bounds=2", "bounds=1"),
                         ("visible=4", "visible=6"), ("lights=2", "lights=0")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_collect([s.replace(old, new) for s in lines], counts, set(), 2, False)
        for trace in (lines[:-1], lines + ["DIFF163 code=10"], lines + ["KIND 8 0"]):
            with self.assertRaises(ValueError):
                check_collect(trace, counts, set(), 2, False)

    def test_collected_calls_reach_the_selected_backend(self):
        counts, lines = self.collect_trace()
        counts.update({a: (0, 2, 0) for a in (0x4CC82C, 0x4D4E00, 0x4D4E58, 0x4D4EA4,
                                               0x4E0704, 0x4CC630, 0x4D7E70, 0x4F15B4)})
        hits = {a: sum(counts.get(a, ())) for a in COLLECT_ENTRIES}
        hits.update({0x4EFA68: 1, 0x4EFA7C: 1, 0x4F0DEC: 2, 0x4D4E18: 2})
        lines.extend(f"ENTRY {name} {hits[a]}" for a, name in COLLECT_ENTRIES.items())
        lines.append("ENTRY render_mesh 2")
        hooks = set(hits)
        self.assertIn("2 blend calls", check_collect(lines, counts, hooks, 2, True))
        for old, new in [("surface_get_dc 1", "surface_get_dc 2"),
                         ("d3d_set_blend 2", "d3d_set_blend 0"),
                         ("render_mesh 2", "render_mesh 1"), ("sprite_bounds 2", "sprite_bounds 1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_collect([s.replace(old, new) for s in lines], counts, hooks, 2, True)
        with self.assertRaises(ValueError):
            check_collect(lines, counts, hooks - {0x4D4E58}, 2, True)

    def test_collect_view_words_allows_batch172_callers(self):
        base_counts, base_lines = self.collect_trace()
        base_counts.update({a: (0, 2, 0) for a in (0x4CC82C, 0x4D4E00, 0x4D4E58, 0x4D4EA4,
                                                   0x4E0704, 0x4CC630, 0x4D7E70, 0x4F15B4)})
        def make(view_triple):
            counts = base_counts | {0x4E0704: view_triple}
            hits = {a: sum(counts.get(a, ())) for a in COLLECT_ENTRIES}
            hits.update({0x4EFA68: 1, 0x4EFA7C: 1, 0x4F0DEC: 2, 0x4D4E18: 2})
            lines = base_lines + [f"ENTRY {name} {hits[a]}" for a, name in COLLECT_ENTRIES.items()]
            lines.append("ENTRY render_mesh 2")
            return lines, counts, set(hits)

        # Pre-172 rejects extra 4E0704 calls.
        lines6, counts6, hooks = make((0, 6, 0))
        with self.assertRaises(ValueError):
            check_collect(lines6, counts6, hooks, 2, True)
        # With hud_reticle (0x4ADB58) installed, requires at least 3*polls in-mission and 0 outside.
        self.assertIn("2 blend calls", check_collect(lines6, counts6, hooks | {0x4ADB58}, 2, True))
        lines11, counts11, _ = make((0, 11, 0))
        self.assertIn("2 blend calls", check_collect(lines11, counts11,
                                                     hooks | {0x4ADB58, 0x4740E4}, 2, True))
        for bad_triple in ((0, 5, 0), (1, 6, 0), (0, 6, 1)):
            blines, bcounts, _ = make(bad_triple)
            with self.subTest(view=bad_triple), self.assertRaises(ValueError):
                check_collect(blines, bcounts, hooks | {0x4ADB58}, 2, True)
        # With only player_hud_message_push (0x4740E4) installed, requires >= polls in-mission.
        lines4, counts4, _ = make((0, 4, 0))
        self.assertIn("2 blend calls", check_collect(lines4, counts4, hooks | {0x4740E4}, 2, True))
        lines1, counts1, _ = make((0, 1, 0))
        with self.assertRaises(ValueError):
            check_collect(lines1, counts1, hooks | {0x4740E4}, 2, True)

    def test_collect_render_part_head_allows_batch179_caller(self):
        base_counts, base_lines = self.collect_trace()
        base_counts.update({a: (0, 2, 0) for a in (0x4CC82C, 0x4D4E00, 0x4D4E58, 0x4D4EA4,
                                                   0x4E0704, 0x4CC630, 0x4D7E70, 0x4F15B4)})
        def make(head_triple):
            counts = base_counts | {0x4CC82C: head_triple}
            hits = {a: sum(counts.get(a, ())) for a in COLLECT_ENTRIES}
            hits.update({0x4EFA68: 1, 0x4EFA7C: 1, 0x4F0DEC: 2, 0x4D4E18: 2})
            lines = base_lines + [f"ENTRY {name} {hits[a]}" for a, name in COLLECT_ENTRIES.items()]
            lines.append("ENTRY render_mesh 2")
            return lines, counts, set(hits)

        lines8, counts8, hooks = make((0, 8, 0))
        with self.assertRaises(ValueError):
            check_collect(lines8, counts8, hooks, 2, True)
        self.assertIn("2 blend calls", check_collect(lines8, counts8, hooks | {0x4EAFF0}, 2, True))
        for bad_triple in ((0, 1, 0), (1, 8, 0), (0, 8, 1)):
            blines, bcounts, _ = make(bad_triple)
            with self.subTest(head=bad_triple), self.assertRaises(ValueError):
                check_collect(blines, bcounts, hooks | {0x4EAFF0}, 2, True)

    def walk_trace(self):
        counts = {a: (0, 3, 0) for a in (0x4F31A8, 0x4F32EC, 0x433BE8, 0x433CA0,
                                          0x4E06B0, 0x4DEF30)}
        return counts, ["FRAMEFROM dispatch=5 extra=0 lost=0", "INDIRECT 432704 5",
                        "ENTRY dispatch_object_frame 5"]

    def test_frame_dispatch_checks_each_original_return_address(self):
        counts, lines = self.walk_trace()
        lines = [s.replace("extra=0", "extra=1").replace("frame 5", "frame 6") for s in lines]
        lines.extend(["WALK setup=3 frames=3 sw=7 d3=0 max=3 bad=0",
                      "REPLAY steps=3 active=1 nodes=3 linked=1 random=0", "FRAMEAT 453F1F"])
        self.assertIn("7 grouped", check_walk(lines, counts, set(), 3, False))
        for old, new in (("453F1F", "453F1C"), ("frame 6", "frame 5"), ("extra=1", "extra=2")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_walk([s.replace(old, new) for s in lines], counts, set(), 3, False)

    def test_submit_requires_each_production_counter(self):
        for device, row, counts in [
                (False, "ratio=45 prepare=45 scan=45 d3=0 blend=0 entry=0", {}),
                (True, "ratio=0 prepare=0 scan=0 d3=7 blend=7 entry=7", {0x4F15B4: (0, 7, 0)})]:
            text = "SUBMIT164 " + row
            self.assertIn("Replaced", check_submit([text], counts, device, False))
            for item in row.split():
                with self.subTest(item=item), self.assertRaises(ValueError):
                    check_submit([text.replace(item, item.split("=")[0] + "=99")], counts, device, False)
            for bad in ("COMPARE164 ", "DIFF164 ", "EDGE164 0 0", text):
                with self.assertRaises(ValueError):
                    check_submit([text, bad], counts, device, False)

    def test_original_edge_octants_and_scan_sampling(self):
        lines = ["COMPARE164 bad=0 preps=129 scans=129 samples=2 packets=0",
                 "D3CMP fixtures=0 blend=0 states=0 draws=0 tl=0 vertices=0"]
        lines.extend(f"EDGE164 {i} {16 + (i == 3)}" for i in range(8))
        self.assertIn("129 edges", check_submit(lines, {}, False, True))
        for old, new in (("EDGE164 3 17", "EDGE164 3 16"), ("samples=2", "samples=1"),
                         ("scans=129", "scans=128"), ("bad=0", "bad=1"), ("draws=0", "draws=1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_submit([s.replace(old, new) for s in lines], {}, False, True)

    def test_original_device_replay_excludes_synthetic_draws(self):
        counts = {0x4F15B4: (0, 7, 0)}
        lines = ["COMPARE164 bad=0 preps=0 scans=0 samples=0 packets=7",
                 "D3CMP fixtures=80 blend=72 states=8 draws=7 tl=5 vertices=6"]
        lines.extend(f"EDGE164 {i} 0" for i in range(8))
        self.assertIn("7 draws", check_submit(lines, counts, True, True))
        for old, new in (("fixtures=80", "fixtures=72"), ("blend=72", "blend=80"),
                         ("states=8", "states=0"), ("draws=7", "draws=79"),
                         ("tl=5", "tl=7"), ("vertices=6", "vertices=9")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_submit([s.replace(old, new) for s in lines], counts, True, True)

    def test_bucket_control_reconciles_original_traversal(self):
        counts, lines = self.walk_trace()
        lines.extend(["WALK setup=3 frames=3 sw=7 d3=0 max=3 bad=0",
                      "REPLAY steps=3 active=1 nodes=3 linked=1 random=0"])
        self.assertIn("7 grouped", check_walk(lines, counts, set(), 3, False))
        with self.assertRaises(ValueError):
            check_walk(lines, counts, set(), 3, True)
        for old, new in [("frames=3", "frames=2"), ("nodes=3", "nodes=1"), ("max=3", "max=2"),
                         ("bad=0", "bad=1"), ("extra=0", "extra=1"), ("lost=0", "lost=1"),
                         ("steps=3", "steps=2"), ("frame 5", "frame 6")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_walk([s.replace(old, new) for s in lines], counts, set(), 3, False)
        for trace in (lines[:-1], lines + ["WALKDIFF 1"], lines + ["FRAMEAT 453F1F"]):
            with self.assertRaises(ValueError):
                check_walk(trace, counts, set(), 3, False)

    def test_packet_consumer_and_surface_accounting(self):
        for d3d in (False, True):
            counts, lines = self.walk_trace()
            locks = 0 if d3d else 5
            counts[0x4F15B4 if d3d else 0x4F9FC4] = (0, 9, 0)
            hits = {a: sum(counts.get(a, ())) for a in WALK_ENTRIES}
            hits.update({0x4F32C4: 2, 0x4E7B5C: locks, 0x4E7B78: locks})
            lines.extend(f"ENTRY {name} {hits[a]}" for a, name in WALK_ENTRIES.items())
            lines.append(f"BACKBUFFER locks={locks} unlocks={locks} bad=0")
            hooks = set(hits)
            self.assertIn("submissions 9", check_walk(lines, counts, hooks, 3, d3d))
            with self.assertRaises(ValueError):
                check_walk(lines, counts, hooks, 3, not d3d)
            with self.assertRaises(ValueError):
                check_walk(lines, counts, hooks - {0x433BE8}, 3, d3d)
            for trace in (lines[:-1], lines + ["REPLAY steps=3"],
                          lines[:-1] + [lines[-1][:-1] + "1"]):
                with self.assertRaises(ValueError):
                    check_walk(trace, counts, hooks, 3, d3d)

    def test_frame_state_and_track_origins(self):
        counts = {a: (0, 3, 0) for a in (0x4DF30C, 0x4E751C, 0x4F3858, 0x433F1C)}
        counts.update({0x46CFEC: (0, 6, 0), 0x484E94: (0, 1, 0)})
        common = ["ENTRY dispatch_object_track 5", "INDIRECT 448730 4",
                  "ORIGIN dispatch=4 extra=1 lost=0", "EXTRA 453F1F"]
        ref = common + ["LOOP latch=3 view=3 menu=6 key=3 overlay=3 resume=1 bad=0"]
        self.assertIn("3 frames", check_loop(ref, counts, set(), 3))
        for old, new in [("EXTRA 453F1F", "EXTRA 453F20"), ("lost=0", "lost=1"),
                         ("extra=1", "extra=2"), ("menu=6", "menu=3"), ("bad=0", "bad=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_loop([s.replace(old, new) for s in ref], counts, set(), 3)
        live = common + [f"ENTRY {name} {sum(counts.get(a, ()))}"
                         for a, name in LOOP_ENTRIES.items()]
        live.append("FILL calls=3 rect=3 bad=0")
        hooks = set(LOOP_ENTRIES)
        self.assertIn("fills 3", check_loop(live, counts, hooks, 3))
        with self.assertRaises(ValueError):
            check_loop(live, counts, hooks - {0x4E751C}, 3)
        for old, new in [("rect=3", "rect=1"), ("bad=0", "bad=1"), ("key 3", "key 0")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_loop([s.replace(old, new) for s in live], counts, hooks, 3)

    def test_dispatch_comparisons_are_scoped(self):
        counts = {OBJECT: (0, 9, 0), PLAYER: (0, 3, 0), VIEW: (0, 3, 0)}
        line = ("NODE player=3 actor=2 no=1 virtual=6 view=3 selected=25 bodies=5 "
                "motions=5 fixtures=6000 routes=40 bad=0 skipped=0")
        self.assertIn("counted only", check_dispatch([line], counts, set()))
        for old, new in [("actor=2", "actor=3"), ("virtual=6", "virtual=5"),
                         ("bad=0", "bad=1"), ("skipped=0", "skipped=1"),
                         ("motions=5", "motions=6"), ("routes=40", "routes=39")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_dispatch([line.replace(old, new)], counts, set())

    def test_live_dispatch_separates_pointer_counts(self):
        counts = {OBJECT: (0, 9, 0), PLAYER: (0, 3, 0), ACTOR: (0, 2, 0), VIEW: (0, 3, 0)}
        hits = {a: sum(v) for a, v in counts.items()}
        hits[NODE] = 12
        lines = [f"ENTRY {name} {hits.get(a, 0)}" for a, name in DISPATCH.items()]
        lines += ["ROUTE skip=1 actor=2 selector=0 virtual=6 lost=0 invalid=0",
                  "INDIRECT 44425C 12", "INDIRECT 432704 4", "INDIRECT 448730 2"]
        installed = set(DISPATCH) | {CALLBACK}
        self.assertIn("432704 4 (original)", check_dispatch(lines, counts, installed))
        self.assertIn("432704 4 (installed)", check_dispatch(lines, counts, installed | {0x432704}))
        for old, new in [("lost=0", "lost=1"), ("invalid=0", "invalid=1"),
                         ("432704 4", "432704 3"), ("448730", "448731"),
                         ("44425C 12", "44425C 11"), ("448730", "432704")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_dispatch([s.replace(old, new) for s in lines], counts, installed)

    def test_controls_reject_gaps(self):
        clip = "CLIPCOMPARE calls=6 lines=0 cross=1 new=2 skipped=0 bad=0 groups=1,1,1,1,1,1"
        frame = "FRAMECOMPARE rate=1000000 rate_bad=0 frames=9 frame_bad=0 transform=4 transform_bad=0"
        self.assertIn("6 clips", control([clip, frame], 9))
        for old, new in [("bad=0", "bad=1"), ("skipped=0", "skipped=1"),
                         ("calls=6", "calls=7"), ("groups=1,1", "groups=0,2"),
                         ("rate=1000000", "rate=100"), ("frames=9", "frames=1"),
                         ("transform=4", "transform=0"), ("transform_bad=0", "transform_bad=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                control([s.replace(old, new) for s in [clip, frame]], 9)


if __name__ == "__main__":
    unittest.main()
