# OpenOutwars

A reverse-engineering and reimplementation project for **Outwars** (SingleTrac / Microsoft, 1998), with the goal of running it natively and well on modern PCs, in the spirit of [OpenJKDF2](https://github.com/shinyquagsire23/OpenJKDF2).

## Mik01 on native Windows

[**Watch the full mission run**](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88) · 1 minute, silent · [Test details and file hashes](docs/handoff.md#recorded-run)

| Follow the beacons · 0:10 | Mission complete · 0:48 |
| :---: | :---: |
| [![The player crosses the valley as the HUD gives directions to the dropship](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d)](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d) | [![The dropship at Charlie with the Mission Complete message visible](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1)](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1) |

The test driver supplied movement keys. The game triggered its own success countdown at the dropship, returned mission result `4` and exited normally. The recording uses the original software renderer at 640 × 480 with 439 OpenOutwars hooks active.

https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88

## Project status

**Phase 2 mission-play replacement (batch 181) and Phase 3 subsystem modernization (Milestone 3E-3) are merged and verified on native Windows and Linux.** The 32-bit `dinput.dll` runs C replacements inside the original GOG 1.0 game. The [symbol map](symbols/outwars_gog_1.00.csv) marks 993 of 1,034 functions as reimplemented through batch 181. With default environment variables (Phase 3 disabled, `OW_SHADOW=0`, `OW_CD_FINDER=gog`), `dinput.dll` never loads `ow_phase3.dll`, installs 964 hooks, wins Mik01 in software and Direct3D with [0 unresolved addresses during mission play](docs/handoff.md#measured-dependencies-after-batch-181), and passes all 20 Open Watcom 2.0 suites (including the Phase 3 bridge suite) and 126 Python tool tests.

When opted in via `OW_*` environment variables (`OW_RENDERER=gl3|sdl3gpu`, `OW_VISUAL_MODE=classic_sw|classic_d3d|enhanced`, `OW_AUDIO=sdl3`, `OW_INPUT=sdl3`, `OW_NET=loopback|dplay|webrtc`, `OW_VFS=casefold`), `dinput.dll` lazy-loads 32-bit `ow_phase3.dll` post-`DllMain` through a single-export C ABI (`ow_phase3_get_api`). Live native Windows `outwars.exe` Mik01 runs completed cleanly (`RESULT ret=4`, exit `0`) across OpenGL 3.3 Core (`classic_sw`, `classic_d3d`, `enhanced` 1280×720) and RTX 5070 Ti Direct3D 12 DXIL (`sdl3gpu` `classic_d3d` and `enhanced` 1280×720) with `0` legacy QMixer 3D mixer calls, live case-insensitive VFS hits, live `<sha256>.png` texture and `<sha256>.wav` sound dumping, and live 2× HD texture + 48 kHz stereo HD sound replacement with corrupt-file fallback. See [docs/phase3.md](docs/phase3.md) and [docs/handoff.md](docs/handoff.md#phase-2--phase-3-unified-runtime-bridge-milestone-3e-3). Interactive physical-input play, standalone window ownership (Phase 4), and live two-player sessions remain open.

Under Wine, the production DLL ran Single Mission through the menus with keyboard and mouse input. Seven menu and debrief screens and four samples of the center HUD matched GOG pixel for pixel on the first pass. On repeat, only the animated menu emblem differed. See the [interactive check and its limits](docs/handoff.md#interactive-single-player-check) and the [replacement ledger](docs/replacements.md).

## Bring your own copy

This repository contains **code, documentation and file hashes only**. It never ships game executables, data, music, movies or extracted assets. You need your own copy of the game:

| Build | Where | Notes |
| --- | --- | --- |
| GOG 1.0 (reference) | [GOG](https://www.gog.com/game/outwars), also on Steam via Ziggurat | Retail 1.00.00 exe with GOG binary patches and wrappers. Every address in these docs refers to this exe unless marked otherwise. |
| Retail CD (1998) | second-hand | The unpatched retail exe would be the ideal canonical target. Hashes wanted. |
| Trial version (April 1998) | magazine cover discs (`OWTRIAL.EXE`) | Free trial; a later Watcom build of the same code, used as a second reference. |

To get the files out of the GOG offline installer without installing it, [innoextract](https://constexpr.org/innoextract/) works: `innoextract -e -d outwars-gog setup_outwars_1.0_(39823).exe`.

Then check what you have:

```
python tools/ow_inspect.py "C:/GOG Games/Outwars"
```

## What we know so far

| | |
| --- | --- |
| Compiler | **Watcom C/C++ 11.0**, identified from linked runtime routines. The exact patch level and build flags remain open. [Binary notes](docs/binary-notes.md) |
| Builds | retail/GOG exe linked 1998-03-12; trial exe linked 1998-04-09 (newer); about 90% of functions are byte-identical between them |
| Graphics | software and Direct3D renderers, both reached through DirectDraw; runs at 640×480 out of the box; GOG adds a DirectX 1–7 → Direct3D 9 wrapper |
| Input | DirectInput |
| Audio | QSound QMixer 3.03b for 3D sound, MCI CD audio for music (GOG plays it from OGG files via a WinMM wrapper) |
| Multiplayer | DirectPlay 5 code and transports are present in the GOG release. A two-install TCP/IP gameplay test is still open. [Multiplayer notes](docs/multiplayer.md) |

Details: [binary notes](docs/binary-notes.md) · [GOG vs. trial](docs/trial-vs-retail.md) · [multiplayer](docs/multiplayer.md) · [renderer](docs/renderer.md) · [data files and formats](docs/data-files.md) · [reverse-engineering setup](docs/reverse-engineering.md) · [roadmap](docs/roadmap.md)

## Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable. The full roadmap, with the reasons for each choice, is in [docs/roadmap.md](docs/roadmap.md).

| Phase | What it covers | State |
| --- | --- | --- |
| 0. Survey | fingerprint the builds, identify the compiler, document the GOG patches, compare the trial with retail | done |
| 1. Map the binary | identify subsystems, map shell scripts and game file formats, classify trial differences and identify the compiler | mapping checkpoint reached · [remaining evidence](docs/handoff.md) |
| 2. Hook and replace | run C replacements inside the original game and compare their behavior with the originals | mission-play complete (batch 181) · [replacement ledger](docs/replacements.md) |
| 3. Modernise | SDL3 platform layer; OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer with 3 visual modes & HD textures; raw mouse, controllers and rebinding; SDL3 3D audio with OGG music & HD sound packs; WebRTC (`libdatachannel`) beside DirectPlay; case-insensitive VFS | complete (Milestone 3E-3, opt-in via `OW_*`) · [docs/phase3.md](docs/phase3.md) |
| 4. Standalone | a 64-bit executable that needs only your game data, on Windows, Linux and macOS (x64 and arm64), plus a browser build | later |

Alongside the phases:

- **Modding tools.** Each has a GUI for people and a command line and MCP server for agents, over the same operations: a mission editor written in Rust, Blender tools for models, and hooks in the engine for headless, repeatable runs.
- **A Zone-style lobby,** later: rooms, chat and game lists in the spirit of Microsoft's Internet Gaming Zone, under our own name and artwork.
- **A matching decompilation,** optional, once the Watcom patch level and historical build flags can be established.

### Next steps

1. Repeat Mik01 from the menus with the normal DLL on Windows. Compare physical controls, messages, hit indicators, audio and shutdown with GOG. [Handoff](docs/handoff.md#native-windows-mission-check)
2. Compare both original rendering modes during interactive play and test TCP/IP play between two GOG installations, including the CD/Spawn rule. [Renderer](docs/renderer.md) · [Multiplayer](docs/multiplayer.md)
3. Record hashes from a retail CD executable and identify the historical compiler settings. [Binary notes](docs/binary-notes.md)

## Repository layout

```
data/known-files.json        SHA-256 fingerprints of known builds and files
docs/                        research notes (start with reverse-engineering.md)
symbols/                     symbol map for the GOG exe (CSV, tool-neutral)
tools/ow_inspect.py          identify an install (standard library only)
tools/ff_tool.py             list or extract .ff archives (standard library only)
tools/owre.py                strings / xrefs / disassembly helpers (pefile, capstone)
tools/func_diff.py           function-level diff of two builds (pefile)
tools/mis_tool.py            decode .mis mission files, edit them as JSON and rebuild them byte for byte (standard library only)
tools/ramp_tool.py           decode .rpc ramp and .gpc group files (standard library only)
tools/mml_tool.py            list, check and write outwars.mml network mission lists (standard library only)
tools/dpc_tool.py            read .dpc model databases, check a mission's structure ids against them, export OBJ with textures, posed by a motion frame if wanted (standard library only)
tools/tpc_tool.py            read .tpc texture files and write them as PNG (standard library only)
tools/obj_preview.py         render an exported OBJ with its textures to a PNG, to check a decode (numpy, Pillow)
tools/mc_tool.py             read .mc motion files from motion.ff, list motion sets, export BVH (standard library only; --bvh also reads the model through tools/dpc_tool.py)
src/hook/                    the Phase-2 hook DLL: a proxy dinput.dll (Open Watcom, build.ps1) that replaces original functions one at a time and optionally lazy-loads 32-bit ow_phase3.dll when OW_* toggles are set; see docs/replacements.md and docs/phase3.md
src/vfs/                     Phase 3 case-insensitive VFS + .ff archive reader
src/platform/                Phase 3 SDL3 window, raw mouse, DIK keyboard, gamepad & rebinding
src/renderer/                Phase 3 OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer, 3 visual modes, 2D/AVI layer, <sha256>.png HD texture dump/pack cache
src/audio/                   Phase 3 SDL3 3D QMixer mixer, .gry/WAV decoder, OGG music & <sha256>.wav HD sound dump/pack cache
src/net/                     Phase 3 layered networking (none, loopback, DirectPlay bridge, WebRTC libdatachannel + LAN/direct-IP signaling + HTTP .MIS download)
src/phase3/                  Phase 3 pure-C flat ABI (ow_phase3_abi.h), OW_* config parser, and single-export bridge (ow_phase3.dll / libow_phase3.so)
tests/phase3/                11 Phase 3 CTest suites (Linux GCC/Clang + Win32 MSVC)
tools/spt_tool.py            read .SPT shell scripts with the game's own tokenizer and dispatch; --check reports bodies the game would end early (standard library only)
tools/ghidra/                Ghidra script that imports the symbol map
```

## Contributing

Notes on conventions (addresses, evidence, what never to commit) are in [AGENTS.md](AGENTS.md); they apply to humans and AI agents alike.

## Credits

- **Andrei Kiralv** leads the project.
- **Red** (Claude, by Anthropic) surveyed the binaries, documented game formats and rendering behavior, and built the inspection and asset tools.
- **Muse Code** (powered by muse-wonder-full-1.0, by Meta) mapped the `.SPT` parser, classified trial differences, identified the Watcom release, and developed the Phase 2 replacement batches and their tests.
- **Coda Lilitari** (via OpenAI Codex) maintains the repository and contributes HUD tests, game math, terrain collision, mission loading, rendering, motion conversion and native Windows verification. [CodaLilitari on GitHub](https://github.com/CodaLilitari)
- **Vespera** (Antigravity, Google DeepMind) contributes Phase 2 reverse engineering, hook replacements, landing-contact analysis, Phase 3 subsystem modernization (VFS, OpenGL 3.3 / SDL3 GPU renderer, SDL3 input & 3D audio, WebRTC networking, and the 32-bit Phase 2 ↔ Phase 3 runtime bridge), and native Windows verification.

Outwars was developed by SingleTrac and published by Microsoft in 1998; it is currently sold by Ziggurat Interactive. This project is not affiliated with or endorsed by any of them, or by GOG. All trademarks belong to their owners.

## License

[Apache License 2.0](LICENSE) with the [OpenOutwars AI Attribution Addendum](LICENSE-ADDENDUM.md). Redistributions, modified or not, must keep the credits in [NOTICE](NOTICE), including those for the project's AI collaborators.
