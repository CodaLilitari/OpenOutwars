# Phase 4 — 64-bit Standalone Engine, Agent/MCP Hooks, WebAssembly + WebGL 2 & Multi-Platform CI

OpenOutwars Phase 4 delivers a pure 64-bit C11 standalone executable (`openoutwars`) that runs directly from the player's own Outwars game data with **no `outwars.exe` required**, an official JSON-RPC 2.0 / MCP stdio control server (`openoutwars-mcp`), an Emscripten **WebAssembly + WebGL 2 + WebRTC** browser build (`openoutwars.js` + `openoutwars.wasm`), and a multi-platform GitHub Actions CI matrix across Linux (`x64`/`arm64`), Windows (`x64`/`arm64`), macOS (`arm64`/`x64`), WebAssembly, Rust, and Python.

All Phase 4 code stays strictly within C11 (`-std=c11 -Wall -Wextra -Wpedantic -Werror`), uses zero 32-bit pointer casts, and executes through a single non-blocking frame step (`ow_game_step(game, dt_ms)`) shared identically by desktop interactive play, deterministic headless CLI runs, MCP agent automation, and browser `emscripten_set_main_loop`.

---

## 1. Architecture & Module Layout

| Path | Responsibility |
| --- | --- |
| `src/standalone/ow_formats.{h,c}` | Pure 64-bit read-only data loaders over `ow_vfs`: `.MML`, `.MIS` (v1.8 & v1.9, zero trailing bytes), `.DPC` (hierarchy, meshes, opcodes 0–15, scale nodes, switches, convex volumes, and heightfields), `.TPC` (8-bit paletted RGB555 + flags + shared palettes), `.GPC`/`.RPC` (exact `world_ground_at` ramp math), `.MC` (`motion.ff` skeletons + shortest-arc 4096-step interpolation), `units.ff`, `shelldb/*.spt`, and mission briefing text (`misn/<name>a.txt`). |
| `src/standalone/ow_sim.{h,c}` | Pure deterministic fixed-timestep simulation core (`ow_sim_step`): seeded PRNG, exact Phase 2 shift-delta heightfield contact math (`0x50EE30` / `0x42F8E0`), `.GPC`/`.RPC` ramp fallback, full trigger & action evaluator (kinds 0–6 triggers, kinds 0–7 actions, cascading flag/counter/switch/unit events, countdowns, Effect 12 `TurnOffJets`, mission victory `result=4` / failure `result=5`), AI nav-point route stepping, pickups, projectiles, camera modes (3rd/1st/free), canonical SHA-256 state hash, and JSON snapshot serializer. |
| `src/standalone/ow_replay.{h,c}` | Deterministic keyframe CSV replay parser & runner (`ow_replay_run`) reporting state hash, sampled trajectory, fired triggers, and mission victory/failure. |
| `src/standalone/ow_game.{h,c}` | Unified runtime integrating `ow_vfs`, `ow_sim`, `ow_renderer` (`gl3` & `sdl3gpu`, all 3 visual modes + HD texture packs), `ow_audio` (3D QMixer math + `.gry` + MS-ADPCM + OGG CD music + HD sound packs), `ow_input` (raw mouse + DIK + gamepad + INI rebinding), `ow_net` (`none`/`loopback`/`webrtc`), 2D RGB565 HUD overlay (`vga8x8.fnt` LSB-first glyphs), and offscreen GL3 PNG frame capture with SHA-256 receipts. |
| `src/standalone/ow_mcp_server.{h,c}` | Self-contained JSON-RPC 2.0 / MCP stdio server (auto-detecting newline JSON and `Content-Length:` framing) and plain JSON control dispatcher (`openoutwars --json-control`). |
| `src/standalone/ow_main.c` | `openoutwars` 64-bit standalone CLI (interactive windowed, headless deterministic, replay runner, `--capture-png`, and `--json-control`). |
| `src/standalone/ow_mcp_main.c` | `openoutwars-mcp` dedicated MCP stdio binary. |
| `src/wasm/ow_wasm_window.c` | Emscripten HTML5 WebGL 2 canvas/context adapter implementing `ow_platform.h` (`ow_window_is_gles() == 1` so `ow_gl3_backend.c` compiles its ES 3.0 shader preamble unmodified). |
| `src/wasm/ow_wasm_tex_cache.c` | Zero-dependency WebAssembly palette decoder & SHA-256 texture cache. |
| `src/wasm/ow_net_webrtc_wasm.c` | Browser `RTCPeerConnection` + dual `RTCDataChannel` (`"ow-rel"` ordered / `"ow-unrel"` unordered `maxRetransmits: 0`) + HTTP `POST /offer` transport speaking the exact 12-byte binary frame format and JSON signaling schema as desktop `src/net/ow_net_webrtc.cpp` and `ow-lobby`. |
| `src/wasm/ow_wasm_main.c` | Exported `ow_wasm_*` JS/WASM entrypoints driving `ow_game_step` via `emscripten_set_main_loop`. |
| `web/{index.html,app.js,style.css}` | Zero-bundled-data browser UI: mounts the player's own local Outwars directory into Emscripten MEMFS via File System Access API / `<input webkitdirectory>`, visual mode selector, mission picker, audio toggle, pointer-lock controls, and WebRTC multiplayer connect panel. |
| `cmake/Module4Standalone.cmake` | Phase 4 native CMake targets (`ow_standalone_core`, `openoutwars`, `openoutwars-mcp`, `phase4_standalone_sim`, `phase4_mcp_server`). |
| `cmake/Module4Wasm.cmake` | Emscripten WebAssembly + WebGL 2 CMake target (`openoutwars.js` + `openoutwars.wasm`). |
| `cmake/Module4Mingw64Toolchain.cmake` | 64-bit Windows (`x86_64-w64-mingw32-gcc-posix`) cross-compilation toolchain. |
| `.github/workflows/ci.yml` | Multi-platform GitHub Actions CI workflow (`linux` x64/arm64, `windows` x64/arm64, `macos` arm64/x64, `wasm-webgl2`, `rust-workspace`, `python-tools`). |
| `skills/openoutwars-engine/SKILL.md` | Agent skill guide for driving `openoutwars` and `openoutwars-mcp`. |

---

## 2. Build & Test Commands

All builds are strictly out-of-tree (never inside the git worktree).

### Linux x64 (GCC 15 or Clang 21, Ninja)

```bash
cmake -S . -B /root/openoutwars-build/p4/linux-gcc -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
  -DOW_ENABLE_RENDERER=ON -DOW_ENABLE_SDL3GPU=ON \
  -DOW_ENABLE_INPUT=ON -DOW_ENABLE_AUDIO=ON \
  -DOW_ENABLE_NET=ON -DOW_ENABLE_WEBRTC=ON \
  -DOW_ENABLE_STANDALONE=ON -DOW_ENABLE_TESTS=ON \
  -DOW_TEST_GAME_DIR=/path/to/outwars-gog
cmake --build /root/openoutwars-build/p4/linux-gcc -j"$(nproc)"
ctest --test-dir /root/openoutwars-build/p4/linux-gcc --output-on-failure -V
```

Swap `-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++` for Clang 21.

### 64-bit Windows (`openoutwars.exe` / `openoutwars-mcp.exe`)

**Cross-compile from Linux via MinGW-w64 POSIX (`x86_64-w64-mingw32`):**

```bash
cmake -S . -B /root/openoutwars-build/p4/win64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=cmake/Module4Mingw64Toolchain.cmake \
  -DOW_ENABLE_RENDERER=OFF -DOW_ENABLE_SDL3GPU=OFF \
  -DOW_ENABLE_INPUT=OFF -DOW_ENABLE_AUDIO=OFF \
  -DOW_ENABLE_NET=OFF -DOW_ENABLE_WEBRTC=OFF \
  -DOW_ENABLE_PHASE3_SHARED=OFF \
  -DOW_ENABLE_STANDALONE=ON -DOW_ENABLE_TESTS=ON
cmake --build /root/openoutwars-build/p4/win64 -j"$(nproc)"
```

**Native Windows MSVC (`x64` or `arm64`):**

```bat
call "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" amd64
cmake -S . -B build-win64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DOW_ENABLE_STANDALONE=ON -DOW_ENABLE_TESTS=ON
cmake --build build-win64 --parallel
ctest --test-dir build-win64 --output-on-failure
```

### macOS (Apple Silicon `arm64` & Intel `x64`)

```bash
cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Release -DOW_ENABLE_STANDALONE=ON -DOW_ENABLE_TESTS=ON
cmake --build build-macos --parallel
ctest --test-dir build-macos --output-on-failure
```

### WebAssembly + WebGL 2 (Emscripten)

```bash
export EM_CACHE=/root/openoutwars-build/p4/em-cache
emcmake cmake -S . -B /root/openoutwars-build/p4/wasm -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DOW_ENABLE_RENDERER=OFF -DOW_ENABLE_SDL3GPU=OFF \
  -DOW_ENABLE_INPUT=OFF -DOW_ENABLE_AUDIO=OFF \
  -DOW_ENABLE_NET=OFF -DOW_ENABLE_WEBRTC=OFF \
  -DOW_ENABLE_PHASE3_SHARED=OFF -DOW_ENABLE_TESTS=OFF \
  -DOW_ENABLE_STANDALONE=OFF -DOW_ENABLE_WASM=ON
cmake --build /root/openoutwars-build/p4/wasm -j"$(nproc)"

# Node.js headless smoke test (synthetic + optional read-only OW_TEST_GAME_DIR)
OW_TEST_GAME_DIR=/path/to/outwars-gog \
  node tests/phase4/test_wasm_smoke.js /root/openoutwars-build/p4/wasm/openoutwars.js
```

To run in a browser, serve `web/` alongside the built `openoutwars.js` and `openoutwars.wasm` from any local static HTTP server (e.g. `python3 -m http.server`) and select your own local Outwars directory in the UI. **No game files are ever bundled or uploaded.**

---

## 3. Standalone CLI & MCP Agent Protocol

### CLI Usage

```bash
# Interactive windowed mode (all 3 visual presets, GL3 or SDL3 GPU)
openoutwars --game-dir /path/to/outwars-gog --mission Mik01 \
  --renderer gl3 --visual-mode enhanced

# Deterministic headless simulation + CSV replay + offscreen PNG capture
openoutwars --headless --game-dir /path/to/outwars-gog --mission Mik01 \
  --seed 42 --replay mik01_walk.csv --capture-png /tmp/mik01.png --print-state

# External / fan-made mission (read-only)
openoutwars --headless --game-dir /path/to/outwars-gog \
  --mission abyss --mission-file /path/to/owup/netmisn/abyss.mis --seed 99 --frames 60
```

### MCP Server (`openoutwars-mcp`) & `--json-control`

`openoutwars-mcp` implements MCP `2024-11-05` over stdio (auto-detecting newline-delimited JSON and `Content-Length:` framing) with Draft 2020-12 JSON Schemas for all six engine hooks:

1. `load_mission(game_dir, mission_name, mission_file?, seed?, headless?)`
2. `step_frames(count, dt_ms?)`
3. `send_input(keys?, mouse_dx?, mouse_dy?, actions?)`
4. `read_state()`
5. `run_replay(replay_csv, is_path?, game_dir?, mission_name?, mission_file?, seed?, dt_ms?, stop_on_end?)`
6. `capture_frame(out_png, visual_mode?, width?, height?)`

---

## 4. Measured Multi-Platform Verification Receipts

All tests below ran strictly read-only against `outwars-gog/` and community fan missions `owup/netmisn/{abyss.mis, anub1-sml.mis}` (zero game assets or binaries committed).

### Exact Phase 2 Shift-3 Heightfield Contact Parity (`structs/mik01.dpc`)

Querying world `(23072, 22240, 3179)` with feet mover 4 `(0, 0, -96)` against `mik01.dpc` heightfield node `0x7B074` (`node_shift=3` under `root_shift=5`, `shift_delta=-2`):

- `local_pt = (5768, 5560, 770)`
- `plane = (2220, 634, 3383), D = -4625`
- `depth_hf = -3`, `world_depth = 12`, `push = (+6, +1, +9)`

Matches the measured Phase 2 `outwars.exe` contact resolution (`docs/handoff.md`) exactly across all four toolchains.

### Cross-Architecture Bit-Identical Replay & Mission Receipts

| Target / Toolchain | Suite Result | Mik01 Victory (`seed=42`, `frames=1857`, `result=4`, `pos=(44452,61154,4288)`) | Fan Missions (`abyss` / `anub1-sml`, `seed=99`, `60f`) |
| --- | --- | --- | --- |
| **Linux x64 (GCC 15.2.0)** | **13/13 PASS** (Phase 3 11/11 + Phase 4 2/2: `136` sim + `169` MCP checks; ASan+UBSan+LSan clean) | `6fd1ed7cdcdcda37a904cc8e3d0ea80fe07e41edf3044b47146901e5f110d00b` | `19cc0826...` / `23747f77...` |
| **Linux x64 (Clang 21.1.8)** | **13/13 PASS** (Phase 3 11/11 + Phase 4 2/2: `136` sim + `169` MCP checks) | `6fd1ed7cdcdcda37a904cc8e3d0ea80fe07e41edf3044b47146901e5f110d00b` | `19cc0826...` / `23747f77...` |
| **Windows x64 PE32+ (MinGW-w64 13, native Windows exec)** | **PASS** (`120` sim + `152` MCP checks + `openoutwars.exe --headless`) | `6fd1ed7cdcdcda37a904cc8e3d0ea80fe07e41edf3044b47146901e5f110d00b` | `19cc0826...` / `23747f77...` |
| **WebAssembly + WebGL 2 (Emscripten 6.0.12 + Node v22)** | **PASS** (`openoutwars.js` 109 KB, `openoutwars.wasm` 143 KB, synthetic + real Mik01) | `6fd1ed7cdcdcda37a904cc8e3d0ea80fe07e41edf3044b47146901e5f110d00b` | verified via MEMFS loader |

Additional mission, rendering, and agent-hook receipts verified identically across toolchains:
- **Live headless CLI (`Mik01`, `seed=42`, `120` frames):** `pos=(23252,22277,3068)`, `triggers=1`, state hash `9041ebb49751535c49d1a3d762e617c1606b5a67f630ff33d85b019ffe11fec6` (bit-identical on Linux GCC 15, Linux Clang 21, and native Windows x64 `openoutwars.exe`).
- **Live stdio `openoutwars-mcp` pipe (`initialize` -> `tools/list` -> `load_mission Mik01` -> `step_frames 30` -> `read_state`):** `tick=30`, `pos=[23090, 22245, 3181]`, state hash `dfb955c9765517719cdbcf77c4b8de4aa8b05917b6a47147c560b8fee6a10717`.
- **Offscreen GL3 3-mode Mik01 PNG captures (bit-identical between GCC 15 and Clang 21, visually inspected for 3D terrain, markers, crosshair, HP/AR bars, and left-to-right `vga8x8.fnt` LSB-first HUD text):**
  - `classic_sw`: `0c9c1ba27bb5a30408f4484e97f444dd930c4e6c10f5e376ad8863e907fe8094`
  - `classic_d3d`: `15be9982002b0058d3e586b37939848066a4cdf832eb872b798d3b7ccc3e1f47`
  - `enhanced`: `a740d831a6dd87065654bd23fb8c20d72ea787e1368ceb46429da3a65df9f2d7`
- **Rag01:** destructible `4003` triggers standalone victory (`result=4`, hash `7222995c3a7d666116c79d4c2a0ff3e8ffd4af8e09551463679145962abbc8e4`).
- **Anub03:** killing turret unit 4 decrements counter 0 (`13 -> 12`) and destroying tunnel `4011` triggers victory (`result=4`).
- **Mik01 triggers verified in standalone replay:** `Game Start` (`0:00`, Effect 12 `TurnOffJets`), `Time for sgt to die` (`0:04`, eliminates `Sgt Deathwish`), `Time for Base Message` (`0:09`, starts `3:01` countdown), and `ReachShip` at `nav Charlie` (`result=4`).
- **Fan missions (`owup/netmisn/`):** both `abyss.mis` (18 units, 0 trailing bytes, `seed=99` 60f hash `19cc0826fe2a04ba3ce3f7cb326882365335ada08270940d5dc9e550878d5774`) and `anub1-sml.mis` (25 units, 0 trailing bytes, trigger 0 `GameStart` at `0:01` fires switch `4901`, `seed=99` 60f hash `23747f77b411da25da1f8818bd17d066e7976770c7a7a278caf14c892d92f921`) load, simulate deterministically, and reproduce identical state hashes across runs.
- **CI & Python regression:** `.github/workflows/ci.yml` validated with `yaml.safe_load` (`6` jobs: `linux`, `windows`, `macos`, `wasm-webgl2`, `rust-workspace`, `python-tools`); `python3 -m unittest discover -s tools/tests` passes (`123` OK, 1 skipped).

---

*Authored by Vespera (Antigravity, Google DeepMind) with Richard Andrei Pemberton (`Andrei` / `CodaLilitari`).*
