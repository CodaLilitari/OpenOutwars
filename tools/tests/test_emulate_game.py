"""Tests for tools/emulate_game.py and tools/win32_emulator.py.

Playing the game needs the unicorn module and its files; those tests run when
both are present (OW_TEST_GAME_DIR names the game directory) and are skipped
otherwise. Playing all of the small recordings again takes an hour, so here it
is the beginning of one; see docs/traces.md for the rest.
"""
from __future__ import annotations

import contextlib
import io
import os
import random
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import emulate_game as eg  # noqa: E402
import win32_emulator as w32  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
SMALL = ROOT / "traces" / "emulated"
SQUADS = "3,10,-20,30,16,0x3;7,1,2,3,0,0x0"


def line(tick: int, before: int, ends: int, clock: int, keys: str = "0x101", x: int = 5, fired: str = "-",
         squads: str = SQUADS, mouse: str = "0 0", step: str = "2 32259", picture: int | None = None,
         view: str = "", heard: str = "", after: str = "", music: str = "") -> str:
    head = f"{tick} {step} {keys} {mouse} {x} -6 7 100 0 0 0 0 0 50 50 280 0 1 0x0 0"
    seen = "" if picture is None else f" p={picture:#x}"
    return f"T {head} | {fired} | {squads} | r={before:#x} c={clock} e={ends:#x}{seen}" + \
        "".join(f" {when}={what}" for when, what in (("v", view), ("s", heard), ("f", after), ("m", music)) if what)


def made_up(updates: int = 40, whole: str = "") -> eg.Trace:
    """A recording that nobody played: five numbers are drawn in each update and two before the next, one of them now
    and then by the picture. After the last update there is none."""
    lines, state, clock, r = [], 0x12345678, 0, random.Random(5)
    for t in range(updates):
        step = "2 0" if t == 0 else r.choice(("2 32259", "1 16667"))
        clock += int(step.split()[1]) + (600 if t == 0 else 0)
        lines.append(line(t, state, eg.draw(state, 5), clock, r.choice(("0x101", "0x2")), x=t * t, step=step,
                          mouse=r.choice(("0 0", "3 -4")),
                          picture=eg.draw(state, 5 + (t % 3 == 0)) if t + 1 < updates else None,
                          view=f"0,{t},-7@1,{-t},300" if t + 1 < updates else "",
                          heard=f"58@1,{t},-3;/52.1" if t % 4 == 0 else "",
                          after=("81.1@1,2,3", "5d;71;72", "9a@7,8,9;81.1@1,2,3")[t % 3] if t % 5 else "",
                          music="c*0;c3-f200303" if t == 0 else f"w*{t}" if t % 7 == 0 else ""))
        state = eg.draw(state, 7)
    header = {"mission": "Nowhere", "driver": "99", "rng_at_load": "0x10", "rng_after_load": "0x20"}
    return eg.Trace(header | ({"whole": whole} if whole else {}), lines, [(4, 2, b"\1\2\3")])


class PlanTests(unittest.TestCase):
    def test_light(self):
        self.assertEqual(eg.ACTIONS[54], (0x56,))
        self.assertEqual([i for i, (k, _, _) in enumerate(eg.plan("light", 70, 1)) if k], [3, 4, 63, 64])

    def test_every_binding_has_a_distinct_code_even_after_a_rebind(self):
        from unittest.mock import Mock
        memory = {}
        game = object.__new__(eg.Game)
        game.mu, game.codes = Mock(), {}
        game.r8 = lambda at: memory.get(at, 0)
        game.mu.mem_write.side_effect = lambda at, data: memory.update({at: data[0]})
        actions = sorted({i for both in eg.ACTIONS for i in both})
        for i in actions:
            game._press(i)
        self.assertEqual(len(set(game.codes.values())), len(actions))
        before = dict(game.codes)
        memory.clear()
        for i in reversed(actions):
            game._press(i)
        self.assertEqual(before, game.codes)

    def test_the_same_seed_gives_the_same_keys(self):
        for kind in eg.PLANS:
            self.assertEqual(eg.plan(kind, 300, 4), eg.plan(kind, 300, 4))
            self.assertEqual(len(eg.plan(kind, 300, 4)), 300)
        self.assertNotEqual(eg.plan("fight", 300, 4), eg.plan("fight", 300, 5))

    def test_every_key_that_the_program_knows_is_pressed(self):
        keys = {kind: 0 for kind in ("wild", "lock", "fight", "aim", "light")}
        for kind in keys:
            for down, _, _ in eg.plan(kind, 3000, 1):
                keys[kind] |= down
        locks = 1 << 27 | 1 << 28
        self.assertEqual(keys["wild"] >> 16, 0, "it would change what the older recordings press")
        self.assertEqual(keys["lock"] ^ keys["fight"], locks, "a fight that keeps and lets go of its targets")
        self.assertEqual(keys["aim"] >> 35, (1 << 19) - 1, "all that aim, and a weapon each")
        # The view before is not pressed, and what his wings do comes with what he does on foot.
        alone = 1 << 10 | sum(1 << i for i in range(29, 35))
        self.assertEqual(keys["wild"] | keys["aim"] | locks | keys["light"],
                         sum(1 << i for i, actions in enumerate(eg.ACTIONS) if actions) & ~alone)
        self.assertLessEqual(len({a for actions in eg.ACTIONS for a in actions}), len(eg.SPARE))

    def test_keys_by_hand(self):
        self.assertEqual(eg.plan("0x101*2,2*1", 5, 1), [(0x101, 0, 0)] * 2 + [(2, 0, 0)] + [(0, 0, 0)] * 2)
        with self.assertRaises(ValueError):
            eg.plan("dance", 5, 1)

    def test_the_mouse_moves_only_when_it_is_asked_for(self):
        self.assertEqual({k[1:] for k in eg.Run.new("Mik01", 400, "wild").keys}, {(0, 0)})
        self.assertGreater(len({k[1:] for k in eg.Run.new("Mik01", 400, "wild", mouse=True).keys}), 5)
        aims = [k[1:] for k in eg.Run.new("Mik01", 4000, "aim", mouse=True).keys]
        self.assertTrue(any(abs(right) == 1 for right, _ in aims), "a single one, which does not turn him")
        self.assertTrue(any(abs(right) > 100 for right, _ in aims))

    def test_explicit_load_and_spawn_states(self):
        # No key plan, clock or later state changes when fixing the two seeds.
        base = eg.Run.new("test", 8, "fight", 17, "vary")
        run = eg.Run.new("test", 8, "fight", 17, "vary", at_load=0, at_spawn=0xFFFFFFFF)
        self.assertEqual((run.at_load, run.at_spawn), (0, 0xFFFFFFFF))
        self.assertEqual(run.keys, base.keys)
        self.assertEqual(run.steps, base.steps)
        self.assertEqual(run.states, [])
        self.assertEqual(eg.Run.new("test", 8, seed=17, at_spawn=1).at_load, base.at_load)
        for bad in ({"at_load": 1 << 32}, {"at_spawn": -1}, {"at_load": 0, "woman": True}):
            with self.assertRaises(ValueError):
                eg.Run.new("test", 1, **bad)

    def test_a_man_or_a_woman(self):
        for seed in range(1, 6):
            self.assertEqual(eg.Run.new("Mik01", 1, seed=seed, woman=True).at_load >> 16 & 1, 1)
            self.assertEqual(eg.Run.new("Mik01", 1, seed=seed, woman=False).at_load >> 16 & 1, 0)


class FormTests(unittest.TestCase):
    def test_what_is_changed_in_a_file(self):
        r = random.Random(3)
        for _ in range(50):
            old = bytes(r.randrange(4) for _ in range(r.randrange(1, 60)))
            new = bytearray(old)
            for _ in range(r.randrange(4)):
                at = r.randrange(len(new) + 1)
                new[at:at + r.randrange(3)] = bytes(r.randrange(256) for _ in range(r.randrange(4)))
            change = eg.changes(old, bytes(new))
            self.assertEqual(eg.changed(old, change), bytes(new))
            self.assertEqual(eg.change_parse(eg.change_text(change)), change)

    def test_how_many_draws(self):
        self.assertEqual(eg.draws_between(5, 5), 0)
        self.assertEqual(eg.draws_between(5, eg.draw(5, 321)), 321)
        self.assertIsNone(eg.draws_between(5, 6, 1000))
        self.assertEqual(eg.draw(0), 0x3039)

    def test_a_small_recording_is_read_as_it_was_written(self):
        trace = made_up()
        one, two = eg.Small.read(eg.small(trace, "a") + "\n" + eg.small(trace, "b", 9))
        self.assertEqual((one.name, two.name, len(one.hashes), len(two.hashes)), ("a", "b", 40, 9))
        ups = [eg.Update.parse(text) for text in trace.lines]
        run = one.run
        self.assertEqual((run.mission, run.at_load, run.keyboard, one.driver), ("Nowhere", 0x10, True, 99))
        self.assertEqual(run.keys, [(int(u.head[2], 16), int(u.head[3]), int(u.head[4])) for u in ups])
        self.assertEqual(run.steps, [int(u.head[1]) for u in ups])
        self.assertEqual(run.clocks, [int(u.more["c"]) for u in ups])
        self.assertEqual(run.states, [int(u.more["r"], 16) for u in ups])
        self.assertEqual(run.change, trace.change)
        self.assertEqual(one.hashes, [eg.line_hash(text) for text in trace.lines])
        self.assertEqual(one.moves, [int(t % 3 == 0) for t in range(39)] + [-1])
        self.assertEqual(two.run.keys, run.keys[:9])
        self.assertEqual(one.heard, eg.heard_hashes(ups))
        self.assertEqual((len(one.heard), len(two.heard)), (2, 1))
        self.assertEqual(one.heard[1], eg.fnv("".join(f"{t} " + f"58@1,{t},-3;/52.1" * (t % 4 == 0) + " " +
                                                      ("81.1@1,2,3", "5d;71;72", "9a@7,8,9;81.1@1,2,3")[t % 3] *
                                                      (t % 5 > 0) + " " + f"w*{t}" * (t % 7 == 0) + "\n"
                                                      for t in range(30, 40))))
        self.assertIsNone(one.run.whole)

    def test_a_player_who_is_whole_again(self):
        text = eg.small(made_up(whole="50,40"), "a")
        self.assertIn(" whole 50,40 name a\n", text)
        self.assertEqual(eg.Small.read(text)[0].run.whole, (50, 40))
        self.assertEqual(eg.whole_of({"whole": "7,0"}), (7, 0))
        self.assertIsNone(eg.whole_of({}))

    def test_the_level_of_detail(self):
        run = eg.Run.new("Mik01", 2, detail=1)
        self.assertEqual((run.detail, eg.Run.new("Mik01", 2).detail), (1, None))
        self.assertEqual((eg.detail_of({"detail": "0"}), eg.detail_of({})), (0, None))
        with self.assertRaisesRegex(ValueError, "detail"):
            eg.small(eg.Trace(made_up().header | {"detail": "1"}, made_up().lines), "a")

    def test_an_older_small_recording_says_nothing_of_the_pictures(self):
        text = eg.small(made_up(), "a")
        older = "\n".join(part for part in text.splitlines() if not part.startswith("moves "))
        self.assertEqual(eg.Small.read(older)[0].moves, [-1] * 40)
        self.assertEqual(eg.Small.read(older)[0].hashes, eg.Small.read(text)[0].hashes)
        older = "\n".join(part for part in text.splitlines() if not part.startswith("heard "))
        self.assertEqual(eg.Small.read(older)[0].heard, [], "nor of the sounds")

    def test_the_hash_is_of_what_the_update_did(self):
        a = eg.line_hash(line(4, 0x10, 0x20, 900))
        self.assertEqual(a, eg.line_hash(line(4, 0x11, 0x20, 901)), "where it began is given to the engine")
        self.assertEqual(a, eg.line_hash(line(4, 0x10, 0x20, 900, picture=0x99, heard='"judd/hooah"', music="w/")),
                         "what comes later and what is heard have their own places")
        seen = eg.line_hash(line(4, 0x10, 0x20, 900, picture=0x99, view="0,1,2@3,4,5"))
        self.assertNotEqual(a, seen, "the view is in it")
        self.assertNotEqual(seen, eg.line_hash(line(4, 0x10, 0x20, 900, picture=0x99, view="0,1,2@3,4,6")))
        for other in (line(4, 0x10, 0x21, 900), line(4, 0x10, 0x20, 900, x=6), line(4, 0x10, 0x20, 900, fired="3")):
            self.assertNotEqual(a, eg.line_hash(other))

    def test_what_makes_no_sense_is_refused(self):
        text = eg.small(made_up(), "a")
        with self.assertRaises(ValueError):
            eg.Small.read(text.replace("mission Nowhere 40", "mission Nowhere 41"))
        with self.assertRaises(ValueError):
            eg.Small.read(text + "heard 1234\n")
        broken = made_up()
        broken.lines[7] = broken.lines[7].replace(" r=0x", " r=0x1")
        with self.assertRaises(ValueError):
            eg.small(broken, "a")
        broken = made_up()
        broken.lines[7] = broken.lines[7].replace(" p=0x", " p=0x1")
        with self.assertRaises(ValueError):
            eg.small(broken, "a")

    def test_the_committed_ones(self):
        """Each has as many of everything as it says, and what is changed in a mission is small."""
        names, updates, missions = set(), 0, set()
        for path in sorted(SMALL.glob("*.txt")):
            if path.name == "network.txt":      # test_emulate_network.py
                continue
            for one in eg.Small.read(path.read_text(encoding="utf-8")):
                self.assertNotIn(one.name, names)
                names.add(one.name)
                missions.add(one.run.mission.lower())
                updates += len(one.hashes)
                self.assertLess(sum(len(new) for _, _, new in one.run.change), 400, one.name)
                self.assertGreaterEqual(min(one.moves[:-1]), 0, "a picture after each update but the last")
                self.assertTrue(one.heard, one.name)
        self.assertEqual(len(missions), 27, "every mission of the campaign")
        self.assertGreater(updates, 45000)


class DifferenceTests(unittest.TestCase):
    def test_what_is_not_the_same_is_named_in_its_order(self):
        theirs = [line(t, 1, 2, 900 + t) for t in range(6)]
        self.assertEqual(eg.differences(theirs, theirs), [])
        ours = list(theirs)
        ours[4] = line(4, 1, 3, 904, x=6)
        ours[2] = line(2, 1, 2, 902, squads=SQUADS.replace("7,1,2,3,0", "7,1,2,4,1"))
        ours[5] = line(5, 1, 2, 905, fired="2,8", squads="3,10,-20,30,16,0x3")
        found = eg.differences(theirs, ours)
        self.assertEqual([f.split(" from update ")[0] for f in found],
                         ["a squad's place", "its hit points", "x", "the random numbers", "the script",
                          "a squad is missing"])
        self.assertIn("x from update 4 (1 times): 5, here 6", found)
        self.assertEqual(eg.differences(theirs, theirs[:4])[0].split(" from ")[0], "the length")

    def test_an_older_recording_has_no_state_at_its_end(self):
        theirs = [line(0, 1, 2, 900).replace(" e=0x2", "")]
        self.assertEqual(eg.differences(theirs, [line(0, 1, 9, 900)]), [])

    def test_what_the_picture_draws(self):
        theirs = [line(0, 1, 2, 900, picture=eg.draw(2, 3))]
        self.assertEqual(eg.differences(theirs, theirs), [])
        self.assertEqual(eg.differences(theirs, [line(0, 1, 2, 900, picture=2)]),
                         ["what the picture draws from update 0 (1 times): 3, here 0"])
        self.assertEqual(eg.differences([line(0, 1, 2, 900)], theirs), [], "the original has not said")
        self.assertEqual(eg.differences(theirs, [line(0, 1, 5, 900, picture=5)]),
                         ["the random numbers from update 0 (1 times): 0x2, here 0x5"], "one follows from the other")

    def test_what_is_heard(self):
        theirs = [line(0, 1, 2, 900), line(1, 1, 2, 901, heard='41.0@1,2,3;>41.0@4,5,6;"judd/hooah"')]
        self.assertEqual(eg.differences(theirs, theirs), [])
        for other, said in ((None, "41.0@1,2,3, here nothing"), ("41.0@1,2,3;41.0@4,5,6", ">41.0@4,5,6, here 41.0@4,5,6"),
                            ('41.0@1,2,3;>41.0@4,5,6;"judd/hooah";54', "nothing, here 54")):
            self.assertEqual(eg.differences(theirs, [theirs[0], line(1, 1, 2, 901, heard=other or "")]),
                             [f"what is heard from update 1 (1 times): {said}"])
        self.assertEqual(eg.differences([line(0, 1, 2, 900)], [line(0, 1, 2, 900, heard="54")]), [],
                         "the recorder in the real game says nothing of it")
        after = [line(0, 1, 2, 900, after="81.1@1,2,3;9a@7,7,7")]
        self.assertEqual(eg.differences(after, [line(0, 1, 2, 900, after="81.1@1,2,3;9a@4,5,6")]),
                         ["what is heard after it from update 0 (1 times): 9a@7,7,7, here 9a@4,5,6"])
        self.assertEqual(eg.differences(after, [line(0, 1, 2, 900, heard="54")]),
                         ["what is heard from update 0 (1 times): nothing, here 54",
                          "what is heard after it from update 0 (1 times): 81.1@1,2,3, here nothing"])

    def test_a_network_game(self):
        """The others, the points, what is played for, and what it says of all that. The rooms do not count."""
        def net(**other: str) -> str:
            fields = {"q": "1,5,6,7;2,8,9,9", "b": "k01:1", "g": "-1,-1,-1;10,0", "n": "1.0500",
                      "o": "-.111d0100;0.11fe01;-.22aa"} | other
            return line(3, 1, 2, 900) + "".join(f" {name}={text}" for name, text in fields.items() if text)
        self.assertEqual(eg.differences([net()], [net()]), [])
        self.assertEqual(eg.differences([net()], [net(o="-.111d0100;-.22aa", n="")]), [])
        for other, said in (({"q": "1,5,6,7;2,8,9,8"}, "the others from update 3 (1 times): 2,8,9,9, here 2,8,9,8"),
                            ({"q": "1,5,6,7"}, "the others from update 3 (1 times): 2,8,9,9, here nothing"),
                            ({"b": ""}, "the points from update 3 (1 times): k01:1, here "),
                            ({"g": "0,-1,-1;10,0"}, "the flags or the ball from update 3 (1 times): -1,-1,-1, here 0,-1,-1"),
                            ({"o": "-.111d0100;-.22ab"}, "what it tells the others from update 3 (1 times): -.22aa, here -.22ab")):
            self.assertEqual(eg.differences([net()], [net(**other)]), [said])
        self.assertEqual(eg.of_the_game("-.1104;-.1105;1.111d;2.111e;-.1122;-.1123;-.1124;0.2200"),
                         "-.1105;1.111d;-.1122;-.1123;0.2200")

    def test_the_numbers_of_whole_frames(self):
        said = "FRAME_RNG continuous=0 synchronized=5 compared=4 alike={} first_div={}\n"
        self.assertEqual(eg.whole_frames(said.format(4, -1)), [])
        self.assertEqual(eg.whole_frames("TRACE_DIFF mission=x\n" + said.format(1, 2)),
                         ["the numbers of the whole frame from update 2 (3 times)"])
        self.assertEqual(eg.whole_frames("nothing of it"), [], "an engine of before")
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertFalse(eg.report("x", [line(0, 1, 2, 900)], [line(0, 1, 2, 900)], frames=["the numbers"]))
        self.assertIn(": the numbers", out.getvalue())

    def test_the_view_and_the_music(self):
        theirs = [line(0, 1, 2, 900, picture=2, view="0,1,2@3,4,5", after="5d", music="w3;w*76")]
        self.assertEqual(eg.differences(theirs, theirs), [])
        ours = [line(0, 1, 2, 900, picture=2, view="0,1,2@3,4,6", after="5d", music="w3")]
        self.assertEqual(eg.differences(theirs, ours), ["the view from update 0 (1 times): 0,1,2@3,4,5, here 0,1,2@3,4,6",
                                                        "the music from update 0 (1 times): w*76, here nothing"])
        older = [line(0, 1, 2, 900, picture=2, after="5d")]
        self.assertEqual(eg.differences(older, ours), [], "older recordings say nothing of both")


class Disc(w32.Windows):
    """Its player, with tracks that are made up"""

    def __init__(self) -> None:
        self.us, self.disc_from, self.disc_to, self.disc_since, self.words = 5_000_000, 0, 0, None, {}

    def track_length(self, track: int) -> int:
        return {2: 7500, 3: 150, 4: 4500}.get(track, 0)

    def r32(self, at: int) -> int:
        return self.words.get(at, 0)

    def w32(self, at: int, value: int) -> None:
        self.words[at] = value

    def command(self, command: int, flags: int = 0, **words: int) -> int:
        self.words = {int(k[1:]): v for k, v in words.items()}
        self.w_mciSendCommandA(1, command, flags, 0)
        return self.r32(4)


class DiscTests(unittest.TestCase):
    def test_a_place_on_it(self):
        disc = Disc()
        for place, frames in ((2, 0), (0x01020102, 4651), (3, 7500), (0x4B000003, 7575), (4, 7650), (5, 12150)):
            self.assertEqual(disc.disc_frames(place), frames, hex(place))
        self.assertEqual([disc.disc_place(n) for n in (0, 6151, 7500, 7649, 7650)], [2, 0x01160102, 3, 0x4A010003, 4])

    def test_it_plays_and_ends(self):
        disc = Disc()
        self.assertEqual(disc.command(0x814, 0x100, _8=4), 0x20D, "it does not play")
        disc.command(0x806, 12, _4=3, _8=4)
        self.assertEqual((disc.command(0x814, 0x100, _8=4), disc.command(0x814, 0x100, _8=2)), (0x20E, 3))
        disc.us += 1_500_000
        self.assertEqual((disc.command(0x814, 0x100, _8=4), disc.command(0x814, 0x100, _8=2)), (0x20E, 0x25010003))
        disc.us += 600_000
        self.assertEqual((disc.command(0x814, 0x100, _8=4), disc.command(0x814, 0x100, _8=2)), (0x20D, 4))
        disc.command(0x806, 4, _4=4)
        disc.us += 1_000_000
        disc.command(0x808)
        disc.us += 9_000_000
        self.assertEqual((disc.command(0x814, 0x100, _8=4), disc.command(0x814, 0x100, _8=2)), (0x20D, 0x00010004))


class WindowsTests(unittest.TestCase):
    def test_every_function_that_is_answered_is_known(self):
        methods = {name[2:] for name in dir(w32.Windows) if name.startswith("w_")}
        self.assertEqual(methods - set(w32.ARGUMENTS), set())

    def test_the_strings_of_a_library(self):
        """A made-up owres.dll with one block of strings, 187 and 190"""
        texts = {187: "Up", 190: "D\u00e9part"}
        block = b"".join(struct.pack("<H", len(texts.get(176 + i, ""))) + texts.get(176 + i, "").encode("utf-16le")
                         for i in range(16))
        at = 0x1000

        def table(*entries: tuple[int, int]) -> bytes:
            return struct.pack("<3I2H", 0, 0, 0, 0, len(entries)) + b"".join(struct.pack("<2I", *e) for e in entries)

        tree = (table((6, 0x80000018)) + table((176 // 16 + 1, 0x80000030)) + table((0x409, 0x48))
                + struct.pack("<4I", at + 0x58, len(block), 0, 0) + block)
        head = bytearray(0x200)
        struct.pack_into("<I", head, 0x3C, 0x40)
        struct.pack_into("<H", head, 0x40 + 6, 1)
        struct.pack_into("<H", head, 0x40 + 20, 224)
        struct.pack_into("<I", head, 0x40 + 24 + 96 + 16, at)
        struct.pack_into("<4I", head, 0x40 + 24 + 224 + 8, len(tree), at, len(tree), 0x200)
        self.assertEqual(w32.string_table(bytes(head) + tree), texts)


@unittest.skipUnless(w32.uc is not None and (GAME / "outwars.exe").is_file(),
                     "needs unicorn and OW_TEST_GAME_DIR with the game")
class PlayingTests(unittest.TestCase):
    def test_the_beginning_of_a_small_recording(self):
        one = next(s for s in eg.Small.read((SMALL / "special.txt").read_text(encoding="utf-8")) if s.name == "door_Dead01")
        self.assertTrue(one.run.change, "a changed mission")
        run = one.run
        run.keys, run.steps = run.keys[:60], run.steps[:60]
        game = eg.Game(GAME, run)
        self.assertIsNone(game.play())
        lines = game.recording("a test", one.driver, 0).splitlines()
        lines = [text for text in lines if text.startswith("T ")]
        self.assertEqual([eg.line_hash(text) for text in lines], one.hashes[:60])
        ups = [eg.Update.parse(text) for text in lines]
        self.assertEqual(eg.heard_hashes(ups), one.heard[:2])
        self.assertIn("58", " ".join(u.more.get("s", "") for u in ups), "the door")

    def test_the_mouse_turns_him_in_the_program(self):
        """By two for each count, but not for a single one. It keeps them in a byte, and 300 are 44. The engine does
        not do that after it. The key to turn round turns him by the half."""
        run = eg.Run.new("Mik01", 12)
        for update, keys in ((5, (0, 10, 0)), (6, (0, 1, 0)), (7, (0, -100, 4)), (8, (0, 300, 0)), (9, (1 << 16, 0, 0))):
            run.keys[update] = keys
        game = eg.Game(GAME, run)
        self.assertIsNone(game.play())
        yaw = [int(eg.Update.parse(text).head[eg.HEAD.index("yaw")])
               for text in game.recording("a test", 99, 0).splitlines() if text.startswith("T ")]
        turned = [(b - a) & 0xFFF for a, b in zip(yaw, yaw[1:])]
        self.assertEqual(turned[:8], [0, 0, 0, 0, 20, 0, 0x1000 - 200, 88])
        self.assertIn(turned[8], (0x800, 0x801))

    def test_the_same_run_twice_and_the_commands(self):
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()) as said:
            for name in ("a", "b"):
                self.assertEqual(eg.main(["record", str(GAME), folder, "ANUB05", "--updates", "20", "--keys", "wild",
                                          "--mouse", "--step", "vary", "--seed", "3", "--name", name]), 0)
            a, b = ((Path(folder) / f"{name}.owtr").read_text(encoding="utf-8") for name in ("a", "b"))
            self.assertEqual(a, b)
            self.assertEqual(eg.main(["small", str(Path(folder) / "a.owtr")]), 0)
            text = said.getvalue()
            small = Path(folder) / "a.txt"
            small.write_text(text[text.index("mission "):], encoding="utf-8")
            self.assertEqual(eg.main(["again", str(GAME), str(small)]), 0)
        self.assertIn("a: 20 of 20 updates, all the same", said.getvalue())


if __name__ == "__main__":
    unittest.main()
