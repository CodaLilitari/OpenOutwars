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

Read the [14 December review](docs/review-2026-12-14.md) and [current handoff](docs/handoff.md) for full details and the ordered worklist.

- **Hook DLL (`src/hook/`, `dinput.dll` + opt-in `ow_phase3.dll`):** Runs C replacements inside the original 32-bit GOG 1.0 executable. With `OW_CD_FINDER=gog` and Phase 3 off, the settings the Windows checks use, it installs 964 hooks covering 993 named functions in the [symbol map](symbols/outwars_gog_1.00.csv) (a count of mapped rows, not the whole binary: [docs/coverage-audit.md](docs/coverage-audit.md) measures 36% of the game's code bytes as replaced) and wins Mik01 in software and Direct3D on walks where a test driver moves the player ([142 call targets seen outside play and 209 never reached remain original code](docs/handoff.md#measured-dependencies-after-batch-181)). Setting `OW_*` environment variables opts into the 32-bit SDL3/OpenGL 3.3/D3D12/audio/VFS/WebRTC bridge ([docs/phase3.md](docs/phase3.md)). See the [replacement ledger](docs/replacements.md) and [Phase 2 batch log](docs/phase2-batch-log.md).
- **Standalone engine (`openoutwars`, `openoutwars-mcp`, `web/`, `android/`):** **Early preview.** Builds natively on Linux, Windows, macOS, WebAssembly, and Android, reads your own Outwars files (folder, CD `.iso`/`.bin`, `.zip`, or GOG installer) and draws levels. In the classic modes it uses the game's own HUD art, `.SPT` menus and `owres.dll` text, read from your files. Its collision, player movement and projectile code are now ported from the hook, its destructible structures from the exe, and it is measured against the original: eight traces recorded from the unmodified game are replayed with `python3 tools/replay_traces.py` ([docs/traces.md](docs/traces.md)). All eight match on every one of their 6,882 ticks for the player, squad rosters, positions, health and flags, triggers and mission result. The default test sets the generator to the recorded start of each update. With [`--continuous`](docs/traces.md#current-measurements) it sets just the first gameplay seed of each play and checks all 6,874 subsequent starts independently. A free run from the load seed alone matches three recordings. The original takes a new seed from the clock after loading. The recordings cover seven missions. The original also [runs all 27 single-player maps in an emulator](docs/reverse-engineering.md#whole-missions), and with the same keys the engine does the same, update by update: every squad from the laborers to the queens, every weapon, doors, keys and the lift, and what the scripts set going. Parts of a level that move by themselves do as well, and some of those open doors. [What is heard](docs/reverse-engineering.md#what-is-heard) in all this is the same too, sound by sound, and so is [the music](docs/reverse-engineering.md#music), which goes by what happens. The player's squadmates [move, fight and answer him](docs/reverse-engineering.md#marines) by them too, and [do what he tells them](docs/reverse-engineering.md#the-players-commands). He is seen through [the original's camera](docs/reverse-engineering.md#the-players-camera), with all of its views. [Classic Software](docs/renderer.md#the-same-picture-without-a-graphics-card) now draws the scene and cockpit in play and in CPU captures at 640 × 480. For [Solo Campaign](docs/campaign.md#playing-through-the-front-end), use `--shell`. The [campaign ledger](docs/campaign.md) records automated wins on the 26 story missions and separate IA01 exercise, plus retries, save and resume, and both endings with FFmpeg. [The keys](docs/phase4.md#keys) are listed in the guide. Agents can [drive the engine and compare OWTR recordings](docs/phase4.md#drive-the-simulation) through either MCP or plain JSON. See [docs/phase4.md](docs/phase4.md) and [docs/assets-and-platforms.md](docs/assets-and-platforms.md).
- **Modding tools (`crates/*`, `tools/`):** Apache-2.0 Rust mission editor (`owedit`), CLI (`owedit-agent`), MCP server (`owedit-mcp`), shared format crate (`owformats` / `owformats-py`), and Python reference tools in `tools/` ([docs/modding-tools.md](docs/modding-tools.md)). Blender 4.2+ `.DPC`/`.TPC`/`.MC` tools live in a separate GPL-3.0 `blender-outwars` repository.
- **Lobby (`lobby/`, `ow-lobby`):** Self-hostable Rust staging lobby, chat, custom `.MIS` host, and WebRTC signalling service ([docs/lobby.md](docs/lobby.md)). Direct signalling is off by default and refuses loopback and private addresses ([#8](https://github.com/CodaLilitari/OpenOutwars/issues/8), fixed on `main`). **The `v0.1.0` bundles still contain the affected build; do not expose that one to untrusted clients.**
- **Still open:** Interactive physical-input menu play on Windows, audible audio and full-frame Direct3D comparison, live two-install DirectPlay/WebRTC sessions, retail CD executable hashes, and the rest of the ordered worklist in [handoff-vespera-2026-12-14.md](docs/handoff-vespera-2026-12-14.md).

## Bring your own copy

This repository contains **code, documentation and file hashes only**. It never ships game executables, data files, art, sound, music, movies, levels or extracted assets, or text such as briefings and dialogue. Some numeric tables, such as weapon, suit and unit values, are reimplemented in code from the game's executable, and the code and documentation use the game's names for missions, game modes, suits and weapons where they need to identify them. You need your own copy of the game:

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
| Multiplayer | DirectPlay 5, every machine with every other, all of it still in the GOG release. [How it works](docs/network-games.md) is known down to each message, from up to eight copies that play with one another under emulation. A test with two real installs is still open. In OpenOutwars one can [host and join](docs/multiplayer.md#playing-it-in-openoutwars). So far that has only been tried on one computer |

Details: [binary notes](docs/binary-notes.md) · [GOG vs. trial](docs/trial-vs-retail.md) · [multiplayer](docs/multiplayer.md) · [network games](docs/network-games.md) · [renderer](docs/renderer.md) · [data files and formats](docs/data-files.md) · [reverse-engineering setup](docs/reverse-engineering.md) · [original traces](docs/traces.md) · [Phase 3](docs/phase3.md) · [Phase 4 standalone preview](docs/phase4.md) · [assets & platforms](docs/assets-and-platforms.md) · [modding tools](docs/modding-tools.md) · [lobby](docs/lobby.md) · [releasing](docs/releasing.md) · [roadmap](docs/roadmap.md)

## Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable. The full roadmap, with the reasons for each choice, is in [docs/roadmap.md](docs/roadmap.md).

| Phase | What it covers | State |
| --- | --- | --- |
| 0. Survey | fingerprint the builds, identify the compiler, document the GOG patches, compare the trial with retail | done |
| 1. Map the binary | identify subsystems, map shell scripts and game file formats, classify trial differences and identify the compiler | mapping checkpoint reached · [remaining evidence](docs/handoff.md) |
| 2. Hook and replace | run C replacements inside the original game and compare their behavior with the originals | in progress (batch 181: 964 hooks, 993 named functions, 36% of the game's code bytes by [docs/coverage-audit.md](docs/coverage-audit.md); wins `Mik01` on scripted movement walks; 142 targets seen outside play and 209 never reached are still original code) · [replacement ledger](docs/replacements.md) |
| 3. Modernise | SDL3 platform layer; OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer with 3 visual modes & HD textures; raw mouse, controllers and rebinding; SDL3 3D audio with OGG music & HD sound packs; WebRTC (`libdatachannel`) beside DirectPlay; case-insensitive VFS | built and self-tested (Milestone 3E-3, opt-in via `OW_*`; offscreen mirror in hooked exe; interactive input/audio & 2P play open) · [docs/phase3.md](docs/phase3.md) |
| 4. Standalone | 64-bit standalone `openoutwars` (collision, player body and projectile cores ported from the hook; unit and mission cores partly ported; 40-weapon table from `0x529364`; 5 suits; AI and campaign; [network games](docs/multiplayer.md#playing-it-in-openoutwars) by the original's rules, with a waiting room; animated DPC + `.MC`; the game's own `.SPT` menus and HUD art in the classic modes; ISO/ZIP/GOG asset loaders), `openoutwars-mcp`, WebAssembly + WebGL 2 (`web/`), Android APK (`android/`), CI and release workflows | early preview (against 8 traces recorded from the original: all 8 match both with per-tick synchronization and with one initial gameplay seed, 3 from the load seed alone; and as the original under emulation in all 27 missions) · [docs/traces.md](docs/traces.md) · [docs/phase4.md](docs/phase4.md) · [docs/assets-and-platforms.md](docs/assets-and-platforms.md) |

Alongside the phases:

- **Modding tools (implemented):** Apache-2.0 Rust suite (`owformats`, `owformats-py`, `owedit-core`, `owedit`, `owedit-agent`, `owedit-mcp`), `.ff` packing in `tools/ff_tool.py` (`pack` / `--pack`), engine agent hooks (`openoutwars` / `openoutwars-mcp`), and agent skills (`skills/owedit/SKILL.md`, `skills/openoutwars-engine/SKILL.md`). See [docs/modding-tools.md](docs/modding-tools.md).
- **Models (separate GPL-3.0 repository):** `blender-outwars` provides the Blender 4.2+ extension, standalone Python + NumPy audit suite, glTF 2.0 exporter, and companion MCP server in its own **GPL-3.0-or-later** repository (strictly separate from Apache-2.0 OpenOutwars due to Blender's `bpy` API, with optional `owformats-py` wheel interop).
- **Zone-style lobby (implemented):** **Outwars Dropzone** (`lobby/` `ow-lobby`), combining Zone-style staging rooms, WebSocket/HTTP chat, sandboxed custom `.MIS` hosting, and Phase 3 / browser WebRTC signalling under our own name and original vector artwork. Direct signalling is off by default and refuses loopback and private addresses ([issue #8](https://github.com/CodaLilitari/OpenOutwars/issues/8), fixed after `v0.1.0`). See [docs/lobby.md](docs/lobby.md) and [skills/ow-lobby/SKILL.md](skills/ow-lobby/SKILL.md).
- **A matching decompilation,** optional, once the Watcom patch level and historical build flags can be established.

### Next steps

The ordered worklist is in [docs/handoff-vespera-2026-12-14.md](docs/handoff-vespera-2026-12-14.md); [docs/handoff.md](docs/handoff.md#next-steps) tracks what has been done.

1. Continue [the original's renderer](docs/roadmap.md#goal-the-picture-is-the-originals) with the hardware drawing path, text rendering and live multiplayer comparisons. See [the latest replay checks](docs/traces.md#current-measurements) for RNG continuity.
2. Repeat Mik01 from the menus with the normal DLL on Windows. Compare physical controls, messages, hit indicators, audio and shutdown with GOG. [Phase 2 batch log](docs/phase2-batch-log.md#native-windows-mission-check)
3. Compare both original rendering modes during interactive play and run live two-player sessions over both DirectPlay TCP/IP (including the CD/Spawn rule) and Outwars Dropzone WebRTC. [Renderer](docs/renderer.md) · [Multiplayer](docs/multiplayer.md) · [Lobby](docs/lobby.md)
4. Record hashes from a retail CD executable and identify the historical compiler settings. [Binary notes](docs/binary-notes.md)

## Repository layout

```
.github/workflows/           multi-platform CI (ci.yml) and the GitHub Release workflow (release.yml), which every push to main rehearses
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
tools/emulate_game.py        play whole missions of the original in an emulator, record them, and compare the engine with them (unicorn; Windows is played by tools/win32_emulator.py). The other tools/emulate_*.py run single parts of it
tools/emulate_network.py     let up to eight copies of the original play a network game with one another in emulators, and record each of them (unicorn)
tools/record_original_traces.py  native Windows private-desktop trace recorder for unmodified GOG 1.0 outwars.exe (standard library only)
tools/release_audit.py       check a release's bundles before they are published: platforms, version, license files, no game files (standard library only)
tools/release_sign.py        make release keys and sign a release's checksums (cryptography); see docs/releasing.md
tools/tests/                 Python reference tool unit & GOG roundtrip tests
traces/                      numeric-only OWTR v1 ground-truth traces recorded from original outwars.exe (`traces/original/`), small recordings of the original under emulation (`traces/emulated/`) and input drivers (`traces/drivers/`)
src/hook/                    Phase 2 hook DLL: proxy dinput.dll (Open Watcom, build.ps1) replacing original functions and optionally lazy-loading 32-bit ow_phase3.dll when OW_* toggles are set; see docs/replacements.md and docs/phase3.md
src/vfs/                     Phase 3 case-insensitive VFS + .ff archive reader + Stage 2 pure-C11 ISO 9660/Joliet VFS, RFC 1951 ZIP extractor, GOG importer & platform config
src/platform/                Phase 3 SDL3 window, raw mouse, DIK keyboard, gamepad & rebinding
src/renderer/                Phase 3 OpenGL 3.3 Core / ES 3.0 + SDL3 GPU (Vulkan/D3D12) renderer, 3 visual modes, 2D/AVI layer, <sha256>.png HD texture dump/pack cache
src/audio/                   Phase 3 SDL3 3D QMixer mixer, .gry/WAV decoder, music from OGG and WAV files & <sha256>.wav HD sound dump/pack cache
src/net/                     Phase 3 layered networking (none, loopback, DirectPlay bridge, WebRTC libdatachannel + LAN/direct-IP signaling + HTTP .MIS download)
src/phase3/                  Phase 3 pure-C flat ABI (ow_phase3_abi.h), OW_* config parser, and single-export bridge (ow_phase3.dll / libow_phase3.so)
src/standalone/              Phase 4 64-bit standalone engine (early preview: 40-weapon table, 5 suits, the original's network games, raycaster, 36-class AI, .CMP campaign, animated DPC+.MC scene, Classic Software scene and cockpit, 3D audio bridge, campaign menus, movies and HUD (the game's `.SPT` menus and HUD art in the classic modes), waiting room + Dropzone client, GitHub Release updater, MCP server)
src/wasm/                    Phase 4 Emscripten WebAssembly + WebGL 2 + browser WebRTC DataChannel, network games & zero-copy ISO/ZIP asset adapters
tests/phase3/                14 Phase 3 CTest suites (Linux GCC/Clang + Win32/Win64 MSVC)
tests/phase4/                41 Phase 4 CTest suites (sim, MCP, LOD/zones/detail, trace replay, updater, combat, projectiles, 60f 40-mission repeatability, render/shell, .SPT/HUD/owres, MP sync, ISO/assets, structures, unit setup, unit actors, squads in play, marines, Hydran brain and body, Hydran steering, Hydran rules, campaign rule coverage, levels, what moves by itself in them, the scripts' effects, what is heard, the music, the player, his body, camera and target, whole missions, the software picture with its polygons and instruments, the picture of a graphics card, and the campaign won by keys and mouse, from the menus and with its movies), WASM smoke & Chrome Dropzone E2E
```

## Contributing

Notes on conventions (addresses, evidence, what never to commit) are in [AGENTS.md](AGENTS.md); they apply to humans and AI agents alike.

## Credits

- **Andrei Kiralv** leads the project.
- **Red** (Claude, by Anthropic) surveyed the binaries, documented game formats and rendering behavior, and built the inspection and asset tools.
- **Muse Code** (powered by muse-wonder-full-1.0, by Meta) mapped the `.SPT` parser, classified trial differences, identified the Watcom release, and developed the Phase 2 replacement batches and their tests.
- **Coda Lilitari** (via OpenAI Codex) maintains the repository and contributes HUD tests, game math, terrain collision, mission loading, rendering, motion conversion, native Windows verification, [Enhanced graphics and sound packs](docs/enhanced.md), [replay checks and squad AI](docs/review-2026-12-19.md). [CodaLilitari on GitHub](https://github.com/CodaLilitari)
- **Vespera** (Antigravity, Google DeepMind) contributes Phase 2 reverse engineering, hook replacements, landing-contact analysis, Phase 3 subsystem modernization (VFS, OpenGL 3.3 / SDL3 GPU renderer, SDL3 input & 3D audio, WebRTC networking, and the 32-bit Phase 2 ↔ Phase 3 runtime bridge), Phase 4 64-bit standalone engine / MCP server / Emscripten WASM + WebGL 2 build / multi-platform CI, the Apache-2.0 Rust modding tools suite (`owformats`, `owedit*`), the Outwars Dropzone lobby (`ow-lobby`), and native Windows verification.

Outwars was developed by SingleTrac and published by Microsoft in 1998; it is currently sold by Ziggurat Interactive. This project is not affiliated with or endorsed by any of them, or by GOG. All trademarks belong to their owners.

## License

[Apache License 2.0](LICENSE) with the [OpenOutwars AI Attribution Addendum](LICENSE-ADDENDUM.md). Redistributions, modified or not, must keep the credits in [NOTICE](NOTICE), including those for the project's AI collaborators.
