# Binary notes: `outwars.exe` (GOG 1.0)

All addresses are virtual addresses in the GOG exe below (image base `0x400000`) unless marked otherwise.

| | |
| --- | --- |
| File | `outwars.exe`, 1,251,328 bytes |
| SHA-256 | `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3` |
| PE timestamp | `0x35081BC4` = 1998-03-12 17:30:44 UTC |
| Version resource | FileVersion / ProductVersion `1.00.00`, CompanyName `SingleTrac` |
| Entry point | `0x50BD48` |
| PE checksum | header `0x132CA7`, actual `0x13FF93`: stale, because GOG edited the file after linking (below) |

## Toolchain: Watcom C/C++32

Evidence:

- Section names `BEGTEXT` and `DGROUP`, `VirtualSize` left at 0 in the section headers (all of them in the trial; GOG's rebuilt `.rsrc` is the one exception here), and linker version 2.18: all characteristic of Watcom's WLINK.
- No Rich header (MSVC's linker always writes one).
- Runtime banner in the data section: `WATCOM C/C++32 Run-Time system. (c) Copyright by WATCOM International Corp. 1988-1995.`
- Two import blocks each for KERNEL32 and USER32 (`KERNEL32.dll` and `KERNEL32.DLL`): the upper-case block holds the C runtime's needs (`RtlUnwind`, TLS, console APIs), the other the game's own.
- A Watcom resource-compiler dependency record (resource type 121) lists the original build paths: `D:\Dev\Outwars\pc\outwar.rc`, `D:\Dev\Outwars\pc\resource.h`, `D:\Dev\Outwars\pc\outwars.ico`, and Watcom headers under `C:\dev\WATCOM\H\`.

The release is **Watcom C/C++ 11.0** (pin added 9 December 2026). The evidence is the C runtime itself, compared routine by routine: the game's `strcmp` (`0x4CEF20`) is byte-for-byte the code assembled from `bld/clib/string/a/cmp386.asm` at Open Watcom's initial checkin — Sybase's 2002 open-source drop of the Watcom 11.0 library — apart from 29 equivalent-encoding choices (`39` vs `3B`-form compares) the modern assembler makes differently; `atoi` (`0x4F396B`) and the `fgetc` fast path (`0x4CDFEC`) are likewise the same routines as that drop, and not Open Watcom 2.0's current builds, whose library has since gained an alignment prologue in `strcmp` (2015 commit) and locking `fgetc` wrappers the game lacks. Watcom 11.0 was also simply the current release for a March 1998 build. Which 11.0 patch level (11.0, 11.0B, …) the routines come from cannot be told apart this way, and the banner's 1988–1995 dates are just old copyright text. The companion resource DLL `owres.dll` (PE timestamp 1998-03-11) was linked with a Microsoft linker (version 5.2).

**Calling convention.** Watcom's default `__watcall` passes the first four integer arguments in `EAX`, `EDX`, `EBX`, `ECX` and the rest on the stack, and the callee preserves most registers. For example, the CD-drive finder at `0x4CE89C` takes its volume-label pointer in `EAX`. This matters for hooking: modern compilers' `regparm` orders differ, so hooks need small assembly thunks.

## Sections

| Section | VA | Raw size | Contents |
| --- | --- | --- | --- |
| `BEGTEXT` | `0x410000` | `0x10DA00` | code |
| `DGROUP` | `0x520000` | `0xFA00` | initialised data, strings |
| `.bss` | `0x530000` | (none) | `0xED1000` bytes (about 15 MB) of zeroed data |
| `.idata` | `0x1410000` | `0x1E00` | imports |
| `.reloc` | `0x1420000` | `0x10A00` | base relocations |
| `.rsrc` | `0x1440000` | `0x1800` | icon, version, manifest (GOG), Watcom dependency record |

Imports go through `jmp [IAT]` thunks clustered around `0x51D4A4`, although many call sites call the IAT directly (`call cs:[slot]`).

## Imports by purpose

| DLL | What the game uses it for |
| --- | --- |
| `DDRAW.dll` | `DirectDrawCreate`, `DirectDrawEnumerateA`; Direct3D is reached through the DirectDraw object |
| `DINPUT.dll` | `DirectInputCreateA` |
| `DPLAYX.dll` | ordinals 1, 2, 4 = `DirectPlayCreate`, `DirectPlayEnumerateA`, `DirectPlayLobbyCreateA` (per Wine's `dplayx.spec`) |
| `WSOCK32.dll` | `WSAStartup`, `gethostname`, `gethostbyname`, `WSACleanup` (probably to show the host's own address for TCP/IP games) |
| `QMIXER.dll` | 28 `QSWaveMix*` functions: QSound 3D positional audio |
| `WINMM.dll` → `_INMM.dll` | 20 functions: `mci*` (CD audio, AVI movies), `aux*` and `mixer*` (volume), `joy*`, `time*` |
| `KERNEL32` | includes `GetDriveTypeA` and `GetVolumeInformationA` (CD detection), file mapping, threads, `QueryPerformanceCounter` |
| `ADVAPI32` | registry |
| `ole32` | `CoInitialize`, `CoCreateInstance`, `CoUninitialize` |
| `IMM32`, `GDI32`, `USER32` | IME suppression, GDI text in the shell, windowing |

## Registry

Settings live in `HKLM\Software\Microsoft\Games\Outwars\1.0.0` (the exe also knows `Software\SingleTrac\default`). GOG's installer writes these defaults: `Window XPos`, `Window YPos`, `Detail Level`, `Delta Side`, `BassVolume`, `TrebleVolume`, `OutputFlipped`, `Renderer`=1, `Fog Enabled`=1, `Resolution Index`=2, `StereoOr3D`=2, `HeadphonesOrSpeakers`=4, `OverallVolume`, `SFXVolume`, `WavMusicVolume`, `CDMusicVolume`, `User`, `Serial`, `Menu Options`, `DirectDraw GUID`.

The exe also reads `SINGLETRAC_PATH`, `OUTWARS_PATH` and `HKLM\Software\Microsoft\Windows\CurrentVersion\App Paths\Outwars.exe` to locate itself, and looks for discs labelled `OUTWARS_CD1` and `OUTWARS_CD2`.

## What GOG changed in the exe

The trial (an untouched Watcom build of the same code, see [trial-vs-retail.md](trial-vs-retail.md)) shows what the original code looked like.

1. **WinMM import renamed.** The import name `WINMM.dll` became `_INMM.dll` (name string at file offset `0x11E248`). GOG's `_inmm.dll` ("GOG.com WinMM wrapper" 1.0.0.1231) emulates CD audio from `music/TrackNN.ogg`.
2. **CD check removed.** The CD-drive finder at `0x4CE89C` used to walk drives A–Z, keep the CD-ROM drives (`GetDriveTypeA` = 5), read each volume label (`GetVolumeInformationA`) and compare it case-insensitively (`CompareStringA`) to the wanted label. GOG replaced the body at `0x4CE8A9` with `mov ebx, 'A'` / `jmp 0x4CE94D`, so it always reports drive A:. `GetVolumeInformationA` is now referenced only by its unused thunk. The original loop is intact in the trial at `trial:0x4CDBAC`.
3. **WinHelp redirected to ShellExecute.** GOG reused the dead space of that function for a new routine at `0x4CE8B6`. It loads `shell32.dll`, resolves `ShellExecuteA`, opens the requested file with verb `open` and `SW_SHOW`, frees the library and returns with `ret 0x10`, matching `WinHelpA`'s four-argument stdcall signature. All 17 former `WinHelpA` call sites (`0x4B6D95` … `0x4C4AED`) now call it.
4. **Help file renamed.** The string `Outwars.hlp` became `outwars.chm` (same length, file offset `0x111E37`), so the redirected help calls open GOG's CHM.
5. **DPI manifest added.** A new `RT_MANIFEST` declares per-monitor DPI awareness (`True/PM`, `PerMonitor`), a schema from 2016.
6. **Checksum not updated.** The header still holds the pre-patch value.

GOG also ships:

- `ddraw.dll`, "GOG.com DirectX 1-7 wrapper" 1.0.0.9082: DirectDraw/Direct3D 1–7 on top of Direct3D 9, configured by `dxcfg.ini` and `dxcfg.exe`.
- `libogg`/`libvorbis`/`libvorbisfile` for the WinMM wrapper.
- `directplay.cmd`, which enables the Windows DirectPlay feature through DISM.

## Open questions

- Hashes of the retail CD exe, to confirm that GOG started from the retail 1.00 build and that the list above is complete.
- The exact compiler flags (the version is pinned above; flags are still wanted before Phase 2 so the replacement code can be compiled to match - the __watcall register convention and the float/double helpers in the binary constrain some of them).
- Function boundaries for code reached only through pointers (the call-target count of 2,586 functions is a lower bound).
