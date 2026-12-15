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

**Phases 0–4, the 64-bit standalone engine (tracked tick-by-tick against recorded original `outwars.exe` traces — see [docs/traces.md](docs/traces.md)), the Rust modding tools suite, Outwars Dropzone, Android APK packaging, and multi-platform release automation are built and tested across Linux, Windows (RTX 5070 Ti GL3 + D3D12), macOS/Android toolchains, and WebAssembly (Chrome WebGL 2 + WebRTC).**

- **Original-simulation trace comparison (`traces/original/*.owtr`, `tools/replay_traces.py`, `openoutwars --replay-trace`):** Numeric-only ground-truth traces recorded from unmodified GOG 1.0 `outwars.exe` (`OW_TRACE_ORIGINAL_SIM=1`, 8 minimal observer hooks) let one command (`python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG>`) measure exact tick-by-tick divergence against the standalone simulation (which now reuses the hook's `0x42F8E0`/`0x4E82E4` collision, `0x428980` player body core, `0x4A9888` projectile core, `0x411E78` units/AI core, and `0x433F70` mission tick ordering in `ow_body_core`, `ow_proj_core`, `ow_units_core`, `ow_mission_core`): all 10 non-unit categories (`pos/hdg/vel/hp/armour/fuel/weap/gnd/trig/res`) match across all ticks on **`ANUB03_death`** (`346` ticks, `r=1`, `0.0u` max err), **`ANUB03_glider`** (`500` ticks, `r=0`, `0.0u` max err), and **`ANUB05_idle`** (`900` ticks, `r=0 hp=42 z=-7278`, `0.0u` max err); **`Anub01_combat_jet`** matches `hp/armour/weap/trig/res` across all `560` ticks (`pos` matches to tick `302`, `140.0u` max err); **`Jug01_idle`**, **`oasis6_idle`**, and **`rag02_idle`** match original `result=0` survival outcomes (`Jug01` `pos/res=-1`, `hp` div `472`; `oasis6` `hdg/vel/hp/trig/res=-1`, `27.1u` slope settle; `rag02` `pos/trig/res=-1`, `hp` div `70`); **`Mik01_route`** matches player kinematics to tick `214` before route drift (`max_pos_err=13,148.8u`, `r=0` vs orig `r=4`). All 8 traces still diverge at **tick 0** on initial `unit[*].pos` (`9.2–71.1u`). See [docs/traces.md](docs/traces.md).

- **Phase 2 & Phase 3 (`dinput.dll` + opt-in `ow_phase3.dll`):** The 32-bit `dinput.dll` runs C replacements inside the original GOG 1.0 game. The [symbol map](symbols/outwars_gog_1.00.csv) marks 993 of 1,034 functions as reimplemented through batch 181. With default environment variables (Phase 3 disabled, `OW_SHADOW=0`, `OW_CD_FINDER=gog`), `dinput.dll` never loads `ow_phase3.dll`, installs 964 hooks, wins Mik01 in software and Direct3D with [0 unresolved addresses during mission play](docs/handoff.md#measured-dependencies-after-batch-181), and passes all 21 Open Watcom 2.0 suites (with the env-gated `OW_TRACE_OUT` recorder completely inactive when unset). When opted in via `OW_*` environment variables (`OW_RENDERER=gl3|sdl3gpu`, `OW_VISUAL_MODE=classic_sw|classic_d3d|enhanced`, `OW_AUDIO=sdl3`, `OW_INPUT=sdl3`, `OW_NET=loopback|dplay|webrtc`, `OW_VFS=casefold`), `dinput.dll` lazy-loads 32-bit `ow_phase3.dll` post-`DllMain` through a single-export C ABI (`ow_phase3_get_api`). Live native Windows `outwars.exe` Mik01 runs completed cleanly (`RESULT ret=4`, exit `0`) across OpenGL 3.3 Core and RTX 5070 Ti Direct3D 12 DXIL (`640×480` Classic + `1280×720` Enhanced) with `0` legacy QMixer 3D mixer calls, live case-insensitive VFS hits, and live `<sha256>.png` / `<sha256>.wav` dumping and HD pack replacement. See [docs/phase3.md](docs/phase3.md) and [docs/handoff.md](docs/handoff.md#phase-2--phase-3-unified-runtime-bridge-milestone-3e-3).
- **Phase 4 + Stage 2 Standalone (`openoutwars`, `openoutwars-mcp`, `web/`, `android/`, `.github/workflows/{ci,release}.yml`):** Pure 64-bit C11 standalone engine running directly from your own retail Outwars data (installed folder, zero-extraction ISO 9660 + Joliet / raw 2352-byte `.bin` CD image, pure-C11 `.zip` archive, or GOG Inno Setup installer via `innoextract` — zero bundled assets) with **no `outwars.exe` required**. Ships all 40 weapons (0/40 table mismatches vs retail `0x00529364`), all 5 marine suits (Infantry / Scout / Combat / Assault / Dreadnaut), jetpack/glider/fall-damage physics, all 6 MP rulesets (FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby), 36-class LOD-9 AI with world raycaster & all 13 orders, `.CMP` campaign progression & atomic saves verified across **40/40 real missions** (26 SP + `ia01` + 11 MP + 2 fan missions), animated `.DPC`+`.MC` skeletons, 3D QMixer/WebAudio bridge, interactive 11-screen Shell (including First-Run Asset Setup) & full tactical HUD, authoritative OWP2 multiplayer + Dropzone client, JSON-RPC 2.0 / MCP stdio server (`openoutwars-mcp`), Emscripten WebAssembly + WebGL 2 + Chrome WebRTC browser build (`web/`), universal Android APK (`android/`, `arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0), 7-job CI, and `v0.1.0`-ready multi-platform release packaging. Measured against recorded original `outwars.exe` traces in [docs/traces.md](docs/traces.md); deterministic across Linux x64 GCC 15 (`19/19` CTests), Linux x64 Clang 21 (`19/19` CTests), Native Windows x64 MSVC 18 (`17/17` CTests + live RTX 5070 Ti GL3 & D3D12 DXIL renders), ASan+UBSan+LSan, WebAssembly (`Node v22`), and live native `openoutwars` ↔ Chrome 158 WASM Dropzone WebRTC multiplayer. See [docs/phase4.md](docs/phase4.md) and [docs/assets-and-platforms.md](docs/assets-and-platforms.md).
- **Modding tools (`crates/*`, `tools/ff_tool.py`, `skills/owedit/SKILL.md`):** Apache-2.0 Rust workspace replacing Windows-only `Builder.exe` with one shared format crate (`owformats` + PyO3 `owformats-py`), one 21-operation editing core (`owedit-core` with Draft 2020-12 JSON Schemas, atomic `plan`/`apply`, overwrite refusal, SHA-256 receipts, and PNG map rendering), and three synchronized front doors: desktop `egui` editor (`owedit`, verified with headless `egui_kittest` offscreen `wgpu`), scriptable CLI (`owedit-agent`), and official `rmcp` MCP stdio server (`owedit-mcp`), plus `tools/ff_tool.py pack`/`--pack` (130 Python tool tests OK). See [docs/modding-tools.md](docs/modding-tools.md).
- **Models (separate GPL-3.0 `blender-outwars` companion repository):** Kept strictly separate from Apache-2.0 OpenOutwars because Blender add-ons built on Blender's `bpy` Python API are licensed **GPL-3.0-or-later**. Provides a Blender 4.2+ extension for `.DPC`/`.TPC`/`motion.ff`/`.MC` import/export and glTF 2.0 export, a standalone Python + NumPy audit suite, and a sandboxed companion MCP server, with an optional wheel slot for Apache-2.0 `owformats-py`.
- **Zone-style lobby (`lobby/`, `skills/ow-lobby/SKILL.md`):** **Outwars Dropzone** (`ow-lobby`), a single-binary self-hostable Rust lobby with embedded retro Zone-style web UI under 100% original branding and vector artwork, 5 staging rooms, WebSocket + HTTP fallback chat, sandboxed custom `.MIS` hosting (with 38-file retail filename guard), and drop-in Phase 3 `libow_phase3.so` + browser WebRTC SDP/ICE signalling. Verified live end-to-end against `libow_phase3.so` in both relay and direct topologies. See [docs/lobby.md](docs/lobby.md).

Under Wine, the Phase 2 production DLL also ran Single Mission through the menus with keyboard and mouse input. Seven menu and debrief screens and four samples of the center HUD matched GOG pixel for pixel on the first pass; on repeat, only the animated menu emblem differed. See the [interactive check and its limits](docs/handoff.md#interactive-single-player-check), the [replacement ledger](docs/replacements.md), and the [Phase 4 & tools handoff](docs/handoff.md#phase-4-modding-tools-blender-extension--zone-style-lobby). Interactive physical-input menu play on Windows, live two-player DirectPlay/WebRTC gameplay sessions, and retail CD executable hashes remain open.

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

Details: [binary notes](docs/binary-notes.md) · [GOG vs. trial](docs/trial-vs-retail.md) · [multiplayer](docs/multiplayer.md) · [renderer](docs/renderer.md) · [data files and formats](docs/data-files.md) · [reverse-engineering setup](docs/reverse-engineering.md) · [original traces](docs/traces.md) · [Phase 3](docs/phase3.md) · [Phase 4 & Stage 2](docs/phase4.md) · [assets & platforms](docs/assets-and-platforms.md) · [modding tools](docs/modding-tools.md) · [lobby](docs/lobby.md) · [roadmap](docs/roadmap.md)

## Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable. The full roadmap, with the reasons for each choice, is in [docs/roadmap.md](docs/roadmap.md).

| Phase | What it covers | State |
| --- | --- | --- |
| 0. Survey | fingerprint the builds, identify the compiler, document the GOG patches, compare the trial with retail | done |
| 1. Map the binary | identify subsystems, map shell scripts and game file formats, classify trial differences and identify the compiler | mapping checkpoint reached · [remaining evidence](docs/handoff.md) |
| 2. Hook and replace | run C replacements inside the original game and compare their behavior with the originals | mission-play complete (batch 181) · [replacement ledger](docs/replacements.md) |
| 3. Modernise | SDL3 platform layer; OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer with 3 visual modes & HD textures; raw mouse, controllers and rebinding; SDL3 3D audio with OGG music & HD sound packs; WebRTC (`libdatachannel`) beside DirectPlay; case-insensitive VFS | complete (Milestone 3E-3, opt-in via `OW_*`) · [docs/phase3.md](docs/phase3.md) |
| 4. Standalone | 64-bit standalone `openoutwars` (hook-derived collision/body/projectile/AI/mission cores, 40 weapons, 5 suits, 6 MP modes, 36-class AI, 40/40 missions, animated DPC+`.MC`, 11-screen Shell & HUD, OWP2 MP, ISO/ZIP/GOG asset targeting), `openoutwars-mcp`, WebAssembly + WebGL 2 (`web/`), Android APK (`android/`), 7-job CI & `v0.1.0` multi-platform release workflow | early preview (hook cores ported; player/trigger/result match on 3/8 traces, unit pos & route diffs remain) · [docs/traces.md](docs/traces.md) · [docs/phase4.md](docs/phase4.md) · [docs/assets-and-platforms.md](docs/assets-and-platforms.md) |

Alongside the phases:

- **Modding tools (complete):** Apache-2.0 Rust suite (`owformats`, `owformats-py`, `owedit-core`, `owedit`, `owedit-agent`, `owedit-mcp`), `.ff` packing in `tools/ff_tool.py` (`pack` / `--pack`), engine agent hooks (`openoutwars` / `openoutwars-mcp`), and agent skills (`skills/owedit/SKILL.md`, `skills/openoutwars-engine/SKILL.md`). See [docs/modding-tools.md](docs/modding-tools.md).
- **Models (separate GPL-3.0 repository):** `blender-outwars` provides the Blender 4.2+ extension, standalone Python + NumPy audit suite, glTF 2.0 exporter, and companion MCP server in its own **GPL-3.0-or-later** repository (strictly separate from Apache-2.0 OpenOutwars due to Blender's `bpy` API, with optional `owformats-py` wheel interop).
- **Zone-style lobby (complete):** **Outwars Dropzone** (`lobby/` `ow-lobby`), combining Zone-style staging rooms, WebSocket/HTTP chat, sandboxed custom `.MIS` hosting, and Phase 3 / browser WebRTC signalling under our own name and original vector artwork. See [docs/lobby.md](docs/lobby.md) and [skills/ow-lobby/SKILL.md](skills/ow-lobby/SKILL.md).
- **A matching decompilation,** optional, once the Watcom patch level and historical build flags can be established.

### Next steps

1. Repeat Mik01 from the menus with the normal DLL on Windows. Compare physical controls, messages, hit indicators, audio and shutdown with GOG. [Handoff](docs/handoff.md#native-windows-mission-check)
2. Compare both original rendering modes during interactive play and run live two-player sessions over both DirectPlay TCP/IP (including the CD/Spawn rule) and Outwars Dropzone WebRTC. [Renderer](docs/renderer.md) · [Multiplayer](docs/multiplayer.md) · [Lobby](docs/lobby.md)
3. Record hashes from a retail CD executable and identify the historical compiler settings. [Binary notes](docs/binary-notes.md)

## Repository layout

```
.github/workflows/           7-job multi-platform CI (ci.yml) + 7-job v0.1.0 multi-platform GitHub Release workflow (release.yml)
android/                     Universal Android APK (arm64-v8a + armeabi-v7a, SDL3 + OpenGL ES 3.0, all 5 Stage 2 modules, SAF asset picker, touch + gamepad HUD)
Cargo.toml                   Apache-2.0 Rust modding-tools workspace manifest
CMakeLists.txt               Phase 3 & Phase 4 cross-platform CMake build (see cmake/)
cmake/                       CMake modules for Phase 3 (3B–3E), Phase 4 standalone/WASM/MinGW64, and Stage 2 modular hooks (Stage2_*.cmake)
crates/owformats/            Apache-2.0 binary readers/writers/exporters (.MIS, .FF, .DPC, .TPC, .MC, .MML, .GRY, .SPT, .CMP)
crates/owformats-py/         PyO3 cp310-abi3 Python extension module (`import owformats`)
crates/owedit-core/          Shared 21-op mission editing core, Draft 2020-12 JSON Schemas, atomic plan/apply, validator, diff & PNG map renderer
crates/owedit/               Cross-platform egui desktop mission editor (+ headless egui_kittest offscreen wgpu tests)
crates/owedit-agent/         Scriptable CLI over owedit-core (inspect, validate, schemas, plan, apply, diff, render-map, export-json, pack-ff, unpack-ff)
crates/owedit-mcp/           Official Rust rmcp MCP stdio server exposing 10 mission/archive tools
lobby/                       Outwars Dropzone (ow-lobby): single-binary Rust Zone-style lobby, room chat, custom .MIS host & WebRTC signalling + embedded web UI + Dockerfile/systemd
web/                         Zero-bundled-data browser UI for the Phase 4 Emscripten WebAssembly + WebGL 2 build
skills/                      Agent skill guides (openoutwars-engine, owedit, ow-lobby)
data/known-files.json        SHA-256 fingerprints of known builds and files
docs/                        research notes, Phase 3/4 specs, modding tools & lobby guides (start with reverse-engineering.md)
symbols/                     symbol map for the GOG exe (CSV, tool-neutral)
tools/ow_inspect.py          identify an install (standard library only)
tools/ff_tool.py             list, extract, or pack .ff archives using exact ow_ff_stricmp sorting (standard library only)
tools/owre.py                strings / xrefs / disassembly helpers (pefile, capstone)
tools/func_diff.py           function-level diff of two builds (pefile)
tools/mis_tool.py            decode .mis mission files, edit them as JSON and rebuild them byte for byte (standard library only)
tools/ramp_tool.py           decode .rpc ramp and .gpc group files (standard library only)
tools/mml_tool.py            list, check and write outwars.mml network mission lists (standard library only)
tools/dpc_tool.py            read .dpc model databases, check a mission's structure ids against them, export OBJ with textures, posed by a motion frame if wanted (standard library only)
tools/tpc_tool.py            read .tpc texture files and write them as PNG (standard library only)
tools/obj_preview.py         render an exported OBJ with its textures to a PNG, to check a decode (numpy, Pillow)
tools/mc_tool.py             read .mc motion files from motion.ff, list motion sets, export BVH (standard library only; --bvh also reads the model through tools/dpc_tool.py)
tools/spt_tool.py            read .SPT shell scripts with the game's own tokenizer and dispatch; --check reports bodies the game would end early (standard library only)
tools/run_local_tests.py     run local real-mission CTests, Python tools/tests, and Rust workspace + lobby tests against your own install and print a PR summary block (standard library only)
tools/ghidra/                Ghidra script that imports the symbol map
tools/replay_traces.py       one-command runner validating and diffing all committed traces/original/*.owtr against standalone openoutwars (standard library only)
tools/record_original_traces.py  native Windows private-desktop trace recorder for unmodified GOG 1.0 outwars.exe (standard library only)
tools/tests/                 Python reference tool unit & GOG roundtrip tests (136 tests)
traces/                      numeric-only OWTR v1 ground-truth traces recorded from original outwars.exe (`traces/original/`) and input drivers (`traces/drivers/`)
src/hook/                    Phase 2 hook DLL: proxy dinput.dll (Open Watcom, build.ps1) replacing original functions and optionally lazy-loading 32-bit ow_phase3.dll when OW_* toggles are set; see docs/replacements.md and docs/phase3.md
src/vfs/                     Phase 3 case-insensitive VFS + .ff archive reader + Stage 2 pure-C11 ISO 9660/Joliet VFS, RFC 1951 ZIP extractor, GOG importer & platform config
src/platform/                Phase 3 SDL3 window, raw mouse, DIK keyboard, gamepad & rebinding
src/renderer/                Phase 3 OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer, 3 visual modes, 2D/AVI layer, <sha256>.png HD texture dump/pack cache
src/audio/                   Phase 3 SDL3 3D QMixer mixer, .gry/WAV decoder, OGG music & <sha256>.wav HD sound dump/pack cache
src/net/                     Phase 3 layered networking (none, loopback, DirectPlay bridge, WebRTC libdatachannel + LAN/direct-IP signaling + HTTP .MIS download)
src/phase3/                  Phase 3 pure-C flat ABI (ow_phase3_abi.h), OW_* config parser, and single-export bridge (ow_phase3.dll / libow_phase3.so)
src/standalone/              Phase 4 + Stage 2 64-bit standalone engine (40 weapons, 5 suits, 6 MP rulesets, raycaster, 36-class AI, .CMP campaign, animated DPC+.MC scene, 3D audio bridge, 11-screen Shell, HUD, OWP2 MP + Dropzone client, MCP server)
src/wasm/                    Phase 4 + Stage 2 Emscripten WebAssembly + WebGL 2 + browser WebRTC DataChannel, OWP2 MP & zero-copy ISO/ZIP asset adapters
tests/phase3/                11 Phase 3 CTest suites (Linux GCC/Clang + Win32/Win64 MSVC)
tests/phase4/                7 Phase 4/Stage 2 CTest suites (sim, MCP, combat, 40-mission AI/campaign, render/shell, MP sync, ISO/assets), WASM smoke & live Chrome Dropzone E2E
```

## Contributing

Notes on conventions (addresses, evidence, what never to commit) are in [AGENTS.md](AGENTS.md); they apply to humans and AI agents alike.

## Credits

- **Andrei Kiralv** leads the project.
- **Red** (Claude, by Anthropic) surveyed the binaries, documented game formats and rendering behavior, and built the inspection and asset tools.
- **Muse Code** (powered by muse-wonder-full-1.0, by Meta) mapped the `.SPT` parser, classified trial differences, identified the Watcom release, and developed the Phase 2 replacement batches and their tests.
- **Coda Lilitari** (via OpenAI Codex) maintains the repository and contributes HUD tests, game math, terrain collision, mission loading, rendering, motion conversion and native Windows verification. [CodaLilitari on GitHub](https://github.com/CodaLilitari)
- **Vespera** (Antigravity, Google DeepMind) contributes Phase 2 reverse engineering, hook replacements, landing-contact analysis, Phase 3 subsystem modernization (VFS, OpenGL 3.3 / SDL3 GPU renderer, SDL3 input & 3D audio, WebRTC networking, and the 32-bit Phase 2 ↔ Phase 3 runtime bridge), Phase 4 64-bit standalone engine / MCP server / Emscripten WASM + WebGL 2 build / multi-platform CI, the Apache-2.0 Rust modding tools suite (`owformats`, `owedit*`), the Outwars Dropzone lobby (`ow-lobby`), and native Windows verification.

Outwars was developed by SingleTrac and published by Microsoft in 1998; it is currently sold by Ziggurat Interactive. This project is not affiliated with or endorsed by any of them, or by GOG. All trademarks belong to their owners.

## License

[Apache License 2.0](LICENSE) with the [OpenOutwars AI Attribution Addendum](LICENSE-ADDENDUM.md). Redistributions, modified or not, must keep the credits in [NOTICE](NOTICE), including those for the project's AI collaborators.
