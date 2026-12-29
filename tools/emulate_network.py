#!/usr/bin/env python3
"""Let several of the original play a network game with one another, each in an
emulator of its own, and record what each of them does.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/win32_emulator.py. Otherwise Python 3 standard library.
The game's folder is only read, and nothing goes over a real network.

Usage:
    emulate_network.py GAME_DIR OUT_DIR MISSION [--players N] [--mode MODE] [--updates N]
                       [--keys PLAN[,PLAN...]] [--mouse] [--seed N] [--looks SUIT[,SUIT...]] [--rules WORD]
                       [--delay N] [--leave PLAYER@UPDATE[,...]] [--whole] [--name NAME] [--mission-file FILE.mis]
    emulate_network.py small OUT.txt NAME_0.owtr NAME_1.owtr ...

It writes a recording for each player, OUT_DIR/NAME_0.owtr and so on, like those
of tools/emulate_game.py (PLAN and most of the options are the same as there).
Two more plans look where the others are: hunt runs to the nearest enemy and
shoots, and goal goes for a flag or the ball and brings a flag home, or where
there is neither, for what lies about.
Five fields of a line are new:

    n=  what he has read from the others in this update, in its order:
        SLOT.HEX, where the first byte is the kind of a message (11 an event, 22
        a player's state), the second one its sort, and the rest what it says.
        SLOT.0500 is DirectPlay's own word that somebody has left, and SLOT.0101
        that this machine is the host from now on
    o=  what he has sent, the same way; the slot is a - when it is for all
    q=  the others as he has them now: slot, place, angles, speed, hit points,
        armour, motion, and the word of flags of a player's state
    b=  the points that are not 0: a kill (k), what his shots have done (s), and
        what he has got otherwise (p), by the killer and the victim
    g=  who carries the two flags and the ball, and then each of them, in the
        order of the mission: whether it is to be seen and solid, how fast it
        falls, its place and its angles

How they meet: the program asks a DirectPlay lobby for a connection when it
starts (0x4DA52C). It gets one here, the first as the host and the others as
guests, and goes to its waiting room (0x4C4F04). That room's picture is left out
(0x465E48). As soon as everybody has his place, the program itself prepares the
players and starts the mission (0x466179, 0x4664DC). From there on it all is its
own code, but for DirectPlay, which this file is.

The machines go in step: nobody begins a round of the program's loop before all
are through with the one before, also while they wait for one another at first.
What somebody sends arrives --delay rounds later (1), in the order of the slots,
so a play is the same each time. The host is the first to know that all are there,
and begins that many rounds before the others.
"""
from __future__ import annotations

import argparse
import math
import random
import struct
import sys
import threading
import traceback
from collections import deque
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import emulate_game as eg  # noqa: E402
import win32_emulator as w32  # noqa: E402

# The methods of IDirectPlay3A and IDirectPlayLobby2A, with this one's word counted
PLAY = """QueryInterface 3 AddRef 1 Release 1 AddPlayerToGroup 3 Close 1 CreateGroup 6 CreatePlayer 7
DeletePlayerFromGroup 3 DestroyGroup 2 DestroyPlayer 2 EnumGroupPlayers 6 EnumGroups 5 EnumPlayers 5 EnumSessions 6
GetCaps 3 GetGroupData 5 GetGroupName 4 GetMessageCount 3 GetPlayerAddress 4 GetPlayerCaps 4 GetPlayerData 5
GetPlayerName 4 GetSessionDesc 3 Initialize 2 Open 3 Receive 6 Send 6 SetGroupData 5 SetGroupName 4 SetPlayerData 5
SetPlayerName 4 SetSessionDesc 3 AddGroupToGroup 3 CreateGroupInGroup 7 DeleteGroupFromGroup 3 EnumConnections 5
EnumGroupsInGroup 6 GetGroupConnectionSettings 5 InitializeConnection 3 SecureOpen 5 SendChatMessage 5
SetGroupConnectionSettings 4 StartSession 3 GetGroupFlags 3 GetGroupParent 3 GetPlayerAccount 5 GetPlayerFlags 3"""
LOBBY = """QueryInterface 3 AddRef 1 Release 1 Connect 4 CreateAddress 7 EnumAddress 5 EnumAddressTypes 5
EnumLocalApplications 4 GetConnectionSettings 4 ReceiveLobbyMessage 6 RunApplication 5 SendLobbyMessage 5
SetConnectionSettings 4 SetLobbyMessageEvent 4 CreateCompoundAddress 5"""
LOBBY_CLASS = 0x2FE8F810                # the first word of CLSID_DirectPlayLobby
TCP_IP = struct.pack("<IHH", 0x36E95EE0, 0x8577, 0x11CF) + bytes.fromhex("960C0080C7534E82")
NO_MESSAGES, TOO_SMALL = 0x887700BE, 0x8877001E
FIRST = 0x100                           # the number of the first player; DirectPlay's own messages come from 0

NET, SESSION, SETTINGS = 0x71BED4, 0x71EAFC, 0x71EAA8
READ, SESSION_UPDATE = 0x4DC56C, 0x4DA91C       # reads all messages; tells the others the session's rules
PLAYER_SIZE, STATE_FLAGS, STATE_SIZE = 0x48E4, 0x71F3DC, 0x24C
KILLS, DAMAGE, POINTS = 0x656B4C, 0x656C4C, 0x656D6C
BLUE, RED, BALL = 0x528518, 0x52851C, 0x528520  # who carries it, or -1
THINGS, VICTIMS = 0x647578, 0x71BC68    # the flags and the ball, 12 bytes each, with their number behind them; whose victim is who
PICTURES = 0xF8FFF0                     # how many frames there have been, also of the wait for the others
HOMES, WHICH = 0x6476FC, (0x647724, 0x647728, 0x647748)  # where the two flags belong; which of the things each of the three is
PICKUPS, PICKUP_COUNT = 0x721158, 0x7210D0
ACTORS, ACTOR_COUNT = 0x64B1DC, 0x64B5E8
MODES = ("all", "assassin", "cyborg", "teams", "flags", "ball")
LOOKING = ("hunt", "goal")              # plans that are made on the way
GATHER = 12                             # so many turns from the last one's coming to the mission


class Wire:
    """The session that they are in, and what goes from one to the other"""

    def __init__(self, count: int, delay: int = 1) -> None:
        self.count, self.delay = count, delay
        self.lock, self.number, self.failed = threading.Condition(), 0, ""
        self.running, self.here = set(range(count)), set()
        self.players: dict[int, tuple[list[str], bytes]] = {}   # by number: his names, and what he says of himself
        self.peers: list[Peer | None] = [None] * count
        self.late: deque[list] = deque([] for _ in range(delay - 1))
        self.rules = [0x44, 8, 0, 0, 0, 0]  # flags, how many at most, and four words of the program's own

    def turn(self, who: int) -> None:
        """Waits until everybody has come here. Then what they have sent arrives."""
        with self.lock:
            self.here.add(who)
            now = self.number
            self._perhaps()
            while self.number == now and not self.failed:
                if not self.lock.wait(900):
                    self._fails(f"{sorted(self.running - self.here)} did not come")
            if self.failed:
                raise RuntimeError(self.failed)

    def leave(self, who: int, why: str | None) -> None:
        with self.lock:
            self.running.discard(who)
            if why:
                self._fails(f"player {who}: {why}")
            self._perhaps()

    def _fails(self, why: str) -> None:
        self.failed = self.failed or why
        self.lock.notify_all()

    def _perhaps(self) -> None:
        if not self.running or not self.here >= self.running:
            return
        self.late.append([m for peer in self.peers if peer for m in peer.sent])
        for to, message in self.late.popleft():
            self.peers[to].waiting.append(message)
        for peer in self.peers:
            if peer:
                peer.sent = []
        self.here = set()
        self.number += 1
        self.lock.notify_all()


class Eyes:
    """Plays for somebody: it looks into his machine's memory, and says what he presses next"""

    def __init__(self, peer: Peer, plan: str, seed: int) -> None:
        self.peer, self.plan, self.r = peer, plan, random.Random(seed)
        self.way: list[tuple[int, int, int]] = []   # where he has been
        self.stuck, self.aside = 0, 0

    def _place(self, at: int) -> tuple[int, int, int]:
        return struct.unpack("<3i", self.peer.mu.mem_read(at, 12))

    def _thing(self, which: int) -> tuple[int, int, int]:
        g = self.peer
        return self._place(g.r32(THINGS + 12 * g.r32(WHICH[which]) + 8) + 0xEC)

    def _enemy(self, place: tuple[int, int, int]) -> int | None:
        """The nearest actor alive who is on another side. An assassin's is his victim, who is on the same."""
        g, best = self.peer, []
        victim = eg.PLAYER + PLAYER_SIZE * g.r8(g.me + 0x461C) if MODES[g.mode] == "assassin" else None
        for i in range(g.i32(ACTOR_COUNT)):
            a = g.r32(ACTORS + 4 * i)
            if a in (0, g.me) or not g.r8(a + 0x10) or g.i16(a + 0x20) < 1:
                continue
            if a == victim or (victim is None and g.r32(a + 0x18) != g.r32(g.me + 0x18)):
                best.append((math.dist(self._place(a + 0x24), place), a))
        return min(best)[1] if best else None

    def _goal(self) -> tuple[int, int, int] | None:
        g, mode = self.peer, MODES[self.peer.mode]
        if mode == "flags":
            team = g.r32(g.me + 0x18) & 1
            if g.r8(g.me + 0x7A - team):                        # he has the other team's: home with it
                return self._place(HOMES + 12 * team)
            if g.r8(g.me + 0x79 + team):                        # or his own
                return self._place(HOMES + 12 * team)
            own = self._thing(team)
            if g.i32((BLUE, RED)[team]) == -1 and own != self._place(HOMES + 12 * team):
                return own
            if g.i32((BLUE, RED)[1 - team]) == -1:
                return self._thing(1 - team)
        elif mode == "cyborg" and g.i32(BALL) == -1:
            return self._thing(2)
        elif mode not in ("cyborg", "ball"):
            place = self._place(g.me + 0x24)
            lie = [self._place(at) for at in range(PICKUPS, PICKUPS + 0x94 * g.i16(PICKUP_COUNT), 0x94) if g.r8(at + 0x90)]
            return min(lie, key=lambda at: math.dist(at, place), default=None)
        return None

    def next(self) -> tuple[int, int, int]:
        g, r = self.peer, self.r
        if g.i16(g.me + 0x20) < 1:
            return 0x100, 0, 0
        place = self._place(g.me + 0x24)
        pitch, _, yaw = struct.unpack("<3h", g.mu.mem_read(g.me + 0x2A4, 6))
        aim = struct.unpack("<h", g.mu.mem_read(g.me + 0x2AC, 2))[0]
        enemy = self._enemy(place)
        goal = self._goal() if self.plan == "goal" else None
        foe = self._place(enemy + 0x24) if enemy else None
        to = goal or foe
        self.way = (self.way + [place])[-12:]
        if to is None:
            return 1, r.randint(-10, 10), 0
        dx, dy, dz = (b - a for a, b in zip(place, to))
        far = math.hypot(dx, dy)
        off = (round(math.atan2(dx, dy) * 2048 / math.pi) - yaw + 2048) % 4096 - 2048
        keys = 0
        if self.stuck == 0 and len(self.way) == 12 and math.dist(self.way[0], place) < 60 and far > 200:
            self.stuck, self.aside = r.randint(15, 40), r.choice((-700, 700, 1100, -1100))
        if self.stuck:                                          # round it, or over it
            self.stuck -= 1
            off, keys = off + self.aside, keys | (64 if r.random() < .8 else 0) | r.choice((4, 8, 0))
        if abs(off) < 600 and (goal or far > 700 or self.stuck):
            keys |= 1
        elif not goal and far < 700:
            keys |= r.choice((4, 8, 2))
        if dz > 250 and far < 6000:
            keys |= 64
        if r.random() < .006:
            keys |= 1 << 12                                     # his wings, or not any more
        if foe:
            fx, fy, fz = (b - a for a, b in zip(place, foe))
            away = math.hypot(fx, fy)
            sight = (round(math.atan2(fx, fy) * 2048 / math.pi) - yaw + 2048) % 4096 - 2048
            wants = round(-math.atan2(fz, max(away, 1)) * 2048 / math.pi)
            if away < 9000 and abs(sight) < 250:
                keys |= 0x100 | (1 << 48 + r.randint(1, 5) if r.random() < .08 else 0)
                keys |= (1 << 35 if aim > wants + 15 else 1 << 36 if aim < wants - 15 else 0)
        return keys, max(-60, min(60, round(off / 3) + r.randint(-2, 2))), 0


class Peer(eg.Game):
    """The program on one of the machines"""
    COMMAND_LINE = b'"C:\\OUTWARS\\OUTWARS.EXE"'

    def __init__(self, game_dir: Path, run: eg.Run, wire: Wire, who: int, mode: int, looks: list[int], rules: int,
                 plan: str = "") -> None:
        self.eyes = Eyes(self, plan, run.at_load) if plan in LOOKING else None
        self.wire, self.who, self.mode, self.looks, self.rules = wire, who, mode, looks, rules
        self.number = FIRST + who
        self.waiting: deque[tuple[int, bytes | tuple]] = deque()    # what has arrived, and from whom
        self.sent: list[tuple[int, tuple[int, bytes | tuple]]] = [] # to which machine it goes
        self.read: list[list[str]] = [[]]
        self.said: list[list[str]] = [[]]
        self.others: list[str] = []
        self.boards: list[str] = []
        self.things: list[str] = []
        self.leaves_room, self.goes_in, self.begun, self.before_it = False, 0, 0, (0, 0)
        self.leaves = False     # the game, after his last update
        self.victims: list[int] = []
        self.waits: list[str] = []      # the pictures before the first update: so many ticks, and the random numbers then
        super().__init__(game_dir, run)
        self.me = eg.PLAYER + PLAYER_SIZE * who
        wire.peers[who] = self
        self.methods["DPLAYX.dll!ord1"] = (3, self._direct_play)
        self.methods["DPLAYX.dll!ord2"] = (2, self._providers)

    # ---- into the mission ----

    def _go_in(self) -> None:
        def call(at: int, fn: int) -> bytes:
            return b"\xb8" + struct.pack("<I", NET) + b"\xe8" + struct.pack("<i", fn - (at + 10))

        def jump(at: int, to: int) -> bytes:
            return b"\xe9" + struct.pack("<i", to - (at + 5))

        # In place of the waiting room: the same place on the stack, and it reads the messages for ever.
        self.room = self.alloc(64)
        enters = bytes.fromhex("5351565755 81ec04010000")
        self.reads = self.room + len(enters)
        turns = self.reads + 10
        self.mu.mem_write(self.room, enters + call(self.reads, READ) + b"\x90" + jump(turns + 1, self.reads))
        self.tells = self.alloc(32)
        self.mu.mem_write(self.tells, call(self.tells, SESSION_UPDATE) + jump(self.tells + 10, self.reads))
        self.button = self.alloc(0x1200)
        self.watch(0x48C268, lambda: self.set_reg("ebp", 2))        # no picture to begin with
        self.watch(0x4C4F12, lambda: self.set_reg("esi", self.room))
        self.watch(turns, self._room)
        self.watch(0x49C0DC, self._find_control)
        self.watch(0x45C74C, self._mission_named)
        self.watch(0x466383, lambda: self.set_reg("eip", 0x46638D))     # there is no screen to put away
        self.watch(0x48B785, self._loaded)
        self.watch(0x479EAD, self._turn)                            # it waits for the others to have loaded

    def _return(self, value: int | None = None) -> None:
        """From the function that is about to begin"""
        esp = self.reg("esp")
        if value is not None:
            self.set_reg("eax", value)
        self.set_reg("eip", self.r32(esp))
        self.set_reg("esp", esp + 4)

    def _turn(self) -> bool:
        try:
            self.wire.turn(self.who)
            return True
        except RuntimeError as e:
            self.error = str(e)
            self.mu.emu_stop()
            return False

    def slots(self) -> list[tuple[int, int]]:
        """Of everybody in the session: where his slot is, and which player he is"""
        table = self.r32(SESSION) + 8
        slots = [self.r32(table + 4 * i) for i in range(8)]
        return [(at, self.i32(at + 0xC)) for at in slots if self.r32(at)]

    def _room(self) -> None:
        if not self._turn():
            return
        settings = self.r32(SETTINGS)
        if self.who == 0 and not self.goes_in:                      # the host's choice, before anybody comes
            self.mu.mem_write(0xA04608, self.the_run.mission.encode() + b"\0")
            self.w32(settings + 0x54, self.mode)
            self.w32(settings + 0x68, self.rules)
            self.set_reg("eip", self.tells)
        self.goes_in = self.goes_in or 2 * self.wire.count + GATHER
        if self.wire.number < self.goes_in:
            return
        slots = self.slots()
        if sorted(i for _, i in slots) != list(range(self.wire.count)):
            self.error = f"the slots are {slots}"
            self.mu.emu_stop()
            return
        self._dress()
        self.leaves_room = True
        self.w32(self.button + 0x1120, 1)
        self.set_reg("eip", 0x466179)

    def _dress(self) -> None:
        """What everybody has put on, and his team. The host has never told the others his own (0x4575FC gives
        him one, and he would choose it in the room)."""
        for at, i in self.slots():
            self.w32(at + 0x118, self.looks[i])
            if self.r32(at + 8) == 0:
                self.w32(at + 8, self.looks[i] >> 30)

    def _loaded(self) -> None:
        """What the host has said last in the room has come after that"""
        self._dress()
        super()._loaded()

    def _find_control(self) -> None:
        """The room's button for wings is on"""
        if self.leaves_room and not self.in_mission:
            self._return(self.button)

    def _mission_named(self) -> None:
        self.mu.mem_write(0xA04608, self.text(self.reg("eax")).encode() + b"\0")
        self._return()

    # ---- DirectPlay ----

    def _providers(self, back, user):
        at = self.alloc(16)
        self.mu.mem_write(at, TCP_IP)
        return w32.Calls([(back, at, self.string(b"Internet TCP/IP"), 6, 0, user)])

    def _direct_play(self, which, out, outer):
        self.w32(out, self.new_object("Play", PLAY))
        return 0

    def w_CoCreateInstance(self, which, outer, context, interface, out):
        if self.r32(which) != LOBBY_CLASS:
            return super().w_CoCreateInstance(which, outer, context, interface, out)
        self.w32(out, self.new_object("Lobby", LOBBY))
        return 0

    def c_Lobby_GetConnectionSettings(self, this, program, at, size):
        if not at:
            self.w32(size, 40)
            return TOO_SMALL
        rules, names = self.alloc(0x50), self.alloc(16)
        self._write_rules(rules)
        name = self.string(f"Player {self.who + 1}".encode())
        self.mu.mem_write(names, struct.pack("<4I", 16, 0, name, name))
        self.mu.mem_write(at, struct.pack("<4I", 40, 2 if self.who == 0 else 1, rules, names) + TCP_IP + bytes(8))
        return 0

    def c_Lobby_Connect(self, this, flags, out, outer):
        for _ in range(2 * self.who + 1 if self.who else 0):        # he comes when the host has his room
            self.wire.turn(self.who)
        self.w32(out, self.new_object("Play", PLAY))
        return 0

    def _write_rules(self, at: int) -> None:
        """DPSESSIONDESC2"""
        flags, most, *own = self.wire.rules
        self.mu.mem_write(at, struct.pack("<2I", 0x50, flags) + b"one session only" + bytes(self.mu.mem_read(0x526734, 16)) +
                          struct.pack("<10I", most, len(self.wire.players), self.string(b"Outwars"), 0, 0, 0, *own))

    def _tell_all(self, *message) -> None:
        self.sent += [(i, (0, message)) for i in range(self.wire.count) if i != self.who]

    def c_Play_QueryInterface(self, this, which, out):
        self.w32(out, this)
        return 0

    def c_Play_CreatePlayer(self, this, out, names, event, data, size, flags):
        self.wire.players[self.number] = ([self.text(self.r32(names + k)) for k in (8, 12)],
                                          bytes(self.mu.mem_read(data, size)))
        self.w32(out, self.number)
        self._tell_all("player", self.number)
        return 0

    def c_Play_EnumPlayers(self, this, session, back, user, flags):
        calls = []
        for number, (names, _) in sorted(self.wire.players.items()):
            at = self.alloc(16)
            self.mu.mem_write(at, struct.pack("<4I", 16, 0, *(self.string(n.encode()) for n in names)))
            calls.append((back, number, 1, at, 0, user))
        return w32.Calls(calls)

    def c_Play_GetSessionDesc(self, this, at, size):
        if not at or self.r32(size) < 0x50:
            self.w32(size, 0x50)
            return TOO_SMALL
        self._write_rules(at)
        return 0

    def c_Play_SetSessionDesc(self, this, at, flags):
        words = struct.unpack("<20I", self.mu.mem_read(at, 0x50))
        self.wire.rules = [words[1], words[10], *words[16:]]
        self._tell_all("rules")
        return 0

    def c_Play_Send(self, this, sender, to, flags, at, size):
        data = bytes(self.mu.mem_read(at, size))
        self.said[-1].append(f"{to - FIRST if to else '-'}.{self._short(data)}")
        self.sent += [(number - FIRST, (sender, data)) for number in sorted(self.wire.players)
                      if number != sender and to in (0, number)]
        return 0

    @staticmethod
    def _short(data: bytes) -> str:
        """Without its number, its time, and whether it wants an answer. In the scores (0x4573A8) three bytes
        after the slot are whatever lay on the stack, and so is the last one."""
        if data[:2] == b"\x11\x22" and len(data) > 36:
            data = data[:33] + bytes(3) + data[36:-1] + b"\0"
        return (data[:2] + data[16:] if data[0] == 0x11 else data[:1] + b"\0" + data[12:]).hex()

    def c_Play_Receive(self, this, sender, to, flags, at, size):
        if not self.waiting:
            return NO_MESSAGES
        number, message = self.waiting.popleft()
        if isinstance(message, tuple):
            if message[0] in ("gone", "host"):
                self.read[-1].append(f"{message[1] - FIRST}.{dict(gone='0500', host='0101')[message[0]]}")
            message = self._own_message(*message)
        else:
            self.read[-1].append(f"{number - FIRST}.{self._short(message)}")
        for where, value in ((sender, number), (to, self.number), (size, len(message))):
            self.w32(where, value)
        self.mu.mem_write(at, message)
        return 0

    def _own_message(self, what: str, *which) -> bytes:
        """DPMSG_CREATEPLAYERORGROUP, DPMSG_DESTROYPLAYERORGROUP, DPMSG_HOST and DPMSG_SETSESSIONDESC"""
        if what == "host":
            return struct.pack("<I", 0x101)
        if what == "gone":
            names, _ = self.wire.players[which[0]]
            return struct.pack("<13I", 5, 1, which[0], 0, 0, 0, 0, 16, 0, *(self.string(n.encode()) for n in names), 0, 0)
        if what == "player":
            names, data = self.wire.players[which[0]]
            at = self.alloc(len(data))
            self.mu.mem_write(at, data)
            return struct.pack("<12I", 3, 1, which[0], len(self.wire.players), at, len(data), 16, 0,
                               *(self.string(n.encode()) for n in names), 0, 0)
        at = self.alloc(0x50)
        self._write_rules(at)
        return struct.pack("<I", 0x104) + bytes(self.mu.mem_read(at, 0x50))

    # ---- the updates ----

    def _begins(self) -> None:
        super()._begins()
        self.begun = self.us // 1000

    def w_timeGetTime(self):
        """The clock that its rules go by. Within an update no time passes on it, so that the steps tell what it says."""
        return self.r32(eg.LAST_US) // 1000 if self.in_mission else super().w_timeGetTime()

    def _leaves(self) -> None:
        """It is over for him. The program would go on to the points, and the others play without him."""
        super()._leaves()
        self.mu.emu_stop()

    def _before(self) -> None:
        if self._turn():
            if not self.lines:
                self.before_it = self.r32(eg.LAST_US), self.r32(PICTURES)
                self.victims = [self.i32(VICTIMS + 4 * i) for i in range(8)]
            super()._before()

    def _after(self) -> None:
        now = len(self.lines)
        if self.in_mission and not now and not self.running:
            self.waits.append(f"{self.i16(eg.FRAME_TICKS)},{self.state():#x}")
        super()._after()
        if len(self.lines) > now:
            self.others.append(self._others())
            self.boards.append(self._board())
            self.things.append(self._things())
            self.read.append([])
            self.said.append([])
            if self.eyes and self.update < len(self.the_run.keys):
                self.the_run.keys[self.update] = self.eyes.next()

    def _others(self) -> str:
        out = []
        for i in range(8):
            p = eg.PLAYER + PLAYER_SIZE * i
            if i == self.who or not self.r8(p + 0x10):
                continue
            place = struct.unpack("<3i", self.mu.mem_read(p + 0x24, 12))
            angles = struct.unpack("<3h", self.mu.mem_read(p + 0x30, 6))
            speed = struct.unpack("<3i", self.mu.mem_read(p + 0xB4, 12))
            out.append(",".join(map(str, (i, *place, *angles, *speed, self.i16(p + 0x20), self.i16(p + 0x4604),
                                          self.i8(p + 0x290), hex(self.r32(STATE_FLAGS + STATE_SIZE * i))))))
        return ";".join(out) or "-"

    def _board(self) -> str:
        out = []
        for name, table in (("k", KILLS), ("s", DAMAGE)):
            words = struct.unpack("<64i", self.mu.mem_read(table, 256))
            out += [f"{name}{i // 8}{i % 8}={v}" for i, v in enumerate(words) if v]
        out += [f"p{i}={v}" for i, v in enumerate(struct.unpack("<8i", self.mu.mem_read(POINTS, 32))) if v]
        return ",".join(out).replace("=", ":") or "-"

    def _things(self) -> str:
        out = [",".join(str(self.i32(at)) for at in (BLUE, RED, BALL))]
        for i in range(self.r32(THINGS + 0x180)):
            _, falls, node = struct.unpack("<IiI", self.mu.mem_read(THINGS + 12 * i, 12))
            place = struct.unpack("<3i", self.mu.mem_read(node + 0xEC, 12))
            angles = struct.unpack("<3h", self.mu.mem_read(node + 0xE4, 6))
            out.append(",".join(map(str, (f"{self.r32(node + 0xC)}{self.r32(node + 0x10)}", falls, *place, *angles))))
        return ";".join(out)

    def recording(self, comment: str, driver: int, seed: int) -> str:
        lines = super().recording(comment, driver, seed).splitlines()
        first = next(i for i, line in enumerate(lines) if not line.startswith("#"))
        notes, head, lines = lines[:first], lines[first], lines[first + 1:]
        head += (f" net={self.who},{MODES[self.mode]},{self.rules:#x} wings=1 spawn={self.the_run.at_spawn:#x}"
                 f" clock={self.begun},{self.before_it[0]} pictures={self.before_it[1]} delay={self.wire.delay} players=" +
                 ";".join(f"{look:#x}" for look in self.looks[:self.wire.count]))
        head += " waits=" + ";".join(self.waits)
        if MODES[self.mode] == "assassin":
            head += " victims=" + ",".join(map(str, self.victims))
        if self.leaves:
            head += " leaves=1"
        for i, line in enumerate(lines[:-1]):
            more = [("q", self.others[i]), ("b", self.boards[i]), ("g", self.things[i]),
                    ("n", ";".join(self.read[i])), ("o", ";".join(self.said[i]))]
            lines[i] = line + "".join(f" {name}={text}" for name, text in more if text)
        return "\n".join([*notes, head, *lines]) + "\n"


# ---- small recordings ---------------------------------------------------------

def line_hash(line: str) -> int:
    first, more = line.rsplit(" | ", 1)
    parts = dict(f.split("=", 1) for f in more.split())
    parts["o"] = eg.of_the_game(parts.get("o", ""))
    return eg.fnv(f"{first} |" + "".join(f" {name}={parts[name]}" for name in "evqbgo" if parts.get(name)))


def small(paths: list[Path]) -> str:
    """One game, from the recordings of all who play it. Only the first update needs a state of the random numbers."""
    lines = []
    for i, path in enumerate(paths):
        trace = eg.Trace.read(path)
        head, ups = trace.header, [eg.Update.parse(line) for line in trace.lines]
        if int(head["net"].split(",")[0]) != i or len(head["players"].split(";")) != len(paths):
            raise ValueError(f"{path.name} is not the one of player {i} of {len(paths)}")
        if i == 0:
            lines.append(f"# {trace.comment.partition('): ')[2]}")
        lines.append(f"mission {head['mission']} {len(ups)} driver {head['driver']} at_load {head['rng_at_load']} "
                     f"after_load {head['rng_after_load']} first {ups[0].more['r']} " +
                     (f"whole {head['whole']} " if "whole" in head else "") + f"name {path.stem}")
        if "waits" not in head:
            raise ValueError(f"{path.name} is an old one: it does not say what they have seen while they waited")
        head["waits"] = ";".join(wait.partition(",")[0] for wait in head["waits"].split(";"))    # those are free, too
        words = [f"{key}={head[key]}" for key in ("wings", "spawn", "clock", "pictures", "delay", "players", "waits", "victims", "leaves")
                 if key in head]
        lines.append(f"net {head['net']} " + " ".join(words))
        for part, words, between in (("change", eg.change_text(trace.change).split() if i == 0 else [], " "), *eg.small_times(ups),
                                     ("lines", [f"{line_hash(line):04x}" for line in trace.lines], ""),
                                     ("heard", [f"{h:04x}" for h in eg.heard_hashes(ups)], "")):
            lines += eg.wrapped(part, words, between)
    return "\n".join(lines) + "\n"


def play(game_dir: Path, runs: list[eg.Run], mode: int, looks: list[int], rules: int, delay: int = 1,
         plans: list[str] = (), leaves: list[int] = ()) -> tuple[list[Peer], list]:
    """Everybody plays. Returns them, and why each has stopped if not at his last update. The others are told of
    those who leave then, while they still play."""
    wire, whys = Wire(len(runs), delay), [None] * len(runs)
    peers = [Peer(game_dir, run, wire, i, mode, looks, rules, plans[i % len(plans)] if plans else "")
             for i, run in enumerate(runs)]
    stay = set(range(len(runs)))
    for i in leaves:
        peers[i].leaves = True

    def one(i: int) -> None:
        try:
            whys[i] = peers[i].play(36000)
        except Exception:  # the others would wait for him
            whys[i] = traceback.format_exc()
        if i in leaves:
            peers[i]._tell_all("gone", peers[i].number)
            stay.remove(i)
            if stay and i < min(stay):  # he was the host, and the next one is it now
                peers[i].sent.append((min(stay), (0, ("host", peers[min(stay)].number))))
        wire.leave(i, whys[i])

    threads = [threading.Thread(target=one, args=(i,)) for i in range(len(runs))]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return peers, whys


def looks_of(suits: list[int], count: int) -> list[int]:
    """The word of what somebody has put on: his suit (0 to 3), 0x10 for a woman, five weapons of five bits, his team.
    The weapons are what the host gives to whoever comes (0x4576F1)."""
    return [suits[i % len(suits)] | 0x2101820 | (1 if i % 2 == 0 else 2) << 30 for i in range(count)]


def main(argv: list[str] | None = None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["small"]:
        parser = argparse.ArgumentParser(prog="emulate_network.py small", description="write a game into a small recording")
        parser.add_argument("out", type=Path)
        parser.add_argument("recordings", type=Path, nargs="+", help="of everybody who plays, the host first")
        a = parser.parse_args(argv[1:])
        a.out.write_text(small(a.recordings), encoding="utf-8", newline="\n")
        return 0
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("mission")
    parser.add_argument("--players", type=int, default=2, choices=range(1, 9), metavar="N")
    parser.add_argument("--mode", choices=MODES, default="all")
    parser.add_argument("--updates", type=int, default=600)
    parser.add_argument("--keys", default="fight", help="a plan for each, with commas between them")
    parser.add_argument("--mouse", action="store_true")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--looks", default="1,17,2,3,19,0", help="suits: 0 to 3, and 16 more for a woman")
    parser.add_argument("--rules", type=lambda s: int(s, 0), default=1 << 27,
                        help="the session's word of rules (docs/multiplayer.md). The default is that the dead come back")
    parser.add_argument("--delay", type=int, default=1)
    parser.add_argument("--leave", default="", help="who leaves after so many updates: 2@150. 0 is the host")
    parser.add_argument("--whole", action="store_true")
    parser.add_argument("--name")
    parser.add_argument("--mission-file", type=Path, help="a changed copy of the mission's file, as for tools/emulate_game.py")
    a = parser.parse_args(argv)
    if w32.uc is None:
        parser.error("needs the unicorn Python package")
    plans = a.keys.split(",")
    change = (eg.changes(eg.mission_file(a.game_dir, a.mission).read_bytes(), a.mission_file.read_bytes())
              if a.mission_file else None)
    leaves = {int(who): int(when) for who, when in (one.split("@") for one in a.leave.split(",") if one)}
    if not all(0 <= who < a.players for who in leaves):
        parser.error("--leave: there is nobody with that number")
    runs = [eg.Run.new(a.mission, leaves.get(i, a.updates), "idle" if (plan := plans[i % len(plans)]) in LOOKING else plan,
                       a.seed + 10 * i, mouse=a.mouse, whole=a.whole, change=change) for i in range(a.players)]
    peers, whys = play(a.game_dir, runs, MODES.index(a.mode), looks_of([int(s) for s in a.looks.split(",")], a.players),
                       a.rules, a.delay, plans, list(leaves))
    a.out.mkdir(parents=True, exist_ok=True)
    name = a.name or f"{a.mission}_{a.mode}{a.players}_{plans[0]}{a.seed}"
    asked = [a.mission] + [f"--{word} {value}" for word, value in vars(a).items() if value != parser.get_default(word) and
                           word in ("players", "mode", "updates", "keys", "seed", "looks", "rules", "delay", "leave")]
    asked += [f"--{word}" for word in ("mouse", "whole") if getattr(a, word)]
    comment = f"recorded under emulation (tools/emulate_network.py): {' '.join(asked)}"
    for peer, why in zip(peers, whys):
        if peer.lines:
            (a.out / f"{name}_{peer.who}.owtr").write_text(peer.recording(comment, 99, a.seed), encoding="utf-8", newline="\n")
        print(f"{name}, player {peer.who}: {len(peer.lines)} updates" + (f", then {why.strip().splitlines()[-1]}" if why else ""),
              flush=True)
    return int(any(whys))


if __name__ == "__main__":
    sys.exit(main())
