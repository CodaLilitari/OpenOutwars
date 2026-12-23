#!/usr/bin/env python3
"""outwars.exe in an emulator, with as much of Windows around it as it asks for.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x). Otherwise Python 3 standard library. This is a module for
tools/emulate_game.py; run on its own it prints this text.

Nothing here comes from Windows or from the game. The program's own code runs
unchanged; what it calls in other libraries is answered in Python:

  * Every slot of the import table points to a stub of its own. A call of one
    ends in Windows._import, which calls the method w_NAME with the arguments
    from the stack, or answers 0 when there is none. ARGUMENTS says how many
    words each function takes, because it is the called function that takes
    them off the stack.
  * DirectDraw and DirectInput give objects with a table of methods. Those are
    stubs too, answered by c_KIND_NAME.
  * Files are read from the folder of the exe, whatever drive the program
    names. What it writes goes nowhere, so the game's folder stays as it is.
  * The clock (Windows.us) only moves when somebody moves it.
  * The disc's music is a player that goes by that clock, with the tracks of
    music/TrackNN.ogg. Threads do not run: whoever wants one to finds it in
    Windows.threads.
  * A real call into Windows leaves its own things on the stack below the
    caller. Some of the game's code reads a word there that it never wrote, so
    each call here clears a stretch of it, as deep as that function goes.
"""
from __future__ import annotations

import struct
import sys
import traceback
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import code_coverage_audit as cca  # noqa: E402

try:
    import unicorn as uc
    from unicorn import x86_const as x86
except ImportError:  # the parts that need no processor still work
    uc = x86 = None

STACK_TOP, STACK_SIZE = 0x0A000000, 0x200000
HEAP, HEAP_SIZE = 0x10000000, 0x20000000
STUBS, RETURN, THREAD, SEGMENTS = 0x70000000, 0x70100000, 0x70200000, 0x70300000
STUBS_SIZE = 0x10000

# How many words each function takes from the stack
ARGUMENTS = {}
for _line in """
CloseHandle 1 CompareStringA 6 CreateFileA 7 CreateFileMappingA 6 CreateMutexA 3 CreateProcessA 10 CreateThread 6
FindResourceA 3 FormatMessageA 7 FreeLibrary 1 GetCommandLineA 0 GetDriveTypeA 1 GetEnvironmentVariableA 3
GetExitCodeProcess 2 GetFileAttributesA 1 GetFileSize 2 GetLastError 0 GetVolumeInformationA 8 GlobalAlloc 2
GlobalFree 1 GlobalHandle 1 GlobalLock 1 GlobalUnlock 1 IsDBCSLeadByte 1 LoadLibraryA 1 LoadResource 2 LocalAlloc 2
LocalFree 1 LockResource 1 MapViewOfFile 5 QueryPerformanceCounter 1 QueryPerformanceFrequency 1 ReadFile 5
ReleaseMutex 1 SetFilePointer 4 Sleep 1 TerminateThread 2 UnmapViewOfFile 1 WaitForSingleObject 2 WriteFile 5
lstrcatA 2 lstrcmpA 2 lstrcmpiA 2 lstrcpyA 2 lstrcpynA 3 lstrlenA 1 CreateEventA 4 DeleteFileA 1
DosDateTimeToFileTime 3 ExitProcess 1 ExitThread 1 FileTimeToDosDateTime 3 FileTimeToLocalFileTime 2 FindClose 1
FindFirstFileA 2 FindNextFileA 2 GetConsoleMode 2 GetCurrentDirectoryA 2 GetCurrentProcessId 0 GetCurrentThreadId 0
GetCurrentThread 0 GetEnvironmentStrings 0 GetFileType 1 GetModuleFileNameA 3 GetModuleHandleA 1 GetProcAddress 2
GetStdHandle 1 GetTimeZoneInformation 1 GetVersion 0 LocalFileTimeToFileTime 2 ReadConsoleInputA 4 RtlUnwind 4
SetConsoleCtrlHandler 2 SetConsoleMode 2 SetCurrentDirectoryA 1 SetEvent 1 SetStdHandle 2 TlsAlloc 0 TlsFree 1
TlsGetValue 1 TlsSetValue 2 VirtualAlloc 4 VirtualFree 3 WriteConsoleA 5
AdjustWindowRect 3 BeginPaint 2 CallNextHookEx 4 CallWindowProcA 5 CharNextA 1 CharPrevA 2 ClientToScreen 2
ClipCursor 1 CreateAcceleratorTableA 2 CreateWindowExA 12 DefWindowProcA 4 DestroyAcceleratorTable 1 DestroyWindow 1
DispatchMessageA 1 DrawMenuBar 1 EnableWindow 2 EndPaint 2 FillRect 3 FindWindowA 2 FlashWindow 2 FrameRect 3
GetAsyncKeyState 1 GetClientRect 2 GetCursorPos 1 GetDC 1 GetFocus 0 GetKeyNameTextA 3 GetMenu 1 GetMenuItemInfoA 4
GetMessagePos 0 GetParent 1 GetPropA 2 GetSystemMetrics 1 GetWindowLongA 2 GetWindowRect 2 IntersectRect 3
InvalidateRect 3 KillTimer 2 LoadAcceleratorsA 2 LoadCursorA 2 LoadIconA 2 LoadImageA 6 LoadMenuA 2 LoadStringA 4
MapVirtualKeyA 2 MessageBeep 1 MessageBoxA 4 MessageBoxExA 5 MoveWindow 6 OffsetRect 3 PeekMessageA 5
PostQuitMessage 1 PostThreadMessageA 4 RegisterClassA 1 RegisterWindowMessageA 1 ReleaseDC 2 RemovePropA 2
ScreenToClient 2 SendMessageA 4 SetActiveWindow 1 SetClassLongA 3 SetCursor 1 SetCursorPos 2 SetFocus 1
SetForegroundWindow 1 SetMenu 2 SetMenuItemInfoA 4 SetPropA 3 SetRect 5 SetTimer 4 SetWindowLongA 3 SetWindowPos 7
SetWindowsHookExA 4 ShowCursor 1 ShowWindow 2 TranslateAcceleratorA 3 TranslateMessage 1 UnhookWindowsHookEx 1
WaitMessage 0 WinHelpA 4 GetActiveWindow 0 wsprintfA 0
BitBlt 9 CreateCompatibleDC 1 CreateFontA 14 CreatePen 3 CreateSolidBrush 1 DeleteDC 1 DeleteObject 1
EnumFontFamiliesA 4 ExtTextOutA 8 GetDeviceCaps 2 GetObjectA 3 GetStockObject 1 GetTextExtentPoint32A 4
GetTextFaceA 3 GetTextMetricsA 2 LineTo 3 MoveToEx 4 SelectObject 2 SetBkColor 2 SetBkMode 2 SetTextColor 2 TextOutA 5
RegCloseKey 1 RegCreateKeyExA 9 RegDeleteKeyA 2 RegOpenKeyA 3 RegOpenKeyExA 5 RegQueryValueExA 6 RegSetValueExA 6
CoCreateInstance 5 CoInitialize 1 CoUninitialize 0
auxGetDevCapsA 3 auxGetNumDevs 0 auxGetVolume 2 auxSetVolume 2 joyGetDevCapsA 3 joyGetNumDevs 0 joyGetPosEx 2
mciGetErrorStringA 3 mciSendCommandA 4 mciSendStringA 4 mixerGetControlDetailsA 3 mixerGetDevCapsA 3
mixerGetLineControlsA 3 mixerGetLineInfoA 3 mixerGetNumDevs 0 mixerSetControlDetails 3 timeBeginPeriod 1
timeEndPeriod 1 timeGetDevCaps 2 timeGetTime 0
DirectDrawCreate 3 DirectDrawEnumerateA 2 DirectInputCreateA 4
ImmAssociateContext 2 ImmGetContext 1 ImmReleaseContext 2 ImmSetOpenStatus 2
QSWaveMixActivate 2 QSWaveMixCloseSession 1 QSWaveMixEnableChannel 4 QSWaveMixFlushChannel 3 QSWaveMixFreeWave 2
QSWaveMixGetDirectSound 2 QSWaveMixGetErrorText 3 QSWaveMixGetLastError 0 QSWaveMixGetPlayPosition 5
QSWaveMixGetPolarPosition 3 QSWaveMixInitEx 1 QSWaveMixIsChannelDone 2 QSWaveMixOpenChannel 3 QSWaveMixOpenWave 4
QSWaveMixPlayEx 6 QSWaveMixSetDistanceMapping 4 QSWaveMixSetFrequency 4 QSWaveMixSetListenerOrientation 4
QSWaveMixSetListenerPosition 3 QSWaveMixSetOptions 3 QSWaveMixSetPolarPosition 4 QSWaveMixSetRoomSize 3
QSWaveMixSetSourcePosition 4 QSWaveMixSetSpeakerPlacement 2 QSWaveMixSetVolume 4 QSWaveMixStartProfile 2
QSWaveMixStopChannel 3 QSWaveMixStopProfile 3
""".split("\n"):
    _words = _line.split()
    ARGUMENTS.update(zip(_words[::2], map(int, _words[1::2])))

# DirectPlay and the sockets, which the program knows by number: how many words, and the answer
BY_NUMBER = {"DPLAYX.dll!ord1": (3, 0x80004005), "DPLAYX.dll!ord2": (2, 0), "DPLAYX.dll!ord4": (5, 0x80004005),
             "WSOCK32.dll!ord115": (2, 1), "WSOCK32.dll!ord116": (0, 0), "WSOCK32.dll!ord52": (1, 0),
             "WSOCK32.dll!ord57": (2, 1)}

# The methods of the objects, in the order of their tables, with this one's word counted
DRAW = """QueryInterface 3 AddRef 1 Release 1 Compact 1 CreateClipper 4 CreatePalette 5 CreateSurface 4
DuplicateSurface 3 EnumDisplayModes 5 EnumSurfaces 5 FlipToGDISurface 1 GetCaps 3 GetDisplayMode 2 GetFourCCCodes 3
GetGDISurface 2 GetMonitorFrequency 2 GetScanLine 2 GetVerticalBlankStatus 2 Initialize 2 RestoreDisplayMode 1
SetCooperativeLevel 3 SetDisplayMode 6 WaitForVerticalBlank 3 GetAvailableVidMem 4"""
SURFACE = """QueryInterface 3 AddRef 1 Release 1 AddAttachedSurface 2 AddOverlayDirtyRect 2 Blt 6 BltBatch 4
BltFast 6 DeleteAttachedSurface 3 EnumAttachedSurfaces 3 EnumOverlayZOrders 4 Flip 3 GetAttachedSurface 3
GetBltStatus 2 GetCaps 2 GetClipper 2 GetColorKey 3 GetDC 2 GetFlipStatus 2 GetOverlayPosition 3 GetPalette 2
GetPixelFormat 2 GetSurfaceDesc 2 Initialize 3 IsLost 1 Lock 5 ReleaseDC 2 Restore 1 SetClipper 2 SetColorKey 3
SetOverlayPosition 3 SetPalette 2 Unlock 2 UpdateOverlay 6 UpdateOverlayDisplay 2 UpdateOverlayZOrder 3
GetDDInterface 2 PageLock 2 PageUnlock 2 SetSurfaceDesc 3"""
CLIPPER = """QueryInterface 3 AddRef 1 Release 1 GetClipList 4 GetHWnd 2 Initialize 3 IsClipListChanged 2
SetClipList 3 SetHWnd 3"""
INPUT = """QueryInterface 3 AddRef 1 Release 1 CreateDevice 4 EnumDevices 5 GetDeviceStatus 2 RunControlPanel 3
Initialize 3"""
DEVICE = """QueryInterface 3 AddRef 1 Release 1 GetCapabilities 2 EnumObjects 4 GetProperty 3 SetProperty 3
Acquire 1 Unacquire 1 GetDeviceState 3 GetDeviceData 5 SetDataFormat 2 SetEventNotification 2 SetCooperativeLevel 3
GetObjectInfo 4 GetDeviceInfo 2 RunControlPanel 3 Initialize 4 CreateEffect 5 EnumEffects 4 GetEffectInfo 3
GetForceFeedbackState 2 SendForceFeedbackCommand 2 EnumCreatedEffectObjects 4 Escape 2 Poll 1 SendDeviceData 5"""

DIRECT_DRAW_2 = 0xB3A6F3E0              # the first word of IID_IDirectDraw2
NO_INTERFACE, NOT_FOUND, NOT_REGISTERED = 0x80004002, 0x887600FF, 0x80040154
WINDOW, SCREEN = 0x10010, 0x20020       # the one window and the one screen
PIXELS = struct.pack("<8I", 32, 0x40, 0, 16, 0xF800, 0x07E0, 0x001F, 0)  # DDPIXELFORMAT: 5, 6 and 5 bits


class Calls:
    """The answer of a function that first calls functions of the program:
    [(function, its arguments...)], then what it returns itself"""

    def __init__(self, calls, result: int = 0) -> None:
        self.calls, self.result = list(calls), result


class Windows:
    COMMAND_LINE = b'"C:\\OUTWARS\\OUTWARS.EXE" /g'
    HOME, NAME = b"C:\\OUTWARS", b"C:\\OUTWARS\\OUTWARS.EXE"
    MODES = ((320, 200), (320, 240), (400, 300), (512, 384), (640, 400), (640, 480))
    HEAP = HEAP                             # a library that has its own place there moves it
    # how far below the caller a call reaches, where it is less than DEPTH
    DEPTH, DEPTHS = 0x2000, {"TlsGetValue": 0x10, "TlsSetValue": 0x10, "GetLastError": 0, "lstrcmpA": 0x40,
                             "lstrcmpiA": 0x40, "lstrlenA": 0x20, "lstrcpyA": 0x20}

    def __init__(self, exe: Path) -> None:
        if uc is None:
            raise RuntimeError("needs the unicorn Python package")
        self.exe, self.dir = Path(exe), Path(exe).parent
        raw = self.exe.read_bytes()
        pe = cca.parse_pe_bytes(raw, self.exe)
        self.mu = mu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_32)
        self.regs = {name: getattr(x86, "UC_X86_REG_" + name.upper())
                     for name in ("eax", "edx", "ebx", "ecx", "esi", "edi", "esp", "ebp", "eip")}
        end = (max(s.va_end for s in pe.sections) + 0xFFF) & ~0xFFF
        mu.mem_map(pe.image_base, end - pe.image_base, uc.UC_PROT_ALL)
        for s in pe.sections:
            if s.raw_offset and s.raw_size:
                mu.mem_write(s.va, raw[s.raw_offset:s.raw_offset + s.raw_size])
        for at, size in ((STACK_TOP - STACK_SIZE, STACK_SIZE), (self.HEAP, HEAP_SIZE), (STUBS, STUBS_SIZE),
                         (RETURN, 0x1000), (THREAD, 0x2000), (SEGMENTS, 0x1000)):
            mu.mem_map(at, size, uc.UC_PROT_ALL)
        mu.mem_write(RETURN, b"\xf4" * 16)
        self._segments()
        self.heap, self.free, self.size = self.HEAP + 0x1000, {}, {}
        self.files: dict[int, list] = {}
        self.threads: dict[int, tuple[int, int]] = {}
        self.disc_from, self.disc_to, self.disc_since = 0, 0, None  # in frames, 75 a second, and when it began
        self.next_handle, self.tls, self.us, self.last_error = 0x100, [], 1_000_000, 0
        self.surfaces: dict[int, list] = {}
        self.strings: dict[int, str] | None = None
        self.names: dict[int, str] = {}
        self.stub_at = STUBS
        for slot, name in sorted(pe.iat.items()):
            self.w32(slot, self.new_stub(name))
        mu.hook_add(uc.UC_HOOK_CODE, self._import, begin=STUBS, end=STUBS + STUBS_SIZE - 1)
        mu.hook_add(uc.UC_HOOK_MEM_UNMAPPED, self._unmapped)
        self.pending: list[tuple[Calls, int]] = []
        self.again = self.new_stub("again")
        self.methods = {name: (words, lambda *_, answer=answer: answer) for name, (words, answer) in BY_NUMBER.items()}
        self.fault = self.error = None

    def _segments(self) -> None:
        """fs points to the thread's block, everything else to all of the memory."""
        def segment(base: int, limit: int, access: int, flags: int) -> bytes:
            return struct.pack("<HHBBBB", limit & 0xFFFF, base & 0xFFFF, base >> 16 & 255, access,
                               limit >> 16 & 15 | flags << 4, base >> 24)

        mu = self.mu
        table = b"\0" * 8 + segment(0, 0xFFFFF, 0x9B, 12) + segment(0, 0xFFFFF, 0x93, 12) + segment(THREAD, 0xFFF, 0x93, 4)
        mu.mem_write(SEGMENTS, table)
        mu.reg_write(x86.UC_X86_REG_GDTR, (0, SEGMENTS, len(table) - 1, 0))
        mu.reg_write(x86.UC_X86_REG_CS, 8)
        for r in (x86.UC_X86_REG_DS, x86.UC_X86_REG_ES, x86.UC_X86_REG_SS):
            mu.reg_write(r, 16)
        mu.reg_write(x86.UC_X86_REG_FS, 24)
        for off, v in ((0, 0xFFFFFFFF), (4, STACK_TOP), (8, STACK_TOP - STACK_SIZE), (0x18, THREAD)):
            self.w32(THREAD + off, v)
        mu.reg_write(x86.UC_X86_REG_FPCW, 0x127F)

    # ---- memory ----

    def r8(self, at: int) -> int:
        return self.mu.mem_read(at, 1)[0]

    def i8(self, at: int) -> int:
        return struct.unpack("<b", self.mu.mem_read(at, 1))[0]

    def i16(self, at: int) -> int:
        return struct.unpack("<h", self.mu.mem_read(at, 2))[0]

    def r32(self, at: int) -> int:
        return struct.unpack("<I", self.mu.mem_read(at, 4))[0]

    def i32(self, at: int) -> int:
        return struct.unpack("<i", self.mu.mem_read(at, 4))[0]

    def w32(self, at: int, value: int) -> None:
        self.mu.mem_write(at, struct.pack("<I", value & 0xFFFFFFFF))

    def put(self, at: int, form: str, *values) -> None:
        self.mu.mem_write(at, struct.pack(form, *values))

    def text(self, at: int, most: int = 1 << 20) -> str:
        """the string there"""
        out = b""
        while len(out) < most:
            piece = bytes(self.mu.mem_read(at + len(out), 64 - (at + len(out)) % 64))   # never past what is mapped
            end = piece.find(b"\0")
            if end >= 0:
                return (out + piece[:end]).decode("latin1")
            out += piece
        return out[:most].decode("latin1")

    def alloc(self, size: int) -> int:
        size = max(size, 1)
        again = self.free.get(size)
        if again:
            at = again.pop()
            self.mu.mem_write(at, b"\0" * size)
            return at
        at = self.heap + 15 & ~15
        self.heap = at + size
        if self.heap > self.HEAP + HEAP_SIZE:
            raise MemoryError
        self.size[at] = size
        return at

    def release(self, at: int) -> None:
        size = self.size.get(at)
        if size:
            self.free.setdefault(size, []).append(at)

    def string(self, value: bytes) -> int:
        at = self.alloc(len(value) + 1)
        self.mu.mem_write(at, value + b"\0")
        return at

    def handle(self) -> int:
        self.next_handle += 4
        return self.next_handle

    # ---- the program ----

    def reg(self, name: str) -> int:
        return self.mu.reg_read(self.regs[name])

    def set_reg(self, name: str, value: int) -> None:
        self.mu.reg_write(self.regs[name], value & 0xFFFFFFFF)

    def watch(self, at: int, fn) -> None:
        """Calls fn() before the instruction there runs."""
        self.mu.hook_add(uc.UC_HOOK_CODE, lambda *_: fn(), begin=at, end=at)

    def run(self, at: int, seconds: float = 0) -> int:
        """Calls the function there, without arguments. Returns what it does."""
        for name in ("eax", "edx", "ebx", "ecx", "esi", "edi", "ebp"):
            self.set_reg(name, 0)
        top = STACK_TOP - 0x1004
        self.w32(top, RETURN)
        self.set_reg("esp", top)
        self.fault = self.error = None
        try:
            self.mu.emu_start(at, RETURN, timeout=int(seconds * 1e6))
        except uc.UcError as e:
            where = f" touching {self.fault[1]:#x}" if self.fault else ""
            raise RuntimeError(f"{e} at {self.reg('eip'):#x}{where}") from None
        if self.error:
            raise RuntimeError(self.error)
        return self.reg("eax")

    def _unmapped(self, mu, access, at, size, value, user) -> bool:
        self.fault = (self.reg("eip"), at)
        return False

    def new_stub(self, name: str) -> int:
        at = self.stub_at
        self.stub_at += 16
        self.mu.mem_write(at, b"\xc3")
        self.names[at] = name
        return at

    def _import(self, mu, at, size, user) -> None:
        name = self.names.get(at)
        if name is None:
            return
        if at == self.again:
            self._go_on()
            return
        short, esp = name.split("!")[-1], self.reg("esp")
        back = self.r32(esp)
        if name in self.methods:
            words, fn = self.methods[name]
        else:
            words, fn = ARGUMENTS.get(short), getattr(self, "w_" + short, None)
        if words is None:
            self.error = f"the program called {name} from {back:#x}"
            mu.emu_stop()
            return
        arguments = [self.r32(esp + 4 + 4 * i) for i in range(words)]
        deep = self.DEPTHS.get(short, self.DEPTH)
        if deep:
            mu.mem_write(esp - deep, b"\0" * deep)
        try:
            answer = fn(*arguments) if fn else 0
        except Exception as e:  # nothing may leave a callback of the emulator
            self.error = f"{name} from {back:#x}: {e}" if isinstance(e, RuntimeError) else traceback.format_exc()
            mu.emu_stop()
            return
        self.set_reg("esp", esp + 4 + 4 * words)
        if isinstance(answer, Calls):
            self.pending.append((answer, back))
            self._go_on()
            return
        self.set_reg("eax", answer or 0)
        self.set_reg("eip", back)

    def _go_on(self) -> None:
        """The next function of the program that a function of Windows calls"""
        waiting, back = self.pending[-1]
        if not waiting.calls:
            self.pending.pop()
            self.set_reg("eax", waiting.result)
            self.set_reg("eip", back)
            return
        fn, *arguments = waiting.calls.pop(0)
        esp = self.reg("esp")
        for v in reversed(arguments):
            esp -= 4
            self.w32(esp, v)
        esp -= 4
        self.w32(esp, self.again)
        self.set_reg("esp", esp)
        self.set_reg("eip", fn)

    # ---- objects ----

    def new_object(self, kind: str, methods: str) -> int:
        words = methods.split()
        table, at = self.alloc(2 * len(words)), self.alloc(16)
        self.w32(at, table)
        for i, (name, count) in enumerate(zip(words[::2], words[1::2])):
            full = f"{kind}!{kind}_{name}"
            self.methods[full] = (int(count), getattr(self, f"c_{kind}_{name}", None) or (lambda *_: 0))
            self.w32(table + 4 * i, self.new_stub(full))
        return at

    # DirectDraw: surfaces are plain memory, 16 bits a pixel

    def w_DirectDrawEnumerateA(self, back, user):
        return Calls([(back, 0, self.string(b"Primary Display Driver"), self.string(b"display"), user)])

    def w_DirectDrawCreate(self, which, out, outer):
        self.w32(out, self.new_object("Draw", DRAW))
        return 0

    def describe(self, at: int, width: int, height: int, pixels: int = 0) -> None:
        """DDSURFACEDESC"""
        flags = 0x100F | (0x800 if pixels else 0)
        self.mu.mem_write(at, struct.pack("<5I", 108, flags, height, width, 2 * width) + b"\0" * 16
                          + struct.pack("<I", pixels) + b"\0" * 32 + PIXELS + struct.pack("<I", 0x840))

    def c_Draw_EnumDisplayModes(self, this, flags, like, user, back):
        calls = []
        for width, height in self.MODES:
            at = self.alloc(108)
            self.describe(at, width, height)
            calls.append((back, at, user))
        return Calls(calls)

    def c_Draw_QueryInterface(self, this, which, out):
        two = self.r32(which) == DIRECT_DRAW_2     # and no Direct3D
        self.w32(out, this if two else 0)
        return 0 if two else NO_INTERFACE

    def c_Draw_CreateClipper(self, this, flags, out, outer):
        self.w32(out, self.new_object("Clip", CLIPPER))
        return 0

    def c_Draw_GetDisplayMode(self, this, at):
        self.describe(at, 640, 480)
        return 0

    def c_Draw_GetAvailableVidMem(self, this, caps, total, unused):
        for at in (total, unused):
            if at:
                self.w32(at, 4 << 20)
        return 0

    def new_surface(self, width: int, height: int) -> int:
        at = self.new_object("Surface", SURFACE)
        self.surfaces[at] = [width, height, self.alloc(2 * width * height), 0]
        return at

    def c_Draw_CreateSurface(self, this, like, out, outer):
        flags, height, width, caps = self.r32(like + 4), self.r32(like + 8), self.r32(like + 12), self.r32(like + 104)
        if not flags & 6:
            width, height = 640, 480
        at = self.new_surface(width, height)
        self.w32(out, at)
        if caps & 0x18 and flags & 0x20:            # with one behind it
            self.surfaces[at][3] = self.new_surface(width, height)
        return 0

    def c_Surface_QueryInterface(self, this, which, out):
        self.w32(out, this)
        return 0

    def c_Surface_GetAttachedSurface(self, this, caps, out):
        self.w32(out, self.surfaces[this][3])
        return 0 if self.surfaces[this][3] else NOT_FOUND

    def c_Surface_GetSurfaceDesc(self, this, at):
        self.describe(at, *self.surfaces[this][:2])
        return 0

    def c_Surface_GetPixelFormat(self, this, at):
        self.mu.mem_write(at, PIXELS)
        return 0

    def c_Surface_Lock(self, this, part, at, flags, event):
        width, height, pixels, _ = self.surfaces[this]
        if part:
            pixels += 2 * (self.r32(part + 4) * width + self.r32(part))
        self.describe(at, width, height, pixels)
        return 0

    def c_Surface_GetDC(self, this, out):
        self.w32(out, SCREEN)
        return 0

    # DirectInput: a keyboard and a mouse that nobody touches

    def w_DirectInputCreateA(self, module, version, out, outer):
        self.w32(out, self.new_object("Input", INPUT))
        return 0

    def c_Input_CreateDevice(self, this, which, out, outer):
        self.w32(out, self.new_object("Device", DEVICE))
        return 0

    c_Device_QueryInterface = c_Surface_QueryInterface

    def c_Device_GetDeviceState(self, this, size, at):
        self.mu.mem_write(at, b"\0" * size)
        return 0

    def c_Device_GetDeviceData(self, this, size, at, count, flags):
        self.w32(count, 0)
        return 0

    # The sound library: every sound is over at once

    def w_QSWaveMixInitEx(self, config):
        return 0x5150

    def w_QSWaveMixGetDirectSound(self, session, out):
        return 1

    def w_QSWaveMixOpenWave(self, session, wave, instance, flags):
        return self.handle()

    def w_QSWaveMixIsChannelDone(self, session, channel):
        return 1

    # The disc: what the program asks of MCI. A place on it is a track, minutes, seconds and frames, a byte each

    def track_length(self, track: int) -> int:
        """In frames, or 0 when there is none"""
        path = self.find(f"music/Track{track:02}.ogg")
        if path is None:
            return 0
        raw = path.read_bytes()
        rate = struct.unpack_from("<I", raw, raw.index(b"\x01vorbis") + 12)[0]
        return struct.unpack_from("<q", raw, raw.rindex(b"OggS") + 6)[0] * 75 // rate

    def disc_frames(self, place: int) -> int:
        track, minutes, seconds, frames = struct.pack("<I", place)
        return sum(self.track_length(n) for n in range(1, track)) + (minutes * 60 + seconds) * 75 + frames

    def disc_place(self, frames: int) -> int:
        track = 1
        while track < 99 and frames >= self.track_length(track) and (self.track_length(track) or track == 1):
            frames -= self.track_length(track)
            track += 1
        return struct.unpack("<I", bytes((track, frames // 4500, frames // 75 % 60, frames % 75)))[0]

    def disc_at(self) -> int:
        """Where it is, in frames"""
        gone = 0 if self.disc_since is None else (self.us - self.disc_since) * 75 // 1_000_000
        return min(self.disc_from + gone, self.disc_to)

    def w_mciSendCommandA(self, device, command, flags, at):
        if command == 0x803:                                    # open
            self.w32(at + 4, 1)
        elif command == 0x806:                                  # play, from (4) and to (8)
            begins = self.disc_frames(self.r32(at + 4)) if flags & 4 else self.disc_at()
            self.disc_to = self.disc_frames(self.r32(at + 8) if flags & 8 else 99)
            self.disc_from, self.disc_since = begins, self.us
        elif command in (0x808, 0x809):                         # stop and pause: the player does the same for both
            self.disc_from, self.disc_since = self.disc_at(), None
        elif command == 0x814:                                  # how is it?
            runs = self.disc_since is not None and self.disc_at() < self.disc_to
            answers = {2: lambda: self.disc_place(self.disc_at()), 3: lambda: 30, 4: lambda: 0x20E if runs else 0x20D,
                       5: lambda: 1, 0x4001: lambda: 0x440 if self.track_length(self.r32(at + 12)) else 0}
            self.w32(at + 4, answers.get(self.r32(at + 8), lambda: 0)())
        return 0

    # ---- memory, strings and threads ----

    def w_CreateThread(self, security, stack, at, user, flags, out):
        handle = self.handle()
        self.threads[handle] = (at, user)
        return handle

    def w_TerminateThread(self, handle, code):
        self.threads.pop(handle, None)
        return 1

    def w_VirtualAlloc(self, at, size, kind, protect):
        return self.alloc(size + 4095 & ~4095)

    def w_VirtualFree(self, at, size, kind):
        return 1

    def w_LocalAlloc(self, flags, size):
        return self.alloc(size)

    def w_LocalFree(self, at):
        self.release(at)
        return 0

    w_GlobalAlloc, w_GlobalFree = w_LocalAlloc, w_LocalFree

    def w_GlobalLock(self, at):
        return at

    w_GlobalHandle = w_GlobalLock

    def w_GlobalUnlock(self, at):
        return 1

    def w_TlsAlloc(self):
        self.tls.append(0)
        return len(self.tls) - 1

    def w_TlsGetValue(self, i):
        self.last_error = 0
        return self.tls[i]

    def w_TlsSetValue(self, i, value):
        self.tls[i] = value
        return 1

    def w_GetCurrentThreadId(self):
        return 1

    def w_GetCurrentProcessId(self):
        return 2

    def w_GetCurrentThread(self):
        return 0xFFFFFFFE

    def w_GetVersion(self):
        return 0xC0000A04                           # Windows 95

    def w_GetModuleHandleA(self, name):
        return 0x400000

    def w_GetModuleFileNameA(self, module, at, size):
        self.mu.mem_write(at, self.NAME + b"\0")
        return len(self.NAME)

    def w_GetCommandLineA(self):
        return self.string(self.COMMAND_LINE)

    def w_GetEnvironmentStrings(self):
        return self.string(b"PATH=C:\\\0")

    def w_GetLastError(self):
        return self.last_error

    def w_GetCurrentDirectoryA(self, size, at):
        self.mu.mem_write(at, self.HOME + b"\0")
        return len(self.HOME)

    def w_SetCurrentDirectoryA(self, at):
        return 1

    def w_CreateMutexA(self, security, owned, name):
        return self.handle()

    def w_CreateEventA(self, security, manual, state, name):
        return self.handle()

    def w_ReleaseMutex(self, handle):
        return 1

    def w_GetDriveTypeA(self, at):
        return 5 if self.text(at)[:1].upper() == "D" else 3     # the disc, or a hard disk

    def w_ExitProcess(self, code):
        raise RuntimeError(f"it ends with {code}")

    def w_lstrlenA(self, at):
        return len(self.text(at)) if at else 0

    def w_lstrcpyA(self, to, at):
        self.mu.mem_write(to, self.text(at).encode("latin1") + b"\0")
        return to

    def w_lstrcpynA(self, to, at, size):
        if size > 0:
            self.mu.mem_write(to, self.text(at).encode("latin1")[:size - 1] + b"\0")
        return to

    def w_lstrcatA(self, to, at):
        self.mu.mem_write(to + len(self.text(to)), self.text(at).encode("latin1") + b"\0")
        return to

    def w_lstrcmpA(self, a, b):
        x, y = self.text(a), self.text(b)
        return (x > y) - (x < y)

    def w_lstrcmpiA(self, a, b):
        x, y = self.text(a).lower(), self.text(b).lower()
        return (x > y) - (x < y)

    def w_CharPrevA(self, start, at):
        return max(start, at - 1)

    def w_CharNextA(self, at):
        return at + 1 if self.r8(at) else at

    # ---- time ----

    def w_timeGetTime(self):
        return self.us // 1000

    def w_QueryPerformanceFrequency(self, at):
        self.put(at, "<q", 1_000_000)
        return 1

    def w_QueryPerformanceCounter(self, at):
        self.put(at, "<q", self.us)
        return 1

    def w_Sleep(self, ms):
        self.us += 1000 * ms
        return 0

    # ---- files ----

    def find(self, name: str) -> Path | None:
        """The file of the game's folder that the program means, however it writes it"""
        parts = [p for p in name.replace("\\", "/").split("/") if p not in ("", ".")]
        if parts and parts[0].endswith(":"):
            parts = parts[1:]
        if parts and parts[0].lower() == "outwars":
            parts = parts[1:]
        at = self.dir
        for part in parts:
            found = [p for p in at.iterdir() if p.name.lower() == part.lower()] if at.is_dir() else []
            if not found:
                return None
            at = found[0]
        return at

    def contents(self, path: Path) -> bytes:
        return path.read_bytes()

    def w_CreateFileA(self, name, access, share, security, how, flags, like):
        path, handle, self.last_error = self.find(self.text(name)), self.handle(), 0
        if access & 0x40000000 and (path is None or how in (1, 2, 4, 5)):
            self.files[handle] = [b"", 0]           # what it writes goes nowhere
            return handle
        if path is None or path.is_dir():
            self.last_error = 2
            return 0xFFFFFFFF
        self.files[handle] = [self.contents(path), 0]
        return handle

    def w_ReadFile(self, handle, at, size, got, overlapped):
        f = self.files.get(handle)
        if f is None:
            self.last_error = 6
            return 0
        data = f[0][f[1]:f[1] + size]
        f[1] += len(data)
        if data:
            self.mu.mem_write(at, data)
        if got:
            self.w32(got, len(data))
        return 1

    def w_WriteFile(self, handle, at, size, got, overlapped):
        if got:
            self.w32(got, size)
        return 1

    def w_SetFilePointer(self, handle, by, high, how):
        f = self.files.get(handle)
        if f is None:
            self.last_error = 6
            return 0xFFFFFFFF
        by -= (by & 0x80000000) << 1
        f[1] = max(0, (0, f[1], len(f[0]))[how] + by)
        return f[1]

    def w_GetFileSize(self, handle, high):
        return len(self.files[handle][0])

    def w_GetFileType(self, handle):
        return int(handle in self.files)

    def w_CloseHandle(self, handle):
        self.files.pop(handle, None)
        return 1

    def w_CreateFileMappingA(self, handle, security, protect, high, low, name):
        self.files[self.next_handle + 4] = [self.files[handle][0], 0]
        return self.handle()

    def w_MapViewOfFile(self, handle, access, high, low, size):
        data = self.files[handle][0]
        at = self.alloc(len(data))
        self.mu.mem_write(at, data)
        return at

    def w_UnmapViewOfFile(self, at):
        self.release(at)
        return 1

    def w_GetFileAttributesA(self, name):
        path = self.find(self.text(name))
        return 0xFFFFFFFF if path is None else 0x10 if path.is_dir() else 0x20

    def w_DeleteFileA(self, name):
        return 1

    # ---- the registry has nothing for the game, and there is nothing to create ----

    def w_RegOpenKeyA(self, key, name, out):
        return 2

    def w_RegOpenKeyExA(self, key, name, options, access, out):
        return 2

    def w_RegCreateKeyExA(self, *_):
        return 5

    def w_RegQueryValueExA(self, *_):
        return 2

    def w_RegSetValueExA(self, *_):
        return 5

    def w_CoCreateInstance(self, which, outer, context, interface, out):
        self.w32(out, 0)
        return NOT_REGISTERED

    # ---- windows and fonts ----

    def w_RegisterClassA(self, at):
        return 0xC000

    def w_CreateWindowExA(self, *_):
        return WINDOW

    def w_GetActiveWindow(self):
        return WINDOW

    w_GetFocus = w_GetActiveWindow

    def w_ShowWindow(self, window, how):
        return 1

    def w_GetClientRect(self, window, at):
        self.put(at, "<4i", 0, 0, 640, 480)
        return 1

    w_GetWindowRect = w_GetClientRect

    def w_AdjustWindowRect(self, at, style, menu):
        return 1

    def w_SetRect(self, at, *sides):
        self.put(at, "<4I", *sides)
        return 1

    def w_GetDC(self, window):
        return SCREEN

    def w_ReleaseDC(self, window, screen):
        return 1

    def w_GetSystemMetrics(self, i):
        return {0: 640, 1: 480}.get(i, 0)

    def w_GetDeviceCaps(self, screen, i):
        return {8: 640, 10: 480, 12: 16, 14: 1}.get(i, 96)

    def w_LoadIconA(self, *_):
        return 1

    w_LoadCursorA = w_LoadAcceleratorsA = w_LoadIconA

    def w_MessageBoxA(self, window, text, title, kind):
        raise RuntimeError(f"it says: {self.text(text)} ({self.text(title)})")

    def w_CreateFontA(self, *_):
        return self.handle()

    def w_SelectObject(self, screen, thing):
        return 1

    def w_GetStockObject(self, i):
        return 1

    def w_GetTextMetricsA(self, screen, at):
        self.put(at, "<11i9B", 16, 13, 3, 0, 0, 7, 14, 400, 0, 96, 96, 32, 255, 31, 32, 0, 0, 0, 0x22, 0)
        return 1

    def w_GetTextFaceA(self, screen, size, at):
        self.mu.mem_write(at, b"Arial\0")
        return 5

    def w_GetTextExtentPoint32A(self, screen, text, count, at):
        self.put(at, "<2i", 7 * count, 16)
        return 1

    def w_LoadStringA(self, module, i, at, size):
        if self.strings is None:
            library = self.find("owres.dll")
            self.strings = string_table(library.read_bytes()) if library else {}
        text = self.strings.get(i, "").encode("cp1252", "replace")[:max(0, size - 1)]
        self.mu.mem_write(at, text + b"\0")
        return len(text)


def string_table(library: bytes) -> dict[int, str]:
    """The strings of a 32-bit library, by their numbers (its RT_STRING resources)"""
    head = struct.unpack_from("<I", library, 0x3C)[0]
    count, optional = struct.unpack_from("<H", library, head + 6)[0], struct.unpack_from("<H", library, head + 20)[0]
    resources = struct.unpack_from("<I", library, head + 24 + 96 + 16)[0]
    sections = [struct.unpack_from("<4I", library, head + 24 + optional + 40 * i + 8) for i in range(count)]

    def place(address: int) -> int:
        return next(address - at + raw for size, at, stored, raw in sections if at <= address < at + max(size, stored))

    def entries(node: int) -> list[tuple[int, int]]:
        named, numbered = struct.unpack_from("<HH", library, node + 12)
        return [struct.unpack_from("<II", library, node + 16 + 8 * i) for i in range(named + numbered)]

    out: dict[int, str] = {}
    root = place(resources)
    blocks = [entry for kind, at in entries(root) if kind == 6 for entry in entries(root + (at & 0x7FFFFFFF))]
    for block, languages in blocks:
        for _, leaf in entries(root + (languages & 0x7FFFFFFF)):
            at = place(struct.unpack_from("<I", library, root + leaf)[0])
            for i in range(16):
                length = struct.unpack_from("<H", library, at)[0]
                if length:
                    out.setdefault((block - 1) * 16 + i, library[at + 2:at + 2 + 2 * length].decode("utf-16le"))
                at += 2 + 2 * length
    return out


if __name__ == "__main__":
    print(__doc__)
