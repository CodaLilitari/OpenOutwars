# Phase 4 — 64-bit Standalone Engine (Early Preview), Agent/MCP Hooks, WebAssembly + WebGL 2, Android APK & Multi-Platform Releases

OpenOutwars Phase 4 is an **early preview** of a pure 64-bit C11 standalone executable (`openoutwars`) running directly from the player's own Outwars game data with **no `outwars.exe` required**, alongside a JSON-RPC 2.0 / MCP stdio control server (`openoutwars-mcp`), an Emscripten **WebAssembly + WebGL 2 + WebRTC** browser build (`openoutwars.js` + `openoutwars.wasm`), an **Android** project (`android/`, `arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0), a 7-job CI matrix (`.github/workflows/ci.yml`), and a 7-job multi-platform GitHub Release workflow (`.github/workflows/release.yml`).

**Current status and known gaps ([14 December 2026 review](review-2026-12-14.md)):**
- **Not yet compared tick-for-tick with the original game.** The test suites in `tests/phase4/` check cross-platform repeatability and self-consistency against expectations written beside them; recording traces from `outwars.exe` via the hook DLL and replaying them here is open ([handoff Item 4](handoff-vespera-2026-12-14.md#4-record-the-original-and-replay-it-the-main-job)).
- **Simplified ground collision ([issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)).** `sim_apply_terrain_contact` (`ow_sim.c`) and `combat_apply_terrain_contact` (`ow_combat.c`) currently check heightfields and `.GPC`/`.RPC` ramps only, not mesh geometry (`hierarchy_collide`). In 900-frame idle runs, the player falls out of the level or dies falling in **14 of 38 GOG missions**.
- **Load-time LOD/zone flattening.** `ow_formats.c` selects the nearest LOD band and inside zone child once at load instead of per frame ([handoff Item 6](handoff-vespera-2026-12-14.md#6-draw-what-the-original-draws)).
- **Custom HUD, custom menus, and resource IDs.** `ow_shell.c` and `ow_hud.c` draw new designs rather than running `.SPT` scripts and the original HUD, and `owres.dll` mission text currently renders as `[RES#...]` IDs ([handoff Item 7](handoff-vespera-2026-12-14.md#7-use-the-games-own-text-and-screens)).
- **Weapon labels.** All 40 rows in `ow_weapons_table.c` equal the 40 × `0x28` bytes at `0x529364` in `outwars.exe`; 14 weapon names come from `outwars.exe`/`owres.dll` and 26 are project labels ([review Finding 1](review-2026-12-14.md#1-the-standalone-engine-is-not-the-verified-code-and-its-parity-is-untested)).

All Phase 4 C code stays strictly within C11 (`-std=c11 -Wall -Wextra -Wpedantic -Werror` on GCC/Clang/Emscripten/Android and `/W4 /WX` on MSVC), uses zero 32-bit pointer casts, and executes through a single non-blocking frame step (`ow_game_step(game, dt_ms)`) shared identically by desktop interactive play, deterministic headless CLI runs, MCP agent automation, Android, and browser `emscripten_set_main_loop`.

---

## 1. Architecture & Module Layout

| Path | Responsibility |
| --- | --- |
| `src/standalone/ow_formats.{h,c}` | Pure 64-bit read-only data loaders over `ow_vfs`: `.MML`, `.MIS` (v1.8 & v1.9, zero trailing bytes), `.DPC` (hierarchy, meshes, opcodes 0–15, scale nodes, switches, convex volumes, and heightfields — currently flattens nearest LOD band and inside zone child at load), `.TPC` (8-bit paletted RGB555 + flags + shared palettes), `.GPC`/`.RPC` (`world_ground_at` ramp math), `.MC` (`motion.ff` skeletons + shortest-arc 4096-step interpolation), `units.ff`, `shelldb/*.spt`, and mission briefing text (`misn/<name>a.txt`). |
| `src/standalone/ow_sim.{h,c}` | Deterministic fixed-timestep simulation core (`ow_sim_step`): seeded PRNG, shift-delta heightfield contact math + `.GPC`/`.RPC` ramp fallback (simplified terrain shortcut — does not yet use `hierarchy_collide`; see [issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)), trigger & action evaluator (kinds 0–6 triggers, kinds 0–7 actions, cascading flag/counter/switch/unit events, countdowns, Effect 12 `TurnOffJets`, mission victory `result=4` / failure `result=5`), AI nav-point route stepping, pickups, projectiles, camera modes (3rd/1st/free), canonical SHA-256 state hash, and JSON snapshot serializer. |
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
| `src/standalone/ow_weapons_table.c`, `ow_combat.{h,c}` | Combat module (`OW_STAGE2_HAVE_COMBAT=1`): 40-weapon table matching the 40 × `0x28` retail rows at `0x00529364` ([review](review-2026-12-14.md#what-held-up); 26 names are project labels), 5 marine suits (Infantry / Scout / Combat / Assault / Dreadnaut), simplified jetpack/glider/fall-damage/armor physics (terrain contact uses heightfield/ramp shortcut; see [issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)), pickups, mines/napalm, and 6 MP ruleset prototypes (FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby). |
| `src/standalone/ow_raycast.c`, `ow_ai.{h,c}`, `ow_campaign.{h,c}` | AI & campaign module (`OW_STAGE2_HAVE_AI_CAMPAIGN=1`): DPC+ramp world raycaster, 36-class unit table, 8 formations, LOD-9 targeting & 13 orders, hazard/trigger/switch/killzone volumes & destructible splash, `.CMP` campaign progression, briefings, and atomic profile saves (not yet compared against `outwars.exe` traces). |
| `src/standalone/ow_skeleton.c`, `ow_render_scene.{h,c}`, `ow_audio_bridge.c`, `ow_shell.{h,c}`, `ow_hud.c`, `web/shell_hud_audio.js` | Animated rendering, audio, custom Shell & HUD (`OW_STAGE2_HAVE_RENDER_SHELL=1`): animated `.DPC`+`.MC` skeletons, dynamic switches/FX across 3 visual modes, 3D QMixer + WebAudio JSON drain, custom 11-screen Shell (not `.SPT`, includes First-Run Asset Setup), and custom tactical HUD (`vga8x8.fnt` glyphs, radar, 3D target bracket, 6-slot weapon strip, radio ticker). |
| `src/standalone/ow_net_proto.{h,c}`, `ow_net_session.c`, `ow_lobby_client.c`, `src/wasm/ow_wasm_mp.c`, `web/mp_client.js`, `tests/phase4/dogfood_e2e.mjs` | Stage 2 multiplayer & E2E (`OW_STAGE2_HAVE_MP_PROTO=1`): 13-message authoritative OWP2 protocol (`ow-rel` + 30 Hz `ow-unrel`), native Dropzone HTTP client (`libcurl` + POSIX/WinSock fallback), browser Dropzone/WebRTC UI, and live native ↔ Chrome WASM E2E harness. |
| `src/vfs/ow_iso9660.{h,c}`, `ow_zip_extract.c`, `ow_asset_setup.{h,c}`, `ow_vfs_iso_bridge.c`, `src/wasm/ow_wasm_assets.c`, `web/asset_picker.js`, `android/` | Stage 2 retail asset targeting & Android (`OW_STAGE2_HAVE_ASSETS=1`): zero-extraction pure-C11 ISO 9660 + Joliet / raw 2352-byte `.bin` VFS, pure-C11 RFC 1951 DEFLATE/STORE `.zip` extractor, GOG Inno Setup importer (`innoextract`), atomic `config.ini` + auto-detect, universal Android APK (`arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0 + SAF pickers + touch/gamepad HUD). See [docs/assets-and-platforms.md](assets-and-platforms.md). |
| `cmake/Stage2_*.cmake` | Modular plugin hooks auto-loaded by desktop, Emscripten WASM, and Android CMake (`Stage2_Combat`, `Stage2_AiCampaign`, `Stage2_RenderShell`, `Stage2_MpDogfood`, `Stage2_Assets`). |
| `.github/workflows/{ci,release}.yml` | 7-job multi-platform CI (`linux`, `windows`, `macos`, `wasm-webgl2`, `rust-workspace`, `python-tools`, `android`) and `v0.1.0`-ready 7-job release workflow with zero-retail-asset audit and `SHA256SUMS.txt`. |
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

> **Known build issue:** `-DOW_ENABLE_NET=OFF` currently fails to link because `ow_net_session.c` calls `ow_net_*` unconditionally ([review Finding 5](review-2026-12-14.md#5-build-options-and-tests-tied-to-one-machine), tracked in [handoff Item 8](handoff-vespera-2026-12-14.md#8-build-and-test-hygiene)).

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

## 4. Measured Build & Repeatability Receipts

All tests below ran strictly read-only against `outwars-gog/` and community fan missions `owup/netmisn/{abyss.mis, anub1-sml.mis}` (zero game assets or binaries committed). Except for the single-point heightfield contact check below, these runs test cross-platform build hygiene and **self-repeatability** (`tests/phase4/`) — they do **not** compare standalone behavior tick-for-tick with `outwars.exe`.

### Single-Point Shift-3 Heightfield Contact Check (`structs/mik01.dpc`)

Re-runnable via `tests/phase4/test_standalone_sim.c` (`OW_TEST_GAME_DIR=<GOG install>`). Querying world `(23072, 22240, 3179)` with feet mover 4 `(0, 0, -96)` against `mik01.dpc` heightfield node `0x7B074` (`node_shift=3` under `root_shift=5`, `shift_delta=-2`):

- `local_pt = (5768, 5560, 770)`
- `plane = (2220, 634, 3383), D = -4625`
- `depth_hf = -3`, `world_depth = 12`, `push = (+6, +1, +9)`

Matches the single-point contact calculation recorded from `outwars.exe` in [docs/handoff.md](handoff.md#landing-contact-resolution) across all four toolchains. This checks one heightfield node only and does not cover mesh collision (`hierarchy_collide`, [issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)).

### Cross-Architecture Build & Repeatability Receipts (all 5 `OW_STAGE2_HAVE_*=1` active)

| Target / Toolchain | Suite Result | Repeatable Scripted `Mik01` Replay (`seed=42`, `frames=1382`, `result=4`, `pos=(44408,61142,4288)`) | 60-Frame Repeatability Across 40 Missions (`abyss` / `anub1-sml`, `seed=99`, `60f`) |
| --- | --- | --- | --- |
| **Linux x64 (GCC 15.2.0, `-Wall -Wextra -Wpedantic -Werror`)** | **18/18 PASS** (synthetic `1.80s` & GOG+fan `40/40`; ASan+UBSan+`float-cast-overflow`+LSan `7/7` clean, `0` OpenOutwars leaks) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **Linux x64 (Clang 21.1.8, `-Wall -Wextra -Wpedantic -Werror`)** | **18/18 PASS** (GOG+fan `40/40`, `70.91s`; `0` warnings) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **Native Windows x64 (MSVC 18 `19.51.36260`, `/W4 /WX`, RTX 5070 Ti)** | **17/17 PASS** (`10.52s`, `0` warnings; `phase3_renderer_sdl3gpu` `direct3d12` GL3 vs D3D12 `PSNR=93.80 dB` + 4 live GPU PNGs visually inspected) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **WebAssembly + WebGL 2 (Emscripten + Node v22)** | **PASS** (`42/42`, `0` warnings; `openoutwars.js` `115 KB` `6881a86e...`, `openoutwars.wasm` `405 KB` `c99232fe...`; synthetic `d8157d34...`) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | tested via MEMFS & ISO VFS (`tests/phase4/test_wasm_smoke.js`) |

Additional repeatable build and test receipts across toolchains:
- **Live RTX 5070 Ti Hardware GPU Renders (`openoutwars.exe --headless --mission Mik01 --seed 42 --frames 30`, `hash=1dce79883ff74f7d634806d9e73b9767928c500f7732cf37c890a287fdeb49e9`, visually inspected for textured 3D terrain, forward-facing animated Infantry marine, custom radar/target/weapon HUD, and radio ticker):**
  - `--renderer gl3 --visual-mode classic_d3d` (`640×480`, `non_black=80.11%`): `3fe6020814274003f5779dba12b0ba8104881173a4e6fd39c810f11ca2b553e2`
  - `--renderer gl3 --visual-mode enhanced` (`1280×720`, `non_black=73.33%`): `6538763d9d8eecc3c14007abb8e5b1966c0c3b4577a7ea7f697e12caeb3892a5`
  - `--renderer sdl3gpu --visual-mode classic_d3d` (D3D12 DXIL SM 6.0, `640×480`, `non_black=80.11%`): `f874da4d7e2a076f5e7bfc8ccefaa3204a7d3ab6fecbcbeea4a75b0722147152`
  - `--renderer sdl3gpu --visual-mode enhanced` (D3D12 DXIL SM 6.0, `1280×720`, `non_black=73.33%`): `417fc5a410d058f03e6a082ef7c288056bfed584b1853028d8a239fced7eaca6`
- **Live All-5-Modules Dogfood E2E (`node tests/phase4/dogfood_e2e.mjs`, Google Chrome `158.0.8127.107`):**
  - (a) `owedit-agent` custom `.MIS` (`dropzone_dogfood.mis`, `2,960 B`, SHA-256 `83c80c5a...`) → live `ow-lobby` → unified `openoutwars --headless` (`tick=60`, `sim_state_hash=8fb2391c...`).
  - (b) Unified native `openoutwars` ↔ Chrome `158` WASM WebGL 2 via Dropzone WebRTC relay (`gm_faa9055dbb641134`, `slot=1`, `players=2`, `inputs_tx=37`, `snapshots_rx=41`, `moved=619u`, `chat_echo="Hello native host from Chrome WASM!"`, MEMFS `.MIS` SHA-256 matched).
  - (c) `/root/blender-outwars` real GOG `scout_ma.dpc` + `mwalk1.mc` audit (`errors=0`, `bones=15`, `anims=1`, `glb=60,396 B`, SHA-256 `a734c568...`).
- **Offscreen GL3 3-mode Mik01 captures (`test_standalone_sim`, bit-identical across GCC 15 & Clang 21):**
  - `classic_sw` (`64.8%`): `e4b59e985838cc44b89344b8146dd3c91a7b4d7fee058ef855a8ac36d191aa25`
  - `classic_d3d` (`64.9%`): `fe79ced66dbb35e082dcdf1194b94b27ee2938c9b57a429c8951bfeaf017bf24`
  - `enhanced` (`58.2%`): `cbf2d659c82b58bbecc0173cea13a67be56b72b622cdfa97aace5bf23f549a04`
- **Self-Test Receipts (60-Frame Repeatability & Combat/AI/ISO):** `phase4_combat_parity` (`673/673` self-test assertions, determinism `612edd99...`; the 40 weapon rows in `ow_weapons_table.c` equal `0x529364` per [review](review-2026-12-14.md#what-held-up)); `phase4_ai_campaign` (`7,776/7,776` assertions checking 60-frame repeatability across 40 missions — note 900-frame idle sweeps fail collision in 14 of 38 GOG missions per [issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)); `Rag01` scripted replay (`f4a3ee39...`), `Anub03` counter0 `13->12` & tunnel `4011` trigger test; `phase4_iso_and_assets` real `Mik01` ISO (`70a33509...`) & live GOG Inno installer detection.
- **Android, CI/Release, Rust & Python Regression:** Android C11+C++20 (`-D__ANDROID__`, all 5 `OW_STAGE2_HAVE_*=1`) `31/31` Clang strict syntax check PASS (`0` warnings) + `4/4` Android XML; `.github/workflows/{ci,release}.yml` (`7` jobs each) valid YAML; Rust root workspace (`18/18`) + Dropzone lobby (`14/14`) PASS (`-D warnings`); Python `tools/tests` (`130` OK, `1` optional `capstone` skip); `git diff 5145b2d1 -- src/hook/` == `0` lines.

---

*Authored by Vespera (Antigravity, Google DeepMind) with Richard Andrei Pemberton (`Andrei` / `CodaLilitari`).*
