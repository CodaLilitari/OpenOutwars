#!/usr/bin/env python3
"""Ask the original's sound library how loud a sound is, and on which side.

    python3 tools/emulate_mixer.py GAME_DIR
    python3 tools/emulate_mixer.py GAME_DIR --golden > tests/phase3/mixer_golden.h

QMIXER.DLL of the game runs in the emulator of tools/win32_emulator.py, by
itself: it is set up as the program does it (0x4CF9F0), and then plays a tone
from here and there. The sound card in front of it is Python, which keeps what
it is given; nothing is heard, and nothing is written to the game's folder. The
table says how much of the tone comes out on the left and on the right.

With --golden it plays noise: first from sixty directions, and then up to three
sounds at once that come and go, move, and get louder and softer, while whoever
listens turns and walks about. Every step the library is told what the program
tells it (0x4D07E0, 0x4D0BAC, 0x4D1448) and makes a tenth of a second. Of each
there are some frames in the header, and tests/phase3/test_audio_mixer.c has the
mixer in src/audio make the same.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x), through tools/win32_emulator.py. Otherwise Python 3 standard library.
"""
from __future__ import annotations

import argparse
import math
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import code_coverage_audit as cca  # noqa: E402
import win32_emulator as win32  # noqa: E402
from emulate_laborer_rules import ScenePicks  # noqa: E402

# What the library calls and the program does not
_WORDS = """
CoFreeUnusedLibraries 0 EnumWindows 2 FlushFileBuffers 1 FreeEnvironmentStringsA 1 FreeEnvironmentStringsW 1 GetACP 0
GetCPInfo 2 GetCurrentProcess 0 GetEnvironmentStringsW 0 GetFullPathNameA 4 GetLogicalDrives 0 GetOEMCP 0
GetPrivateProfileIntA 4 GetPrivateProfileStringA 6 GetStartupInfoA 1 GetStringTypeA 5 GetStringTypeW 4
GetWindowThreadProcessId 2 HeapAlloc 3 HeapCreate 3 HeapDestroy 1 HeapFree 3 IsBadReadPtr 2 IsBadWritePtr 2
LCMapStringA 6 LCMapStringW 6 MultiByteToWideChar 6 OpenFile 3 OutputDebugStringA 1 PostMessageA 4 PulseEvent 1
SetHandleCount 1 SizeofResource 2 TerminateProcess 2 UnregisterClassA 2 WideCharToMultiByte 8 mmioAscend 3
mmioClose 2 mmioDescend 4 mmioGetInfo 3 mmioOpenA 3 mmioRead 3 mmioSeek 3 timeKillEvent 1 timeSetEvent 5
waveOutClose 1 waveOutGetDevCapsA 3 waveOutGetNumDevs 0 waveOutOpen 6 waveOutPause 1 waveOutPrepareHeader 3
waveOutReset 1 waveOutRestart 1 waveOutUnprepareHeader 3 waveOutWrite 3""".split()
win32.ARGUMENTS.update(zip(_WORDS[::2], map(int, _WORDS[1::2])))

RATE, TONE, LOUD = 22050, 441, 10000    # the library's rate, and a tone that goes round fifty times in a second
WAVE_DONE = 0x3BD                       # MM_WOM_DONE
FULL, FOREVER = 0x7FFF, 0xFFFFFFFF
NEAR = 159 / 300                        # most sounds of the game are as loud as they get from there on
AHEAD, UP = (0.0, 0.0, 1.0), (0.0, -1.0, 0.0)   # as the program's view has it: x right, y down and z ahead
PIECE = RATE // 10                      # what the library makes at a time
LONG, NOISE = (3000, 5000, 7001), 12000 # the sounds of the scenes, in frames, and how loud they are
STEPS = 90
COSINES = (4096, 3956, 3547, 2896, 2048, 1060, 0)   # of 0, 15, 30 degrees and so on, in 4,096ths


class Library(win32.Windows):
    """QMIXER.DLL with one session, a listener who stands at (0, 0, 0), and a sound card"""

    HEAP = 0x30000000                   # the library's own place is 0x18000000

    def __init__(self, game: Path) -> None:
        super().__init__(Path(game) / "QMIXER.DLL")
        self.heard: list[bytes] = []    # what the card was given,
        self.waiting: list[int] = []    # what it has not played yet,
        self.classes: list[int] = []    # and the windows by which the library is told of it
        self.windows: dict[int, int] = {}
        raw = self.exe.read_bytes()
        pe = cca.parse_pe_bytes(raw, self.exe)
        header = struct.unpack_from("<I", raw, 0x3C)[0] + 24
        self.exports = self._exports(pe.image_base + struct.unpack_from("<I", raw, header + 96)[0], pe.image_base)
        self.call(pe.image_base + struct.unpack_from("<I", raw, header + 16)[0], pe.image_base, 1, 0)
        self.session = self._begin()

    def _exports(self, at: int, base: int) -> dict[str, int]:
        count, functions, names, numbers = struct.unpack("<4I", self.mu.mem_read(at + 24, 16))
        return {self.text(base + self.r32(base + names + 4 * i)):
                base + self.r32(base + functions + 4 * (self.i16(base + numbers + 2 * i) & 0xFFFF)) for i in range(count)}

    def _begin(self) -> int:
        """What the program does at 0x4CF9F0 when there is no DirectSound, and the listener."""
        config = self.alloc(40)
        self.put(config, "<10I", 40, 4, RATE, 0, 0, 24, 1, 400, 0, 0)
        s = self.session = self.QSWaveMix("InitEx", config)
        self.QSWaveMix("Activate", s, 1)
        self.QSWaveMix("OpenChannel", s, 0, 1)
        self.QSWaveMix("EnableChannel", s, 0, 1, 1)
        self.QSWaveMix("SetOptions", s, 1, 1)
        self.QSWaveMix("SetSpeakerPlacement", s, 0)
        self.QSWaveMix("SetOptions", s, 0, 4)
        self.QSWaveMix("SetListenerPosition", s, self.floats(0.0, 0.0, 0.0), 0)
        self.QSWaveMix("SetListenerOrientation", s, self.floats(*AHEAD), self.floats(*UP), 0)
        return s

    # ---- the calls into it ----

    def call(self, at: int, *arguments: int) -> int:
        """Calls the function there. Returns what it does."""
        for name in ("eax", "edx", "ebx", "ecx", "esi", "edi", "ebp"):
            self.set_reg(name, 0)
        top = win32.STACK_TOP - 0x1004 - 4 * len(arguments)
        self.put(top, "<%dI" % (1 + len(arguments)), win32.RETURN, *(a & 0xFFFFFFFF for a in arguments))
        self.set_reg("esp", top)
        self.fault = self.error = None
        try:
            self.mu.emu_start(at, win32.RETURN)
        except win32.uc.UcError as e:
            raise RuntimeError(f"{e} at {self.reg('eip'):#x}") from None
        if self.error:
            raise RuntimeError(self.error)
        return self.reg("eax")

    def QSWaveMix(self, name: str, *arguments: int) -> int:
        return self.call(self.exports["QSWaveMix" + name], *arguments)

    def floats(self, *values: float) -> int:
        at = self.alloc(4 * len(values))
        self.put(at, "<%df" % len(values), *values)
        return at

    def wave(self, samples: list[int], channels: int = 1, rate: int = RATE) -> int:
        """a sound of 16 bits, by the handle that the library gives it"""
        form, data, at = self.alloc(18), self.alloc(2 * len(samples)), self.alloc(12)
        self.put(form, "<HHIIHHH", 1, channels, rate, 2 * channels * rate, 2 * channels, 16, 0)
        self.put(data, "<%dh" % len(samples), *samples)
        self.put(at, "<III", form, data, 2 * len(samples))
        return self.QSWaveMix("OpenWave", self.session, at, 0, 9)

    def play(self, wave: int, place: tuple[float, float, float] | None = None, near: float = NEAR, fades: float = 0.5,
             volume: int = FULL, times: int = FOREVER, pieces: int = 6) -> list[tuple[int, int]]:
        """The next tenths of a second with that sound and nothing else, left and right. With a
        place it is one of the game's sounds (0x4D0BAC), and without one a voice (0x4D32E0)."""
        s = self.session
        self.QSWaveMix("FlushChannel", s, 0, 0)
        self.heard = []
        if place is None:
            self.QSWaveMix("SetPolarPosition", s, 0, 0, self.floats(0.0, 0.0, 0.0))
        else:
            mapping = self.alloc(16)
            self.put(mapping, "<I3f", 16, near, 2.0 ** 32, fades)
            self.QSWaveMix("SetDistanceMapping", s, 0, 0, mapping)
            self.QSWaveMix("SetSourcePosition", s, 0, 0, self.floats(*place))
        self.QSWaveMix("SetVolume", s, 0, 0, volume)
        if self.QSWaveMix("PlayEx", s, 0, 0x20, wave, times, 0):
            raise RuntimeError("the library does not play it")
        while len(self.heard) < pieces and self.waiting:
            self._card_plays()
        out = b"".join(self.heard)
        return list(struct.iter_unpack("<hh", out))

    # ---- what the program does with a sound ----

    def listens(self, offset: list[int], basis: list[int]) -> None:
        """0x4D07E0: the view's offset, and its rows to the right, down and ahead"""
        s = self.session
        self.QSWaveMix("SetListenerPosition", s, self.floats(*(-v / 2400 for v in offset)), 0)
        self.QSWaveMix("SetListenerOrientation", s, self.floats(*(v / 4096 for v in basis[6:])),
                       self.floats(*(-v / 4096 for v in basis[3:6])), 0)

    def tells(self, channel: int, place: list[float], near: int, far: int, fades: float, percent: int) -> None:
        """0x4D0BAC and 0x4D1448, all but the beginning. Without a far end the library sees to it that a sound
        fades, and else the program does (0x4D1260), and the library goes by what it was told the last time."""
        s, volume = self.session, FULL
        if far == -1:
            mapping = self.alloc(16)
            self.put(mapping, "<I3f", 16, near / 300, 4294967295.0, fades)
            self.QSWaveMix("SetDistanceMapping", s, channel, 0, mapping)
        self.QSWaveMix("SetSourcePosition", s, channel, 0, self.floats(*place))
        if far != -1:
            polar = self.alloc(12)
            self.QSWaveMix("GetPolarPosition", s, channel, polar)
            away = int(struct.unpack("<f", self.mu.mem_read(polar + 4, 4))[0] * 300)
            volume = 0 if away >= far else volume * (far - away) // (far - near) if away > near else volume
        self.QSWaveMix("SetVolume", s, channel, 0, volume if percent == -1 else percent * volume // 99)

    def begins(self, channel: int, wave: int, times: int = FOREVER) -> None:
        if self.QSWaveMix("PlayEx", self.session, channel, 0x20, wave, times, 0):
            raise RuntimeError("the library does not play it")

    def makes(self) -> list[tuple[int, int]]:
        """the next tenth of a second"""
        made = len(self.heard)
        while len(self.heard) == made:
            self._card_plays()
        return list(struct.iter_unpack("<hh", self.heard[-1]))

    # ---- the sound card ----

    def _card_plays(self) -> None:
        at = self.waiting.pop(0)
        self.us += 100_000
        self.w32(at + 16, self.r32(at + 16) & ~0x10 | 1)
        for window, procedure in list(self.windows.items()):
            self.call(procedure, window, WAVE_DONE, 1, at)

    def w_waveOutGetNumDevs(self) -> int:
        return 1

    def w_waveOutGetDevCapsA(self, device, at, size) -> int:
        self.mu.mem_write(at, struct.pack("<HHI32sIHHI", 1, 1, 0x400, b"card", 0xFFF, 2, 0, 0x2F)[:size])
        return 0

    def w_waveOutOpen(self, out, device, form, callback, instance, flags) -> int:
        if out:
            self.w32(out, 1)
        return 0

    def w_waveOutPrepareHeader(self, handle, at, size) -> int:
        self.w32(at + 16, self.r32(at + 16) | 2)
        return 0

    def w_waveOutUnprepareHeader(self, handle, at, size) -> int:
        self.w32(at + 16, self.r32(at + 16) & ~2)
        return 0

    def w_waveOutWrite(self, handle, at, size) -> int:
        self.heard.append(bytes(self.mu.mem_read(self.r32(at), self.r32(at + 4))))
        self.waiting.append(at)
        self.w32(at + 16, (self.r32(at + 16) | 0x10) & ~1)
        return 0

    # ---- the rest of Windows, as far as it asks ----

    def w_RegisterClassA(self, at) -> int:
        self.classes.append(self.r32(at + 4))
        return 0xC001

    def w_CreateWindowExA(self, *arguments) -> int:
        window = 0x10040 + len(self.windows)
        self.windows[window] = self.classes[-1]
        return window

    def w_GetVersion(self) -> int:
        return 0xC3B60004                   # Windows 95

    def w_GetPrivateProfileIntA(self, section, key, default, file) -> int:
        return default

    def w_GetPrivateProfileStringA(self, section, key, default, out, size, file) -> int:
        value = self.text(default) if default else ""
        self.mu.mem_write(out, value.encode() + b"\0")
        return len(value)

    def w_HeapCreate(self, *arguments) -> int:
        return 0x5000

    def w_HeapAlloc(self, heap, flags, size) -> int:
        return self.alloc(size)

    def w_HeapFree(self, heap, flags, at) -> int:
        self.release(at)
        return 1

    def w_GetStartupInfoA(self, at) -> int:
        self.mu.mem_write(at, b"\0" * 68)
        return 0

    def w_GetEnvironmentStrings(self) -> int:
        return self.string(b"\0")

    def w_GetACP(self) -> int:
        return 1252

    def w_GetCPInfo(self, page, at) -> int:
        self.put(at, "<I14B", 1, 63, 0, *([0] * 12))
        return 1

    def w_timeSetEvent(self, *arguments) -> int:
        return 1

    def w_CoCreateInstance(self, *arguments) -> int:
        return win32.NOT_REGISTERED


def tone(channels: int = 1, side: int | None = None) -> list[int]:
    """a second of it, on both sides or on one"""
    one = [round(LOUD * math.sin(2 * math.pi * TONE * i / RATE)) for i in range(RATE)]
    if channels == 1:
        return one
    return [x if side is None or side == k else 0 for x in one for k in (0, 1)]


def sides(played: list[tuple[int, int]]) -> tuple[float, float]:
    """How loud the tone is on the left and on the right, against the file. The first half is not
    looked at: a filter has to settle."""
    half = played[len(played) // 2:]
    return tuple((sum(p[k] ** 2 for p in half) / len(half)) ** 0.5 / (LOUD / 2 ** 0.5) for k in (0, 1))


def around(degrees: float, far: float = NEAR) -> tuple[float, float, float]:
    """so far away, and turned to the right by that much"""
    return far * math.sin(math.radians(degrees)), 0.0, far * math.cos(math.radians(degrees))


# ---- the scenes ------------------------------------------------------------

def noise(g: ScenePicks, frames: int) -> list[int]:
    return [g.span(NOISE) for _ in range(frames)]


def direction(k: int) -> list[int]:
    """Six degrees farther to the right each time, and always as near as a sound of the game can be"""
    angle = math.radians(6 * k - 180)
    return [round(1200 * math.sin(angle)), 0, round(1200 * math.cos(angle))]


def cosine(k: int) -> int:
    k = min(k % 24, 24 - k % 24)
    return COSINES[k] if k <= 6 else -COSINES[12 - k]


def view(turn: int, tilt: int) -> list[int]:
    """The rows of the view of somebody who has turned and looks up by so many times 15 degrees"""
    c, s, u, v = cosine(turn), cosine(turn + 18), cosine(tilt), cosine(tilt + 18)
    part = lambda a, b: int(a * b / 4096)   # noqa: E731
    return [c, s, 0, part(-s, v), part(c, v), -u, part(-s, u), part(c, u), v]


class Sound:
    """One of the three of the scenes: where it is, and how it fades"""

    def __init__(self) -> None:
        self.channel = -1

    def moves(self, g: ScenePicks, his: list[int]) -> None:
        self.there = g.pick(6) != 0             # or it is where he is
        self.place = [v + g.span(3000) for v in his]
        self.near, self.fades = g.of(159, 400, 1000), g.of(0.25, 0.5, 1.0, 1.35)
        self.far = self.near + 1 + g.pick(1500) if g.pick(5) == 0 else -1
        self.percent = g.of(-1, 99, 60, 30)


class Scene:
    """Steps of a tenth of a second. The order of the draws is test_audio_mixer.c's."""

    def __init__(self) -> None:
        self.g = ScenePicks()
        self.waves = [noise(self.g, frames) for frames in LONG]
        self.his, self.basis = [0, 0, 0], view(0, 0)
        self.sounds = [Sound() for _ in LONG]

    def step(self):
        """What happens: ("ends" or "goes" or "begins", which)"""
        g = self.g
        if g.pick(3):
            self.his = [v + g.span(400) for v in self.his]
        if g.pick(3) == 0:
            self.basis = view(g.pick(24), g.pick(5) - 2)
        for k, sound in enumerate(self.sounds):
            if sound.channel >= 0 and g.pick(9) == 0:
                yield "ends", k
                sound.channel = -1
            elif sound.channel >= 0 and g.pick(2):
                sound.moves(g, self.his)
                yield "goes", k
            elif sound.channel < 0 and g.pick(3) == 0:
                sound.channel = min(set(range(4)) - {s.channel for s in self.sounds})
                sound.moves(g, self.his)
                yield "begins", k


def some(made: list[tuple[int, int]]) -> list[int]:
    """Eight times two frames, one after the other. The library reckons with whole numbers, and the last part of its
    filters leaves so much over each time that a slow wave of up to some hundreds is added to what it makes. From one
    frame to the next that is hardly anything. A sound that moves gets louder or softer in steps of eight frames."""
    return [v for i in range(8) for k in (0, 1) for v in made[264 * i + k]]


def behind(library: Library) -> list[int]:
    """For each way to look, turned by 15 degrees and then 15 more, from 30 degrees down to 30 up: is a sound that is
    just where he is behind him?"""
    out, polar = [], library.alloc(12)
    for turn in range(24):
        for tilt in range(-2, 3):
            library.listens([-100, 200, -300], view(turn, tilt))
            library.tells(0, [100 / 2400, -200 / 2400, 300 / 2400], 159, -1, 0.5, -1)
            library.QSWaveMix("GetPolarPosition", library.session, 0, polar)
            out.append(int(abs(struct.unpack("<f", library.mu.mem_read(polar, 4))[0]) > 90))
    return out


def golden(library: Library) -> dict[str, list[int]]:
    """What the header has, by name"""
    scene, around_him, steps = Scene(), [], []
    waves, flat = [library.wave(samples) for samples in scene.waves], library.wave([20000] * 5000)
    library.listens([0, 0, 0], [4096, 0, 0, 0, 4096, 0, 0, 0, 4096])
    library.begins(0, library.wave([0] * PIECE), 0)     # it makes nothing before there is something to play
    library.makes()
    library.tells(0, [0, 0, 6000 / 2400], 159, 100_000, 0.5, -1)     # nobody has told it how that fades
    library.begins(0, flat)
    own_end = [library.makes()[100][0]]
    library.QSWaveMix("FlushChannel", library.session, 0, 0)
    library.makes()
    for k in range(60):
        library.tells(0, [v / 2400 for v in direction(k)], 159, -1, 0.5, -1)
        library.begins(0, waves[0], 0)
        made = library.makes()
        around_him += some(made)
        library.QSWaveMix("FlushChannel", library.session, 0, 0)
        library.makes()
    ahead = [v / 2400 for v in direction(30)]
    library.tells(0, ahead, 159, -1, 0.5, -1)
    library.begins(0, flat)
    library.makes()
    library.tells(0, ahead, 159, -1, 0.5, 30)
    softer = [left for left, _ in library.makes()[:768:8]]
    library.QSWaveMix("FlushChannel", library.session, 0, 0)
    library.makes()
    for _ in range(STEPS):
        told = False
        for what, k in scene.step():
            sound = scene.sounds[k]
            if what == "ends":
                library.QSWaveMix("FlushChannel", library.session, sound.channel, 0)
                continue
            if not told:                # the library hears of him only then
                library.listens([-v for v in scene.his], scene.basis)
                told, at = True, [v / 2400 for v in scene.his]
            library.tells(sound.channel, [v / 2400 for v in sound.place] if sound.there else at, sound.near, sound.far,
                          sound.fades, sound.percent)
            if what == "begins":
                library.begins(sound.channel, waves[k])
        steps += some(library.makes())
    return {"OWN_END": own_end, "AROUND": around_him, "SOFTER": softer, "STEPS_MADE": steps, "BEHIND": behind(library)}


def print_golden(library: Library) -> None:
    print("/* Generated by tools/emulate_mixer.py --golden from the QMIXER.DLL of GOG's version: what the library")
    print(" * makes of the sounds of test_audio_mixer.c. A sound of 20,000 with an end of its own; left and right, of")
    print(" * eight times two frames from each of 60 directions; every eighth frame of a sound of 20,000 that gets")
    print(" * softer; as from the directions, of each step; and whether a sound where he is is behind him. */")
    for name, values in golden(library).items():
        print(f"static const int16_t {name}[{len(values)}] = {{")
        for i in range(0, len(values), 16):
            print("    " + ", ".join(map(str, values[i:i + 16])) + ",")
        print("};")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("game_dir", type=Path)
    parser.add_argument("--golden", action="store_true", help="print tests/phase3/mixer_golden.h")
    options = parser.parse_args(argv)
    library = Library(options.game_dir)
    if options.golden:
        print_golden(library)
        return 0
    one, two, left = library.wave(tone()), library.wave(tone(2), 2), library.wave(tone(2, 0), 2)
    rows = [("a voice", library.play(one)), ("a file with two sides", library.play(two)),
            ("and one with nothing on its right", library.play(left))]
    rows += [(f"{abs(d)} degrees to the {'right' if d > 0 else 'left'}" if d else "straight ahead",
              library.play(one, around(d))) for d in (0, 15, 30, 60, 90, 120, 150, 180, -150, -120, -90, -60, -30, -15)]
    rows += [("above", library.play(one, (0.0, -NEAR, 0.0))), ("where he is", library.play(one, (0.0, 0.0, 0.0)))]
    rows += [(f"{far:g} away, fading by {fades:g}", library.play(one, around(0, far), fades=fades))
             for fades in (0.25, 0.5, 1.35) for far in (1, 2, 5, 20)]
    rows += [("told to be half as loud", library.play(one, AHEAD, near=1.0, volume=FULL // 2 + 1))]
    print(f"{'':36}  left  right")
    for name, played in rows:
        print(f"{name:36} %5.3f  %5.3f" % sides(played))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
