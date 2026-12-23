#!/usr/bin/env python3
"""Ask the original's sound library how loud a sound is, and on which side.

    python3 tools/emulate_mixer.py GAME_DIR

QMIXER.DLL of the game runs in the emulator of tools/win32_emulator.py, by
itself: it is set up as the program does it (0x4CF9F0), and then plays a tone
from here and there. The sound card in front of it is Python, which keeps what
it is given; nothing is heard, and nothing is written to the game's folder. The
table says how much of the tone comes out on the left and on the right.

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


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("game_dir", type=Path)
    game = parser.parse_args(argv).game_dir
    library = Library(game)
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
