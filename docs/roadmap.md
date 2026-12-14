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

## Phase 4: standalone, on every platform

Once everything is replaced, build a 64-bit executable that needs only the original game data, as OpenJKDF2 does. Supporting several platforms is a goal from the start, not a late port:

- **Targets:** Windows, Linux and macOS, on x64 and arm64, Apple Silicon included. All of them are little-endian, like the file formats, so the readers need no byte swapping.
- **CI:** once the standalone build exists, build every target on every push so that no platform rots.
- **Browser play, similar to jkweb:**
  - **Build:** a WebAssembly build of the same code, drawing through WebGL 2.
  - **Game data:** read from the player's own copy, which stays on their machine. We never host or bundle game data.
  - **Main loop:** it has to hand control back to the browser every frame, so reimplemented code avoids blocking loops from the start.
  - **Multiplayer:** the modern transport only.
- **Later, if wanted:** further targets, the way OpenJKDF2 has added them over time.

## Modding tools

The only Outwars modding tool ever released is SingleTrac's own Mission Builder. Every tool we build has two front doors: a GUI for people and a headless interface for agents, over the same operations. Andrei's rule is agentic hooks in everything. The pattern comes from two of our other projects: [RED](https://github.com/CodaLilitari/RED), our Sith level editor, whose Qt editor, `red-agent` CLI and `red-mcp` server share one editing core, and our [Blender-Sith fork](https://github.com/CodaLilitari/blender-sith).

### The shared pattern

- **One operation registry.** Every change is a named operation with a JSON Schema (Draft 2020-12): place a unit, move a pickup, add a trigger, set the fog. The GUI, the command-line tool and the MCP server all call the same operations, so anything a person can do, an agent can do, and the other way round.
- **Inspect, plan, apply.** An agent reads the mission, sends a patch of 1 to 1000 operations, gets a preview of what would change, and applies the patch whole or not at all. The tool prints its own schemas.
- **Checks before writing.** Output goes to a new file; the original is never overwritten. Before anything is written, the result must rebuild byte for byte, stay within the game's limits (50 triggers, 64 pickups, 100 nav points and so on), keep its references valid (actions to triggers, units to the header's unit list), and name only files that exist in the player's install.
- **Review.** In the GUI, a patch an agent proposes shows as a before-and-after view, on the map and in the lists, for a person to accept or reject.
- **Receipts.** Headless runs report what they read and wrote, with hashes.
- **Agent skills.** Each tool ships short guides that tell an agent what to run at each step, as RED and Blender-Sith do.
- **One format crate.** `owformats`, a Rust crate ported from the readers in `tools/`, reads and writes every decoded format. The editor and its command-line tool and MCP server link it directly, and Python code, the Blender tools included, uses it as a Python module built with PyO3. Each format is written once. The Python tools stay as the reference: the crate must rebuild every shipped and fan-made file byte for byte, as they do.

### Mission editor

A desktop application for Windows, Linux and macOS, modelled on RED. It doesn't run in a browser.

- **Language: Rust, with egui for the GUI.** Agents are first-class users of this tool, and Rust serves them best:
  - one static binary per platform, which an agent can run anywhere without a Python environment or a Qt install, and which starts in milliseconds;
  - the compiler checks agent-written code. Each operation is one variant of a Rust enum, so an operation that the GUI, the CLI or the MCP server fails to handle is a build error rather than a parity gap;
  - the types that read and write patches also generate their JSON Schemas (serde and schemars), so the schemas can't drift from the code;
  - the MCP server uses rmcp, the official Rust MCP SDK;
  - egui_kittest drives an egui interface through its accessibility tree and takes image snapshots without a screen, so agents can test the GUI too.

  On 9 December Andrei asked for the tools to suit agents as well as people. That tipped the choice from Python with PySide6, the first proposal, to Rust. Python stays for the reverse-engineering scripts, where quick experiments matter more.
- **Parity with the Builder.** The same four placement tools (nav points, models, units, pickups) over the mission map, triggers and actions in lists, and the mission-parameter tabs. Field names follow `Builder.exe` itself ([data-files.md](data-files.md#mis-missions)). It reads and writes v1.8 and v1.9 files.
- **Beyond the Builder.** Trigger and action logic shown as readable sentences (as `mis_tool.py --script` prints it), validation while you edit, the mission lists (`outwars.mml` now, `outwars.cmp` once decoded), a custom-missions folder for OpenOutwars (so a custom mission no longer has to take an existing mission's name), and a test-play button that starts OpenOutwars on the mission through the engine hooks below.
- **Headless.** Working names: `owedit` for the GUI, `owedit-agent` for the CLI (validate, plan, apply, diff two missions, render the map to an image, export JSON) and `owedit-mcp` for the MCP server, with the same command set in both, as RED's CLI and MCP server share theirs.
- **Later:** a 3D view, now that `.dpc` and `.tpc` are decoded.

### Models: Blender tools with agent hooks

Modelled on our Blender-Sith fork; we don't fork Blender itself.

- **A Blender extension** that imports and exports units, structures and levels (`.dpc`) with their textures (`.tpc`), and animations (`motion.ff`).
- **An MCP companion** that runs bounded jobs on allowed files, with receipts and hashes, next to Blender's official MCP server.
- **Audits that run without Blender,** in plain Python and NumPy, so an agent or CI can check a model against the game's limits before it ships.

It lives in its own repository under the GPL, because Blender add-ons built on Blender's Python API are treated as GPL. `owformats` stays Apache-2.0; the extension bundles its Python module as a wheel for each platform, which Blender's extension format supports. `.dpc`, `.tpc` and the `.mc` motions in `motion.ff` are decoded, bones included, so the work can start; it needed the file loaders rather than the whole decompilation. The original pipeline, a customized MultiGen, is gone, and these tools take its place. The enhanced renderer can also take glTF for replacement models.

### Agent hooks in the engine

- **Headless mode:** no window, renderer or sound, with a fixed timestep and seeded randomness so that a run repeats exactly.
- **Control:** an MCP server and a plain JSON interface to load a mission, step frames, read state (units, positions, flags, counters, which triggers fired), send input and capture frames offscreen.
- **Parity traces:** in phase 2 the hook DLL records the same state traces from the original exe, so the two can be compared frame by frame. That is how each replaced function gets tested.
- **Replays:** recorded input that plays back to the same result, for regression tests.
- **Fan-made missions** join the test set: they must play the same in OpenOutwars as in the original.

### Archives

`tools/ff_tool.py` lists and extracts `.ff` archives. Adding packing would let mods ship as archives.

## Down the road: a Zone-style lobby

Outwars was on Microsoft's Internet Gaming Zone; its readme asks for Internet Explorer 4.01 for Zone play ([multiplayer.md](multiplayer.md)). The goal is to do what jediknight.zone does for Jedi Knight: a lobby with the Zone's look and feel.

- **Rooms, chat and game lists** in the Zone's style, both on the web and inside the game.
- **One service.** It grows out of the lobby and signalling service that the modern transport needs anyway, so there is only one thing to host.
- **Joining from the lobby.** OpenOutwars and the browser build join directly from the lobby. The original exe can't be connected by a lobby: it uses DirectPlay's lobby API only to build addresses and never reads a lobby's connection settings ([multiplayer.md](multiplayer.md#sessions-and-lobbies)). Players on the original exe would join by address, unless the hook DLL adds lobby support.
- **Our own name and artwork.** Evoke the Zone's style without Microsoft's names or logos.

## Matching decompilation (optional, parallel)

A byte-matching decomp is possible later but needs the exact Watcom release and flags first. Watcom emits OMF object files, which common matching tools don't read, so that tooling would need work.

## Next steps

1. Repeat Mik01 from the menus with the normal DLL. Compare physical input, messages, hit indicators, audio and shutdown on Windows against GOG. [Handoff](handoff.md#native-windows-mission-check)
2. Compare interactive gameplay in both original rendering modes. Run a TCP/IP session between two GOG installs and exercise the CD/Spawn rule. [Renderer](renderer.md) · [Multiplayer](multiplayer.md)
3. Record SHA-256 hashes from a retail CD executable and seek evidence for the historical Watcom patch level and build flags. [Binary notes](binary-notes.md)
