"""Tests for tools/emulate_network.py.

Playing needs the unicorn module and the game's files; that test runs when both
are present (OW_TEST_GAME_DIR names the game directory) and is skipped otherwise.
tests/phase4/test_network_games.c plays the small recordings again.
"""
from __future__ import annotations

import os
import re
import sys
import tempfile
import threading
import unittest
from collections import deque
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "tests"))
import emulate_game as eg  # noqa: E402
import emulate_network as en  # noqa: E402
import win32_emulator as w32  # noqa: E402
from test_emulate_game import made_up  # noqa: E402

GAME = Path(os.environ.get("OW_TEST_GAME_DIR", ""))
SMALL = ROOT / "traces" / "emulated" / "network.txt"
MISSIONS = {"anub1m", "anub2m", "anub3m", "dead1m", "dead2m", "mikhal1m", "oasis1m", "oasis6m", "rag2m", "rag3m", "rag4m"}


def write_one(path: Path, who: int, players: int, waits: str = "2,0x10;3,0x20") -> None:
    """What one of them has recorded, though nobody played"""
    trace = made_up()
    head = trace.header | {"net": f"{who},flags,0x8000000", "wings": "1", "spawn": "0x7", "clock": "1,2", "pictures": "2",
                           "delay": "1", "players": ";".join(["0x42101821"] * players)} | ({"waits": waits} if waits else {})
    path.write_text("\n".join([
        "# recorded under emulation (tools/emulate_network.py): Nowhere --players 2 --seed 5",
        f"# change {eg.change_text(trace.change)}", "OWTR 1 " + " ".join(f"{k}={v}" for k, v in head.items()), *trace.lines,
        f"E ticks={len(trace.lines)}"]) + "\n", encoding="utf-8")


class WireTests(unittest.TestCase):
    def play(self, count: int, delay: int, turns: int) -> list[list[list]]:
        """Everybody tells all others in each turn which one it is. Returns what each has got after each turn."""
        wire, got = en.Wire(count, delay), [[] for _ in range(count)]
        wire.peers = [SimpleNamespace(sent=[], waiting=deque()) for _ in range(count)]

        def one(who: int) -> None:
            me = wire.peers[who]
            for turn in range(turns):
                me.sent = [(to, (who, turn)) for to in range(count) if to != who]
                wire.turn(who)
                got[who].append(list(me.waiting))
                me.waiting.clear()
            wire.leave(who, None)

        threads = [threading.Thread(target=one, args=(who,)) for who in range(count)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(60)
        self.assertEqual(wire.failed, "")
        return got

    def test_what_is_sent_arrives_so_many_turns_later_in_the_order_of_the_slots(self):
        for delay in (1, 2, 5):
            for who, got in enumerate(self.play(3, delay, 12)):
                for turn, messages in enumerate(got):
                    sent = turn - (delay - 1)
                    self.assertEqual(messages, [(by, sent) for by in range(3) if by != who] if sent >= 0 else [])

    def test_when_one_fails_the_others_do_not_wait_for_him(self):
        wire = en.Wire(2)
        wire.leave(1, "he fell")
        with self.assertRaisesRegex(RuntimeError, "player 1: he fell"):
            wire.turn(0)


class FormTests(unittest.TestCase):
    def test_what_somebody_has_put_on(self):
        looks = en.looks_of([1, 2], 3)
        self.assertEqual([word & 7 for word in looks], [1, 2, 1])
        self.assertEqual([word >> 30 for word in looks], [1, 2, 1], "blue, red and blue again")
        self.assertEqual([[word >> 5 + 5 * k & 31 for k in range(5)] for word in looks], [[1, 6, 0, 1, 1]] * 3)

    def test_a_small_recording(self):
        with tempfile.TemporaryDirectory() as folder:
            paths = [Path(folder, f"a_{who}.owtr") for who in range(2)]
            for who, path in enumerate(paths):
                write_one(path, who, 2)
            text = en.small(paths)
            read = eg.Small.read(text)
            self.assertTrue(text.startswith("# Nowhere --players 2 --seed 5\n"))
            self.assertEqual([one.name for one in read], ["a_0", "a_1"])
            for who, (one, path) in enumerate(zip(read, paths)):
                trace = eg.Trace.read(path)
                self.assertTrue(one.net.startswith(f"{who},flags,0x8000000 wings=1 spawn=0x7 "))
                self.assertIn(" waits=2;3", one.net, "the numbers that the pictures have taken are free")
                self.assertEqual(one.hashes, [en.line_hash(line) for line in trace.lines])
                self.assertEqual(one.run.states, [0x12345678], "and so are those of the game")
            self.assertEqual(read[0].run.change, [(4, 2, b"\1\2\3")])
            self.assertEqual(read[1].run.change, [], "it is said only once")

            with self.assertRaisesRegex(ValueError, "not the one of player 0"):
                en.small(paths[::-1])
            with self.assertRaisesRegex(ValueError, "not the one of player 0"):
                en.small(paths[:1])
            write_one(paths[1], 1, 2, waits="")
            with self.assertRaisesRegex(ValueError, "while they waited"):
                en.small(paths)

    def test_the_committed_ones(self):
        """Every mission and every kind of game that can be played, and from everybody in it a recording"""
        text = SMALL.read_text(encoding="utf-8")
        missions, modes, sizes = set(), set(), []
        for game in re.split(r"^# ", text, flags=re.M)[1:]:
            machines = eg.Small.read(game)
            sizes.append(len(machines))
            missions.add(machines[0].run.mission.lower())
            for who, one in enumerate(machines):
                slot, mode, rules = one.net.split()[0].split(",")
                words = dict(word.split("=", 1) for word in one.net.split()[1:])
                self.assertEqual(int(slot), who)
                self.assertEqual(len(words["players"].split(";")), len(machines), one.name)
                self.assertEqual(len(words["waits"].split(";")), int(words["pictures"]), one.name)
                self.assertEqual(one.name, re.sub(r"\d$", str(who), machines[0].name))
                self.assertTrue(one.heard, one.name)
                self.assertEqual(int(rules, 16) & ~0xDFFFFFFF, 0, one.name)
                modes.add(mode)
        self.assertEqual(missions, MISSIONS)
        self.assertEqual(modes, set(en.MODES) - {"ball"})
        self.assertEqual((len(sizes), sum(sizes), min(sizes), max(sizes)), (32, 108, 2, 8))
        left = [one.name for one in eg.Small.read(text) if " leaves=1" in one.net]
        self.assertEqual(len(left), 15)
        self.assertEqual([name for name in left if name.endswith("_0")], ["host_flags_0", "host_ball_0", "host_victims_0"])


@unittest.skipUnless(w32.uc and (GAME / "outwars.exe").is_file(), "needs unicorn and OW_TEST_GAME_DIR")
class GameTests(unittest.TestCase):
    def test_two_of_them_play(self):
        """They meet in the waiting room, load the mission and see one another."""
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(en.main([str(GAME), folder, "rag2m", "--players", "2", "--updates", "12", "--seed", "5",
                                      "--name", "two"]), 0)
            first, second = (eg.Trace.read(Path(folder, f"two_{who}.owtr")) for who in range(2))
        for who, trace in enumerate((first, second)):
            self.assertEqual(len(trace.lines), 12)
            last = eg.Update.parse(trace.lines[-1])
            self.assertEqual(last.more["q"].split(",")[0], str(1 - who), "he has the other one")

    def test_the_host_leaves(self):
        """The others hear of it from DirectPlay, and the next one that he is the host now."""
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(en.main([str(GAME), folder, "rag2m", "--players", "3", "--updates", "12", "--seed", "5",
                                      "--leave", "0@6", "--name", "left"]), 0)
            traces = [eg.Trace.read(Path(folder, f"left_{who}.owtr")) for who in range(3)]
        self.assertEqual([len(trace.lines) for trace in traces], [6, 12, 12])
        self.assertEqual(["leaves" in trace.header for trace in traces], [True, False, False])
        for who, news in ((1, ["0.0500", "1.0101"]), (2, ["0.0500"])):
            heard = [m for line in traces[who].lines for m in eg.Update.parse(line).more.get("n", "").split(";")]
            self.assertEqual([m for m in heard if m[1:] in (".0500", ".0101")], news)
            self.assertEqual(len(eg.Update.parse(traces[who].lines[5]).more["q"].split(";")), 2)
            self.assertEqual(len(eg.Update.parse(traces[who].lines[-1]).more["q"].split(";")), 1, "he is not there any more")


if __name__ == "__main__":
    unittest.main()
