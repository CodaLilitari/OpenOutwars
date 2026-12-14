# Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable entirely.

## Phase 0: survey (done)

- Fingerprinted the GOG 1.0 build and the April 1998 trial (`data/known-files.json`).
- Identified the toolchain (Watcom C/C++32) and documented every GOG patch ([binary-notes.md](binary-notes.md)).
- Compared the trial with retail: about 90% of functions are identical ([trial-vs-retail.md](trial-vs-retail.md)).
- Traced the DirectPlay code and transports in the GOG release. A two-install TCP/IP gameplay test is still open. [Multiplayer notes](multiplayer.md)
- `tools/ow_inspect.py` reports what any install contains; `tools/func_diff.py` compares builds.

## Phase 1: map the binary (mapping checkpoint reached)

The GOG [symbol map](../symbols/outwars_gog_1.00.csv) and its Ghidra importer cover the shell, archive and mission loaders, renderers, input, audio and DirectPlay. Project tools read the game formats, export textured models as OBJ, and export marine animations as BVH. The notes describe what was decoded and how to check it. [Game formats](data-files.md) · [Reverse-engineering setup](reverse-engineering.md)

The trial comparison classifies 246 changed functions. The runtime routines identify Watcom C/C++ 11.0. The retail CD executable hashes, exact Watcom patch level and historical compiler flags are still wanted. [Trial comparison](trial-vs-retail.md#code) · [Binary notes](binary-notes.md)

## Phase 2: hook-and-replace runtime (mission-play milestone complete)

The 32-bit `dinput.dll` loads C replacements into the original game. Small assembly thunks bridge Watcom's register calling convention. Platform-independent cores are intended for reuse in the standalone build. The [replacement ledger](replacements.md) records addresses, behavior and test evidence.

The [symbol map](../symbols/outwars_gog_1.00.csv) marks 993 of 1,034 functions as reimplemented through [batch 181](handoff.md#phase-2-closing-batch-mission-and-player-ticks-cheat-dispatch-and-unit-stats). With 964 hooks installed on native Windows (`OW_SHADOW=0`, `OW_CD_FINDER=gog`), both software and dgVoodoo2 Direct3D Mik01 walks won cleanly with **0 unresolved targets during mission play** (`Checked 1017 targets, 142 unresolved observed, 0 during play`; see [measured dependencies after batch 181](handoff.md#measured-dependencies-after-batch-181)).

The Phase 2 closure boundary is explicitly accounted for from measured traces:

- **Mission-play active (431 distinct targets):** 423 installed C replacements, 4 QMixer audio backend routines (`0x4D0BAC`, `0x4D1448`, `0x4D1870`, `0x4D1AA8`, whose callers already run in C — forming the clean Phase 3 SDL3 audio boundary), 3 Watcom CRT helpers (`0x4EE38A` `sprintf`, `0x4F4AC0` `malloc`, `0x4F4BAF` `free`), 1 retained GOG CD stub (`0x4CE89C` `cd_find_drive_by_label`), and **0 unresolved**.
- **Outside mission play:** 142 observed unresolved targets (130 pre-mission load/init only, 7 post-mission teardown only, 5 pre+post only), 3 pre-mission CRT helpers (`fgetc`, `ungetc`, `operator_new`), 4 observed Win32 import thunks, and 209 unobserved static entries (multiplayer, rare/cheat and error paths).
- **Still open for Phase 3 and interactive verification:** physical input, Direct3D whole-frame image parity, audible QMixer/SDL3 audio playback, and live two-player multiplayer sessions.

[Batch 181](handoff.md#batch-181-comparisons) replaced the final six mission/player routines (`36,815B`), matching 120 live original-vs-replacement comparisons per walk (`48` for `action_cheat_dispatch` covering all 33 action IDs, `40` for `unit_stats_init_by_type` covering all 36 unit types, and `8` each for the four top-level ticks) with all 19 Watcom suites passing and zero warnings. Earlier milestones through [batch 170](handoff.md#briefing-controls-and-landing) and batches 171–180 (UI, mission loaders, menus/viewports, world FX, HUD, audio/music, physics/world queries, units/AI, projectiles and player helpers) are recorded in [docs/handoff.md](handoff.md) and [docs/replacements.md](replacements.md).

[Batch 169](handoff.md#match-settings-and-opening-motion) matched 1,152 controlled calls to local settings and slot routines. The mode reader also ran in both Mik01 walks. [Opening motion](handoff.md#vertical-motion-in-the-opening) now has per-step evidence through frame 51. The other 17 settings entries still need multiplayer observation.

The [animation track checks](handoff.md#animation-track-checks) compare the two virtual methods identified in the [node dispatch checks](handoff.md#node-dispatch-checks). The [batch 161 runs](handoff.md#mission-loop-and-viewport-checks) compared 3,734 frame updates and viewport fill requests with the original game. The [batch 162 controls](handoff.md#packet-order-and-animation-checks) matched the original order for 1,389,195 grouped packet submissions. The [batch 163 controls](handoff.md#scene-collection-and-sprite-checks) checked 115,912 compact draws and 101,858 part transforms after a matrix return correction. The [batch 164 controls](handoff.md#original-comparisons-for-batch-164) checked 783,583 Direct3D draws and 2,514,439 software edges. The [batch 165 controls](handoff.md#original-comparisons-for-batch-165) matched 5,961 samples of software queues, solid fills and lines. The [batch 166 controls](handoff.md#original-comparisons-for-batch-166) compared 3,383 sampled software draws and 896 synthetic cases with the original. [Batch 167](handoff.md#software-packet-dispatch) replaces the software packet dispatcher. Its control compared 12,406 sampled packets with the original. One earlier run had [56 unexplained missing solid-queue calls](handoff.md#preliminary-runs-for-batch-167). [Batch 168](handoff.md#general-surface-lock-and-unlock) replaces the general DirectDraw lock and unlock routines. The original and replacement agreed on 270 controlled cases. Two [preliminary software walks](handoff.md#preliminary-runs-for-batch-168) missed the exact opening position. Measured C calls reached 41 unresolved targets during mission play. The [sound queue checks](handoff.md#sound-queue-checks) compare request state and track four original mixer routines. The earlier [mesh packet and sprite checks](handoff.md#mesh-packet-and-sprite-checks) compare the native packet builders, gradients and sprite expansions with the original and record 76 unresolved targets during the mission. The [measured calls and rendering checks](handoff.md#measured-calls-and-rendering-checks) compare clipping, transform, timing, visibility and sound state with the original game and identify calls still reaching it. The [movie and shutdown checks](handoff.md#movie-and-shutdown-checks) cover normal playback, quitting during a clip and two separate Mik01 victories. The [window and viewport checks](handoff.md#window-and-viewport-checks) compare software tile setup against the original and account for extra message processing in Direct3D. The [frame and device checks](handoff.md#frame-and-device-checks) cover presentation in three modes and simulated immediate and buffered input. The [native Windows comparison](handoff.md#hierarchy-walk-verification) covers Mik01 with the C hierarchy walk in software and two Direct3D modes. The [interactive comparison](handoff.md#interactive-single-player-check) covers menu selection, movement, a sample of the software HUD and a manual mission exit under Wine.

## Phase 3: modernise subsystems (complete — Milestone 3E-3)

Each subsystem now lives behind a portable **SDL3** platform layer in collision-free directories (`src/vfs/`, `src/platform/`, `src/renderer/`, `src/audio/`, `src/net/`, `src/phase3/`), built with CMake + Ninja on Linux (GCC 15 & Clang 21) and native 32-bit Windows (MSVC 19.51 `ow_phase3.dll`), and bridged into Phase 2's 32-bit Open Watcom `dinput.dll` via strictly opt-in `OW_*` environment variables ([phase3.md](phase3.md)). With `OW_*` unset, Phase 2 keeps identical legacy behavior and never loads `ow_phase3.dll`.

- **Renderer (`src/renderer/`):** unified `ow_renderer` vtable with **OpenGL 3.3 Core / OpenGL ES 3.0** (WebGL 2 shader subset) and **SDL3 GPU API** (Vulkan SPIR-V + Direct3D 12 DXIL SM 6.0), three composable visual presets (`Classic: Software`, `Classic: Direct3D`, `Enhanced` — all individual toggles overridable via `OW_*`), 2D/HUD RGB565 & AVI movie layer, and content-hashed `<sha256>.png` texture dumping and arbitrary-resolution HD replacement with safe fallback ([renderer.md](renderer.md), [phase3.md](phase3.md)). Verified both standalone against `mik01.dpc` and live inside 32-bit Windows `outwars.exe` across OpenGL 3.3 Core and RTX 5070 Ti D3D12 DXIL (`640×480` Classic + `1280×720` Enhanced).
- **Input (`src/platform/`):** SDL3 raw mouse, full DIK scancode map + buffered key queue, modern controller/gamepad support, and INI runtime rebinding (`OW_INPUT=sdl3`, `OW_INPUT_CONFIG`).
- **Audio (`src/audio/`):** SDL3 3D software mixer matching `outwars.exe`'s exact QMixer math (`1/2400` position scale, `1/4096` basis, `300.0` min distance, dual distance rolloff, 20 logical channels + 50-slot voice queue), `.gry`/WAV decoding, OGG Vorbis CD music streaming (`OW_MUSIC_DIR`), and content-hashed `<sha256>.wav` HD sound pack dumping and arbitrary sample-rate replacement with safe fallback (`OW_SFX_DUMP_DIR`, `OW_SFX_PACK_DIR`). Verified live inside `outwars.exe` with `0` legacy QMixer 3D mixer calls and live 48 kHz stereo HD sound replacement.
  - For authoring community HD sound packs, begin from Andrei's Jedi Knight / Mysteries of the Sith FlashSR methodology (retaining originals below ~10 kHz or "HD open" redraw from roll-off, auditioned by ear beside the original).
- **Networking (`src/net/`):** layered `ow_net_transport` with `none`, `loopback`, DirectPlay-compatible bridge (`dplay`, plus 32-bit C `IDirectPlay3A` COM shim in `src/hook/phase3_bridge.c`), and `webrtc` (`libdatachannel` DTLS+SCTP reliable/unreliable channels, ICE/STUN/TURN, serverless LAN UDP beacon + direct-IP HTTP signaling, and HTTP custom `.mis` download with SHA-256 verification). Verified cross-process on Linux and Win32; live two-player gameplay sessions remain open.
- **Files (`src/vfs/`):** case-insensitive lookup (`\` ↔ `/`, path-traversal rejection, read-only base + writable overlay) and `.ff` archive reader (`OW_VFS=casefold`), verified read-only against the GOG install and live inside `outwars.exe`.
- **Current boundary before Phase 4:** inside the hooked 1998 binary, Phase 3 mirrors live 3D rendering offscreen alongside `ddraw.dll` (supporting headless PNG capture and parity testing); full standalone window ownership, 64-bit native executables, and WebAssembly/WebGL 2 browser builds belong to Phase 4.

## Phase 4 + Stage 2: standalone gameplay parity, on every platform (complete)

The 64-bit C11 standalone executable (`openoutwars`), JSON-RPC 2.0 / MCP stdio server (`openoutwars-mcp`), Emscripten WebAssembly + WebGL 2 browser build (`web/`), universal Android APK (`android/`), 7-job multi-platform CI (`.github/workflows/ci.yml`), and `v0.1.0`-ready multi-platform GitHub Release pipeline (`.github/workflows/release.yml`) now run the complete standalone game directly from your own Outwars game data with **no `outwars.exe` required** ([phase4.md](phase4.md), [assets-and-platforms.md](assets-and-platforms.md), [skills/openoutwars-engine/SKILL.md](../skills/openoutwars-engine/SKILL.md)):

- **Full Stage 2 standalone gameplay parity (`OW_STAGE2_HAVE_*=1` across all 5 tracks):**
  - **Combat (`ow_weapons_table.c`, `ow_combat.c`):** all 40 weapons verified `0/40` mismatches against retail `outwars.exe` VA `0x00529364`, all 5 marine suits (Infantry / Scout / Combat / Assault / Dreadnaut), jetpack + glider + fall-damage + armor absorption physics, pickups, mines/napalm, and all 6 multiplayer rulesets (FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby).
  - **AI & Campaign (`ow_raycast.c`, `ow_ai.c`, `ow_campaign.c`):** world DPC+ramp raycaster, 36-class unit table, 8 formations, LOD-9 targeting & all 13 orders, hazard/trigger/switch/killzone volumes & destructible splash, `.CMP` campaign progression, briefings, and atomic profile saves verified across **40/40 real missions** (26 SP + `ia01` + 11 MP + 2 community fan missions `abyss.mis` & `anub1-sml.mis`).
  - **3D Animated Scene, Audio Bridge, 11-Screen Shell & HUD (`ow_skeleton.c`, `ow_render_scene.c`, `ow_audio_bridge.c`, `ow_shell.c`, `ow_hud.c`, `web/shell_hud_audio.js`):** animated `.DPC`+`.MC` skeletons (`scout_ma.dpc`, `infan_ma.dpc`, `mwalk1.mc`), dynamic world switches & FX, 3D QMixer + WebAudio JSON drain, interactive 11-screen Shell (including First-Run Asset Setup, Campaign/Briefing/Debrief, Multiplayer Lobby Browser, Options, Pause), and full tactical HUD.
  - **Authoritative OWP2 Multiplayer & Dropzone E2E (`ow_net_proto.c`, `ow_net_session.c`, `ow_lobby_client.c`, `ow_wasm_mp.c`, `web/mp_client.js`, `tests/phase4/dogfood_e2e.mjs`):** 13-message OWP2 protocol (`ow-rel` reliable + 30 Hz `ow-unrel`), native Dropzone HTTP client, and live cross-platform native `openoutwars` ↔ Google Chrome `158` WASM WebGL 2 multiplayer via Outwars Dropzone WebRTC relay.
  - **Zero-Bundled-Data Asset Targeting, Android APK & Releases (`ow_iso9660.c`, `ow_zip_extract.c`, `ow_asset_setup.c`, `ow_wasm_assets.c`, `web/asset_picker.js`, `android/`, `.github/workflows/release.yml`):** mounts installed folders, retail CD `.iso`/raw 2352-byte `.bin` images (zero extraction via pure-C11 ISO 9660 + Joliet), `.zip` archives (pure-C11 RFC 1951 DEFLATE/STORE), and GOG Inno Setup installers (`innoextract`) with atomic `config.ini` persistence. Android ships all 5 Stage 2 modules in a universal `arm64-v8a` + `armeabi-v7a` SDL3 + OpenGL ES 3.0 APK with SAF asset pickers and touch + gamepad HUD.
- **Targets & CI/Release Verification:** `.github/workflows/ci.yml` (7 jobs) and `.github/workflows/release.yml` (7 jobs, Windows x64/arm64, macOS arm64/x64, Linux x64/arm64, Android universal APK, WebAssembly + WebGL 2, zero-retail-asset audit + `SHA256SUMS.txt`). Verified unified across Linux x64 GCC 15 (`18/18` CTests, synthetic & GOG 40/40), Linux x64 Clang 21 (`18/18` CTests, GOG 40/40), GCC 15 ASan+UBSan+`float-cast-overflow`+LSan (`0` errors, `0` OpenOutwars leaks), Native Windows x64 MSVC 18 `/W4 /WX` (`17/17` CTests + live **RTX 5070 Ti** OpenGL 3.3 Core & D3D12 DXIL renders), Emscripten WASM + WebGL 2 (`42/42`, `0` warnings, `Node v22`), live Chrome `158` WASM ↔ native `openoutwars` Dropzone E2E, Android C11+C++20 `-D__ANDROID__` syntax check (`0` warnings), Rust (`18/18` + `14/14`), and Python (`130` OK), with bit-identical `Mik01` victory hash `70a33509...` across GCC 15, Clang 21, Windows MSVC x64, and WASM.

## Modding tools (complete)

The only Outwars modding tool ever released is SingleTrac's own Mission Builder. Every tool we built has two front doors: a GUI for people and a headless CLI / MCP server for agents, over the same operations. The pattern follows [RED](https://github.com/CodaLilitari/RED) and our [Blender-Sith fork](https://github.com/CodaLilitari/blender-sith). Full build, CLI, MCP, and schema documentation lives in [docs/modding-tools.md](modding-tools.md) and [skills/owedit/SKILL.md](../skills/owedit/SKILL.md).

### The shared pattern (implemented)

- **One operation registry (`crates/owedit-core`):** 21 named `MissionOp` variants deriving `serde` and `schemars` (JSON Schema Draft 2020-12), compiled exhaustively across `owedit`, `owedit-agent`, and `owedit-mcp`.
- **Inspect, plan, apply:** atomic transactions of 1 to 1,000 operations applied to a clone with before-and-after diffs (`MissionDiff`), overwrite refusal on source paths (including relative/non-existent `..` paths, symlinks, and Unix hardlinks), engine limit checks (`<= 50` triggers, `<= 200` actions, `<= 1000` units/models, `<= 64` orders/unit, `<= 64` pickups, `<= 100` nav points, `<= 32` flags/counters, unit name `<= 31` chars), reference-integrity guards, optional `game_dir` asset cross-checks, byte-for-byte re-serialization verification, and SHA-256 read/write receipts.
- **Review & skills:** `owedit` renders proposed agent patches visually as a before-and-after overlay on the 2D map and change lists with **Accept Patch** / **Reject Patch**. Agent guides ship in [skills/owedit/SKILL.md](../skills/owedit/SKILL.md), [skills/openoutwars-engine/SKILL.md](../skills/openoutwars-engine/SKILL.md), and [skills/ow-lobby/SKILL.md](../skills/ow-lobby/SKILL.md).
- **One Apache-2.0 format crate (`crates/owformats` + `crates/owformats-py`):** reads/writes `.MIS` (v1.8/v1.9), `.FF`, `.TPC`, `.MC`, `.MML`, `.GRY`, and `.CMP` (verified byte-for-byte against GOG & fan files) and reads/inspects/exports `.DPC` (bounds-checked, OBJ/MTL) and `.SPT`, exposed to Python 3.10–3.14 via a PyO3 `abi3-py310` wheel (`owformats-py`). The Python tools in `tools/` remain as the reference suite.

### Mission editor (complete — [docs/modding-tools.md](modding-tools.md))

A desktop application for Windows, Linux and macOS in Rust (`Cargo.toml` workspace, `18/18` workspace tests passing with `RUSTFLAGS="-D warnings"`, both synthetic and against read-only GOG assets):

- **`crates/owedit` (`egui` / `eframe` GUI):** 2D map canvas with Select/drag and all four Builder placement tools (nav points, models, units, pickups), Undo, readable English trigger/action sentences, mission-parameter and fog/atmosphere tabs, `outwars.mml` editor, custom-missions directory browser, visual agent patch review, live validation, safe Save As, and a Test Play launcher (`OPENOUTWARS_BIN`). Verified headlessly through `egui_kittest` AccessKit + offscreen `wgpu` rendering (`4/4` GUI tests).
- **`crates/owedit-agent` (CLI) & `crates/owedit-mcp` (`rmcp` MCP stdio server):** share the exact 10-command surface (`inspect`, `validate`, `schemas`, `plan`, `apply`, `diff`, `render-map`, `export-json`, `pack-ff`, `unpack-ff`) over `owedit-core`.
- **Later:** an interactive 3D viewport inside `owedit`, building on the decoded `.dpc`/`.tpc` loaders.

### Models: Blender tools with agent hooks (complete — separate GPL-3.0 `blender-outwars` repository)

Implemented in its own standalone **`GPL-3.0-or-later`** repository (`blender-outwars`, kept strictly outside Apache-2.0 OpenOutwars because Blender add-ons built on Blender's `bpy` Python API are treated as GPL; zero GPL code is merged into OpenOutwars):

- **Blender 4.2+ Extension (`blender_manifest.toml`, `blender_outwars/addon/`):** imports and exports `.DPC` units, structures, and levels with paired `.TPC` textures, imports and exports `motion.ff` / `.MC` armatures and animations, exports glTF 2.0 (`.glb`/`.gltf`) for the Enhanced Renderer, and runs in-Blender audits from the 3D View **Outwars** panel.
- **Standalone Python + NumPy Core & Audits (`blender_outwars/core/`, `blender_outwars/audits/`):** runs without Blender (`27/27` tests PASS; `96/96` GOG `.DPC` + `96/96` `.TPC` + `59/59` `.MC` roundtrip-verified, including `ow_dpc_fixup` pointer relocation across `72,052` nodes / `164` auxiliary pointers). Includes an optional `wheels` slot for bundling Apache-2.0 `owformats-py` wheels alongside a pure-Python + NumPy fallback.
- **Companion MCP Server (`blender_outwars/mcp_server.py`):** local path-sandboxed JSON-RPC 2.0 / MCP stdio server exposing 10 Draft 2020-12 tools with SHA-256 receipts.

### Agent hooks in the engine (complete — [docs/phase4.md](phase4.md))

- **Headless mode (`openoutwars --headless`):** fixed-timestep, seeded deterministic simulation (`ow_sim.c`) with canonical SHA-256 state hashes and no window, renderer, or sound required.
- **Control (`openoutwars-mcp` & `openoutwars --json-control`):** MCP stdio server and plain JSON control exposing `load_mission`, `step_frames`, `send_input`, `read_state`, `run_replay`, and `capture_frame` (offscreen GL3 PNG capture with SHA-256 receipts).
- **Replays & fan-made missions:** deterministic CSV keyframe replay (`ow_replay.c`) verified bit-for-bit across GCC 15, Clang 21, Win64, and WebAssembly on GOG (`Mik01`, `Rag01`, `Anub03`) and community fan missions (`abyss.mis`, `anub1-sml.mis`). Phase 2's parity traces remain in `src/hook/` unchanged.

### Archives (complete)

`tools/ff_tool.py` now supports `pack` / `--pack` alongside `list` and `extract` (and `owedit-agent pack-ff` / `unpack-ff` + `owedit-mcp` provide the Rust equivalent), using Outwars's exact `ow_ff_stricmp` comparator verified byte-for-byte across all 22 GOG `.ff` archives (`tools/tests/test_ff_tool.py`).

## Down the road: a Zone-style lobby

**Status: complete — Outwars Dropzone (`lobby/`, [docs/lobby.md](lobby.md), [skills/ow-lobby/SKILL.md](../skills/ow-lobby/SKILL.md)).**

Outwars was on Microsoft's Internet Gaming Zone; its readme asks for Internet Explorer 4.01 for Zone play ([multiplayer.md](multiplayer.md)). **Outwars Dropzone** (`ow-lobby`) delivers a Zone-inspired lobby in the spirit of jediknight.zone as a single self-contained Rust binary (`axum` + `tokio`, `14/14` unit/integration tests passing with `RUSTFLAGS="-D warnings"`, Dockerfile + systemd unit):

- **Rooms, chat and game lists:** five built-in staging rooms, live pilot rosters, WebSocket room chat with HTTP polling fallback, filterable game tables, and an embedded retro web UI compiled directly into the binary with zero external CDNs.
- **One service:** combines the human lobby, sandboxed custom `.MIS` hosting (256 KB cap, `v1.8`/`v1.9` magic, 38-file retail stock blocklist, immutable SHA-256 uploads), and WebRTC SDP/ICE signalling (`relay` and `direct` proxy modes) in one deployable binary. Verified live end-to-end against Phase 3's `libow_phase3.so` (`lobby/scripts/run_phase3_interop.sh`).
- **Joining from the lobby:** OpenOutwars desktop (`OW_NET_SIGNAL` / `openoutwars://join?...`) and the browser WebAssembly build join directly from the lobby. The original unhooked exe still uses DirectPlay's lobby API only to build addresses ([multiplayer.md](multiplayer.md#sessions-and-lobbies)); hooked Phase 2 + Phase 3 (`OW_NET=webrtc`) connects via `OW_NET_SIGNAL`.
- **Our own name and artwork:** 100% original **Outwars Dropzone** branding and vector `logo.svg`, zero Microsoft, MSN, or Gaming Zone trademarks or logos.

## Matching decompilation (optional, parallel)

A byte-matching decomp is possible later but needs the exact Watcom release and flags first. Watcom emits OMF object files, which common matching tools don't read, so that tooling would need work.

## Next steps

1. Repeat Mik01 from the menus with the normal Phase 2 DLL on Windows. Compare physical input, messages, hit indicators, audio and shutdown against GOG. [Handoff](handoff.md#native-windows-mission-check)
2. Compare interactive gameplay in both original rendering modes, and run live two-player DirectPlay TCP/IP sessions (exercising the CD/Spawn rule; standalone native ↔ Chrome WASM Dropzone WebRTC multiplayer is verified live in `tests/phase4/dogfood_e2e.mjs`). [Renderer](renderer.md) · [Multiplayer](multiplayer.md) · [Lobby](lobby.md)
3. Record SHA-256 hashes from a retail CD executable and seek evidence for the historical Watcom patch level and build flags. [Binary notes](binary-notes.md)
4. Optional follow-on: interactive 3D viewport in `owedit` and tagging/publishing `v0.1.0` via `.github/workflows/release.yml`.
