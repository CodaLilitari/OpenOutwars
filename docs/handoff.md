# Handoff, December 2026

Red started this handoff. Muse Code and Vespera recorded the Phase 2 replacements, Phase 3 modernization, Phase 4 standalone engine, Stage 2 standalone engine modules, Rust modding tools, Outwars Dropzone lobby, and multi-platform packaging. See [AGENTS.md](../AGENTS.md) for contribution rules.

**Review, 14 December.** Red reviewed `main` at `7bac922`: [review-2026-12-14.md](review-2026-12-14.md). Two issues are open from it: [#8](https://github.com/CodaLilitari/OpenOutwars/issues/8), the lobby's direct mode forwards requests to any address, and [#9](https://github.com/CodaLilitari/OpenOutwars/issues/9), the standalone player falls out of the level in 14 of 38 missions. The work that follows from the review is laid out, in order, in [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md).

## Stage 2 Standalone Engine Modules (Early Preview — Self-Tested)

> **Scope note ([review-2026-12-14.md](review-2026-12-14.md)):** The standalone engine builds and repeats deterministically across platforms, but has **not yet been compared tick-for-tick with `outwars.exe`**. Its tests in `tests/phase4/` check cross-platform repeatability and self-consistency; its ground contact uses a heightfield-and-ramp shortcut rather than `hierarchy_collide`, causing the idle player to fall out of the level or die falling in 14 of 38 GOG missions ([issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)).

The Stage 2 integration merges all five Wave 1 standalone tracks (`--no-ff`, `0` merge conflicts) atop `vespera/stage2-base` (`466ed8c3`), activates all five feature macros together (`ow_stage2_compiled_features_mask() == 0x1Fu`: `OW_STAGE2_HAVE_COMBAT=1`, `OW_STAGE2_HAVE_AI_CAMPAIGN=1`, `OW_STAGE2_HAVE_RENDER_SHELL=1`, `OW_STAGE2_HAVE_MP_PROTO=1`, `OW_STAGE2_HAVE_ASSETS=1`), wires all 5 tracks into `android/app/src/main/cpp/CMakeLists.txt`, and resolves cross-module integration findings (legacy `cloak_ms` sync, unified `ctf_flags[].drop_timer_ms` countdown, CTF flag-carrier `OW_MSG_LOADOUT` rejection, `OW_VOL_KILLZONE` SP failure handling, headless `--renderer sdl3gpu` capture dispatch, and MSVC `/W4 /WX` clean zero-init):

1. **Combat (`vespera/s2-combat` @ `3f510424`):** 40 retail weapons (`0/40` mismatches vs `outwars.exe` VA `0x00529364` per [review](review-2026-12-14.md#what-held-up); 26 names are project labels), 5 marine suits (Infantry / Scout / Combat / Assault / Dreadnaut), simplified jetpack/glider/fall/armor physics, pickups, mines/napalm, and 6 MP ruleset prototypes (FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby).
2. **AI & Campaign (`vespera/s2-ai-campaign` @ `f810aab2`):** DPC+ramp raycaster, 36-class unit table, 8 formations, LOD-9 targeting & 13 orders, hazard/trigger/switch/killzone volumes & destructible splash, `.CMP` campaign progression, briefings, and atomic profile saves (60-frame repeatability tested across 40 missions: 26 SP + `ia01` + 11 MP + 2 fan missions).
3. **3D Animated Rendering, Audio Bridge, Custom Shell & HUD (`vespera/s2-render-shell` @ `f2dc4e58`):** animated `.DPC`+`.MC` skeletons (`scout_ma.dpc`, `infan_ma.dpc`, `mwalk1.mc`, load-time LOD/zone flattening), world switches/FX, 3D QMixer + WebAudio JSON drain, custom 11-screen Shell (not `.SPT`, includes First-Run Asset Setup), and custom tactical HUD.
4. **Authoritative OWP2 Multiplayer & Dropzone E2E (`vespera/s2-mp-dogfood` @ `64172dc9`):** 13-message OWP2 protocol (`ow-rel` + 30 Hz `ow-unrel`), native Dropzone HTTP client (`libcurl` + POSIX/WinSock fallback), browser `web/mp_client.js`, and automated live Chrome WASM ↔ native `openoutwars` E2E (`tests/phase4/dogfood_e2e.mjs`).
5. **Retail Asset Targeting, Android APK & Multi-Platform Releases (`vespera/s2-assets-android` @ `d0577fc0`):** zero-extraction pure-C11 ISO 9660 + Joliet / raw 2352-byte `.bin` VFS, pure-C11 RFC 1951 DEFLATE/STORE `.zip` extractor, GOG Inno Setup `.exe` importer (`innoextract`), atomic `config.ini` + auto-detect, universal Android APK (`arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0), 7-job CI (`.github/workflows/ci.yml`), and `v0.1.0`-ready 7-job release workflow (`.github/workflows/release.yml`, [docs/assets-and-platforms.md](assets-and-platforms.md)).

### Stage 2 Multi-Platform Build & Repeatability Matrix

All builds ran strictly out-of-tree (`/root/openoutwars-build/s2-final/`, temp Win64 dir deleted after inspection) against read-only GOG assets (`outwars-gog/`), live read-only GOG installer (`setup_outwars_1.0_(39823).exe`), and community fan missions (`owup/netmisn/{abyss.mis, anub1-sml.mis}`):

| Target / Suite | Result | Measured Build & Test Receipts |
| --- | --- | --- |
| **Linux x64 GCC 15.2.0 (`-Wall -Wextra -Wpedantic -Werror`)** | **18/18 CTests PASS** (synthetic `1.80s` & GOG+fan `40/40` 60f repeatability; `320/320` targets, `0` warnings) | `phase4_standalone_sim` `136/136`, `phase4_mcp_server` `169/169`, `phase4_combat_parity` `673/673` (`612edd99...`), `phase4_ai_campaign` `7,776/7,776` (`40/40` missions, 60f), `phase4_render_shell` `1,404/1,404`, `phase4_mp_sync` `1,139/1,139`, `phase4_iso_and_assets` PASS (real `Mik01` ISO + live GOG `.exe`); scripted `Mik01` replay `frames=1382`, `pos=(44408,61142,4288)`, `result=4`, `hash=70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f`. |
| **Linux x64 Clang 21.1.8 (`-Wall -Wextra -Wpedantic -Werror`)** | **18/18 CTests PASS** (GOG+fan `40/40`, `70.91s`; `320/320` targets, `0` warnings) | Bit-identical `Mik01` victory (`70a33509...`), combat determinism (`612edd99...`), `40/40` missions (`7,776/7,776`), `phase4_render_shell` (`1,404/1,404`), `phase4_mp_sync` (`1,139/1,139`), `phase4_iso_and_assets` PASS. |
| **GCC 15 ASan + UBSan + `float-cast-overflow` + LSan** | **7/7 unified binaries PASS** (`0` sanitizer errors, `0` OpenOutwars leaks) | `test_combat_parity` (`673/673`), `test_ai_campaign_all_missions` (`7,776/7,776`, `40/40`), `test_mp_sync` (`1,139/1,139`), `test_iso_and_assets`, `test_render_shell` (`1,404/1,404`), `test_standalone_sim` (`136/136`), `test_mcp_server` (`169/169`) with `halt_on_error=1`, `detect_leaks=1`. |
| **Native Windows x64 MSVC 18 (`19.51.36260`, `/W4 /WX`) + Live RTX 5070 Ti** | **17/17 CTests PASS** (`10.52s`; `383/383` targets, `0` warnings) + **4/4 live GPU PNGs visually inspected** | `phase3_renderer_sdl3gpu` (`direct3d12`, Mik01 Classic:D3D GL3 vs D3D12 `PSNR=93.80 dB`, `99.99%` exact); bit-identical `Mik01` victory (`70a33509...`); live RTX 5070 Ti `openoutwars.exe --headless --mission Mik01 --seed 42 --frames 30` (`hash=1dce7988...`): `gl3 classic_d3d` (`640×480`, `80.11%`, `3fe60208...`), `gl3 enhanced` (`1280×720`, `73.33%`, `6538763d...`), `sdl3gpu (D3D12) classic_d3d` (`640×480`, `80.11%`, `f874da4d...`), `sdl3gpu (D3D12) enhanced` (`1280×720`, `73.33%`, `417fc5a4...`) — visually confirmed textured 3D terrain, forward-facing animated Infantry marine, radar/target/weapon HUD. Temp Win64 build & PNGs deleted. |
| **Emscripten WASM + WebGL 2 (`-Wall -Wextra -Wpedantic -Werror`, Node v22)** | **PASS** (`42/42` targets, `0` warnings) | `openoutwars.js` (`115 KB`, `6881a86e...`) + `openoutwars.wasm` (`405 KB`, `c99232fe...`); synthetic (`d8157d34...`) + real GOG `Mik01` (`70a33509...`, bit-identical across GCC 15, Clang 21, Windows MSVC x64, and WASM); `node --check` PASS on all `web/*.js` (`0` `innerHTML`/`eval`/CDNs). |
| **Live All-5-Modules `node tests/phase4/dogfood_e2e.mjs` (Chrome `158.0.8127.107`)** | **ALL 3 WORKFLOWS PASS** (`0` stray processes) | (a) `owedit-agent` custom `.MIS` (`2,960 B`, `83c80c5a...`) → Dropzone → `openoutwars --headless` (`tick=60`, `8fb2391c...`); (b) unified native `openoutwars` ↔ Chrome `158` WASM WebGL 2 via Dropzone WebRTC relay (`gm_faa9055dbb641134`, `slot=1`, `players=2`, `inputs_tx=37`, `snapshots_rx=41`, `moved=619u`, `chat_echo="Hello native host from Chrome WASM!"`, MEMFS `.MIS` SHA match); (c) `/root/blender-outwars` GOG `scout_ma.dpc`+`mwalk1.mc` (`errors=0`, `bones=15`, `anims=1`, `glb=60,396 B`, `a734c568...`). |
| **Android C11/C++20, Rust, Python, CI/Release & Phase 2 Zero-Regression** | **ALL PASS** | Android `-D__ANDROID__` + all 5 `OW_STAGE2_HAVE_*=1` Clang strict syntax check `31/31` PASS (`0` warnings) + `4/4` Android XML; Rust workspace `18/18` PASS + Dropzone lobby `14/14` PASS (`-D warnings`); Python `tools/tests` `130` OK (`1` optional `capstone` skip); `.github/workflows/{ci,release}.yml` (`7` jobs each) valid YAML; `git diff 5145b2d1 -- src/hook/` == `0` lines. |

## Phase 4, Modding Tools, Blender Extension & Zone-Style Lobby

Unified branch `vespera/phase4-and-tools` merges three Apache-2.0 tracks atop `vespera/phase2-phase3` (`55d5d5c1`):

- **Phase 4 standalone engine, MCP hooks, WebAssembly + WebGL 2, and CI** (`vespera/phase4-standalone` @ `46983387`, [docs/phase4.md](phase4.md), [skills/openoutwars-engine/SKILL.md](../skills/openoutwars-engine/SKILL.md)).
- **Apache-2.0 Rust modding tools suite & `.ff` archive packing** (`vespera/modding-tools` @ `75fb986c`, [docs/modding-tools.md](modding-tools.md), [skills/owedit/SKILL.md](../skills/owedit/SKILL.md)).
- **Outwars Dropzone — Zone-style lobby, chat, custom `.MIS` host & WebRTC signalling** (`vespera/zone-lobby` @ `9ad5a83a`, [docs/lobby.md](lobby.md), [skills/ow-lobby/SKILL.md](../skills/ow-lobby/SKILL.md)).
- **Separate GPL-3.0 Blender extension repository (`blender-outwars`):** tested independently at `main` @ `21f87656` (`27/27` tests PASS, `96/96` GOG `.DPC`/`.TPC` + `59/59` `.MC` roundtrip-tested, `10`-tool sandboxed MCP server, deterministic Blender 4.2+ extension package with optional `owformats-py` wheel slot). Kept strictly separate from Apache-2.0 OpenOutwars to preserve license separation (`GPL-3.0-or-later` vs `Apache-2.0`).

### Unified regression matrix (`vespera/phase4-and-tools`)

All builds ran strictly out-of-tree against read-only GOG assets (`outwars-gog/`) and community fan missions (`owup/netmisn/{abyss.mis, anub1-sml.mis}`):

| Target / Suite | Result | Measured Build & Test Receipts |
| --- | --- | --- |
| **Linux x64 GCC 15.2.0 (CMake + Ninja)** | **13/13 CTests PASS** (`0` warnings) | Phase 3 `11/11` + `phase4_standalone_sim` `136/136` + `phase4_mcp_server` `169/169`; `libow_phase3.so` `77b6192c...`; Mik01 victory `6fd1ed7c...`; headless 120f `9041ebb4...`; offscreen GL3 3-mode PNGs (`classic_sw` `0c9c1ba2...`, `classic_d3d` `15be9982...`, `enhanced` `a740d831...`). |
| **Linux x64 Clang 21.1.8 (CMake + Ninja)** | **13/13 CTests PASS** (`0` warnings) | Phase 3 `11/11` + `phase4_standalone_sim` `136/136` + `phase4_mcp_server` `169/169`; `libow_phase3.so` `908d2c0b...`; Mik01 victory `6fd1ed7c...`, headless 120f `9041ebb4...`, and all 3 offscreen GL3 PNGs bit-identical to GCC 15. |
| **Windows x64 PE32+ (MinGW-w64 13, native Windows exec)** | **PASS** (`0` warnings) | `test_standalone_sim.exe` `120/120` (GOG `Mik01`/`Rag01`/`Anub03` + fan `abyss`/`anub1-sml`), `test_mcp_server.exe` `152/152`, `openoutwars.exe --headless` Mik01 120f `9041ebb4...` bit-identical. |
| **Emscripten WASM + WebGL 2 (`Node v22`)** | **PASS** | `openoutwars.js` (`109 KB`, `c044b245...`) + `openoutwars.wasm` (`143 KB`, `72a0be0a...`); synthetic smoke (`a9baa54a...`) + real GOG `Mik01` victory (`6fd1ed7c...`, bit-identical across all 4 targets). |
| **Rust modding workspace (`Cargo.toml`, `-D warnings`)** | **18/18 PASS** (synthetic & GOG) | `cargo check --workspace --all-targets` + `cargo test --workspace`: `owformats` `6/6`, `owedit-core` `6/6`, `owedit-agent` `1/1`, `owedit-mcp` `1/1`, `owedit` `4/4` headless `egui_kittest` offscreen `wgpu`; `0` ignored, `0` warnings. |
| **Rust Dropzone lobby (`lobby/Cargo.toml`, `-D warnings`)** | **14/14 PASS** + live interop **PASS** | `7/7` unit + `7/7` HTTP/WS integration (`0` warnings); live `lobby/scripts/run_phase3_interop.sh` against newly built unified `linux-gcc/libow_phase3.so`: `Mik01.mis` stock `403`, Scenario A `relay` + Scenario B bare-root `direct` DTLS+SCTP `"ow-rel"` & `"ow-unrel"` PASS, synthetic `.MIS` (`d74603e9...`) & real read-only `Mik01.mis` (`7,325 B`, `eafc26bd...`) SHA-256 matched. |
| **Python `tools/tests`** | **130 OK** (`1` optional `capstone` skip) | Passes both without and with `OW_TEST_GAME_DIR` (including `test_ff_tool.py` 22/22 GOG `.ff` unpack/repack SHA-256 identity). |
| **CI workflow & Phase 2 zero-regression** | **PASS** | `.github/workflows/ci.yml` validated via `yaml.safe_load` (`6` jobs: `linux`, `windows`, `macos`, `wasm-webgl2`, `rust-workspace`, `python-tools`); `git diff 55d5d5c1 -- src/hook/` is strictly empty (`0` lines changed in Phase 2 hooks). |

## Native Windows mission check

### Phase 2 + Phase 3 unified runtime bridge (Milestone 3E-3)

Branch `vespera/phase2-phase3` merges Phase 3 modernization (`4e07fa9f`) into
the closed Phase 2 runtime (`a14ac9bc`, merge commit `5fce583`) and wires a
strictly opt-in 32-bit runtime bridge (`src/hook/phase3_bridge.h`,
`src/hook/phase3_bridge.c`, `src/hook/test_phase3_bridge.c`, and guarded
cut-points in `src/hook/dinput_proxy.c`) connecting Open Watcom 2.0
`dinput.dll` (`-3r`) to MSVC-built 32-bit `ow_phase3.dll` (`__cdecl`, single
export `ow_phase3_get_api`). No `LoadLibraryA` occurs inside `DllMain`:
`ow_p3_probe_env` inspects `OW_*` environment variables only, and
`ow_phase3.dll` is lazy-loaded post-`DllMain` solely when one or more of
`OW_RENDERER`, `OW_AUDIO`, `OW_INPUT`, `OW_NET`, or `OW_VFS` is non-legacy.

#### Layer 1: Phase 2 legacy zero-regression (`OW_*` unset)

- **Static & unit suites:** `tools/phase2_inventory.py` matches `993 / 1,034`
  named CSV functions ([review Finding 3](review-2026-12-14.md#3-993-of-1034-functions-counts-named-functions-not-the-game)), `965` potential hook sites (`964` with `OW_CD_FINDER=gog`),
  `0` hooks without function rows, and `2,866` literal calls. All **20/20**
  Open Watcom 2.0 suites pass (`0` warnings, including `test_angles` with GOG
  `sintab.dat` and `test_phase3_bridge`); **126/126** Python `tools/tests`
  pass; `tools/check_trampolines.py` reports **56/56** shadow trampolines
  with `0` errors.
- **Native Windows legacy Mik01 & movie walks (`OW_SHADOW=0`, `OW_*` unset):**
  production `dinput.dll` (`a3d3e6fb...`), QA `careRayPhase3BridgeQA`
  (`06e2a569...`), and ClipQA `careRayPhase3BridgeClipQA` (`1735044a...`)
  produced **`0` `[p3]` lines** in every `owhook.log` (`ow_phase3.dll` never
  loaded) and passed all 7 Phase 2 validators:
  - `p3legacy-soft-final`: `exit=0` (`63.827s`), `964` installs, `1,847`
    polls, exact Frame 51 `23090, 22241, 3179` (`Frame 2 37,788 µs`).
  - `p3legacy-flip-final3`: `exit=0` (`64.122s`), `964` installs, `1,853`
    polls, `16` surface samples, exact Frame 51 `23090, 22241, 3179`
    (`Frame 2 37,706 µs`), `682,043` D3D `0x80` packets (`16,365` bit `0x02`).
  - `p3legacy-end-final` (`8.029s`) and `p3legacy-quit-final` (`4.565s`):
    `Both exits passed with 964 installs, 11 commands on completion and 10 on early quit`.
  - `check_phase2_calls.py`: all 14 external batch fixture suites (`168..181`) matched
    every recorded case (external lab drivers not yet committed; see [handoff Item 9](handoff-vespera-2026-12-14.md#9-bring-the-phase-2-evidence-into-the-repo)), `Observed outside selected source inventory 0`.
  - `check_phase2_targets.py`: `Checked 1017 targets, 141 unresolved observed, 0 during play`.

#### Layer 2: Unified Phase 3 cross-platform rebuilds (from merged tree)

- **Linux GCC 15.2.0** (`libow_phase3.so`, SHA-256 `264b02f3...`, 1 export):
  `0` warnings, **11/11** synthetic + **11/11** real GOG CTest PASS.
- **Linux Clang 21.1.8** (`libow_phase3.so`, SHA-256 `32ec6cff...`, 1 export):
  `0` warnings, **11/11** synthetic + **11/11** real GOG CTest PASS.
- **Native Win32 MSVC 19.51** (`ow_phase3.dll`, SHA-256 `abdc08e0...`, 1 export):
  `0` warnings, **11/11** synthetic (`47.12s`) + **11/11** real GOG (`28.15s`)
  CTest PASS on RTX 5070 Ti OpenGL 3.3 Core + D3D12 DXIL SM 6.0.
- **Open Watcom 2.0 ABI check:** **43/43** checks, `0` failures against
  merged `ow_phase3.dll` (`struct_size=220`).

#### Layer 3: Live native Windows `outwars.exe` + `dinput.dll` + `ow_phase3.dll` Mik01 runs

Six sequential live Mik01 runs (`DG\outwars.exe`, `OW_SHADOW=0`,
`SDL_AUDIO_DRIVER=dummy`) loaded 32-bit `ow_phase3.dll` post-`DllMain`,
returned `RESULT ret=4 AL=4`, exited `0` naturally, and exercised offscreen 3D
rendering, VFS case-folding, SDL3 3D audio (`0` legacy QMixer calls to
`0x4D0BAC`/`0x4D1448`/`0x4D1870`/`0x4D1AA8`), asset dumping, and live HD pack
replacement + fallback (see full table and honest Phase 3 → Phase 4 boundaries
in [docs/phase3.md](phase3.md#live-native-windows-outwarsexe--dinputdll--ow_phase3dll-mik01-runs)):

| Run | Mode & Stack | Time (s) | Key Live Counts | `scene_0250.png` |
| --- | --- | ---: | --- | --- |
| `p3live-gl3-d3d` | GL3 `classic_d3d` + SDL3 audio/input + loopback net + VFS + dumps | `66.064` | `vfs=21`, `pkts=763,274`, `tex=204`, `tex_dump=200`, `aud=3,556`, `sfx_dump=134`, `qmix=0` | `640×480` `84.9%` non-black `(51.4, 52.2, 51.8)` |
| `p3live-gl3-sw` | GL3 `classic_sw` (nearest, true Mik01 SW per-channel fog, 4×4 Bayer dither) | `64.804` | `frames=1,819`, `pkts=770,140`, `tex=197` | `640×480` `85.1%` non-black `(47.1, 55.4, 55.2)` |
| `p3live-gl3-enh` | GL3 `enhanced` (`1280×720`, MSAA 4×, aniso, `0x74→0x7C` UV preservation) | `68.945` | `frames=1,817`, `pkts=765,173`, `tex=197` | `1280×720` `84.8%` non-black `(49.5, 50.3, 49.9)` |
| `p3live-gpu-d3d` | SDL3 GPU D3D12 DXIL `classic_d3d` + all 5 subsystems | `64.823` | `D3D12.dll`, `vfs=21`, `pkts=787,711`, `aud=3,722`, `qmix=0` | `640×480` `85.0%` non-black `(51.0, 51.8, 51.4)` |
| `p3live-gpu-enh` | SDL3 GPU D3D12 DXIL `enhanced` (`1280×720`, MSAA 4×, aniso) | `65.105` | `D3D12.dll`, `frames=1,826`, `pkts=768,246`, `tex=197` | `1280×720` `84.8%` non-black `(49.4, 50.2, 49.8)` |
| `p3live-hd-packs` | GL3 `enhanced` + SDL3 audio + VFS + 2× HD tex + 48 kHz HD SFX + corrupt fallbacks | `66.549` | `tex_hd_hits=5`, `tex_hd_fallbacks=192`, `sfx_replaced=5`, `sfx_fallback=130` | `1280×720` `84.8%` non-black `(50.3, 51.1, 50.8)` |

### Phase 2 closing batch: mission and player ticks, cheat dispatch and unit stats

[Batch 181](replacements.md) closes the Phase 2 mission-play replacement
milestone by replacing the final six mission/player top-level functions
(`36,815B` total across inclusive `ret` spans): `action_cheat_dispatch`
(`0x41EFD4`, `4,533B`), `player_body_control_tick` (`0x428980`,
`12,371B`), `mission_sim_tick` (`0x433F70`, `5,877B`),
`unit_stats_init_by_type` (`0x452244`, `2,662B`),
`player_local_actions_tick` (`0x46E974`, `9,520B`) and
`player_sim_tick` (`0x47117C`, `1,852B`). Both selected Mik01 walks
reached Charlie, won, returned 4 and exited normally. The instrumented
DLL installed 964 hooks on a private desktop with `OW_SHADOW=0` and
`OW_CD_FINDER=gog`. Software used simulated immediate input. Direct3D
used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `close181-soft` | 1,858 | 42898, 63458, 4288 | 37 / 17 | 775,443 |
| `close181-flip` | 1,858 | 42895, 63456, 4288 | 47 / 21 | 772,622 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs (197 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 181 comparisons

The external `phase2-display/close_live_181.py` driver invokes all six
entries before and after installing the hooks across 120 controlled
cases (`48` for `0x41EFD4` covering all 33 cheat action IDs `0..32`,
ON/OFF toggles, SP/MP/MP-host gates, entry gate and out-of-range IDs;
`40` for `0x452244` covering all 36 valid unit type IDs plus 4 invalid
boundary IDs; and `8` each for `0x428980`, `0x433F70`, `0x46E974` and
`0x47117C`). Each walk matched all 120 cases (`bad=0 diff=0`),
comparing return values, modified cheat flags, player records, live
unit stat blocks, camera/HUD/multiplayer globals, stack-arg calls
(`0x436390`, `0x436554`, `0x44F21C`, `0x46720C`, `0x47247C`,
`0x472728`, `0x4732C0`, `0x475418`, `0x475628`, `0x4A9888`, `0x4D9BB4`
and `0x4DC328`) and `vtable+0x08` callbacks. During `run181`, 172
external callees (plus nested `0x47117C` during `0x433F70`, and nested
`0x428980`/`0x46E974` during `0x47117C`) are temporarily redirected to
a unified register-and-stack mock dispatcher with full state save and
restore so pre-CRT `DllMain` comparisons never disturb live mission
state.

Five of the six entries ran outside the fixtures on both walks:
`0x428980` (`1,858`), `0x433F70` (`1,858`), `0x46E974` (`1,858`),
`0x47117C` (`1,858`) and `0x452244` (`77` pre-mission unit setup
calls). `0x41EFD4` (`action_cheat_dispatch`) was fixture-only on Mik01.

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (frame 2 elapsed 37,790 µs software and
38,585 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `close181-soft` | 37,790 | -3 | 102 | 23090, 22241, 3179 |
| `close181-flip` | 38,585 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 181

The instrumented C adapters reached 659 distinct targets across the
selected runs (1,017 in the static source inventory). These included
502 installed replacements (up from 459 in batch 180; 44 newly
adapter-observed installed targets exposed by the newly replaced
top-level orchestrators, minus `0x4143E0` `unit_activate` which did
not trigger on these walks), four imports, the retained GOG CD stub,
ten mapped originals and 142 unresolved targets (0 outside the selected
source inventory).

**During mission play, unresolved targets dropped to strictly 0**
(`Checked 1017 targets, 142 unresolved observed, 0 during play`).
Across the 431 distinct targets hit during mission play in the union of
`close181-soft` and `close181-flip`:

- **423** are installed C replacements.
- **4** are QMixer audio backend routines (`0x4D0BAC`
  `mixer_start_packet`, `0x4D1448` `mixer_update_packet`, `0x4D1870`
  `mixer_stop_packet` and `0x4D1AA8` `mixer_flush_channels`); all of
  their callers already run in C, leaving this four-function seam as
  the clean Phase 3 SDL3 audio boundary.
- **3** are Watcom CRT helpers (`0x4EE38A` `sprintf`, `0x4F4AC0`
  `malloc` and `0x4F4BAF` `free`).
- **1** is the retained GOG CD stub (`0x4CE89C`
  `cd_find_drive_by_label` under `OW_CD_FINDER=gog`).
- **0** are unresolved.

All 142 observed unresolved targets occur strictly outside mission play
(`130` pre-mission only, `7` post-mission only and `5` pre- and
post-mission only, alongside 3 pre-mission CRT helpers `0x4CDFEC`
`fgetc`, `0x4CE02C` `ungetc` and `0x4D91AC` `operator_new`, plus 4
Win32 import thunks); the remaining 209 static unresolved entries were
unobserved on Mik01 (multiplayer, rare/cheat and error paths).

#### Rechecking batch 181

The ordinary DLL SHA-256 is
`0f01efea29d58d3dc3cd8aefd2c68a7580ed6b69490f0f22f60400523173c0aa`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `close-181.json`, `targets-181.csv`
and `clip-181.json`. The build extensions are `close_live_181.py` and
`movie_close181.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/close181-soft" "$driver/close181-flip" "$lab/careRayClose181QA" --root "$lab/carePacketClose181"
python -B tools/check_phase2_calls.py "$driver/close181-soft" "$driver/close181-flip" "$lab/careRayClose181QA" --root "$lab/carePacketClose181" --details
python -B tools/check_mik01.py "$driver/close181-soft" "$lab/careRayClose181QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/close181-flip" "$lab/careRayClose181QA"
python -B tools/check_movie.py "$driver/close181-end" "$driver/close181-quit" "$lab/careRayClose181ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/close181-soft" "$driver/close181-flip" "$lab/careRayClose181QA" "$lab/phase2-display/targets-181.csv" --root "$lab/carePacketClose181"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft181 careRayClose181QA GOG 120 mik01 0 walk
python -B "$driver/play.py" repeat-flip181 careRayClose181QA DG 120 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end181 careRayClose181ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit181 careRayClose181ClipQA GOG 60 mik01 0 clipcheck-quit
```

### Player helpers, HUD, physics collision and keyboard readers

[Batch 180](replacements.md) replaces 35 player-helper, HUD/targeting,
physics-collision, world point-query and keyboard/input routines
(`18,826B` total: 19 in 180a `4,299B` and 16 in 180b `14,527B`):
world bounds enforcement, pickup search, area-trigger ticking, HUD nav
markers/compass/trail/ammo/position updates, auto-targeting and reticle/box
updates, weapon cooldown/regen, burn-zone checks, HUD flag and input
action/move readers, the four keyboard motion readers, player angle and
position integrators, `world_point_query` (`0x4E32A0`) and scale getter,
`player_slide_response` (`0x4315CC`), `player_physics_collide` (`0x42F8E0`)
and `player_anim_posture_step` (`0x416434`). Both selected Mik01 walks
reached Charlie, won, returned 4 and exited normally. The instrumented
DLL installed 958 hooks on a private desktop with `OW_SHADOW=0` and
`OW_CD_FINDER=gog`. Software used simulated immediate input. Direct3D
used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `player180-soft` | 1,838 | 42879, 63476, 4288 | 45 / 20 | 762,026 |
| `player180-flip` | 1,852 | 42894, 63457, 4288 | 46 / 21 | 766,145 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs (197 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 180 comparisons

The external `phase2-display/player_live_180.py` driver invokes each of
the 35 entries with 8 inputs before and after installing the hooks.
Each walk matched all 280 cases (`bad=0 diff=0`), comparing return
values (including 8-bit `AL` for `0x485EB8`, `0x436554`, `0x4371F4`,
`0x4CDCF8`, `0x505A1C` and `0x4CDC6C`, and `ret 4` stack balance plus
register preservation for `0x436554` and `0x44F21C`), modified player,
HUD, compass, target-slot, trigger, query and scratch buffers, actor
vtable callbacks (`+0x04` `ret 0`, `+0x08` `ret 4`), and globals.
During `run180`, 54 external callees (`0x4C65D9`, `0x4843D4`, `0x47271C`,
`0x4740E4`, `0x455578`, `0x4555F0`, `0x4556F8`, `0x4569E4`, `0x456DAC`,
`0x485B98`, `0x484F30`, `0x41427C`, `0x420254`, `0x410010`, `0x435AF0`,
`0x435EB0`, `0x4C8F38`, `0x43F29C`, `0x4F380C`, `0x4F3C7C`, `0x4E6960`,
`0x4F37F0`, `0x4F3BB0`, `0x4E6354`, `0x4CC53C`, `0x4E7EA8`, `0x4D4DEC`,
`0x433E28`, `0x472728`, `0x485E2C`, `0x456364`, `0x4232C4`, `0x4D9BB4`,
`0x4AF264`, `0x4AE6B4`, `0x423484`, `0x423768`, `0x4EAFF0`, `0x455D80`,
`0x456C84`, `0x473B9C`, `0x474C3C`, `0x427C28`, `0x431EC8`, `0x431E0C`,
`0x4EBFB4`, `0x435E54`, `0x46E4C0`, `0x431A60`, `0x4DF204`, `0x415B0C`,
`0x4D32AC`, `0x487A10` and `0x414E88`) are temporarily redirected to
deterministic mocks with full state save/restore so pre-CRT `DllMain`
invocations never touch live mission state while exercising identical
paths before and after install.

Twenty-eight entries ran outside the fixtures on both walks (`0x416434`,
`0x42B9D4`, `0x42BBCC`, `0x42DD84`, `0x42F8E0`, `0x4315CC`, `0x433A14`,
`0x436554`, `0x4371F4`, `0x4373F4`, `0x4392D0`, `0x43E598`, `0x43EBE4`,
`0x4412D0`, `0x441340`, `0x441520`, `0x441664`, `0x44F1E0`, `0x46E2B0`,
`0x46E4D0`, `0x470EA4`, `0x475808`, `0x485EB8`, `0x4ADD90`, `0x4CDC6C`,
`0x4CDCF8`, `0x4DF86C` and `0x4E32A0`). Seven entries were fixture-only
on Mik01 (`0x42C314` `kbd_turn_read`, `0x42CAE4` `kbd_walk_read`,
`0x42D094` `kbd_pitch_read`, `0x4371EC` `hud_flag_set`, `0x4373B0`
`target_box_update`, `0x44F21C` `target_validate` and `0x505A1C`
`input_dev_any_pressed`).

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (frame 2 elapsed 43,696 µs software and
39,837 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `player180-soft` | 43,696 | -3 | 103 | 23090, 22241, 3179 |
| `player180-flip` | 39,837 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 180

The instrumented C adapters reached 618 distinct targets across the
selected runs (913 in the static source inventory). These included 459
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 144 unresolved targets (0 outside the selected
source inventory).

Batch 180 added zero new active unresolved targets (all 16 guarded
callbacks in `ow_player_ops` stayed at 0 hits on Mik01). During mission
play, `0x433F70` remains unresolved in both runs (`1,838` software,
`1,852` Direct3D); `player180-soft` also hit pre-existing `0x452244`
three times from `src/hook/mission.c:2763` (`ow_unit_spawn`, previously
observed three times in Batch 157 when combat timing triggers an extra
squad respawn, paired with `0x4143E0` `unit_activate`) and hit Mik01's
optional pre-mission `0x433E9C` once (moving overall observed unresolved
targets from 142 to 144, and unresolved during play to 2 in the union
and 1 in `player180-flip`). Comparing `targets-179.csv` and
`targets-180.csv` shows 15 newly observed installed targets: seven
newly observed batch 180 sub-callees (`0x4315CC`, `0x43E598`,
`0x43EBE4`, `0x441340`, `0x44F1E0`, `0x4DF86C` and `0x4E32A0`) plus
eight previously installed routines (`0x4143E0` `unit_activate`,
`0x414E88` `motion_set_start`, `0x415B0C` `motion_ended_or_looping`,
`0x47271C` `player_record`, `0x4CC52C` `frame_dt_sec`, `0x4E6354`
`binding_first_joystick`, `0x4F37F0` `binding_first_key` and
`0x4F3BB0` `binding_first_pointer`), while the remaining 21 live batch
180 hooks ran directly from unhooked callers.

#### Rechecking batch 180

The ordinary DLL SHA-256 is
`37e4c7c30150df00222d7abde9856de5b5ee2de0dbd75c6ed959e250f09fac00`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `player-180.json`, `targets-180.csv`
and `clip-180.json`. The build extensions are `player_live_180.py` and
`movie_player180.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/player180-soft" "$driver/player180-flip" "$lab/careRayPlayer180QA" --root "$lab/carePacketPlayer180"
python -B tools/check_phase2_calls.py "$driver/player180-soft" "$driver/player180-flip" "$lab/careRayPlayer180QA" --root "$lab/carePacketPlayer180" --details
python -B tools/check_mik01.py "$driver/player180-soft" "$lab/careRayPlayer180QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/player180-flip" "$lab/careRayPlayer180QA"
python -B tools/check_movie.py "$driver/player180-end" "$driver/player180-quit" "$lab/careRayPlayer180ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/player180-soft" "$driver/player180-flip" "$lab/careRayPlayer180QA" "$lab/phase2-display/targets-180.csv" --root "$lab/carePacketPlayer180"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft180 careRayPlayer180QA GOG 120 mik01 0 walk
python -B "$driver/play.py" repeat-flip180 careRayPlayer180QA DG 120 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end180 careRayPlayer180ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit180 careRayPlayer180ClipQA GOG 60 mik01 0 clipcheck-quit
```

### Projectiles and environment pool tick

[Batch 179](replacements.md) replaces the `0x4A9888` projectile and
environment pool tick and 28 Mik01-active sub-routines (`15,259B`
total): ribbon trails, ballistic/homing/swarm movers and slot frees,
burn pool ticking, linear projectile stepping, projectile cleanup and
loop-sound lookup, projectile collision, actor segment hit testing,
world/voxel/terrain collision and ray traversal (`part_collide_world`,
`world_ray_segment`, `world_cell_ray`, `voxel_grid_cell_empty`,
`terrain_height_at`, `ground_height_query`, `ballistic_ground_test`,
`collide_push_vec`, `vec3_normalize_q12`), projectile detonation,
explosion particle spawning and destructible splash loops. Both
selected Mik01 walks reached Charlie, won, returned 4 and exited
normally. The instrumented DLL installed 923 hooks on a private desktop
with `OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used simulated
immediate input. Direct3D used simulated buffered repeat through
dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `proj179-soft` | 1,849 | 42897, 63456, 4288 | 47 / 21 | 782,463 |
| `proj179-flip` | 1,849 | 42897, 63456, 4288 | 42 / 19 | 781,388 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs (197 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 179 comparisons

The external `phase2-display/proj_live_179.py` driver invokes each of
the 29 entries with 8 inputs before and after installing the hooks.
Each walk matched all 232 cases (`bad=0 diff=0`), comparing return
values (including 8-bit `AL` for `0x4A9888` and `0x4AB374`, `ret 4`
stack balance for `0x4A9888`, `0x451770`, `0x433874`, `0x433698` and
`0x4EAFF0`, and `ret 8` stack balance for `0x41E59C` and `0x477AA0`),
modified projectile/mover/burn/collision buffers, actor vtable
callbacks (`+0x04`, `+0x08` `ret 4`, `+0x0C` `ret 0`), and globals.
During `run179`, 27 external callees (`0x4C65D9`, `0x4AE6B4`,
`0x4AE940`, `0x431EC8`, `0x4E7020`, `0x4E71CC`, `0x4E71DC`, `0x4E723C`,
`0x4DF204`, `0x4E82E4`, `0x4EBFEC`, `0x4C8F38`, `0x4C8FD0`, `0x455578`,
`0x4555F0`, `0x4556F8`, `0x4722FC`, `0x48616C`, `0x43883C`, `0x472728`,
`0x451724`, `0x4672F4`, `0x426A04`, `0x426674`, `0x42649C`, `0x433814`
and `0x4AD57C`) are temporarily redirected to deterministic mocks with
full state save/restore so pre-CRT `DllMain` invocations never touch
live mission state while exercising identical paths before and after
install.

Twenty-four entries ran outside the fixtures on both walks
(`0x416F0C`, `0x41E59C`, `0x426AFC`, `0x431734`, `0x431E54`,
`0x433698`, `0x433874`, `0x437F04`, `0x438070`, `0x451624`,
`0x451A80`, `0x477AA0`, `0x48FF48`, `0x4A8B58`, `0x4A8C4C`,
`0x4A8D28`, `0x4A9888`, `0x4AB374`, `0x4B2920`, `0x4DFB18`,
`0x4EAFF0`, `0x4EB8EC`, `0x4EBA08` and `0x4EBFB4`). Five entries were
fixture-only on Mik01 (`0x45161C` `ballistic_slot_free`, `0x451760`
`homing_slot_free`, `0x451770` `homing_steer_angles`, `0x48FEE0`
`swarm_slot_free` and `0x4C5140` `vec3_normalize_q12` sphere-boundary
normalization).

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 39,047 µs software
and 38,169 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `proj179-soft` | 39,047 | -3 | 102 | 23090, 22241, 3179 |
| `proj179-flip` | 38,169 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 179

The instrumented C adapters reached 603 distinct targets across the
selected runs (884 in the static source inventory). These included 446
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 142 unresolved targets (0 outside the selected
source inventory).

During mission play **1** target remains unresolved (`0x433F70`), with
zero new unresolved targets reached during play or overall (the guarded
cluster-burst callback `0x4AD57C` was never invoked on Mik01). Overall
observed unresolved targets moved from 143 to 142 because both runs
took Mik01's 6-TPC-load randomized pre-mission branch (skipping the
optional pre-mission `0x433E9C` node, matching `worldfx174-soft` and
`worldfx174-flip`). Comparing `targets-178.csv` and `targets-179.csv`
shows all twenty-nine newly observed targets are installed: twenty-two
newly observed batch 179 sub-callees (`0x416F0C`, `0x41E59C`,
`0x426AFC`, `0x431734`, `0x431E54`, `0x433698`, `0x433874`, `0x438070`,
`0x451624`, `0x451A80`, `0x477AA0`, `0x48FF48`, `0x4A8B58`, `0x4A8C4C`,
`0x4A8D28`, `0x4AB374`, `0x4B2920`, `0x4DFB18`, `0x4EAFF0`, `0x4EB8EC`,
`0x4EBA08` and `0x4EBFB4`) plus seven previously installed routines
(`0x4385C4` `lightning_sweep`, `0x4AE940` `sound_stop_current`,
`0x4E7020` `nuke_create`, `0x4E71DC` `nuke_set_position`, `0x4E82E4`
`hierarchy_collide`, `0x4EBFEC` `world_ground_at` and post-mission
`0x4F966C` `cd_music_play`), while `0x4A9888` (`proj_env_pool_tick`,
1,849/1,849) and `0x437F04` (`ballistic_ground_test`, 43,319/43,818)
ran directly from unhooked callers. Once `0x4EAFF0`
(`part_collide_world`) is installed, `0x4CC82C` (`render_part_head`) is
also reached through its adapter (`1,849 + 7,613 = 9,462` software,
`1,849 + 7,540 = 9,389` Direct3D), and `tools/check_phase2_calls.py`
accounts for that caller alongside Batch 172's `0x4E0704`.

#### Rechecking batch 179

The ordinary DLL SHA-256 is
`9187144ecd1dc66327a47015026056372ffabb9b00afd87afd1ac44e4d819a1e`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `proj-179.json`, `targets-179.csv`
and `clip-179.json`. The build extensions are `proj_live_179.py` and
`movie_proj179.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/proj179-soft" "$driver/proj179-flip" "$lab/careRayProj179QA" --root "$lab/carePacketProj179"
python -B tools/check_phase2_calls.py "$driver/proj179-soft" "$driver/proj179-flip" "$lab/careRayProj179QA" --root "$lab/carePacketProj179" --details
python -B tools/check_mik01.py "$driver/proj179-soft" "$lab/careRayProj179QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/proj179-flip" "$lab/careRayProj179QA"
python -B tools/check_movie.py "$driver/proj179-end" "$driver/proj179-quit" "$lab/careRayProj179ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/proj179-soft" "$driver/proj179-flip" "$lab/careRayProj179QA" "$lab/phase2-display/targets-179.csv" --root "$lab/carePacketProj179"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft179 careRayProj179QA GOG 120 mik01 0 walk
python -B "$driver/play.py" repeat-flip179 careRayProj179QA DG 120 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end179 careRayProj179ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit179 careRayProj179ClipQA GOG 60 mik01 0 clipcheck-quit
```

### Units and AI squad tick

[Batch 178](replacements.md) replaces the `0x411E78` units/AI tick and
20 sub-routines (`5,501B` total plus four `<5B` trivial inline getters/setters):
squad LOD materialization and visual slot pooling, formation local/world
offsets, target acquisition, offscreen abstract movement and combat,
unmaterialized order execution, waypoint progression, mission trigger
firing, and actor/nav/squad accessors. Both selected Mik01 walks reached
Charlie, won, returned 4 and exited normally. The instrumented DLL
installed 894 hooks on a private desktop with `OW_SHADOW=0` and
`OW_CD_FINDER=gog`. Software used simulated immediate input. Direct3D
used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `units178-soft` | 1,860 | 42895, 63452, 4288 | 42 / 19 | 781,016 |
| `units178-flip` | 1,858 | 42896, 63455, 4288 | 47 / 21 | 777,101 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 178 comparisons

The external `phase2-display/units_live_178.py` driver invokes each of
the 21 entries with 8 inputs before and after installing the hooks.
Each walk matched all 168 cases (`bad=0 diff=0`), comparing return
values (including 8-bit `AL` for `0x454A34` and `ret 4` stack balance
for `0x4335E4`), modified squad/actor/visual/trigger buffers, actor
vtable callbacks (`+0x04`, `+0x08` `ret 4`, `+0x14`, `+0x28`), and
globals. During `run178`, `0x4C65D9` (`rand`), `0x453490`
(`unit_release_link`), `0x4CCB58` (`selector_parent`), `0x485B98`
(`trigger_match`), `0x484F30` (`action_run`) and `0x41427C`
(`orders_on_trigger`) are temporarily redirected to deterministic mocks
so pre-CRT `DllMain` invocations never touch live mission or actor
state while exercising identical control paths before and after
install.

All twenty-one entries ran outside the fixtures on both walks
(`0x4117E8`, `0x411808`, `0x4119C4`, `0x411B7C`, `0x411E78`, `0x41230C`,
`0x4124DC`, `0x412760`, `0x413FE0`, `0x4334B0`, `0x4335E4`, `0x436738`,
`0x436754`, `0x453464`, `0x454A34`, `0x4824B0`, `0x4824F8`, `0x48250C`,
`0x4843A8`, `0x485E2C` and `0x4860C4`), with zero fixture-only entries.

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 38,406 µs software
and 38,163 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `units178-soft` | 38,406 | -3 | 102 | 23090, 22241, 3179 |
| `units178-flip` | 38,163 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 178

The instrumented C adapters reached 575 distinct targets across the
selected runs (844 in the static source inventory). These included 417
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 143 unresolved targets (0 outside the selected
source inventory).

During mission play **1** target remains unresolved (`0x433F70`), with
zero new unresolved targets reached during play or overall. Overall
observed unresolved targets dropped from 144 to 143 as `0x4335E4`
(`formation_offset_world`, previously called from `unit_spawn_pos`
during mission load) moved from unresolved to installed. Comparing
`targets-177.csv` and `targets-178.csv` shows all twenty-six newly
observed targets are installed (zero dropped): nineteen newly observed
batch 178 sub-callees (`0x4117E8`, `0x411808`, `0x4119C4`, `0x411B7C`,
`0x41230C`, `0x4124DC`, `0x412760`, `0x413FE0`, `0x4334B0`, `0x436738`,
`0x436754`, `0x453464`, `0x454A34`, `0x4824B0`, `0x4824F8`, `0x48250C`,
`0x4843A8`, `0x485E2C` and `0x4860C4`) plus seven previously installed
routines (`0x453450` `live_unit_at`, `0x453490` `unit_release_link`,
`0x484F30` `action_run`, `0x485B98` `trigger_match`, `0x4CCB58`
`selector_parent`, `0x433B54` `impact_spawn` and `0x4DEFB0`
`node_bounce`), while `0x411E78` (`units_update_tick`) ran directly
from unhooked `0x433F70` on every frame (1,860 software / 1,858
Direct3D).

#### Rechecking batch 178

The ordinary DLL SHA-256 is
`f7a09fa5ad16ae95818fc493dd641d6862351fac1ec0ad0fc92204acfa204f75`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `units-178.json`, `targets-178.csv`
and `clip-178.json`. The build extensions are `units_live_178.py` and
`movie_units178.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/units178-soft" "$driver/units178-flip" "$lab/careRayUnits178QA" --root "$lab/carePacketUnits178"
python -B tools/check_phase2_calls.py "$driver/units178-soft" "$driver/units178-flip" "$lab/careRayUnits178QA" --root "$lab/carePacketUnits178" --details
python -B tools/check_mik01.py "$driver/units178-soft" "$lab/careRayUnits178QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/units178-flip" "$lab/careRayUnits178QA"
python -B tools/check_movie.py "$driver/units178-end" "$driver/units178-quit" "$lab/careRayUnits178ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/units178-soft" "$driver/units178-flip" "$lab/careRayUnits178QA" "$lab/phase2-display/targets-178.csv" --root "$lab/carePacketUnits178"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft178 careRayUnits178QA GOG 120 mik01 0 walk
python -B "$driver/play.py" repeat-flip178 careRayUnits178QA DG 120 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end178 careRayUnits178ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit178 careRayUnits178ClipQA GOG 60 mik01 0 clipcheck-quit
```

### Simulation sub-ticks, camera and demolition/shatter FX

[Batch 177](replacements.md) replaces 37 small and medium single-player
sub-ticks beneath `0x433F70`: frame-delta float getters, sound/voice
state leaves, powerup respawn, target overlays, door animation, patrol
movement, the camera subsystem and scripted demolition/shatter FX. Both
selected Mik01 walks reached Charlie, won, returned 4 and exited
normally. The instrumented DLL installed 873 hooks on a private desktop
with `OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used simulated
immediate input. Direct3D used simulated buffered repeat through
dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `sim177-soft` | 1,865 | 42871, 63475, 4288 | 45 / 20 | 780,585 |
| `sim177-flip` | 1,858 | 42871, 63476, 4288 | 42 / 19 | 783,241 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 177 comparisons

The external `phase2-display/sim_live_177.py` driver invokes each of
the 37 entries with 8 inputs before and after installing the hooks.
Each walk matched all 296 cases (`bad=0 diff=0`), comparing return
values (including exact IEEE-754 `st(0)` float bits for `0x4CC52C` and
`0x4CC534`, 8-bit `AL` for `0x4B6A94` and `ret 8` stack balance for
`0x4C8F38`), modified structures, mock callbacks and globals. During
`run177`, `0x4C65D9` (`rand`), `0x4AE6B4` (`sound_play`), `0x4CD044`
(`sound_stop_request`), `0x4D03CC` (`sound_device_state`), `0x431EC8`
(`particle_spawn`), `0x4CDC84` (`input_action`), `0x4C8FD0`
(`hierarchy_raycast`), `0x4DF204` (`node_command`), `0x4CC630`
(`render_part_transform`), `0x4DDB1C` (`render_hierarchy`), `0x455578`
(`net_game_active`), `0x4555D0` (`net_field8_4555d0`), `0x4555F0`
(`net_local_player`), `0x46E4C0` (`player_body`) and `0x47271C`
(`player_record`) are temporarily redirected to deterministic mocks so
pre-CRT `DllMain` invocations never touch live audio, input, render
or player state while exercising identical control paths before and
after install.

Twenty-nine of the thirty-seven entries ran outside the fixtures on
both walks (`0x4235A0`, `0x426C94`, `0x427324`, `0x427D84`, `0x436740`,
`0x438B88`, `0x46E01C`, `0x473B50`, `0x49DE00`, `0x49DF20`, `0x4A2AEC`,
`0x4A690C`, `0x4A8458`, `0x4AE940`, `0x4B5F08`, `0x4B5F18`, `0x4B5F20`,
`0x4B5F28`, `0x4C6404`, `0x4C8F38`, `0x4CC52C`, `0x4CC534`, `0x4DF1CC`,
`0x4DF6CC`, `0x4E1AF8`, `0x4E1B78`, `0x4E1BD0`, `0x4E4B08` and
`0x4E5960`). The remaining eight entries (`0x4270C4`, `0x427C28`,
`0x431E0C`, `0x433E68`, `0x466F28`, `0x4AF21C`, `0x4AF264` and
`0x4B6A94`) are gated on scripted demolition events, closing doors,
active patrol emitters or multiplayer respawn broadcasts and were
checked through the external 8-case pre/post fixtures ([handoff Item 9](handoff-vespera-2026-12-14.md#9-bring-the-phase-2-evidence-into-the-repo)) and offline Watcom tests.

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 37,771 µs software
and 37,535 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `sim177-soft` | 37,771 | -3 | 102 | 23090, 22241, 3179 |
| `sim177-flip` | 37,535 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 177

The instrumented C adapters reached 549 distinct targets across the
selected runs (820 in the static source inventory). These included 390
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 144 unresolved targets (0 outside the selected
source inventory).

During mission play **1** target remains unresolved (`0x433F70`), with
zero new unresolved targets reached during play or overall (144
unresolved observed overall, unchanged from batch 176). Comparing
`targets-176.csv` and `targets-177.csv` shows all sixteen newly
observed targets are already installed: ten newly reached batch 177
sub-callees (`0x436740`, `0x4A8458`, `0x4C6404`, `0x4C8F38`, `0x4CC534`,
`0x4DF1CC`, `0x4DF6CC`, `0x4E1B78`, `0x4E1BD0` and `0x4E5960`) plus six
previously installed routines (`0x4C52BC` `atan2_fixed`, `0x4C6324`
`angles_wrap_i16`, `0x4C63DC` `angle_wrap_i16`, `0x4C8FD0`
`hierarchy_raycast`, `0x4CC544` `frame_scale_get` and `0x4CC55C`
`frame_count_get`), while the other nineteen live batch 177 entries ran
from unhooked callers and three intermittent installed targets observed
in batch 176 (`0x433B54` `impact_spawn`, `0x4DEFB0` `node_bounce` and
post-mission `0x4F966C` `cd_music_play`) did not trigger in this pair.

#### Rechecking batch 177

The ordinary DLL SHA-256 is
`a9759e237640384fda021fed139e90432524c5e90a2fd907583f78d7a6b948ca`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `sim-177.json`, `targets-177.csv`
and `clip-177.json`. The build extensions are `sim_live_177.py` and
`movie_sim177.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/sim177-soft" "$driver/sim177-flip" "$lab/careRaySim177QA" --root "$lab/carePacketSim177"
python -B tools/check_phase2_calls.py "$driver/sim177-soft" "$driver/sim177-flip" "$lab/careRaySim177QA" --root "$lab/carePacketSim177" --details
python -B tools/check_mik01.py "$driver/sim177-soft" "$lab/careRaySim177QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/sim177-flip" "$lab/careRaySim177QA"
python -B tools/check_movie.py "$driver/sim177-end" "$driver/sim177-quit" "$lab/careRaySim177ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/sim177-soft" "$driver/sim177-flip" "$lab/careRaySim177QA" "$lab/phase2-display/targets-177.csv" --root "$lab/carePacketSim177"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft177 careRaySim177QA GOG 110 mik01 0 walk
python -B "$driver/play.py" repeat-flip177 careRaySim177QA DG 110 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end177 careRaySim177ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit177 careRaySim177ClipQA GOG 60 mik01 0 clipcheck-quit
```

### Audio event, ambient and music loops

[Batch 176](replacements.md) replaces 29 audio-loop, music-state,
QMixer stream, CD-audio MCI, Windows mixer and CRT routines, closing all
three remaining audio loops (`0x4AF288`, `0x4B3BA0` and `0x4B5008`) and
their transitive callees. Both selected Mik01 walks reached Charlie,
won, returned 4 and exited normally. The instrumented DLL installed 836
hooks on a private desktop with `OW_SHADOW=0` and `OW_CD_FINDER=gog`.
Software used simulated immediate input. Direct3D used simulated
buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `audio176-soft` | 1,858 | 42894, 63455, 4288 | 47 / 21 | 766,342 |
| `audio176-flip` | 1,860 | 42898, 63459, 4288 | 41 / 18 | 777,471 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 176 comparisons

The external `phase2-display/audio_live_176.py` driver invokes each of
the 29 entries with 8 inputs before and after installing the hooks.
Each walk matched all 232 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. During
`run176`, `0x4C65D9` (`rand`), `0x4AE6B4` (`sound_play`), `0x4CD044`
(`sound_stop_request`), `0x4CD1D4` (`sound_request_reset`), `0x4D03CC`
(`sound_device_state`), `0x4F86C4` (`cd_audio_command`), `0x4F96A0`
(`cd_music_stop`), `0x5023B0` (`msgbox_show`) and 14 Win32/QMixer IAT
slots (`0x14106A8` `QueryPerformanceCounter`, `0x141056C`
`timeGetTime`, `0x1410540` `mciSendCommandA`, `0x1410524`
`auxGetNumDevs`, `0x1410554` `mixerGetLineInfoA`, `0x1410550`
`mixerGetLineControlsA`, `0x141055C` `mixerSetControlDetails` and
`0x141091C`/`0x1410928`/`0x141092C`/`0x1410930`/`0x1410948`/`0x1410970`/
`0x1410978` QMixer functions) are temporarily redirected to
deterministic mocks so pre-CRT `DllMain` invocations never touch live
audio hardware, MCI handles or wall-clock timers while exercising
identical control paths before and after install. Caller-saved scratch
register `EDX` clobbered by original `0x4F84F8`, `0x4F8654`, `0x4F966C`,
`0x4F96B4` and `0x513A7C` is zeroed in the comparison snapshot, and
`0x4FF604` tone-control error injection skips the three `0x4FFC50`
calls so original `0x4FFC50` never forwards uninitialized stack fields.

Seventeen entries ran outside the fixtures on both walks (`0x4AF288`,
`0x4B29F8`, `0x4B380C`, `0x4B3BA0`, `0x4B4A24`, `0x4B5008`, `0x4CC564`,
`0x4D288C`, `0x4D2D78`, `0x4F8478`, `0x4F84F8`, `0x4F8654`, `0x4F966C`,
`0x4F96B4`, `0x4FF408`, `0x4FF604` and `0x4FFC50`), and `0x4B5C9C`
(`cd_track_play_segment`) also ran once live on the Direct3D walk. The
remaining eleven entries (`0x426958`, `0x4B24D0`, `0x4B2740`, `0x4B4DFC`,
`0x4D24E0`, `0x4D2694`, `0x4D2770`, `0x4D2B3C`, `0x4D2CAC`, `0x4F968C`
and `0x513A7C`) are gated on other missions, active QMixer music/ambient
streams, pause menu or CD-mixer aux fallback and were checked through
the external 8-case pre/post fixtures ([handoff Item 9](handoff-vespera-2026-12-14.md#9-bring-the-phase-2-evidence-into-the-repo)) and offline Watcom tests.

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 40,219 µs software
and 37,982 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `audio176-soft` | 40,219 | -3 | 102 | 23090, 22241, 3179 |
| `audio176-flip` | 37,982 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 176

The instrumented C adapters reached 536 distinct targets across the
selected runs (796 in the static source inventory). These included 377
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 144 unresolved targets (0 outside the selected
source inventory).

During mission play **1** target remains unresolved, down from 4
(`0x433F70`). Comparing `targets-175.csv` and `targets-176.csv`
accounts for all three audio loops removed from mission play
(`0x4AF288`, `0x4B3BA0` and `0x4B5008`) plus pre/post-mission
`0x4D288C`, with zero new unresolved targets reached during play or
overall (144 unresolved observed overall, down from 148). All fourteen
newly observed targets are already installed: twelve newly reached
batch 176 sub-callees (`0x4B380C`, `0x4B4A24`, `0x4CC564`, `0x4D2D78`,
`0x4F8478`, `0x4F84F8`, `0x4F8654`, `0x4F966C`, `0x4F96B4`, `0x4FF408`,
`0x4FF604` and `0x4FFC50`) plus two previously installed routines
(`0x47AC64` `hud_set_redraw_5299d0` and `0x4C68B8` `vec3_distance`),
while `0x4B29F8` (`music_cue_set`) and Direct3D `0x4B5C9C`
(`cd_track_play_segment`) ran from unhooked callers.

#### Rechecking batch 176

The ordinary DLL SHA-256 is
`22508b748db02134bd9d80e698e840bfa8be07ab1c12c8817e2634607dc1b85b`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `audio-176.json`, `targets-176.csv`
and `clip-176.json`. The build extensions are `audio_live_176.py` and
`movie_audio176.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/audio176-soft" "$driver/audio176-flip" "$lab/careRayAudio176QA" --root "$lab/carePacketAudio176"
python -B tools/check_phase2_calls.py "$driver/audio176-soft" "$driver/audio176-flip" "$lab/careRayAudio176QA" --root "$lab/carePacketAudio176" --details
python -B tools/check_mik01.py "$driver/audio176-soft" "$lab/careRayAudio176QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/audio176-flip" "$lab/careRayAudio176QA"
python -B tools/check_movie.py "$driver/audio176-end" "$driver/audio176-quit" "$lab/careRayAudio176ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/audio176-soft" "$driver/audio176-flip" "$lab/careRayAudio176QA" "$lab/phase2-display/targets-176.csv" --root "$lab/carePacketAudio176"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft176 careRayAudio176QA GOG 110 mik01 0 walk
python -B "$driver/play.py" repeat-flip176 careRayAudio176QA DG 110 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end176 careRayAudio176ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit176 careRayAudio176ClipQA GOG 60 mik01 0 clipcheck-quit
```

### HUD inner loop, widgets, radar and scoreboard

[Batch 175](replacements.md) replaces 28 HUD inner-loop, widget,
radar, 2D line-clipping, text-style, scoreboard and math-helper
routines. Both selected Mik01 walks reached Charlie, won, returned 4
and exited normally. The instrumented DLL installed 807 hooks on a
private desktop with `OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software
used simulated immediate input. Direct3D used simulated buffered repeat
through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `hud175-soft` | 1,849 | 42897, 63456, 4288 | 41 / 18 | 789,516 |
| `hud175-flip` | 1,849 | 42897, 63456, 4288 | 47 / 21 | 767,613 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs (197 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 175 comparisons

The external `phase2-display/hud_live_175.py` driver invokes each of
the 28 entries with 8 inputs before and after installing the hooks.
Each walk matched all 224 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. During
`run175`, `0x4C65D9` (`rand`), `0x4EFA68`/`0x4EFA7C` (`surface_get_dc`/
`surface_release_dc`), `0x4F32C4` (`packet_draw`), `0x4ECE34`
(`text_draw`), `0x4ED364` (`text_draw_box`), `0x4D9BB4`
(`string_load`) and three Win32 IAT slots (`0x1410218`
`GetTextExtentPoint32A`, `0x141056C` `timeGetTime` and `0x1410200`
`DeleteObject`) are temporarily redirected to deterministic mocks so
pre-CRT `DllMain` invocations never touch live DirectDraw surfaces, GDI
DCs or wall-clock timers while exercising identical control paths
before and after install.

Twenty-six of the twenty-eight entries ran outside the fixtures on both
walks (`0x43B270`, `0x43B944`, `0x43D874`, `0x43D9D8`, `0x43DC14`,
`0x43DF34`, `0x43DFE8`, `0x43E0EC`, `0x43E1F4`, `0x43E30C`, `0x43E644`,
`0x43E6D0`, `0x43EE14`, `0x43F438`, `0x43F878`, `0x441754`, `0x441E48`,
`0x442030`, `0x4424E0`, `0x47AC64`, `0x4C5230`, `0x4ECB40`, `0x4ECBD8`,
`0x4ED820`, `0x4ED8B4` and `0x4ED8C0`). The remaining two entries
(`0x4375AC` `hud_help_close` and `0x4CC524` `fps_get_4cc524`) are gated
on closing the help overlay or enabling FPS-cheat flag `0xC` and were
checked through the external 8-case pre/post fixtures ([handoff Item 9](handoff-vespera-2026-12-14.md#9-bring-the-phase-2-evidence-into-the-repo)) and offline Watcom tests.

Both runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 37,772 µs software
and 38,066 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `hud175-soft` | 37,772 | -3 | 102 | 23090, 22241, 3179 |
| `hud175-flip` | 38,066 | -3 | 102 | 23090, 22241, 3179 |

#### Measured dependencies after batch 175

The instrumented C adapters reached 522 distinct targets across the
selected runs (773 in the static source inventory). These included 359
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 148 unresolved targets (0 outside the selected
source inventory).

During mission play **4** targets remain unresolved, down from 8
(`0x433F70`, `0x4AF288`, `0x4B3BA0` and `0x4B5008`). Comparing
`targets-174.csv` and `targets-175.csv` accounts for all four HUD inner
entries removed from mission play (`0x441754`, `0x441E48`, `0x442030`
and `0x4424E0`) plus pre-mission `0x4ED8B4`, with zero new unresolved
targets reached during play (pre-mission `0x433E9C` triggered once
before mission start in both walks, yielding 148 unresolved observed
overall). Twenty-two of the twenty-three newly observed targets are
already installed: 18 newly reached batch 175 sub-callees (`0x43B270`,
`0x43B944`, `0x43D9D8`, `0x43DC14`, `0x43DF34`, `0x43E0EC`, `0x43E1F4`,
`0x43E30C`, `0x43E644`, `0x43E6D0`, `0x43EE14`, `0x43F438`, `0x43F878`,
`0x4C5230`, `0x4ECB40`, `0x4ECBD8`, `0x4ED820` and `0x4ED8C0`) plus
four previously installed routines (`0x420254` `action_flag_get`,
`0x433B54` `impact_spawn`, `0x4556F8` `net_mode` and `0x4C51C4`
`sin_4c51c4`), while `0x43D874` and `0x43DFE8` ran via indirect vtable
calls (`+0xC`) and `0x47AC64` ran from unhooked pre-mission setup.

#### Rechecking batch 175

The ordinary DLL SHA-256 is
`db835d142e0fa2af004a0275e18ae36ab85914d7877806845d9baf44bb5ecc85`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `hud-175.json`, `targets-175.csv`
and `clip-175.json`. The build extensions are `hud_live_175.py` and
`movie_hud175.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/hud175-soft" "$driver/hud175-flip" "$lab/careRayHud175QA" --root "$lab/carePacketHud175"
python -B tools/check_phase2_calls.py "$driver/hud175-soft" "$driver/hud175-flip" "$lab/careRayHud175QA" --root "$lab/carePacketHud175" --details
python -B tools/check_mik01.py "$driver/hud175-soft" "$lab/careRayHud175QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/hud175-flip" "$lab/careRayHud175QA"
python -B tools/check_movie.py "$driver/hud175-end" "$driver/hud175-quit" "$lab/careRayHud175ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/hud175-soft" "$driver/hud175-flip" "$lab/careRayHud175QA" "$lab/phase2-display/targets-175.csv" --root "$lab/carePacketHud175"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft175 careRayHud175QA GOG 110 mik01 0 walk
python -B "$driver/play.py" repeat-flip175 careRayHud175QA DG 110 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end175 careRayHud175ClipQA GOG 60 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit175 careRayHud175ClipQA GOG 60 mik01 0 clipcheck-quit
```

### World-FX, health bars, beacon reticle and sky geometry

[Batch 174](replacements.md) replaces 15 world-FX, 3D health-bar,
beacon-reticle, line-clipping and sky-geometry routines. Both selected
Mik01 walks reached Charlie, won, returned 4 and exited normally. The
instrumented DLL installed 779 hooks on a private desktop with
`OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used simulated immediate
input. Direct3D used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `worldfx174b-soft` | 1,859 | 42866, 63473, 4288 | 50 / 22 | 778,232 |
| `worldfx174-flip` | 1,856 | 42896, 63459, 4288 | 44 / 20 | 786,519 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs (197 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 174 comparisons

The external `phase2-display/worldfx_live_174.py` driver invokes each
of the 15 entries with 8 inputs before and after installing the hooks.
Each walk matched all 120 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. During
`run174`, `0x4C65D9` (`rand`) is redirected to a deterministic LCG mock
so pre-CRT `DllMain` invocations never dereference uninitialized Watcom
thread data while still exercising identical pseudo-random sequences
before and after install. Terminal packet and particle sinks
(`0x4D4E18`, `0x4F32C4`, `0x431EC8`, `0x4D638C`, `0x4D7950`) are mocked
to hash all defined fields and render state without touching live
DirectDraw surfaces or bucket memory. For `0x4A9F34`
(`fx_draw_dispatch`) and `0x4391C4` (`clip_point_to_rect`), the harness
masks `EAX & 0xFF` to match their 8-bit `AL` return contracts; caller-saved
scratch registers clobbered by original `0x4391C4` (`EDX`/`EBX`/`ECX`),
`0x490160` (`EDX`) and `0x4ADA44` (`EDX`/`EBX`/`ECX`) are zeroed in the
comparison snapshot.

All fifteen entries ran outside the fixtures on both walks (`0x417028`,
`0x41D750`, `0x437C10`, `0x438324`, `0x438D54`, `0x4391C4`, `0x4392F8`,
`0x448C10`, `0x4879E4`, `0x490160`, `0x4A9F34`, `0x4AD9E0`, `0x4ADA44`,
`0x4D85C0` and `0x4E427C`).

Both selected runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 39,418 µs software
and 38,021 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing). One earlier
software walk (`worldfx174-soft`, retained in
`worldfx-history-174.json`) experienced QPC host-load jitter on frame 2
(51,025 µs, displacement −4, `ticks=3`), landed at `clearance = -11`
(saved 3,187, smoothed 3,188), passed frame 51 at `23092, 22241, 3181`
(`ticks=103`), and won normally (`42867, 63471, 4288`, 40 / 18,
`WORLDFXTEST174 bad=0 diff=0`).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `worldfx174b-soft` | 39,418 | -3 | 102 | 23090, 22241, 3179 |
| `worldfx174-flip` | 38,021 | -3 | 102 | 23090, 22241, 3179 |
| `worldfx174-soft` | 51,025 | -4 | 103 | 23092, 22241, 3181 |

#### Measured dependencies after batch 174

The instrumented C adapters reached 499 distinct targets across the
selected runs (737 in the static source inventory). These included 332
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 152 unresolved targets (0 outside the selected
source inventory).

During mission play **8** targets remain unresolved, down from 11
(breaking into single digits). Comparing `targets-173.csv` and
`targets-174.csv` accounts for all three removed from mission play
(`0x438D54`, `0x4A9F34` and `0x4E427C`), with zero new unresolved
targets observed anywhere (pre-mission `0x433E9C` also did not trigger
in the selected runs, reducing unresolved observed targets from 156 to
152). All 14 newly observed targets are already installed: the 12 newly
reached batch 174 sub-callees (`0x417028`, `0x41D750`, `0x437C10`,
`0x438324`, `0x4391C4`, `0x4392F8`, `0x448C10`, `0x4879E4`, `0x490160`,
`0x4AD9E0`, `0x4ADA44` and `0x4D85C0`) plus two previously installed
routines (`0x431EC8` `particle_spawn` reached from `fx_stream_spawn`,
and `0x4DEFB0` `node_bounce`), while `0x433B54` (`impact_spawn`) and
pre-mission `0x433E9C` did not trigger in the selected walks.

#### Rechecking batch 174

The ordinary DLL SHA-256 is
`1db587dee7b3a450bff2496be915594eb827a6c148ca0884e2c7f789bcd0fa8e`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `worldfx-174.json`,
`targets-174.csv`, `worldfx-history-174.json` and `clip-174.json`.
The build extensions are `worldfx_live_174.py` and `movie_worldfx174.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/worldfx174b-soft" "$driver/worldfx174-flip" "$lab/careRayWorldFX174QA" --root "$lab/carePacketWorldFX174"
python -B tools/check_phase2_calls.py "$driver/worldfx174b-soft" "$driver/worldfx174-flip" "$lab/careRayWorldFX174QA" --root "$lab/carePacketWorldFX174" --details
python -B tools/check_mik01.py "$driver/worldfx174b-soft" "$lab/careRayWorldFX174QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/worldfx174-flip" "$lab/careRayWorldFX174QA"
python -B tools/check_movie.py "$driver/worldfx174-end" "$driver/worldfx174-quit" "$lab/careRayWorldFX174ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/worldfx174b-soft" "$driver/worldfx174-flip" "$lab/careRayWorldFX174QA" "$lab/phase2-display/targets-174.csv" --root "$lab/carePacketWorldFX174"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft174 careRayWorldFX174QA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip174 careRayWorldFX174QA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end174 careRayWorldFX174ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit174 careRayWorldFX174ClipQA GOG 25 mik01 0 clipcheck-quit
```

### View setup, pause menu and particles

[Batch 173](replacements.md) replaces 11 view-transform/setup, pause-menu
and particle-draw routines. Both selected Mik01 walks reached Charlie,
won, returned 4 and exited normally. The instrumented DLL installed 764
hooks on a private desktop with `OW_SHADOW=0` and `OW_CD_FINDER=gog`.
Software used simulated immediate input. Direct3D used simulated
buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `viewmenu173c-soft` | 1,850 | 42898, 63460, 4288 | 47 / 21 | 779,248 |
| `viewmenu173b-flip` | 1,850 | 42897, 63458, 4288 | 46 / 20 | 777,891 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 173 comparisons

The external `phase2-display/viewmenu_live_173b.py` driver invokes each
of the 11 entries with 8 inputs before and after installing the hooks.
Each walk matched all 88 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. For
`0x4DD0DC` (`input_consume_key`), the original routine leaves the key
byte in `AH` while returning `0/1` in `AL`, so the harness masks
`EAX & 0xFF`. For `0x4320C0` (`particles_draw`), the harness intercepts
`0x4D4E18` (`sprite_bounds`) to hash every defined field of each
emitted sprite packet (header, vectors, alpha/mode flags, RGB, UVs and
texture ID) without comparing uninitialized stack padding from the
original `0x74`-byte local buffer. For `0x4E0D04`
(`view_frustum_init_4e0d04`), `ow_view_frustum_init_4e0d04` forces the
32-bit `float` rounding boundary on `trig_f[0]` (`0x12D7340`) before
`tan`/`cos`/`sin` to match original `0x4E0E5E`/`0x4E0E70` bit-for-bit
across `views`, `trig_f[0..5]` and `trig_q12[0..3]`.

All eleven entries ran outside the fixtures on both walks (`0x4320C0`,
`0x46C698`, `0x46CC74`, `0x46CFF4`, `0x4C56B0`, `0x4C576C`, `0x4DD0DC`,
`0x4E0D04`, `0x4E11B0`, `0x4E1498` and `0x4E1750`).

Both selected runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 37,916 µs software
and 37,633 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing). One earlier
software walk (`viewmenu173b-soft`, retained in
`viewmenu-history-173.json`) experienced QPC host-load jitter on frame 2
(60,491 µs, displacement −4, `ticks=4`) and frames 4/6/7/9 (42.3–48.6 ms),
landed at `clearance = -35` (saved 3,180, smoothed 3,181), passed
frame 51 at `23089, 22244, 3179` (`ticks=108`), and won normally
(`42872, 63476, 4288`, 39 / 17, `VIEWMENUTEST173 bad=0 diff=0`).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `viewmenu173c-soft` | 37,916 | -3 | 102 | 23090, 22241, 3179 |
| `viewmenu173b-flip` | 37,633 | -3 | 102 | 23090, 22241, 3179 |
| `viewmenu173b-soft` | 60,491 | -4 | 108 | 23089, 22244, 3179 |

#### Measured dependencies after batch 173

The instrumented C adapters reached 487 distinct targets across the
selected runs (725 in the static source inventory). These included 316
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 156 unresolved targets (0 outside the selected
source inventory).

During mission play **11** targets remain unresolved, down from 17.
Comparing `targets-172.csv` and `targets-173.csv` accounts for all six
removed from mission play (`0x4320C0`, `0x46C698`, `0x46CC74`,
`0x46CFF4`, `0x4E1498` and `0x4E1750`) plus pre-mission `0x4E11B0`
(`view_zoom_4e11b0`, reducing unresolved observed targets from 163 to
156), with zero new unresolved targets observed anywhere. All eight
newly observed targets are already installed: the four newly reached
batch 173 callees (`0x4C56B0`, `0x4C576C`, `0x4DD0DC` and `0x4E0D04`)
plus four previously installed routines (`0x433B54` `impact_spawn`,
`0x4C66F8` `mat3_mul_vec_clone`, `0x4CC988` `part_alloc` and `0x4F9B24`
`sw_view_setup`) now reached from the new C adapters (while `0x4DEFB0`
`node_bounce` did not trigger in the selected walks).

#### Rechecking batch 173

The ordinary DLL SHA-256 is
`41a0b7fa68c302f13d8a134f54458f363d751aa7a27dd2ff15c87cce9c11d183`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `viewmenu-173.json`,
`targets-173.csv`, `viewmenu-history-173.json` and `clip-173.json`.
The build extensions are `viewmenu_live_173b.py` and `movie_viewmenu173b.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/viewmenu173c-soft" "$driver/viewmenu173b-flip" "$lab/careRayViewMenu173QAB" --root "$lab/carePacketViewMenu173"
python -B tools/check_phase2_calls.py "$driver/viewmenu173c-soft" "$driver/viewmenu173b-flip" "$lab/careRayViewMenu173QAB" --root "$lab/carePacketViewMenu173" --details
python -B tools/check_mik01.py "$driver/viewmenu173c-soft" "$lab/careRayViewMenu173QAB" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/viewmenu173b-flip" "$lab/careRayViewMenu173QAB"
python -B tools/check_movie.py "$driver/viewmenu173b-end" "$driver/viewmenu173b-quit" "$lab/careRayViewMenu173ClipQAB" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/viewmenu173c-soft" "$driver/viewmenu173b-flip" "$lab/careRayViewMenu173QAB" "$lab/phase2-display/targets-173.csv" --root "$lab/carePacketViewMenu173"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft173 careRayViewMenu173QAB GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip173 careRayViewMenu173QAB DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end173 careRayViewMenu173ClipQAB GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit173 careRayViewMenu173ClipQAB GOG 25 mik01 0 clipcheck-quit
```

### Mission HUD, camera, particles, pickups and hotkeys

[Batch 172](replacements.md) replaces 21 mission-loop HUD, camera,
reticle, message, particle, pickup, hotkey, text-draw, view-getter,
file-size and wave-search routines. Both selected Mik01 walks reached
Charlie, won, returned 4 and exited normally. The instrumented DLL
installed 753 hooks on a private desktop with `OW_SHADOW=0` and
`OW_CD_FINDER=gog`. Software used simulated immediate input. Direct3D
used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `mission172b-soft` | 1,845 | 42896, 63460, 4288 | 47 / 21 | 778,510 |
| `mission172c-flip` | 1,860 | 42895, 63452, 4288 | 47 / 21 | 783,708 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 172 comparisons

The external `phase2-display/mission_live_172b.py` driver invokes each
of the 21 entries with 8 inputs before and after installing the hooks.
Each walk matched all 168 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. For
`0x441614` (`hud_msg_set`), the original routine leaves `EDX` clobbered
by Win32 `lstrcpyA` whereas `reg_thunk` preserves `EDX`, so the harness
masks `EDX` while comparing `EAX` and the full output buffer hash.

Twenty entries ran outside the fixtures on both walks (`0x431F88`,
`0x437238`, `0x43DABC`, `0x441614`, `0x442644`, `0x46E184`, `0x46E714`,
`0x4740E4`, `0x474354`, `0x474CC0`, `0x4ADB58`, `0x4ADFF4`, `0x4CE674`,
`0x4D363C`, `0x4E0610`, `0x4E0630`, `0x4E06D4`, `0x4E1C8C`, `0x4E71CC`
and `0x4ECE34`). One entry — `binding_key_code` (`0x4F36FC`) — has
direct comparison and offline C test evidence only on Mik01.

Both selected runs matched the nominal opening frame-51 coordinate
`23090, 22241, 3179` (`ticks=102`, frame 2 elapsed 37,808 µs software
and 38,039 µs Direct3D, displacement −3, Z 3709, landing at
`clearance = -11` with `+9` push and `+1` smoothing). One earlier
Direct3D walk (`mission172b-flip`, retained in `mission-history-172.json`)
experienced frames 8–9 QPC timing jitter (37.7–40.8 ms), landed at
`clearance = -19` (saved 3,183, smoothed 3,184), passed frame 51 at
`23094, 22242, 3177` (`ticks=102`), and won normally
(`42868, 63480, 4288`, 40 / 18, `MISSIONTEST172 bad=0 diff=0`).

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `mission172b-soft` | 37,808 | -3 | 102 | 23090, 22241, 3179 |
| `mission172c-flip` | 38,039 | -3 | 102 | 23090, 22241, 3179 |
| `mission172b-flip` | 38,907 | -3 | 102 | 23094, 22242, 3177 |

#### Measured dependencies after batch 172

The instrumented C adapters reached 480 distinct targets across the
selected runs (716 in the static source inventory). These included 302
installed replacements, four imports, the retained GOG CD stub, ten
mapped originals and 163 unresolved targets (0 outside the selected
source inventory).

During mission play **17** targets remain unresolved, down from 27.
Comparing `targets-171.csv` and `targets-172.csv` accounts for all ten
removed from mission play (`0x431F88`, `0x437238`, `0x442644`,
`0x46E184`, `0x46E714`, `0x4740E4`, `0x474354`, `0x474CC0`, `0x4CE674`
and `0x4D363C`), with zero new unresolved targets observed anywhere.
All 15 newly observed targets are already installed: the ten paired
batch 172 callees (`0x43DABC`, `0x441614`, `0x4ADB58`, `0x4ADFF4`,
`0x4E0610`, `0x4E0630`, `0x4E06D4`, `0x4E1C8C`, `0x4E71CC` and
`0x4ECE34`) plus five previously installed routines (`0x4CE158`
`file_open`, `0x4CEC10` `path_join`, `0x4CEF20` `strcmp`, `0x4E723C`
`nuke_set_level` and `0x5000D6` `strncpy`) now reached from the new C
adapters. Installing `hud_reticle` (`0x4ADB58`) and
`player_hud_message_push` (`0x4740E4`) also adds nested `view_words`
(`0x4E0704`) adapter calls during mission play (`5,540` software and
`5,585` Direct3D, checked by `tools/check_phase2_calls.py`).

#### Rechecking batch 172

The ordinary DLL SHA-256 is
`e19e0242d7c07bbbd91c933b24230d9f47f7c5693a8fbf79352de95a84ec9f3f`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `mission-172.json`,
`targets-172.csv`, `mission-history-172.json` and `clip-172.json`.
The build extensions are `mission_live_172b.py` and `movie_mission172.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/mission172b-soft" "$driver/mission172c-flip" "$lab/careRayMission172QAB" --root "$lab/carePacketMission172"
python -B tools/check_phase2_calls.py "$driver/mission172b-soft" "$driver/mission172c-flip" "$lab/careRayMission172QAB" --root "$lab/carePacketMission172" --details
python -B tools/check_mik01.py "$driver/mission172b-soft" "$lab/careRayMission172QAB" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/mission172c-flip" "$lab/careRayMission172QAB"
python -B tools/check_movie.py "$driver/mission172-end" "$driver/mission172-quit" "$lab/careRayMission172ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/mission172b-soft" "$driver/mission172c-flip" "$lab/careRayMission172QAB" "$lab/phase2-display/targets-172.csv" --root "$lab/carePacketMission172"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft172 careRayMission172QAB GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip172 careRayMission172QAB DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end172 careRayMission172ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit172 careRayMission172ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Mission cleanup, pause menu init and landing resolution

[Batch 171](replacements.md) replaces 15 cleanup, pause-menu, scrollbar,
sound, CD-audio and display routines. Both selected Mik01 walks reached
Charlie, won, returned 4 and exited normally. The instrumented DLL
installed 732 hooks on a private desktop with `OW_SHADOW=0` and
`OW_CD_FINDER=gog`. Software used simulated immediate input. Direct3D
used simulated buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `cleanup171d-soft` | 1,858 | 42871, 63476, 4288 | 47 / 21 | 775,443 |
| `cleanup171b-flip` | 1,856 | 42898, 63462, 4288 | 44 / 20 | 769,289 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
307 successful general lock/unlock pairs (204 with explicit selectors).
Movie playback completed with 11 commands and early quit with 10.
Physical input, whole-frame parity, audible playback and live
multiplayer remain unverified.

#### Batch 171 comparisons

The external `phase2-display/cleanup_live_171b.py` driver invokes each
of the 15 entries with 8 inputs before and after installing the hooks.
Each walk matched all 120 cases (`bad=0 diff=0`), comparing return
registers, modified structures, mock callbacks and globals. For
`0x46BE14` (`mission_menu_init`) the driver temporarily maps `owres.dll`
as a datafile into `0x12B20F8` so `LoadStringA` resolves real resource
strings on both sides, then restores the handle and globals.

Twelve entries ran outside the fixtures on both walks (`0x44A708`,
`0x453408`, `0x46BE14`, `0x4A31D8`, `0x4B59D0`, `0x4B629C`, `0x4D03D4`,
`0x4ED7C0`, `0x4EED00`, `0x4F84A8`, `0x4F86C4` and `0x4F96A0`). Three
entries — `listview_scrollbar_setup` (`0x44DF2C`), `control_pictures_dtor`
(`0x490A90`) and `sound_deactivate` (`0x4D0488`) — have direct comparison
and offline C test evidence only on Mik01. In `ow_textbox_dtor`
(`0x4A31D8`), original `0x4A3209` checks only `owner != 0` before
dereferencing `[record+0x374]->+0x34`; the C replacement adds a defensive
null check on the picture pointer, exercised in
[the UI tests](../src/hook/test_spt.c) without sending a null picture
with a non-null owner to the original game.

#### Landing contact resolution

The open [landing question](#landing-measurements) from batch 170 is
closed. Replaying `structs/mik01.dpc` directly against all 306 opening
frames across six saved traces (`ui170-soft`, `ui170b-flip`, `ui170-flip`,
`rules169-soft`, `rules169b-soft`, `rules169-flip`) reproduced every
frame with zero mismatches. All hooked routines on the path match
original `outwars.exe`; the `+9` push and frame-51 shifts are
deterministic original engine physics.

In `mik01.dpc`, heightfield node `0x7B074` sits under an opcode-12 scale
node with `shift = 3` (versus header `base_shift = 5`), giving a shift
delta of −2 (`>> 2` into heightfield coordinates, `<< 2` back to world
units). On frame 21 at `(23072, 22240, 3179)`, player feet mover 4
`(0, 0, -96)` from `0x431A60` queries `(5768, 5560, 770)` against cell
`(15, 2)` triangle 1 plane `(2220, 634, 3383), D = -4625` (~34.3° slope),
giving `depth_hf = -3` and world depth `wdepth = +12`. Contact routine
`0x42F8E0` first raycasts the floor at `0x431052` (`3339 - 245 = 3094`,
`clearance = -11`) and then adds slot 4's push from `0x431734`:
`((2220*12)>>12, (634*12)>>12, (3383*12)>>12) = (+6, +1, +9)`, raising Z
from 3,179 to saved 3,188 before `0x4C650C` smooths +1 to 3,189.

While grounded (`vz = 0`), `0x42B3A2` steps Z down −1 per frame across
`Z % 4 == 3` boundaries (`depth_hf = -1`, `wdepth = +4`), triggering
`(+2, 0, +3)` slot-4 pushes. Early QPC timing spikes shift the landing
bucket and advance that ratchet: `ui170-flip` exits frame 21 at
`(23078, 22241, 3188)` — the exact frame-23 state of `ui170-soft` — and
reaches `23092, 22241, 3181` one ratchet frame ahead, while
`rules169-soft` reaches `23097, 22243, 3172`. Two earlier batch 171
software runs under host CPU load (`cleanup171b-soft` and
`cleanup171c-soft`, retained in `cleanup-history-171.json`) experienced
frames 2–9 QPC spikes of 43–51 ms, landed at `clearance = -23`
(`depth_hf = -5`, `wdepth = +20`, `+16` Z push) and won normally while
missing the nominal frame-51 coordinate. On idle CPU, both selected runs
matched `23090, 22241, 3179`.

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `cleanup171d-soft` | 37,967 | -3 | 102 | 23090, 22241, 3179 |
| `cleanup171b-flip` | 39,633 | -3 | 102 | 23090, 22241, 3179 |
| `cleanup171b-soft` | 43,356 | -3 | 106 | 23096, 22243, 3176 |
| `cleanup171c-soft` | 48,949 | -3 | 105 | 23096, 22243, 3175 |

`0x42F8E0` itself (7,404 bytes, 39 direct callees, 11 indirect calls) is
not among the unresolved mission-active targets in `targets-171.csv` and
is deferred in favor of the remaining mission-active targets.

#### Measured dependencies after batch 171

The instrumented C adapters reached 465 distinct targets across the
selected runs. These included 277 installed replacements, four imports,
the retained GOG CD stub, ten mapped originals and 173 unresolved
targets (0 outside the selected source inventory).

During mission play **27** targets remain unresolved, down from 33.
Comparing `targets-170.csv` and `targets-171.csv` accounts for all six
removed from mission play (`0x44A708`, `0x453408`, `0x46BE14`,
`0x4A31D8`, `0x4B59D0` and `0x4D03D4`). Two previously before-mission
unresolved targets (`0x4ED7C0` and `0x4EED00`) also moved to installed,
while two unresolved targets were observed outside mission play:
`0x433E9C` before Direct3D mission start and `0x4F804C` from
`ow_cd_audio_command` before and after mission play.

#### Rechecking batch 171

The ordinary DLL SHA-256 is
`ab0c333395a86f5acaf9027234394a96f6f44cfde03907365c57ebe04e589dc5`.
All 19 Watcom suites passed with zero warnings. The external lab's
`phase2-display` directory contains `cleanup-171.json`,
`targets-171.csv`, `cleanup-history-171.json` and `clip-171.json`.
The build extensions are `cleanup_live_171b.py` and `movie_cleanup171.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/cleanup171d-soft" "$driver/cleanup171b-flip" "$lab/careRayCleanup171QAB" --root "$lab/carePacketCleanup171"
python -B tools/check_phase2_calls.py "$driver/cleanup171d-soft" "$driver/cleanup171b-flip" "$lab/careRayCleanup171QAB" --root "$lab/carePacketCleanup171" --details
python -B tools/check_mik01.py "$driver/cleanup171d-soft" "$lab/careRayCleanup171QAB" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/cleanup171b-flip" "$lab/careRayCleanup171QAB"
python -B tools/check_movie.py "$driver/cleanup171-end" "$driver/cleanup171-quit" "$lab/careRayCleanup171ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/cleanup171d-soft" "$driver/cleanup171b-flip" "$lab/careRayCleanup171QAB" "$lab/phase2-display/targets-171.csv" --root "$lab/carePacketCleanup171"
```

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft171 careRayCleanup171QAB GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip171 careRayCleanup171QAB DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end171 careRayCleanup171ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit171 careRayCleanup171ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Briefing controls and landing

[Batch 170](replacements.md) replaces six listbox routines and four
other UI routines. Both selected Mik01 walks reached Charlie, won,
returned 4 and exited normally. The instrumented DLL installed 717
hooks on a private desktop with `OW_SHADOW=0` and `OW_CD_FINDER=gog`.
Software used simulated immediate input. Direct3D used simulated
buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets |
| --- | ---: | --- | --- | ---: |
| `ui170-soft` | 1,852 | 42878, 63477, 4288 | 45 / 20 | 782,065 |
| `ui170b-flip` | 1,849 | 42897, 63456, 4288 | 47 / 21 | 779,588 |

Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit) and logged
301 successful general lock/unlock pairs. Movie playback completed
with 11 commands and early quit with 10. Physical input, whole-frame
parity, audible playback and live multiplayer remain unverified.

#### UI comparisons

The external `phase2-display/ui_live_170b.py` driver invokes each
entry with 16 inputs before and after installing the hooks. Each
walk matched all 160 cases. It compares the full synthetic record,
scrollbar, keyboard flag and EAX, EDX, EBX and ECX. For `0x490DB0`
it checks the stack-relative EAX and ECX results before comparing.
For `0x4828A8`, `0x48D85C` and `0x4CDC04` it also compares ZF.
The driver restores the environment name and keyboard byte.

Eight entries ran outside the fixtures on both walks. The backward
search (`0x44B844`) and explicit scroll (`0x44B964`) have direct
comparison evidence only. Other replacements can call C helpers
without re-entering the installed hooks. [The list tests](../src/hook/test_spt.c)
exercise invalid scroll and selection states without sending them
to the original game.

The original sets EDX to 10 at `0x479408`. Both `0x4552A4` and
`0x4E0704` preserve it through the chat record write at `0x479419`
and rectangle call at `0x47942A`. The C loading path previously
used 1,004 for both. Restoring those two values in an isolated
build failed three assertions in [run139_cases](../src/hook/test_mission.c)
(`carePacketUI170OldXb/build.log`). The fixed test checks the
rectangle and textbox against the saved X, Y, width and height
of 10, 350, 300 and 20. The session is simulated.

#### Landing measurements

All three walks won. The first Direct3D walk failed the exact
frame-51 position check. The repeat used the same DLL and settings.
The failed trace is retained separately in `ui-history-170.json`.

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `ui170-soft` | 41,099 | -3 | 102 | 23090, 22241, 3179 |
| `ui170-flip` | 60,999 | -4 | 104 | 23092, 22241, 3181 |
| `ui170b-flip` | 38,840 | -3 | 102 | 23090, 22241, 3179 |

`GROUND170` adds saved height and speed at player +0x2C4 and +0xD4,
clearance at +0x330 and floor at +0x334 to the [movement samples](#vertical-motion-in-the-opening).
The copies starting at `0x42B1CB` and `0x42B1E9` follow the
contact call at `0x42B1AE`. On both selected walks the frame-21 transform moved
Z from 3,230 to 3,179. The floor was 3,094, giving clearance
3,179 − 3,094 − 96 = −11. Saved Z was 3,188. The rate-26 call
to `0x4C650C` then moved it one unit toward 3,190. Speed went
from −1,280 to zero. The first Direct3D walk had the same changes
with transformed Z, floor, saved Z and final Z each one unit lower.

[The checker](../tools/check_phase2_calls.py) verified 51 transformed
displacements and replayed 31 vertical approaches per walk using
the saved position, floor + 96 and frame rate. See `0x42B33B`
and `0x42B3A2`. It measures the change before smoothing. The
original contact routine at `0x42F8E0` still needs investigation
to explain the nine-unit adjustment.

#### Measured dependencies after batch 170

The instrumented C adapters reached 455 distinct targets across the
selected runs. These included 261 installed replacements, four
imports, the retained GOG CD stub, ten mapped originals and 179
unresolved targets. The ten were the [four mixer functions](#mixer-and-runtime-dependencies),
`fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.

During mission play **33** targets remain unresolved. Comparing
`targets-169.csv` and `targets-170.csv` accounts for all eight
removed from the previous 41. The eight UI entries with live
coverage now have replacements. One other address, `0x433E9C`,
had been seen outside mission play and did not recur. The new
table uses [verified_rows](../tools/check_phase2_targets.py) on
the same two saved walks as the totals.

#### Rechecking batch 170

The ordinary DLL SHA-256 is
`7b369d5e2eecece3d807df5fc4ffd99daaeb9081c1f9a77ecf48ca2d20ebf798`.
All 19 Watcom suites passed. The external lab's `phase2-display`
directory contains `ui-170.json`, `targets-170.csv`,
`ui-history-170.json` and `clip-170.json`. The build extensions
are `ui_live_170b.py` and `movie_ui170.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/ui170-soft" "$driver/ui170b-flip" "$lab/careRayUI170QAB" --root "$lab/carePacketUI170B"
python -B tools/check_phase2_calls.py "$driver/ui170-soft" "$driver/ui170b-flip" "$lab/careRayUI170QAB" --root "$lab/carePacketUI170B" --details
python -B tools/check_mik01.py "$driver/ui170-soft" "$lab/careRayUI170QAB" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/ui170b-flip" "$lab/careRayUI170QAB"
python -B tools/check_movie.py "$driver/ui170-end" "$driver/ui170-quit" "$lab/careRayUI170ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/ui170-soft" "$driver/ui170b-flip" "$lab/careRayUI170QAB" "$lab/phase2-display/targets-170.csv" --root "$lab/carePacketUI170B"
```

For fresh runs use Python with psutil, unique result names and one
run at a time. Substitute those names in the first five checks.
The target CSV belongs to the two saved walks. A new pair needs its own table.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft170 careRayUI170QAB GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip170 careRayUI170QAB DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end170 careRayUI170ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit170 careRayUI170ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Match settings and opening motion

[Batch 169](replacements.md) installs 18 entries for [local match
settings](multiplayer.md#local-match-settings) and player slot status.
The instrumented Mik01 walks below reached Charlie, won, returned 4
and exited normally. Both used 707 installed hooks on a private
desktop with `OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used
simulated immediate input. Direct3D used simulated buffered repeat
through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets | Mode calls outside fixtures |
| --- | ---: | --- | --- | ---: | ---: |
| `rules169b-soft` | 1,854 | 42872, 63465, 4288 | 42 / 19 | 772,831 | 173,943 |
| `rules169-flip` | 1,854 | 42871, 63476, 4288 | 42 / 19 | 777,221 | 177,387 |

Both matched `23090,22241,3179` at frame 51. Software matched five
`pump-soft` tile samples. Direct3D passed 16 [surface checks](renderer.md#direct3d-readback-limit)
and recorded 307 successful general lock/unlock pairs. Movie playback
completed with 11 commands and early quit used 10. The checks leave
physical input, whole-frame parity and audible playback unverified.

#### Original comparisons for batch 169

The external driver in `phase2-display/rules_live_169.py` invokes
each of the 18 entries with 64 inputs before installation and again
afterward. It saves and restores the two game pointers, alternates
between two local settings records and uses an eight-slot session.
Each walk matched **1,152 comparisons**. The checks cover EAX,
preserved EBX, ECX and EDX, the updated word, the returned object
pointer and neighboring data. The native tests in `rules169_cases`
also specify expected field values, signed division and slot results.

Only the mode reader at `0x4556F8` ran outside these fixtures.
The other 17 entries still need observation during multiplayer use.
These comparisons did not open a DirectPlay session.

#### Vertical motion in the opening

`rules169-soft` won and exited normally but **failed the exact
opening check**. The repeat used the same driver DLL. All three
traces recorded initial Z 3712 and frame-2 vertical speed -64.

| Run | Frame 2 elapsed (µs) | Frame 2 displacement | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | ---: | --- |
| `rules169-soft` | 70,787 | -5 | 108 | 23097, 22243, 3172 |
| `rules169b-soft` | 39,006 | -3 | 102 | 23090, 22241, 3179 |
| `rules169-flip` | 41,143 | -3 | 102 | 23090, 22241, 3179 |

The driver buffers 51 steps bracketing `0x433F70` and records the
player transform at `0x42BD45` using the existing `0x4C6684` adapter.
`STEP169` includes elapsed microseconds at `0xF8FFF4`, both floats
at `0xF8FFE8` and `0xF8FFEC`, and Z at player +0x2C and +0x2A0.
`MOVE169` records speed at +0xBC and local and world Z displacement.

At `0x42BBDB` through `0x42BC0C` the game caps the 60 Hz float
at 10 and stores a third of it as a float. With both observed
flags clear, `0x42BCE5` through `0x42BD2F` multiplies speed by
that step and by 1/16, then truncates toward zero via `0x4CDF84`.
[The checker](../tools/check_phase2_calls.py) reproduced all 153
local displacements. World Z displacement matched local Z on this
route. On all three walks the first difference between pre-add Z
plus world displacement and the final Z for the step was frame 21.
This explains the frame-2 difference, while the later position
differences need more evidence. Retain the exact frame-51 check.
[Batch 168](#preliminary-runs-for-batch-168) lacks these float samples.

#### Measured dependencies after batch 169

The C adapters reached **456 distinct targets**. These included
253 installed replacements, four imports, the retained GOG CD stub
and ten mapped originals. The ten were the [four mixer functions](#mixer-and-runtime-dependencies),
`fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.
Of 188 unresolved targets, **41** ran during mission play.
`impact_spawn` did not recur in the passing pair.

Four previously unresolved addresses now have hooks and names.
They account for 16 literal C call sites. The adapter counters
recorded no calls to any of the four on these walks. The separate
entry counts for `0x4556F8` above show why adapter counts alone
cannot prove that a function is unused.

The first CSV exports for batches 168 and 169 used the preliminary
software trace for individual counts. The selected walks and their
totals were correct. The corrected files change 174 and 160 rows
respectively. The original exports and receipts remain under
`phase2-display/pre-correction-169`. [The table check](../tools/check_phase2_targets.py)
now verifies every row, including unobserved entries, source sites
and counts before, during and after each mission.

#### Rechecking batch 169

The ordinary DLL SHA-256 is
`8f770c9dadd6f7dc30706c1396ced6f7c2ff031d5823e1d406350a29084580c6`.
All 19 Watcom suites passed. The external lab's `phase2-display`
directory contains `rules-169.json`, `targets-169.csv`,
`rules-history-169.json` and `clip-169.json`. The two build extensions
are `rules_live_169.py` and `movie_rules169.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/rules169b-soft" "$driver/rules169-flip" "$lab/careRayRules169QA" --root "$lab/carePacketRules169"
python -B tools/check_phase2_calls.py "$driver/rules169b-soft" "$driver/rules169-flip" "$lab/careRayRules169QA" --root "$lab/carePacketRules169" --details
python -B tools/check_mik01.py "$driver/rules169b-soft" "$lab/careRayRules169QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/rules169-flip" "$lab/careRayRules169QA"
python -B tools/check_movie.py "$driver/rules169-end" "$driver/rules169-quit" "$lab/careRayRules169ClipQA" "$driver/GOG/movies/MIK01B.AVI"
python -B tools/check_phase2_targets.py "$driver/rules169b-soft" "$driver/rules169-flip" "$lab/careRayRules169QA" "$lab/phase2-display/targets-169.csv" --root "$lab/carePacketRules169"
python -B tools/check_phase2_targets.py "$driver/surface168c-soft" "$driver/surface168b-flip" "$lab/careRaySurface168QAB" "$lab/phase2-display/targets-168.csv" --root "$lab/carePacketSurface168"
```

For fresh runs use Python with psutil, unique result names and one
run at a time. Substitute those names in the first five checks.
The two CSV checks apply only to their exact saved runs.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft169 careRayRules169QA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip169 careRayRules169QA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end169 careRayRules169ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit169 careRayRules169ClipQA GOG 25 mik01 0 clipcheck-quit
```

### General surface lock and unlock

[Batch 168](replacements.md) installs the two [general surface calls](renderer.md#general-surface-calls)
at `0x4EEBCC` and `0x4EEC98`. The default backbuffer wrappers at
`0x4E7B5C` and `0x4E7B78` share the C implementation. The general
entries keep their own calling conventions.

Two instrumented Mik01 walks reached Charlie, won, returned 4 and
exited normally on a private desktop. Both installed 689 hooks with
`OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used simulated immediate
input. Direct3D used buffered repeat through dgVoodoo2.

| Run | Polls | Final XYZ | Health / armor | Packets | Default pairs | General pairs |
| --- | ---: | --- | --- | ---: | ---: | ---: |
| `surface168c-soft` | 1,823 | 42894, 63464, 4288 | 47 / 21 | 763,956 | 84,078 | 0 |
| `surface168b-flip` | 1,869 | 42870, 63483, 4288 | 39 / 18 | 794,717 | 0 | 307 |

All 307 Direct3D locks returned a nonzero pixel address and pitch
through caller outputs. Of the 307 calls to each entry, 204 supplied
a surface and 103 used the default selector. All rectangles and unlock
addresses were null. Each call succeeded and each unlock cleared the
global target. The software backbuffer counts exclude the fixtures.

Both walks recorded `23090,22241,3179` at simulation frame 51.
Software matched all five `pump-soft` tile samples. Direct3D passed
16 [surface checks](renderer.md#direct3d-readback-limit). The movie
driver recorded 11 commands on completion and 10 on early quit.
Physical input, whole-frame parity and audible playback remain unverified.

#### Original comparisons for batch 168

The external driver calls the same two entry addresses before and
after installation. It uses synthetic DirectDraw methods and restores
the original global target and pitch. Each launch compares 240 locks
(five surface selections, four output combinations, two rectangles,
two window states and three results) and 30 unlocks (five selections,
two address choices and three results). The success and error results
are 0, 1 and -7. Each walk recorded zero differences and zero
expectation failures. These fixtures are separate from gameplay.

Checks cover the descriptor, arguments, outputs, cached pitch, global
target, HRESULT and returned registers. ECX after a failed lock is
volatile and excluded. A changed pitch without a caller pitch slot
would rebuild live tile steps. The fixtures avoid that side effect.
[Native tests](../src/hook/test_render.c) check this path with a
callback that records the write order, as well as aliased output slots.

#### Preliminary runs for batch 168

All three preliminary walks won and returned 4. `surface168-flip`
matched the opening reference and recorded 307 general pairs. That
driver lacked the per-call outcome counts added in `surface_live_168b.py`.
Two software walks **failed the exact opening check**.

| Run | Frame 2 Z | Frame 51 ticks | Frame 51 XYZ |
| --- | ---: | ---: | --- |
| `surface168-soft` | 3707 | 107 | 23089, 22244, 3179 |
| `surface168b-soft` | 3708 | 103 | 23092, 22241, 3181 |
| `surface168c-soft` (repeat) | 3709 | 103 | 23090, 22241, 3179 |

The last two runs used the same DLL. Both recorded five ticks and
no key input at frame 2. Z already differed by one. The second
failure matches [an earlier observation](#preliminary-runs-for-batch-167).
The cause remains open. Keep the exact check and capture the first
two simulation time steps and vertical motion on the next investigation.

#### Measured dependencies after batch 168

The instrumented adapters reached **457 distinct targets** across
the passing pair. Of these, 254 had installed replacements, four
were imports, one was the retained GOG CD stub and ten were mapped
originals. The latter were the [four mixer routines](#mixer-and-runtime-dependencies)
and `fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.
Of 188 unresolved targets, **41** ran during the mission. Relative
to [batch 167](#measured-dependencies-after-batch-167), `impact_spawn`
ran again during play and `0x433E9C` ran once before play on each
path. The general entries receive calls from the executable and
have separate counters. They do not add C adapter targets.

#### Rechecking batch 168

The ordinary DLL SHA-256 is
`1b928ecf237b315651c30926245faf5b7626b64526f26b5af3d99dc2149142c5`.
Its 19 Watcom suites passed. The external lab's `phase2-display`
directory contains `surface-168.json`, `surface-history-168.json`,
`targets-168.csv` and `clip-168.json`. The driver extensions are
`surface_live_168b.py` and `movie_surface168.py`.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/surface168c-soft" "$driver/surface168b-flip" "$lab/careRaySurface168QAB" --root "$lab/carePacketSurface168"
python -B tools/check_phase2_calls.py "$driver/surface168c-soft" "$driver/surface168b-flip" "$lab/careRaySurface168QAB" --root "$lab/carePacketSurface168" --details
python -B tools/check_mik01.py "$driver/surface168c-soft" "$lab/careRaySurface168QAB" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/surface168b-flip" "$lab/careRaySurface168QAB"
python -B tools/check_movie.py "$driver/surface168-end" "$driver/surface168-quit" "$lab/careRaySurface168ClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, unique result names and one
run at a time. Substitute those names in the checks above.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft168 careRaySurface168QAB GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip168 careRaySurface168QAB DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end168 careRaySurface168ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit168 careRaySurface168ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Software packet dispatch

[Batch 167](replacements.md) installs [the C dispatcher](renderer.md#software-packet-dispatch)
at `0x4F9FC4`. The two single-packet paths and the software bucket walk
still call the entry address. Both renderers now use C for packet dispatch.

Each instrumented Mik01 walk below reached Charlie, won, returned 4
and exited normally on a private desktop. The driver used simulated
input, `OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used immediate
input. Direct3D used buffered repeat and dgVoodoo2.

| Run | Installs | Polls | Final XYZ | Health / armor | Submissions |
| --- | ---: | ---: | --- | --- | ---: |
| `dispatch167e-soft` | 687 | 1,860 | 42895, 63452, 4288 | 47 / 21 | 783,005 |
| `dispatch167e-flip` | 687 | 1,857 | 42871, 63476, 4288 | 47 / 21 | 776,203 |
| `dispatch167e-base-soft` | 686 | 1,857 | 42873, 63477, 4288 | 36 / 17 | 793,705 |
| `dispatch167e-base-flip` | 686 | 1,853 | 42946, 63445, 4288 | 47 / 21 | 765,924 |

All four recorded `23090,22241,3179` at simulation frame 51. Both
software walks matched the five `pump-soft` tile samples. Each
Direct3D walk passed 16 [surface checks](renderer.md#direct3d-readback-limit)
and recorded no software submissions. Movie completion and early
quit passed separately. Physical input, whole-frame parity and
audible playback remain unverified.

#### Original comparisons for batch 167

`dispatch167e-base-soft` left the original dispatcher in place and
sampled the first call and every 64th after it per masked kind. On
each sample the control recorded the original decisions and replayed
the C dispatcher on a private copy of the 424 scratch bytes from
`0x13FADC8` through `0x13FAF6F` and the stamp at `0x52D3EC`.

| Masked kind | Replacement entries | Original entries | Compared |
| --- | ---: | ---: | ---: |
| `28` | 20,790 | 20,868 | 327 |
| `40` | 62,818 | 55,017 | 860 |
| `7C` | 7,885 | 7,873 | 124 |
| `90` | 25,642 | 22,545 | 353 |
| `A0` | 330,729 | 352,014 | 5,501 |
| `B0` | 335,141 | 335,388 | 5,241 |

All **12,406 sampled packets** matched. The control checked
39,995 edge preparations and 39,995 scans, including the point
pairs, edge slot addresses and order. It checked 1,187 colour
packs, all destination addresses, EAX inputs and line coordinates.
It compared scratch and stamp before the calls and on return from
the dispatcher. It captured the callee result and post-call state
for the replay. This checks propagation through the dispatcher.
It does not independently test drawing the same packet twice.
[Batch 166](#original-comparisons-for-batch-166) tested the tile
draws separately.

The control also compared **1,280 synthetic packets**. It ran
64 per known kind other than A0, plus 64 unknown-type cases. A0 had
512 combinations of five flags, mode, lighting, edge coverage
and bit 1 of the type. Eight selected lit by mode alone. The
fixtures substituted edge and queue results, varied the texture
and material inputs, and restored the saved tables, switches,
stamp and scratch. They exercised 704 terminal calls. The live
walks never selected the simple perspective or alternate line
routine. The fixtures cover dispatcher choices only for those paths.

#### Preliminary runs for batch 167

The first `dispatch167-soft` walk won but the periodic log skipped
from frame 50 to 56. Later drivers request frame 51 separately if
necessary. [check_mik01.py](../tools/check_mik01.py) now distinguishes
a missing or duplicate sample from a measured coordinate difference.
The required position is unchanged. The intermediate control
`dispatch167c-base-soft` failed with `23092,22241,3181` after 103 ticks.
Both final software walks recorded the required position after 103
ticks. Tick totals alone do not explain the difference.

The initial Direct3D drivers also called the original texture sort
comparator at `0x4D46B0` for diagnostics. The ordinary DLL and final
walks use `ow_texture_fit_compare` without that diagnostic. Early
fixtures tied lighting and mode to two packet flags and reused the
dispatcher return for the last callee. The final control varies
the switches independently and captures the callee return directly.

**One discrepancy remains open.** In `dispatch167c-soft`, 20,892
type 28 and 336,675 type B0 packets led to 357,511 solid calls,
56 fewer than the combined submissions. This build did not record
zero-coverage exits. The original has exits at `0x4FA57A` and
`0x4FAB79`. Their existence does not establish why this run differed.
Neither final software trace repeated the gap.

The final replacement driver counts each exit at the coverage test.
The control checks whether an original packet without a destination
left coverage zero. [check_phase2_calls.py](../tools/check_phase2_calls.py)
requires those counts by kind, reconciles sampled exits and checks
the edge bounds for sampled and remaining packets separately. An
earlier trace without that evidence cannot use this allowance.

#### Measured dependencies after batch 167

The replacement pair reached **455 distinct targets** through the
measured C adapters. Of those, 253 had installed replacements, four
were imports and one was the retained GOG CD stub. The ten mapped
originals were the [four mixer routines](#mixer-and-runtime-dependencies),
`fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.

The measured software path added eight visible call targets versus
[batch 166](#measured-dependencies-after-batch-166). These were the
two edge functions, colour packing, solid and textured queues,
lit and mask perspective passes and the ordinary line. The 783,005
dispatcher entries accounted for 2,498,133 edge pairs, 83,608
colour packs and 783,005 destinations. `impact_spawn` and the
unresolved `0x433E9C` did not recur in this pair. The latter ran
once before play in `draw166c-soft`. Its absence explains the change
from 188 to 187 unresolved targets. The same **41** remained active
during mission play. Calls made entirely inside the original game
remain outside these adapter counts.

#### Rechecking batch 167

The ordinary DLL SHA-256 is
`994831ffa94d5ae93f5dc2a8254e2e85a11cce1d5ddae1e347be49d8d190c6a2`. The external
lab's `phase2-display` directory contains `dispatch-167.json`,
`targets-167.csv`, `clip-167.json` and `dispatch-history-167.json`.
The saved build extensions are `dispatch_live_167e.py`,
`dispatch_check_167e.py` and `movie_dispatch167.py`. The following
commands check the saved builds and traces.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/dispatch167e-base-soft" "$driver/dispatch167e-base-flip" "$lab/careRayDispatch167CheckE" --root "$lab/carePacketDispatch167B"
python -B tools/check_packet_kinds.py "$driver/dispatch167e-soft" "$driver/dispatch167e-flip" "$lab/careRayDispatch167QAE" --root "$lab/carePacketDispatch167B"
python -B tools/check_phase2_calls.py "$driver/dispatch167e-soft" "$driver/dispatch167e-flip" "$lab/careRayDispatch167QAE" --root "$lab/carePacketDispatch167B" --details
python -B tools/check_mik01.py "$driver/dispatch167e-soft" "$lab/careRayDispatch167QAE" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/dispatch167e-base-soft" "$lab/careRayDispatch167CheckE" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/dispatch167-end" "$driver/dispatch167-quit" "$lab/careRayDispatch167ClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, unique result names and one
walk at a time. The driver sets `OW_CD_FINDER=gog` on each copy.
Use the new result names in the checks above. The last two walks
below keep the original dispatcher for comparison.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft167 careRayDispatch167QAE GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip167 careRayDispatch167QAE DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end167 careRayDispatch167ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit167 careRayDispatch167ClipQA GOG 25 mik01 0 clipcheck-quit
python -B "$driver/play.py" control-soft167 careRayDispatch167CheckE GOG 100 mik01 0 walk
python -B "$driver/play.py" control-flip167 careRayDispatch167CheckE DG 100 mik01 1 walk-flip-repeat
```

### Software tile draws

[Batch 166](replacements.md) replaces all seven tile drawing
entries called by the software queues. The [renderer notes](renderer.md#software-tile-draws)
cover the fixed-point, transparency and coverage differences. The
software dispatcher at `0x4F9FC4` still ran original code in that batch.

The four instrumented walks below reached Charlie, won Mik01,
returned 4 and exited normally on the private desktop. They used simulated input,
`OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used immediate input.
Direct3D used buffered repeat and dgVoodoo2.

| Run | Installs | Polls | Final XYZ | Health / armor | Submissions |
| --- | ---: | ---: | --- | --- | ---: |
| `draw166c-soft` | 686 | 1,858 | 42893, 63458, 4288 | 38 / 17 | 774,276 |
| `draw166c-flip` | 686 | 1,860 | 42895, 63452, 4288 | 47 / 21 | 787,622 |
| `draw166c-repeat-soft` | 679 | 1,854 | 42871, 63478, 4288 | 47 / 21 | 782,208 |
| `draw166c-compare-flip` | 679 | 1,857 | 42865, 63476, 4288 | 37 / 17 | 787,442 |

Both software walks matched the five `pump-soft` samples. Each
Direct3D walk passed 16 [surface checks](renderer.md#direct3d-readback-limit)
and recorded no software draws. The separate movie checks passed
on completion and early quit. These checks leave physical input,
audible playback and whole-frame parity open.

#### Original comparisons for batch 166

The software control kept the seven draws in the executable.
The calling adapter copied the inputs on the first invocation of
each routine and every 64th thereafter. The C version worked on
copies. The original drew once to the live target. The comparison
covered EAX, the state block at `0x13FADD0`, all 5,376 tiles,
the active queue pointers relative to the tile array, and the
entire 480-row pixel buffer including padding. No difference or
lost comparison was recorded in **3,383 samples of 216,421 draws**.

| Draw | Replacement calls | Input tiles | Control calls | Samples |
| --- | ---: | ---: | ---: | ---: |
| Overlap `0x4FD83C` | 1,631 | 16,986 | 1,401 | 22 |
| Mask `0x4FDCA4` | 13,506 | 81,552 | 13,638 | 214 |
| Textured MMX `0x511980` | 199,377 | 9,841,720 | 201,382 | 3,147 |

The other four draws at `0x4FD404`, `0x510D20`, `0x512400` and
`0x512FB0` had no mission calls. The control also compared each C
routine against the original in 128 deterministic cases on
scratch targets. All 896 matched. The fixtures
include empty and repeated entries, fractional UV masks, keyed
and opaque textures, shade bands, full and partial coverage,
and row duplication. The control restores the saved state,
queue slots, targets and switches before processing the live call.

The earlier `draw166-soft` run won but failed the opening position
check. Its log skipped from frame 47 to 52. The first Watcom build
used per-pixel calls and REP MOVS for a two-byte copy in `texel_row`.
Explicit byte stores and a separate opaque loop removed that work.
The revised `draw166c-soft` trace recorded frame 51 at
`23090,22241,3179` after 102 ticks. Timing varies between walks.
Both versions and the failed trace remain in the external lab.

One intermediate control (`draw166c-base-soft`) recorded 27,909
animation track entries and 27,900 dispatches. Of the nine extra
calls the log recorded eight at `0x453F1F` and lost one when the
buffer filled. The checker rejected that run. The final control
repeated both walks with a 1,024-slot log. The two control sources differ only in the size
and capacity check of `lc_site`. The first run with the larger
log (`draw166c-compare-soft`) won with no draw mismatches but
recorded `23092,22241,3181` at frame 51. It failed the exact opening
check. The table uses a fresh walk with the same DLL and settings.
Both attempts recorded 103 ticks at frame 51. The cause of the
position difference remains open.

#### Measured dependencies after batch 166

The replacement pair reached 449 distinct targets through measured
C calls. Of these, 245 had installations, four were imports, one
was the retained GOG CD stub and 11 were mapped originals. The
latter comprise the software dispatcher, four mixer routines,
`fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.
There were 188 unresolved targets, with the same 41 reached during
play as in [batch 165](#measured-dependencies-after-batch-165).

[check_phase2_calls.py](../tools/check_phase2_calls.py) checks all
seven entry counts against the corresponding adapter totals and
bounds them by the queue counts. It separates real calls, samples
and fixtures, rejects mixed hook sets and checks for software draw
activity in the Direct3D runs. The counters cover the instrumented
C adapters. They miss other original calls, including indirect
dispatch entirely inside the game.

#### Rechecking batch 166

The ordinary DLL SHA-256 is
`bfda3ede3b1c1adf32139dca57213c22e2dbcd969a9bc31d6ad2197fe0c19b54`.
The lab's `phase2-display` directory holds `draw-166.json`,
`targets-166.csv` and `clip-166.json` with hashes and results.
`opening-166.json` records the software timing check before and after
the loop change. Its render hash covers the instrumented C file
and its assembly hash covers the ordinary disassembly.
`control-history-166.json` records all four control pairs, including
the two rejected pairs and the earlier build before the loop change.
The generators are `draw_live_166.py`, `draw_check_166d.py` and
`movie_draw166c.py`. The two packet reports run the mission,
call, tile and draw checks before summing the measured raw kinds.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/draw166c-repeat-soft" "$driver/draw166c-compare-flip" "$lab/careRayDraw166CheckD" --root "$lab/carePacketDraw166C"
python -B tools/check_packet_kinds.py "$driver/draw166c-soft" "$driver/draw166c-flip" "$lab/careRayDraw166QAC" --root "$lab/carePacketDraw166C"
python -B tools/check_phase2_calls.py "$driver/draw166c-soft" "$driver/draw166c-flip" "$lab/careRayDraw166QAC" --root "$lab/carePacketDraw166C" --details
python -B tools/check_mik01.py "$driver/draw166c-soft" "$lab/careRayDraw166QAC" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/draw166c-repeat-soft" "$lab/careRayDraw166CheckD" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/draw166c-end" "$driver/draw166c-quit" "$lab/careRayDraw166ClipQAC" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, unique result names and one
walk at a time. The driver sets `OW_CD_FINDER=gog` on each copy.
Use the new result names in the checks above. The last two walks
below keep the original draws for comparison.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft166 careRayDraw166QAC GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip166 careRayDraw166QAC DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end166 careRayDraw166ClipQAC GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit166 careRayDraw166ClipQAC GOG 25 mik01 0 clipcheck-quit
python -B "$driver/play.py" control-soft166 careRayDraw166CheckD GOG 100 mik01 0 walk
python -B "$driver/play.py" control-flip166 careRayDraw166CheckD DG 100 mik01 1 walk-flip-repeat
```

### Software tiles and lines

[Batch 165](replacements.md) replaces the seven destinations
identified by the [packet observers](#software-packet-destinations)
and both solid fills. The [renderer notes](renderer.md#software-work-after-the-scan)
describe the mask, projection and line rules. The ordinary build
passed all 19 Watcom suites.

All four private desktop runs won Mik01 at Charlie, returned 4 and
exited normally. The instrumented builds used simulated input,
`OW_SHADOW=0` and `OW_CD_FINDER=gog`. Software used immediate
input and Direct3D used buffered repeat with dgVoodoo2.

| Run | Installs | Polls | Final XYZ | Health / armor | Submissions |
| --- | ---: | ---: | --- | --- | ---: |
| `tile165-soft` | 679 | 1,862 | 42897, 63455, 4288 | 47 / 21 | 776,184 |
| `tile165-flip` | 679 | 1,839 | 42892, 63454, 4288 | 47 / 21 | 793,132 |
| `tile165-base-soft` | 684 | 1,845 | 42873, 63484, 4288 | 47 / 21 | 762,629 |
| `tile165-base-flip` | 684 | 1,857 | 42872, 63475, 4288 | 47 / 21 | 774,750 |

Both software walks matched five `pump-soft` samples. Both Direct3D
walks passed 16 [surface checks](renderer.md#direct3d-readback-limit)
apiece and recorded zero software entries. The movie runs
`tile165-end` and `tile165-quit` passed with 11 and 10 commands.
These checks leave physical input, audible playback and final
image parity open.

#### Original comparisons for batch 165

The two controls used 670 previous installs and 14 observers. The
seven entry observers predicted results on copies before running
each sampled original. Seven observers on downstream draws checked
the first draw's input and recorded draw order. Only the original
draws wrote to the live target. The controls explicitly enabled
these observers with general shadow checks off.

| Entry | Replacement calls | Control calls | Samples |
| --- | ---: | ---: | ---: |
| Solid queue `0x4FBDE4` | 355,878 | 353,274 | 2,760 |
| Textured queue `0x4FBF38` | 27,269 | 24,842 | 195 |
| Lit perspective `0x4FC22C` | 303,106 | 293,794 | 2,296 |
| Simple perspective `0x4FC9EC` | 0 | 0 | 0 |
| Mask perspective `0x4FCF3C` | 30,951 | 29,406 | 230 |
| Masked line `0x4FDF0C` | 58,980 | 61,313 | 480 |
| Alternate line `0x4FE084` | 0 | 0 | 0 |

The first call and every 128th thereafter per entry yielded **5,961
samples**, with zero recorded differences or lost comparisons.
Queue checks covered 5,376 tiles, 64 row records, the state block
at `0x13FADD0`, active list entries relative to the tile array and
the selected draw sequence. Comparison took place before the first
downstream draw or after return if none ran. Solid fills and lines
also compared the 480-row target. Lines checked EAX and EDX.
The replacement walk used the wide fill on 893,870 queued tiles.
The scalar fill, simple perspective and alternate line have
[offline cases](../src/hook/test_render.c) only.

[check_phase2_calls.py](../tools/check_phase2_calls.py) derives the
mode from the saved hook table, excludes observers from replacement
counts, checks the sampling interval and reconciles each group with
the packet kinds. A0 gives only the sum of the three perspective
entries. These walks had one destination per submission. Zero
coverage returns in the original dispatcher still need separate tests.

#### Measured dependencies after batch 165

The replacement pair reached 449 distinct addresses through measured
C calls. There were 242 installed targets, four imports, the retained
CD stub, 14 mapped originals and 188 without function or import rows.
The 41 unresolved targets reached during play match the
[batch 164 set](#measured-dependencies-after-batch-164). The mapped
originals include the same 11 as before and the three draws below.
The C queues now make these calls visible to the adapter counters.

| Original draw | Replacement calls | Control observations |
| --- | ---: | ---: |
| Overlap `0x4FD83C` | 1,820 | 1,598 |
| Mask `0x4FDCA4` | 14,229 | 14,311 |
| Textured MMX `0x511980` | 203,433 | 197,175 |

Neither walk recorded `0x4FD404`, `0x510D20`, `0x512400` or
`0x512FB0`. All seven draws remain original dependencies.
The counts exclude uninstrumented calls wholly inside the game.

#### Rechecking batch 165

The ordinary DLL SHA-256 is
`95425e0705e435d42d5faae120c44972f54864298f0cad394e86373bc11a0549`.
The lab's `phase2-display` directory holds `tile-165.json`,
`targets-165.csv` and `clip-165.json` with hashes and results.
The generators are `tile_live_165.py`, `tile_check_165b.py` and
`movie_tile165.py`. The two packet reports run the mission,
call and tile checks before summing the measured raw kinds.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/tile165-base-soft" "$driver/tile165-base-flip" "$lab/careRayTile165CheckB" --root "$lab/carePacketTiles165"
python -B tools/check_packet_kinds.py "$driver/tile165-soft" "$driver/tile165-flip" "$lab/careRayTile165QA" --root "$lab/carePacketTiles165"
python -B tools/check_phase2_calls.py "$driver/tile165-soft" "$driver/tile165-flip" "$lab/careRayTile165QA" --root "$lab/carePacketTiles165" --details
python -B tools/check_mik01.py "$driver/tile165-soft" "$lab/careRayTile165QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/tile165-end" "$driver/tile165-quit" "$lab/careRayTile165ClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, unique result names and one
walk at a time. Repeat the first two commands with
`careRayTile165CheckB` for the original comparisons. Substitute
the new result names when checking.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft165 careRayTile165QA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip165 careRayTile165QA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end165 careRayTile165ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit165 careRayTile165ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Direct3D submission and software edge checks

[Batch 164](replacements.md) replaces the Direct3D packet consumer
and three internal software routines in [render.c](../src/hook/render.c).
In this batch the original software dispatcher still selected rasterization paths.
The [renderer notes](renderer.md#remaining-packet-consumers) give the
packet layouts and the remaining dependencies.

All four Mik01 walks reached Charlie, won, returned 4 and exited
normally. They ran on the private desktop with simulated input,
`OW_CD_FINDER=gog` and `OW_SHADOW=0`. The two software walks used
immediate input. Both Direct3D walks used buffered repeat and
dgVoodoo2. Each build came from a separate external source copy.

| Run | Installs | Polls | Final XYZ | Health / armor | Measured submissions |
| --- | ---: | ---: | --- | --- | ---: |
| `submit164-soft` | 670 | 1,829 | 42875, 63481, 4288 | 36 / 17 | 767,265 |
| `submit164-flip` | 670 | 1,859 | 42872, 63476, 4288 | 47 / 21 | 784,026 |
| `submit164-base-soft` | 668 | 1,850 | 42876, 63469, 4288 | 47 / 21 | 784,528 |
| `submit164-base-flip` | 668 | 1,867 | 42898, 63465, 4288 | 39 / 18 | 783,583 |

The two replacement runs recorded 2,463,751 software edge preparations,
ratio evaluations and scans apiece, and 784,026 Direct3D consumer
entries with one C blend call each. The latter include 672,031 raw
80 and 22,527 raw 82 packets. Both software walks matched the five
`pump-soft` samples. All 16 [surface samples](renderer.md#direct3d-readback-limit)
per Direct3D walk matched their copies. `submit164-end` and
`submit164-quit` passed the separate movie checks with 11 and 10
commands. The ordinary build passed 19 Watcom suites. Physical input,
audible playback and final image parity still need independent checks.

#### Original comparisons for batch 164

The controls used the earlier 666 installs and two software observers.
They excluded the four new replacements. The control generator
explicitly initialized its two original callbacks with general shadow
checks off. Each control compared the two implementations at the same
call. Timing and damage vary between independent walks.

- Software compared 2,514,439 edge preparations across all eight
  octants. The complete 64-byte record and EAX, EDX and EBX agreed.
  The original setup includes its own ratio calculation. For the
  first scan and every 128th thereafter the observer copied the
  edge, all 5,376 tiles, 64 rows, the two Y limits and coverage
  word before calling the C scan. These matched the original after
  all 19,645 sampled scans, including the returned edge pointer
  relative to each copy.
- Direct3D compared 783,583 original draws and 237,084 state calls
  with the C requests in order. A forwarding device sent only the
  original calls to the real device. The check covered the cache
  block at `0x1355B30`, draw parameters, 693,570 direct vertex
  pointers and counts, and 237,558 generated vertices. It checked
  XY, Z, reciprocal W, diffuse colour and textured UVs. It excluded
  the original's unwritten fields. Both consumers used the same
  lower-level C blend and filter helpers. There were zero recorded
  differences.
- A separate set of 80 synthetic packets exercised the nine kinds
  and one unknown kind with eight flag combinations each. The
  mock device returned failures and no fixture drew to the real
  display. The 72 recognized fixtures entered the blend adapter.
  These counters are separate from the mission counts.

#### Measured dependencies after batch 164

The replacement pair reached **446 distinct addresses** through
measured C calls. Of those, 242 had installs, four were imports,
one was the retained CD stub, 11 were mapped originals and 188
lacked function or import rows. The 11 comprise the software
consumer, four mixer routines, `fgetc`, `ungetc`, `operator_new`,
`sprintf`, `malloc` and `free`. The 41 unresolved targets reached
during play match the [previous set](#measured-dependencies-after-batch-163).
The additional setup call was `0x433E9C` via the `0x4218FB` case in
[envcb.c](../src/hook/envcb.c). It stores EAX at `0x64AC30` and
writes 1 at EAX+12. Its broader role remains unclassified. Calls
inside the executable are outside this count. The software edge
entries and the direct C blend call have separate counters.

The software replacement walk observed 7,224 entries at `0x432704`.
The dispatch counter accounted for 7,223. The remaining return
address was `0x453F1F`, immediately after `call [EDX+0x1C]` at
`0x453F1C`. The slot at `0x525D7C` contains `0x432704`.
[check_phase2_calls.py](../tools/check_phase2_calls.py) requires the
dispatch total plus each independently logged return to equal the
entry total. It rejects other sites and lost samples.

#### Software packet destinations

A fifth walk (`paths164-soft`) retained the 670 replacement installs
and added seven counting observers. These observers pass the
original routines their incoming registers and stack. They do not
count toward replacement coverage. The walk won at Charlie after
1,858 polls and matched the five reference tile samples. The
[checker](../tools/check_software_paths.py) reconciles the raw packet
byte from the calling C adapter with the observer counts and the
return addresses following 13 original direct calls.

| Packet (hex) | Submissions | Original destination and count |
| --- | ---: | --- |
| 28 | 20,587 | `0x4FBDE4` × 20,587 |
| 40 | 61,996 | `0x4FDF0C` × 61,996 |
| 7C | 7,877 | `0x4FBF38` × 7,877 |
| 90 | 19,389 | `0x4FBF38` × 19,389 |
| A0 | 337,341 | `0x4FC22C` × 308,135 and `0x4FCF3C` × 29,206 |
| B0 | 335,790 | `0x4FBDE4` × 335,790 |

All 782,980 submissions reached one observed destination apiece.
No call reached `0x4FC9EC` or `0x4FE084`. The early returns on
zero coverage, for example at `0x4FA0B9`, need separate cases.
This counts routine entries. It does not measure visible pixels.

`phase2-display/software-paths-164.json` records the hashes and
counter results for `software_paths_164.py`. To repeat, use
`careRaySubmit164Paths` with the GOG walk below and a fresh name.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
python -B tools/check_software_paths.py "$lab/wrappers-1212/paths164-soft" "$lab/careRaySubmit164Paths"
```

#### Rechecking batch 164

The ordinary DLL SHA-256 is
`664958cfa4db2ca71a97a977a31b8609f9d7ca136661b88c910943eacab9c458`.
The lab's `phase2-display` directory holds `submit-164.json`,
`targets-164.csv` and `clip-164.json` with hashes and results.
The generators are `packet_live_164.py`, `packet_ctrl_164.py` and
`movie_submit164.py`. Each packet report runs the mission and
call checks before summing the measured raw kinds.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/submit164-base-soft" "$driver/submit164-base-flip" "$lab/careRaySubmit164Check" --root "$lab/carePacketSubmit164"
python -B tools/check_packet_kinds.py "$driver/submit164-soft" "$driver/submit164-flip" "$lab/careRaySubmit164QA" --root "$lab/carePacketSubmit164"
python -B tools/check_phase2_calls.py "$driver/submit164-soft" "$driver/submit164-flip" "$lab/careRaySubmit164QA" --root "$lab/carePacketSubmit164" --details
python -B tools/check_mik01.py "$driver/submit164-soft" "$lab/careRaySubmit164QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/submit164-end" "$driver/submit164-quit" "$lab/careRaySubmit164ClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, unique result names and one
walk at a time. Repeat the first two commands with
`careRaySubmit164Check` for the original comparisons. Substitute
the new result names when checking.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft164 careRaySubmit164QA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip164 careRaySubmit164QA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end164 careRaySubmit164ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit164 careRaySubmit164ClipQA GOG 25 mik01 0 clipcheck-quit
```

### Scene collection and sprite checks

Both [batch 163](replacements.md) replacement runs on 12 December
2026 won Mik01 at Charlie, returned 4 and exited normally. The
instrumented runs used simulated input, 666 installed hooks,
`OW_SHADOW=0` and `OW_CD_FINDER=gog`. The ordinary build passed
all 19 Watcom suites.

| Run | Input and renderer | Polls | Final XYZ | Health / armor | Points | Segments | Part transforms |
| --- | --- | ---: | --- | --- | ---: | ---: | ---: |
| `pass163-soft` | Immediate, software | 1,858 | 42895, 63456, 4288 | 41 / 18 | 65,432 | 3,859 | 51,995 |
| `pass163-flip` | Buffered repeat, dgVoodoo2 Direct3D | 1,857 | 42888, 63456, 4288 | 45 / 20 | 47,680 | 4,399 | 50,487 |

Software used 94,280 default lock pairs and 1,867 successful
presentation copies. All five tile samples matched `pump-soft`.
Direct3D made three copies and 1,964 flips without errors. All
16 [surface samples](renderer.md#direct3d-readback-limit) matched
their copies. The surface DC entries paired 7,615 times in software
and 7,821 times in Direct3D. The latter entered the blend adapter
778,322 times, matching the number of calls to the original Direct3D
consumer. This counts adapter entries, not device state changes.
`pass163-end` and `pass163-quit` passed the movie checks with 11
and 10 successful commands. Final image parity, physical input and
audible sound still need separate checks.

#### Matrix return regression

On `collectC-base-soft` and `collectC-base-flip`, the original
part transform at `0x4CC630` wrote the expected fields but returned
an unexpected pointer in 52,430 and 52,873 comparisons. Both first
failures were `DIFF163 code=10`. The original matrix multiply at
`0x4C5C1D` copies EDX into EAX. The older adapter called a void C
routine without restoring the destination. The corrected
[thunks](../src/hook/thunks.asm) return the destination in both
registers. The vector products at `0x4C6610`, `0x4C66F8` and
`0x4C6684` preserve EAX and EBX and return the final Z in EDX.
Both new controls exercised all four installed matrix entries with
fixed inputs and checked the output and EDX:EAX. The mesh adapter
also returns the incoming renderer in EDX as at `0x4D5BBC`.

#### Original scene comparisons

These controls kept the 30 new functions original. They used the
636 earlier replacements with corrected returns and three observers,
for 639 installations. Both controls won and recorded zero differences.

| Run | Mesh bounds and light updates | Sprite submissions | Reached packet builder | Gradient calls | Part transforms |
| --- | ---: | ---: | ---: | ---: | ---: |
| `pass163-base-soft` | 1,862 | 56,882 | 21,593 | 1,514 | 51,132 |
| `pass163-base-flip` | 1,872 | 59,030 | 24,010 | 0 | 50,726 |

- The sprite observer ran the C routine on a separate vertex pool
  and state block. It compared the screen bounds, flags, 372 state
  bytes after pointer normalization and 1,040 pool bytes before the
  first gradient or packet call, or on return if culled. Only the
  game path actually submitted the packet. This checks the caller
  with shared lower-level helpers. See [screen bounds and clipping](renderer.md#screen-bounds-before-sprite-and-mesh-submission).
- The part observer compared the first 368 part bytes, the 48-byte
  output record and the two return registers after translating output
  pointers. All measured transforms accepted their parts. Rejection,
  the separate point visibility test, lines and explicit polygons
  are covered by [offline cases](../src/hook/test_render.c).
- The light observer compared all 16 records and the visibility
  flag. The HUD and sound passes have entry counts and
  [offline tests](../src/hook/test_mission.c). They have no
  equivalent live state comparison yet.

#### Measured dependencies after batch 163

Across 86 measured expressions the replacement runs reached 445
distinct fixed addresses. Of these, 241 had installed replacements,
12 were mapped originals, four were imports, one was the retained
GOG CD stub and 187 lacked a function or import row. Of the 187,
41 ran during mission play. The 12 mapped originals include both
[packet consumers](renderer.md#remaining-packet-consumers) and
the four [mixer backends](#mixer-and-runtime-dependencies).

Of the 48 unresolved mission addresses in [batch 162](#measured-dependencies-after-batch-162),
15 now have replacements. The new callers exposed eight additional
unresolved addresses. `0x441E48`, `0x442030`, `0x4424E0`,
`0x474354`, `0x4AF288`, `0x4B3BA0` and `0x4B5008` each ran
3,715 times. `0x4E1498` ran four times during play. The counts omit
calls made entirely inside the executable. For example, the
`0x4CC630` adapter recorded two and four more entries respectively
than the measured C calls. The caller check at `0x432704` recorded
no extra entries in the four final runs.

#### Packet kinds in Mik01

Two additional walks with private counters won at Charlie, returned
4 and exited normally with 666 installs. `kinds163-soft` ran for
1,873 polls and `kinds163-flip` for 1,858. All five software tile
samples matched `pump-soft`. The 16 Direct3D surface samples matched
their copies. Treat these as separate runs from `pass163-*`.

The [consumer table](renderer.md#remaining-packet-consumers)
accounts for all 792,047 software and 777,485 Direct3D calls from
the measured adapters. All occurred during mission play. No caller
was unclassified. The `PKTYPE` counter reads the final packet at +7,
whereas `KIND` reads compact sprite input at +0x36. The two describe
different stages. The busiest grouped cases were
Direct3D raw 80 and 82, and software A0 and B0. Both consumers
ran in the original executable during batch 163.

The private generator `phase2-display/packet_kinds_163.py` produced
`careRayPacketKinds163`. Only the proxy source differs from
`careRayPass163QA`. The DLL SHA-256 is
`e1b1c000be168fbe1186952c021c7daa8a5544584caf83ecaf0d1dcb1bac87b4`.
`phase2-display/packet-kinds-163.json` records the file hashes and
counts. To repeat, use the two walk commands below with this build
and unused run names. To check the saved pair, run

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_packet_kinds.py "$driver/kinds163-soft" "$driver/kinds163-flip" "$lab/careRayPacketKinds163" --root "$lab/carePacketFrame163"
```

#### Rechecking batch 163

The ordinary DLL SHA-256 is
`807d2487f61324ef674bda3353d2be9185e3ab77f08051fcb5496fbfe5477cd2`.
The instrumented replacement DLL SHA-256 is
`ee4216d1f0f8d0213ea5d1cf18503bb9228b5c133ff6a773b5ac90867915b91e`.
The private lab stores `collect-163.json`, `clip-163.json` and
`collect-163-before.json` in `phase2-display` with the per-phase
`targets-163.csv`. The generators are `collect_live_c163.py`,
`collect_check_d163.py` and `movie_pass163.py`. Exclude the
preliminary `collect-*` runs with duplicate counters and the first
`collect-base-soft` diagnostic, which stopped after a missing
observer callback. The final control initializes all three original
callbacks even with general shadow comparisons off.

From the checkout, check the recorded runs against the frozen map.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/pass163-base-soft" "$driver/pass163-base-flip" "$lab/careRayPass163CollectCheck" --root "$lab/carePacketFrame163"
python -B tools/check_phase2_calls.py "$driver/pass163-soft" "$driver/pass163-flip" "$lab/careRayPass163QA" --root "$lab/carePacketFrame163" --details
python -B tools/check_mik01.py "$driver/pass163-soft" "$lab/careRayPass163QA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/pass163-end" "$driver/pass163-quit" "$lab/careRayPass163ClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
For the original controls repeat the two walks with
`careRayPass163CollectCheck` in place of `careRayPass163QA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft163 careRayPass163QA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip163 careRayPass163QA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end163 careRayPass163ClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit163 careRayPass163ClipQA GOG 25 mik01 0 clipcheck-quit
```


### Packet order and animation checks

On 12 December 2026 the [batch 162](replacements.md) replacements
won Mik01 at Charlie in both modes. The game returned 4 to the loader
and exited normally. Both runs used simulated input, 636 installed
hooks, `OW_SHADOW=0` and `OW_CD_FINDER=gog`. The ordinary build passed
19 Watcom suites. The following figures come from instrumented builds.

| Run | Renderer and input | Polls | Final XYZ | Health / armor | Single packets | Grouped packets |
| --- | --- | ---: | --- | --- | ---: | ---: |
| `bucket-soft` | Software, immediate | 1,860 | 42896, 63451, 4288 | 42 / 19 | 89,888 | 689,759 |
| `bucket-flip` | dgVoodoo2 Direct3D, buffered repeat | 1,848 | 42892, 63456, 4288 | 42 / 19 | 86,174 | 693,051 |

The original packet consumers handled 779,647 software calls and
779,225 Direct3D calls. Subtract the single-packet entries at
`0x4F32C4` to get the grouped totals above. Software used 91,748
successful lock pairs, one per single packet and one per grouped
pass. The replacement writes the target during the lock, so
`sw_target_set` had zero entries in that run. All five tile samples
matched `pump-soft`. Presentation reported 1,869 successful copies.
Direct3D used no default lock pairs, made three copies and 1,954
flips without error, and matched all 16 surface readbacks to their
copies. These are [intermediate surfaces](renderer.md#direct3d-readback-limit).
The traces leave final image parity, audible output and physical
controls open. Both `bucket-end` and `bucket-quit` exited normally
with 11 and 10 successful movie commands respectively.

#### Original packet and state comparisons

The control builds kept all 24 new entries original. They installed
612 existing replacements plus two observers on `0x4F9FC4` and
`0x4F15B4`. Each observer passed the call to the game once. Both
runs won. The C setup used a separate 4,096-head table and checked
the owner, EAX and links after pointer normalization. The unused
final software tail was copied from the result and checked separately
in the offline tests. Before each grouped pass, the C walk recorded
packet addresses without drawing. The observers compared the actual
route, packet address, order, Direct3D display pointer and final
count. This comparison excludes single submissions. Each run has
its own timing and packet totals.

| Control | Setups and passes | Grouped packets | Peak per pass | Active particle updates | Timed switches | Linked chains | Random draws replayed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `bucket-base-soft` | 1,849 | 690,237 | 554 | 630 | 2,026 | 48 | 43 |
| `bucket-base-flip` | 1,858 | 698,958 | 568 | 330 | 1,661 | 48 | 2 |

No comparisons differed. At `0x433BE8` each control compared EAX
and all 720 bytes of the particle pool after every step. For the
timed switches it compared the non-pointer fields of each copied
node, consumption of the game's random draws and the return value
for unlinked nodes. Cycle, bounce and random selection ran. The
weighted switch and alternate setup entry had no recorded entries.
Some helpers, including the switch delay and Direct3D walk, run
inside C callers without going through their own installed entries.

#### Measured dependencies after batch 162

The replacement pair reached 426 distinct fixed addresses through
86 measured expressions. Of these, 213 had installed replacements,
12 were mapped originals, four were imports, one was the GOG CD
stub and 196 had no function or import row. Of those 196, 48 ran
during mission play. The mapped originals include the four
[mixer routines](#mixer-and-runtime-dependencies) and the two
[packet consumers](renderer.md#packet-order). The impact sprite
path called `0x4D4E18` 725 times. The counter covers only calls
through the measured expressions.

Separate return-address checks on `0x432704` counted 9,434 and
8,019 calls through the dispatcher in the two replacement runs.
The controls counted 8,662 and 9,830. No extra entries occurred
in these four runs. The additional call seen in the previous
[Direct3D control](#measured-dependencies-after-batch-161) remains
unattributed.

#### Rechecking batch 162

The ordinary DLL SHA-256 is
`9521e7f1d320c8b380712d1d01e70e8f086f8e5892c914fa42dae993494c07ae`.
The instrumented replacement DLL SHA-256 is
`c1293382867732701fa02b9787c440ea338efa5d76cf6139a4eb31cfad12d5ee`.
The private lab keeps the snapshots, captures and binaries outside
Git. Under `phase2-display`, `bucket-162.json` and `clip-162.json`
bind the evidence by hash. `targets-162.csv` records both renderers
by phase. The drivers used `bucket_live_162.py`, `bucket_check_162.py`
and `movie_162.py`.

From the checkout, check the recorded runs against the frozen map.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/bucket-base-soft" "$driver/bucket-base-flip" "$lab/careRayWalkCheck" --root "$lab/carePacketWalk162"
python -B tools/check_phase2_calls.py "$driver/bucket-soft" "$driver/bucket-flip" "$lab/careRayBucketQA" --root "$lab/carePacketWalk162" --details
python -B tools/check_mik01.py "$driver/bucket-soft" "$lab/careRayBucketQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/bucket-end" "$driver/bucket-quit" "$lab/careRayBucketClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
For the original controls repeat the two walks with
`careRayWalkCheck` in place of `careRayBucketQA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft162 careRayBucketQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip162 careRayBucketQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end162 careRayBucketClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit162 careRayBucketClipQA GOG 25 mik01 0 clipcheck-quit
```


### Mission loop and viewport checks

Both [batch 161](replacements.md) runs on 12 December 2026 won Mik01
at Charlie, returned 4 and exited normally. They used 612 installed
hooks, simulated input, `OW_SHADOW=0` and `OW_CD_FINDER=gog`. The ordinary
build passed all 19 Watcom suites. The instrumented builds recorded
these results.

| Run | Input and renderer | Polls | Final XYZ | Health / armor | Viewport fills | Presentation |
| --- | --- | ---: | --- | --- | ---: | --- |
| `loop-soft` | Immediate, software | 1,852 | 42875, 63474, 4288 | 42 / 19 | 1,852 | 1,861 copies |
| `loop-flip` | Buffered repeat, dgVoodoo2 Direct3D | 1,850 | 42881, 63471, 4288 | 40 / 18 | 1,850 | 3 copies and 1,957 flips |

No fill or presentation call failed. All five software tile samples
matched `pump-soft`. All 16 Direct3D surface samples matched their
copies. `loop-end` and `loop-quit` passed the movie checks with 11
and 10 successful MCI commands and normal exits. These checks leave
final image quality, audible output and physical controls open.

#### Original loop comparisons

The controls kept the 23 new functions original and installed 589
other hooks. Both won. On each frame the driver compared previous
and current indices, signed ticks and EAX at `0x4DF30C`. It obtained
the original rectangle, RGB and converted pixel using `0x4E07F8`,
`0x4E1C5C` and `0x4E8000`. A recording Blt compared the C surface,
rectangle, flags and all 100 effect bytes to the expected request
built from those values. The original fill ran once on the real
surface. This verifies the inputs and result separately from the
surface samples.

| Control | Frame and fill pairs | Menu reads | Pause reads | Overlay reads | Resumes | Differences |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `loop-base-soft` | 1,859 | 3,718 | 1,859 | 1,859 | 1 | 0 |
| `loop-base-flip` | 1,875 | 3,750 | 1,875 | 1,875 | 1 | 0 |

The runs did not press Pause. The changed second sample at
`0x47A615` is covered by `frame_state_cases` in
[test_mission.c](../src/hook/test_mission.c). Neither replacement
run directly entered `0x46E008`, `0x484E8C`, `0x4E07F8` or
`0x4EF5CC`. The viewport wrapper uses the latter two as C helpers.

#### Measured dependencies after batch 161

The two replacement traces together reached 419 distinct fixed
addresses through 86 measured expressions. Of these, 198 had hooks,
ten were [mapped originals](#mixer-and-runtime-dependencies), four
were imports, one was the GOG CD stub and 206 lacked a function or
import row. Of those 206, 57 ran during mission play. Relative to
[batch 160](#remaining-mission-dependencies), 18 observed addresses
now had hooks. The other change was `0x433E9C`, which did not run in
this replacement pair and remains unresolved.

A separate caller check on `0x448730` recorded 24,131 and 29,289
calls through the known dispatcher and three and one additional
entries respectively. Both additional sets returned to `0x453F1F`,
immediately after the original indirect call at `0x453F1C`. The two
controls also recorded four extra entries from the same site.
[Batch 160](#animation-track-checks) did not record return addresses,
so its four extra entries cannot be assigned retroactively. The
Direct3D control also counted one extra entry at `0x432704`. Its
caller remains unmeasured. These checks cannot enumerate calls made
entirely inside the original game.

#### Rechecking batch 161

The ordinary DLL SHA-256 is
`5d49d99d5a40cb4fe021f57127002eb06269ff5deaeddb1b91a5efee57485238`.
The instrumented replacement DLL SHA-256 is
`4a6657e7f060beace194996b3f1c972dd32056cfd432d104a45afac7481c35f0`.
The private lab keeps the snapshots, captures and binaries outside
Git. Under `phase2-display`, `loop-161.json` and `clip-161.json` bind
the evidence by hash. `targets-161.csv` records both renderers by
phase. The drivers used `loop_live_161.py`, `loop_check_161.py` and
`movie_161.py`.

From the checkout, check the recorded runs against the frozen map.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/loop-base-soft" "$driver/loop-base-flip" "$lab/careRayLatchCheck" --root "$lab/carePacketLatch161"
python -B tools/check_phase2_calls.py "$driver/loop-soft" "$driver/loop-flip" "$lab/careRayLatchQA" --root "$lab/carePacketLatch161" --details
python -B tools/check_mik01.py "$driver/loop-soft" "$lab/careRayLatchQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/loop-end" "$driver/loop-quit" "$lab/careRayLatchClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
For the original controls repeat the two walks with
`careRayLatchCheck` in place of `careRayLatchQA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft161 careRayLatchQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip161 careRayLatchQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end161 careRayLatchClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit161 careRayLatchClipQA GOG 25 mik01 0 clipcheck-quit
```


### Animation track checks

On 12 December 2026 both [batch 160](replacements.md) runs won Mik01
at Charlie, returned 4 and shut down normally with 589 hooks installed.
These checks used simulated input, `OW_SHADOW=0` and `OW_CD_FINDER=gog`.
The ordinary build passed all 19 Watcom suites. The instrumented
builds recorded the following results.

| Run | Input and renderer | Polls | Final XYZ | Health / armor | Presentation |
| --- | --- | ---: | --- | --- | --- |
| `track-soft` | Immediate, software | 1,858 | 42895, 63456, 4288 | 47 / 21 | 1,867 copies |
| `track-flip` | Buffered repeat, dgVoodoo2 Direct3D | 1,849 | 42898, 63456, 4288 | 46 / 20 | 3 copies and 1,955 flips |

No presentation call failed. Five software tile checks matched
`pump-soft` and 16 Direct3D surface samples matched their copies.
The `track-end` and `track-quit` movie checks recorded 11 and 10
successful MCI commands, respectively. Both exited cleanly. These
checks leave physical input, final image quality and audible output
unverified.

#### What matched the original methods

The controls installed 584 hooks and retained the five new entry
points. Both won Mik01. For each observed virtual call through
`0x452100`, the driver predicted the result on copied records,
executed the original once and compared EAX, the track state
(348 bytes) or object prefix (520 bytes), and the selected child
bytes. Pointers into copies were translated back for comparison.
It checked the staged 52-byte request, 12-byte position and AL at
`0x4AE6B4` without playing each sound twice.

| Control | Tracks | Pending changes | Frame objects | Child bytes | Sound requests | Differences |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `track-base-soft` | 27,671 | 282 | 9,584 | 64,824 | 303 | 0 |
| `track-base-flip` | 28,409 | 295 | 9,749 | 66,465 | 309 | 0 |

Both traces give state mask `0x2B` (0, 1, 3 and 5). The other
states depend on [offline cases](../src/hook/test_mission.c).
Each control separately compared 480 generated calls to `0x4169B8`
including EDX, EAX, all 28 frame bytes and the selector byte for
six modes, eight cursor values, five deltas and two flag settings.

#### Remaining mission dependencies

Both virtual targets now enter C. The software and Direct3D runs
recorded 10,482 and 9,711 calls through the dispatcher to `0x432704`,
and 26,327 and 27,458 to `0x448730`. In each run two more entries
reached `0x448730` outside those counted calls. Their callers remain
unidentified. The three smaller hooks at `0x4169B8`, `0x416BBC` and
`0x453540` had zero direct entries in these runs. The two methods
call their C helpers directly.

The 86 instrumented fixed-address expressions reached 420 distinct
targets across both runs. Of these, 180 had hooks, four were imports,
one was the GOG CD stub, ten were [mapped originals](#mixer-and-runtime-dependencies)
and 225 lacked a function or import row. Of the 225, 68 ran during
the mission. The most frequent was `0x46CFEC` with 7,414 mission
calls in total. The pointer counts above are separate. Replacing
those two methods did not reduce the count of unresolved fixed
addresses from [batch 159](#node-dispatch-checks). Calls wholly
within the executable and unmonitored indirect calls can escape
both measurements.

#### Rechecking batch 160

The ordinary DLL SHA-256 is
`ee14e77fc8dafbb8732a675a192b6736c2a426a00c8c1769e756c0d07b77dbf9`.
The instrumented replacement DLL SHA-256 is
`c18685945ef0ccb997230620b69c6070597b74ea56f16d5827fe320ccdc893d0`.
The private lab keeps the binaries, source snapshots, drivers and
captures outside Git. Under `phase2-display`, `track-160.json` and
`clip-160.json` bind the files by hash. `targets-160.csv` records
the source locations and per-renderer counts before, during and
after the mission. The control and replacement builds used
`track_compare_160.py` and `track_live_160.py`, respectively.

From the checkout, check the recorded runs against the frozen map.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/track-base-soft" "$driver/track-base-flip" "$lab/careRayFrameTrackCheck" --root "$lab/carePacketTrackFinal160"
python -B tools/check_phase2_calls.py "$driver/track-soft" "$driver/track-flip" "$lab/careRayTrackQA" --root "$lab/carePacketTrackFinal160" --details
python -B tools/check_mik01.py "$driver/track-soft" "$lab/careRayTrackQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/track-end" "$driver/track-quit" "$lab/careRayTrackClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
For the original controls repeat the two walks with
`careRayFrameTrackCheck` in place of `careRayTrackQA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft160 careRayTrackQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip160 careRayTrackQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end160 careRayTrackClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit160 careRayTrackClipQA GOG 25 mik01 0 clipcheck-quit
```


### Node dispatch checks

[Batch 159](replacements.md) installed 584 hooks in GOG mode. Both
Mik01 walks won and exited normally. The stock comparison paths in
`node-base-soft` and `node-base-flip` kept the thirteen new entries
original with 571 other hooks and also won.

| Run | Polls | Health / armor | Calls to `0x44425C` | Original `0x448730` | Original `0x432704` |
| --- | ---: | --- | ---: | ---: | ---: |
| `node-soft` | 1,858 | 47 / 21 | 42,071 | 27,725 | 10,186 |
| `node-flip` | 1,849 | 46 / 20 | 42,333 | 30,332 | 7,719 |

The controls matched 6,197 live player and actor records, 30,985
selector bytes, 3,710 view updates and 2,147 no-op routes. The driver
compared the motion inputs and reused the observed result when
replaying the caller. Each control also compared 6,000 generated
selector cases and 40 object types. The mission did not cover the
default selector branch or the actor transition to 19. The controls
only counted virtual calls here. [Batch 160](#animation-track-checks)
compares both methods. The fixed-address census in `targets-159.csv`
recorded 420 targets including 225 unresolved, 68 during mission play.

The ordinary DLL SHA-256 is
`04fa9acbd7012dfd4b23e7ebe95f3c4899cb31d9d6246c532c48fa1e81e12344`.
The instrumented replacement DLL SHA-256 is
`42e8578f7e11f118f5796cb4cb1f44df4f4a3336ddf51bd7b32f24101f245d86`.
The `phase2-display/node-159.json` receipt binds the files and the
frozen map. Use the same private lab and driver paths as above.

```powershell
python -B tools/check_phase2_calls.py "$driver/node-base-soft" "$driver/node-base-flip" "$lab/careRayNodeCheck" --root "$lab/carePacketNodeFinal159"
python -B tools/check_phase2_calls.py "$driver/node-soft" "$driver/node-flip" "$lab/careRayNodeLiveQA" --root "$lab/carePacketNodeFinal159" --details
python -B tools/check_mik01.py "$driver/node-soft" "$lab/careRayNodeLiveQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
```

### Sound queue checks

On 12 December 2026 both [batch 158](replacements.md) runs reached
Charlie in Mik01, won the countdown, returned 4 and exited normally.
Both used simulated input, `OW_SHADOW=0`, `OW_CD_FINDER=gog` and 571
installed hooks. The ordinary build passed all 19 Watcom suites.
The instrumented builds gave these results.

| Run | Input and renderer | Polls | Final XYZ | Health / armor | Presentation |
| --- | --- | ---: | --- | --- | --- |
| `sound-soft` | Immediate, software | 1,849 | 42897, 63456, 4288 | 42 / 19 | 1,858 copies |
| `sound-flip` | Buffered repeat, dgVoodoo2 Direct3D | 1,858 | 42895, 63456, 4288 | 47 / 21 | 3 copies and 1,965 flips |

No presentation call failed. All five software tile checks matched
`pump-soft`. All 16 Direct3D surface samples matched their copies.
The different endpoints and health values limit what a comparison
between runs can establish. The separate `sound-end` and `sound-quit`
checks recorded 11 and 10 successful MCI commands, respectively,
and normal exits. Physical controls, composited image quality and
audible output remain unverified by these checks.

#### Original sound controls

The two controls kept the ten new entries in the original game and
installed 561 other hooks. At each monitored call to `0x4CCCD8` or
`0x4CCDE0` the driver captured the 52-byte request and twenty pairs.
It ran the original once, then replayed the C decision on the copies
and compared all 212 bytes and EAX. The replay used the observed
return value on an update and inferred allocation success from the
resulting slot. This checks the queue logic without a second mixer
operation. It cannot independently validate those backend results.

| Control | Updates | Submissions | Live differences | Muted cases | Muted differences |
| --- | ---: | ---: | ---: | ---: | ---: |
| `sound-base-soft` | 39,978 | 3,898 | 0 | 2,560 | 0 |
| `sound-base-flip` | 35,504 | 3,552 | 0 | 2,560 | 0 |

Each control also used 256 generated cases per entry with the mixer
disabled, restoring the saved queue and mute byte before continuing.
The fixtures compare EAX and queue bytes and include direct calls to
the three helpers at `0x4CCC7C`, `0x4CCCAC` and `0x4CD1B8`. Those
three had no separate live entry hits on the replacement runs.
The [offline cases](../src/hook/test_mission.c) cover enabled refresh
with a simulated mixer, negative limits, allocation failure and stop
before sweep. Neither control saw the stop bit on a live submission.

#### Mixer and runtime dependencies

The replacement runs recorded the following calls through the loading
return. The request functions call the original game mixer with EAX
holding the device and a 52-byte packet on the stack. The three packet
callees pop `0x34` bytes. The separate flush path passes EDX.

| Run | Update `0x4D1448` | Start `0x4D0BAC` | Stop `0x4D1870` | Flush `0x4D1AA8` | C refresh `0x4D1DD4` |
| --- | ---: | ---: | ---: | ---: | ---: |
| `sound-soft` | 10,275 | 407 | 34 | 1 | 1,852 |
| `sound-flip` | 11,462 | 441 | 35 | 1 | 1,861 |

All 848 starts returned nonzero AL, including one before the mission
in each run. The 86 instrumented adapter expressions reached 412
distinct targets. Of these, 171 had active hooks, ten were mapped
originals (the four mixer routines above and six Watcom functions),
four were imports and one was the GOG CD stub. The other 226 lacked
function or import rows, including 69 reached during `ow_mission_run`.
The largest of those was `0x452100` with 80,728 mission calls. The
[static inventory](#phase-2-dependencies) covers all observed targets.
Calls made entirely within the executable can escape this measurement.

#### Rechecking batch 158

The ordinary DLL SHA-256 is
`c013db584f16ce768967fecda8d0e1ecac7114276027c919ab192a2ca85d0c65`.
The instrumented replacement DLL SHA-256 is
`4c5703ada5ade4d4b3ddc19373ce0550bd76a0f236f4a05642f6dde51bf3f83c`.
The lab keeps the source snapshot, binaries and results outside Git.
Under `phase2-display`, `sound-158.json` and `clip-158.json` bind
the evidence by hash. `targets-158.csv` lists each source site and
the counts before, during and after the mission for each renderer.

From the checkout, check the recorded runs against the frozen map.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/sound-base-soft" "$driver/sound-base-flip" "$lab/careRaySoundCheck" --root "$lab/carePacketSound158"
python -B tools/check_phase2_calls.py "$driver/sound-soft" "$driver/sound-flip" "$lab/careRaySoundQA" --root "$lab/carePacketSound158" --details
python -B tools/check_mik01.py "$driver/sound-soft" "$lab/careRaySoundQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/sound-end" "$driver/sound-quit" "$lab/careRaySoundClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
For the original controls repeat the two walks with
`careRaySoundCheck` in place of `careRaySoundQA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft158 careRaySoundQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip158 careRaySoundQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end158 careRaySoundClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit158 careRaySoundClipQA GOG 25 mik01 0 clipcheck-quit
```

### Mesh packet and sprite checks

On 12 December 2026 both [batch 157](replacements.md) mission runs
reached Charlie, won the countdown, returned 4 and exited normally
after 1,858 polls. Both used simulated input with `OW_SHADOW=0`
and `OW_CD_FINDER=gog`. The ordinary DLL passed all 19 Watcom
suites. The mission results below use instrumented builds.

| Run | Input | Final XYZ | Health / armor | Presentation |
| --- | --- | --- | --- | --- |
| `sprite-soft` | Immediate | 42895, 63456, 4288 | 47 / 21 | 1,867 copies |
| `sprite-flip` | Buffered repeat | 42894, 63455, 4288 | 46 / 20 | 3 copies and 1,964 flips |

Both installed 561 hooks. No presentation call failed. All five
software tile samples matched `pump-soft`. All 16 Direct3D surface
samples matched their copies through dgVoodoo2. Physical controls,
final composited images and a full audio comparison remain open.
The separate `sprite-end` and `sprite-quit` tests verified 11 and
10 successful MCI commands and two normal process exits with the
same install count. These checks cover playback control and teardown.

#### Original comparisons

The `packet-base` pair ran the [batch 155](#measured-calls-and-rendering-checks)
install set. The driver called the new C computations on copies
of the render state, vertex data and pending packet, keeping the
original routines responsible for the displayed scene. It compared
corner decisions and vertex words, gradient bytes, packet fields,
bucket links, cursors and the emitters' return registers. No call
was skipped and no comparison differed.

| Run | Accepted / rejected corners | Gradient calls | Polygon packets |
| --- | ---: | ---: | ---: |
| `packet-base-soft` | 210,145 / 41,331 | 323,942 | 659,152 |
| `packet-base-flip` | 210,357 / 41,289 | 0 | 672,570 |

The software packets included 491 affine, 323,942 perspective and
334,719 solid polygons. The driver saw 185,448 gradient requests
with point lighting and 82,885 requiring projection. Of 429,659
textured Direct3D packets, 21,138 used the half-texel inset.
Neither run produced a two-point line. The [render tests](../src/hook/test_render.c)
cover both line layouts. With batch 156 installed, `packet-soft`
and `packet-flip` finished after 1,849 polls with 557 installs.

The `sprite-base` pair kept those 557 installs. It compared the
return, flags, render state and eight pool slots on 1,580 point
and 12,722 segment calls in software and 1,398 point and 12,967
segment calls in Direct3D. All matched. Only offline tests hit the
near and zero-length rejection paths. Each process also compared
4,096 generated inputs per UV routine with the original using a
temporary vertex list. All matched. Those calls are included in
the control traces. Neither UV hook ran during ordinary mission
play in the final pair.

#### Remaining calls

On the final pair the driver recorded 411 distinct destinations
from 85 instrumented C expressions. All were in the
[source inventory](#phase-2-dependencies). Of these, 167 had an
active install, six were Watcom runtime calls, four were imports
and one was the GOG CD stub. The same eleven exceptions are
listed in the [batch 155 breakdown](#what-still-ran-in-the-executable).
Another 233 lacked a function or import row, including 76 reached
inside `ow_mission_run`. Counts stop at the loading return and
omit calls made entirely inside the executable.

For example, `sprite-soft` recorded 1,825 point calls from these
adapters and 57,144 actual entries. The tests above compare the
mesh calls, not every caller of each replacement. The largest
remaining mission counts were 79,834 calls to `0x452100` from
`ow_startup_callback` and 72,834 to `0x4CCCD8` from the sound
path. The other sound branch at `0x4CCDE0` received 7,344 mission
calls and two earlier calls.

#### Rechecking batches 156 and 157

The ordinary batch 157 DLL SHA-256 is
`516b49e81b160a8fbbb8f36d10fc6d2456b62b43e185389f5339ee2fe5775751`.
The instrumented mission DLL SHA-256 is
`b93a665bf961fb25fe57270b1254ba64aa5c235e59296e965a259a768bcbde38`.
The external lab keeps both ordinary source trees and maps, the
matching driver builds and the raw results. Under `phase2-display`,
`packet-156.json`, `sprite-157.json` and `clip-157.json` bind
the inputs and outputs by hash. `targets-157.csv` lists 633
destinations with source sites and counts by phase and renderer.
A zero only means the monitored adapters recorded no calls.

From the checkout run the following commands. The archived roots
keep later symbol discoveries from changing the reported counts.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/packet-base-soft" "$driver/packet-base-flip" "$lab/careRayPacketBaseCompare" --root "$lab/carePacketTest156"
python -B tools/check_phase2_calls.py "$driver/packet-soft" "$driver/packet-flip" "$lab/careRayPacketQA" --root "$lab/carePacketTest156"
python -B tools/check_phase2_calls.py "$driver/sprite-base-soft" "$driver/sprite-base-flip" "$lab/careRaySpriteCheck" --root "$lab/carePacketSprite157"
python -B tools/check_phase2_calls.py "$driver/sprite-soft" "$driver/sprite-flip" "$lab/careRaySpriteQA" --root "$lab/carePacketSprite157" --details
python -B tools/check_mik01.py "$driver/sprite-soft" "$lab/careRaySpriteQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/sprite-end" "$driver/sprite-quit" "$lab/careRaySpriteClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil, one run at a time, with
unused result names. Substitute those names in the checks above.
To repeat a control use its exact build directory name in place
of `careRaySpriteQA`.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft157 careRaySpriteQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip157 careRaySpriteQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end157 careRaySpriteClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit157 careRaySpriteClipQA GOG 25 mik01 0 clipcheck-quit
```

### Measured calls and rendering checks

On 12 December 2026 both [batch 155](replacements.md) drivers
reached Charlie on the [Mik01 route](#reproducing-the-route),
completed the countdown, returned 4 and exited normally.
Each finished at (42897, 63456, 4288) after 1,849 polls.
The software run ended with 47 health and 21 armor, Direct3D
with 46 and 20. Both installed 551 hooks with `OW_SHADOW=0`
and `OW_CD_FINDER=gog`. The driver supplied simulated keyboard
input and skipped the intro. Each used the C frame clock.

| Run | Input | Clipper entries | Visibility entries | Presentation |
| --- | --- | ---: | ---: | --- |
| `bounds-soft` | Immediate | 4,760,659 | 435,326 | 1,858 copies |
| `bounds-flip` | Repeated buffered presses | 4,886,151 | 452,137 | 3 copies and 1,955 flips |

No copy or flip reported failure. All five software samples matched
the [original tile setup](#window-and-viewport-checks). All 16
dgVoodoo2 Direct3D surface samples agreed with their copies.
These checks leave final display parity and physical input open.
Separate `bounds-end` and `bounds-quit` runs repeated the
[movie and shutdown checks](#movie-and-shutdown-checks) with
551 installs, 11 and 10 successful MCI commands and exit code 0.

#### What still ran in the executable

The private driver counts 85 C expressions that resolve executable
calls, including the register bridges. `TARGET` records separate
counts before, inside and after `ow_mission_run` up to the loading
return. `ENTRY` records count selected replacement entries across
all callers. In software the driver counted 4,586,526 clipper calls
at the adapters and 4,760,659 at the entry. The difference shows
why the adapter counts alone cannot describe every caller.

Both runs together reached 409 distinct adapter destinations.
The [expanded source inventory](#phase-2-dependencies) includes
all 409. Of the 251 without an active install, 240 have no matching
function or import row. Of those 240, 81 ran inside the mission.
The remaining 11 destinations break down as follows.

- Six runtime functions are `fgetc`, `ungetc`, `operator_new`,
  `sprintf`, `malloc` and `free`.
- Four import thunks lead to DirectDraw creation and enumeration,
  DirectPlay ordinal 1 and `ImmAssociateContext`.
- The GOG CD finder at `0x4CE89C` ran 14 times before each mission
  and twice inside each. The optional replacement was disabled.

The most frequent unresolved calls were `0x4D7950` (675,962 in
Direct3D), `0x4D638C` (655,481 in software) and `0x4D7270` (500,964
across both). The route also reached `0x4CCCD8` and `0x4CCDE0`.
The counters omit calls made solely within the game, indirect
paths outside these adapters, and work after the loading return.
`display_flip_set` had no separate entry hits. Mode changes use
its C implementation directly. These results leave Phase 2 open.

#### Comparisons against original entries

The first control pair kept the 534 installs of batch 153. The
original clipper produced the game's visible lists. The driver
ran the C clipper separately on the same inputs with private
output storage. It compared list order, the returned polygon
pointer, crossing flag, cursor, masked components and both range
fields. All six recorded groups ran, with no skips or mismatches.
The [two-point line](renderer.md#plane-clipping) was tested offline.

| Run | Clip comparisons | New vertices | Transform and slot comparisons | Clock updates |
| --- | ---: | ---: | ---: | ---: |
| `plane-control-soft` | 4,707,264 | 389,836 | 1,005,328 | 1,859 |
| `plane-control-flip` | 4,658,517 | 388,568 | 1,011,313 | 1,860 |

Both controls matched the first million frame-rate calculations.
Clock checks replayed the game's sampled microseconds and compared
the updated fields including the two float bit patterns. This
isolates the update arithmetic from the time of sampling. The
transform counts cover the measured register calls. Original
and C results agreed on every comparison. The `plane-soft` and
`plane-flip` runs then finished with all 13 new entries installed.

The second pair kept batch 154's 547 installs. It compared the
visibility result, the device state and every byte of the 52-byte
sound request after reset. All matched.

| Run | Accepted | Of which bypassed | Rejected | Resets | Device reads |
| --- | ---: | ---: | ---: | ---: | ---: |
| `bounds-base-soft` | 301,659 | 24 | 146,505 | 44,541 | 44,541 |
| `bounds-base-flip` | 305,270 | 12 | 144,526 | 38,474 | 38,474 |

The channel-state entry ran 19,283 and 18,497 times respectively
in the two replacement runs. Its AL behavior was checked offline.
No comparison of the mixed audio was made.

#### Reproduction on the lab machine

The ordinary build `careBounds155` passed all 19 Watcom suites.
Its DLL SHA-256 is
`1d82f8e1c02673ac9fffde3cd8e98eea7f094f2815e20ce90221d493f678edbc`.
The instrumented mission DLL `careRayBoundsQA` has SHA-256
`aa9f9c685cdd4455b1d435bb3654ff8a37edce7b110dcc76620727e9aba48fcf`.
Under the external lab directory, `phase2-display/plane-154.json`,
`bounds-155.json` and `clip-155.json` bind builds and saved outputs.
Keep these files and the supplied installations outside Git.

Check the saved runs from the repository root. The call checker
uses the saved build and its log for installs and the selected
source tree for names. A newer map can classify more addresses.
The archived map and source in `careBounds155` preserve the
classifications used here. The private `phase2-display/targets-155.csv`
lists all 633 addresses, their source sites and the counts before,
during and after the mission for each renderer. A zero means the
instrumented adapters recorded no calls to that address in that
interval. `phase2-display/counts-155.json` records the hashes.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
python -B tools/check_phase2_calls.py "$driver/census-soft" "$driver/census-flip" "$lab/careRayCensusQA"
python -B tools/check_phase2_calls.py "$driver/plane-control-soft" "$driver/plane-control-flip" "$lab/careRayPlaneControl" --comparison
python -B tools/check_phase2_calls.py "$driver/plane-soft" "$driver/plane-flip" "$lab/careRayPlaneQA"
python -B tools/check_phase2_calls.py "$driver/bounds-base-soft" "$driver/bounds-base-flip" "$lab/careRayBoundsControl"
python -B tools/check_phase2_calls.py "$driver/bounds-soft" "$driver/bounds-flip" "$lab/careRayBoundsQA" --details --root "$lab/careBounds155"
python -B tools/check_mik01.py "$driver/bounds-soft" "$lab/careRayBoundsQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_movie.py "$driver/bounds-end" "$driver/bounds-quit" "$lab/careRayBoundsClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

For fresh runs use Python with psutil and unused output names,
one run at a time. Replace the saved names in the last three
checks above with the corresponding repeat names.

```powershell
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft155 careRayBoundsQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip155 careRayBoundsQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end155 careRayBoundsClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit155 careRayBoundsClipQA GOG 25 mik01 0 clipcheck-quit
```

### Movie and shutdown checks

On 12 December 2026 both [batch 153](replacements.md) mission runs
reached Charlie on the [Mik01 route](#reproducing-the-route),
finished the countdown, returned 4 and exited with code 0. Both
recorded 1,858 polls and ended at (42871, 63476, 4288). The last
health and armor values differed (42 and 19 in software, 47 and
21 in Direct3D). The private driver supplied simulated movement
and skipped the intro. Neither mission called the movie player.

| Run | Keyboard | Action flag reads | Presentation | Comparison |
| --- | --- | ---: | --- | --- |
| `movie-soft` | Immediate | 27,157 | 1,867 copies | All five tile samples matched `pump-soft` |
| `movie-flip` | Buffered, repeated presses | 30,032 | 3 copies and 1,964 flips | All 16 Direct3D surface samples matched their copies |

The [software control](#window-and-viewport-checks) uses the
original tile setup. The dgVoodoo2 check compares reads from the
same moving frame by two paths. Neither run reported a failed
copy or flip. Both entered `display_flip_gdi` once.

Two separate software runs called the loading screen's player
with `movies\MIK01B.AVI` and flags `0xF` before the mission.
The private driver set movie volume to zero in the test process,
supplied no key edges and posted WM_QUIT to its own thread.

- `clip-end` received one completion notification, sought to the
  end and closed the alias and device. Playback returned 0 after
  3,109 ms. All 11 MCI commands succeeded. The driver then quit.
- `clip-quit` quit on the first wait with the alias still playing.
  The pump called `movie_close`, which closed the alias and device
  without a completion notification. All 10 commands succeeded.
  This run exited before the 4.6-second graphics module snapshot.

Both traces ended with playback, alias and device flags clear at
the call to `0x50BCC3` with buffer `0x12B20B8` and value 1. Both
processes exited with code 0 before the deadline. The trace stops
at the call boundary. Startup still saves the jump context at
`0x4D9621` and tests the return at `0x4D962B`. The checks leave
the code after the jump, physical input, sound and final screen
pixels unverified.

All four runs installed 534 hooks with `OW_CD_FINDER=gog` and
`OW_SHADOW=0`. The ordinary DLL passed all 19 Watcom suites.
The two instrumented DLLs are private test builds. The receipts
`phase2-display/movie-153.json` and `phase2-display/clip-153.json`
under the lab directory bind the builds, drivers and saved traces.

| Build | DLL SHA-256 |
| --- | --- |
| `careMovie153` | `4012531ad984ee4a8cda032fffd24aed08d10882280be0421b828c4e54d113ce` |
| `careRayMovieQA` | `5a4b05617d3d8dfa85ad9614fe7e10282f1ae2414477e3e556e0c6e545fe1817` |
| `careRayClipQA` | `1f16acd211c3224bd033040bbdd05b1edb29feb169bab785cf8c403f771afdb3` |

Run these commands serially from the repository root on the lab
machine with Python 3 and psutil. Use fresh output names for new
runs. To check the saved runs only, set the paths and run the last
three commands with `movie-soft`, `movie-flip`, `clip-end` and
`clip-quit` in place of the four repeat names.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-soft153 careRayMovieQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip153 careRayMovieQA DG 100 mik01 1 walk-flip-repeat
python -B "$driver/play.py" repeat-end153 careRayClipQA GOG 25 mik01 0 clipcheck
python -B "$driver/play.py" repeat-quit153 careRayClipQA GOG 25 mik01 0 clipcheck-quit
python -B tools/check_mik01.py "$driver/repeat-soft153" "$lab/careRayMovieQA" --tile-reference "$driver/pump-soft" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/repeat-flip153" "$lab/careRayMovieQA"
python -B tools/check_movie.py "$driver/repeat-end153" "$driver/repeat-quit153" "$lab/careRayClipQA" "$driver/GOG/movies/MIK01B.AVI"
```

### Window and viewport checks

On 12 December 2026 the [batch 151](replacements.md) driver reached
Charlie in Mik01 twice on the [documented route](#reproducing-the-route).
Both runs completed the countdown, returned 4 and exited normally.
All 513 expected installs matched with `OW_CD_FINDER=gog` and
`OW_SHADOW=0`. Synthetic keyboard input was immediate in software
and used repeated buffered presses in Direct3D.

| Run | Polls | Message pump calls | Texture fitting calls to pump | Presentation |
| --- | ---: | ---: | ---: | --- |
| `win-soft` | 1,842 | 1,842 | 0 | 1,851 copies |
| `win-flip` | 1,858 | 2,062 | 204 | 3 copies and 1,964 flips |

The extra Direct3D calls came from texture fitting (`0x4D4414`).
Each run built the input sequence tree once. Both ran viewport
setup 11 times. Only software applied the tile pitch and reset the
tile masks, with 1,871 resets. Neither mission entered movie
close. The [later playback runs](#movie-and-shutdown-checks)
exercise shutdown separately. Physical input, surface loss and
final composited pixels still need separate checks.

The software control `pump-soft` used 507 installs, leaving six
[viewport entries](renderer.md#software-tile-setup) original. The
driver recorded the first, third, 12th, 50th and 100th calls to
`0x4F97D4`. All five records agree in `tiles-soft` (batch 150)
and `win-soft` (batch 151), including the returned address, full
dimensions and checksums for masks, bounds, flags and pitch.
These samples cover the aligned 640 by 480 case. The 64 partial
and aligned edge combinations are tested offline. In `win-flip`
the 16 moving Direct3D readbacks agreed with the copied surfaces.

The ordinary build `careWindow151` passed 19 Watcom suites with DLL
SHA-256 `93de1dad2ffbdb338c9c4c9dfaaeee6bec8d7973312527fc3eca31738e366534`.
The instrumented driver `careRayWindowQA` has DLL SHA-256
`32e4a281720a1b69e1226eadc8409284d5fa0b644adc0c238fa46337030bae39`.
The private receipts `phase2-display/tiles-150.json` and
`phase2-display/window-151.json` bind the saved builds and runs.
The driver, original installation and recordings stay outside Git.

For a fresh comparison on this machine, use new output names with
the saved private drivers. To verify the existing files only, run
the last two commands with `win-soft`, `pump-soft` and `win-flip`
in place of the three repeat names after setting the two paths.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-base151 careRayPumpQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-soft151 careRayWindowQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip151 careRayWindowQA DG 100 mik01 1 walk-flip-repeat
python -B tools/check_mik01.py "$driver/repeat-soft151" "$lab/careRayWindowQA" --tile-reference "$driver/repeat-base151" "$lab/careRayPumpQA"
python -B tools/check_mik01.py "$driver/repeat-flip151" "$lab/careRayWindowQA"
```

### Binding checks

On 12 December 2026 both Mik01 tests of [batch 148](replacements.md)
matched all 502 installs with `OW_CD_FINDER=gog` and `OW_SHADOW=0`.
Both reached Charlie on the [documented route](#reproducing-the-route),
returned 4 and exited normally. All three regular device binding
readers ran the same number of times within each run. Their three
binding 7 selectors each ran once per poll.

| Run | Driver input | Polls | Calls per regular reader | Presentation |
| --- | --- | ---: | ---: | --- |
| `bind-soft` | Immediate state | 1,860 | 150,838 | 1,869 copies |
| `bind-flip` | Repeated buffered presses | 1,849 | 149,891 | 3 copies and 1,955 flips |

Direct3D readbacks agreed for 16 moving frames. The buffered run
sent 1,553 presses and 49 releases. This is synthetic input with
the keyboard enabled during the poll. The two additional helpers
at `0x4DD250` and `0x4DD0AC` had zero calls. Physical devices,
surface loss and final display parity still require separate checks.

The 14-second single-press control `bind-check` matched all 52
common simulation samples from [the original reader control](#frame-and-device-checks)
after excluding wall time. Both consumed a single press by frame 150
and stopped moving. This test ends at its deadline with code 777.
It is excluded from the two successful runs.

`careBindings148` passed 19 Watcom suites. The ordinary DLL SHA-256 is
`d615d167c65695f66c719515cc689181aa3eab6ac6b3fa2a8764551e3c3aeba8`.
The instrumented driver `careRayBindingQA` has SHA-256
`b1b1be9b29fa94bcafa3c76b94257246cfe30a0b8b92e4ddb60091abd4597b17`.
The external receipt `phase2-display/bindings-148.json` records the
build and run hashes, counters and comparison frames.

Run the following from the repository in a fresh PowerShell session
with the existing private test copies. Use new output names for
each repetition. [check_mik01.py](../tools/check_mik01.py) accepts
the completed run directory and its driver build. It reads saved
files only and rejects stopped trials. It checks this route's
specific frame 51 position, countdown, Charlie radius, render
device, scene calls and presentation results. The expected Charlie
center in game coordinates is (44224, 62720, 4192), with radius
1600, using 32 units per mission unit.

```powershell
$lab = Join-Path $HOME 'OpenOutwars-work/build/native-7611ec5'
$driver = Join-Path $lab 'wrappers-1212'
$env:OW_SHADOW = '0'
python -B "$driver/play.py" repeat-key148 careRayBindingQA DG 14 mik01 1 walk-flip
python -B "$driver/play.py" repeat-soft148 careRayBindingQA GOG 100 mik01 0 walk
python -B "$driver/play.py" repeat-flip148 careRayBindingQA DG 100 mik01 1 walk-flip-repeat
python -B tools/check_mik01.py "$driver/repeat-soft148" "$lab/careRayBindingQA"
python -B tools/check_mik01.py "$driver/repeat-flip148" "$lab/careRayBindingQA"
```

### Frame and device checks

On 12 December 2026 these five Mik01 runs reached Charlie on
[the same route](#reproducing-the-route), completed the countdown,
returned 4 and exited with code 0. Each had Z = 3179 on frame 51.
The driver used a private desktop, `OW_SHADOW=0`, `OW_CD_FINDER=gog`
and a separate test copy for each graphics wrapper. The wrapper
in Direct3D was [dgVoodoo2](renderer.md#direct3d-on-dgvoodoo2).

| Local run | Build batch | Mode | Polls | Ticks | Blt | Flip |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| `frame-soft` | 146 | GOG software | 1,849 | 3,698 | 1,858 | 0 |
| `frame-flip` | 146 | Direct3D flip | 1,858 | 3,716 | 3 | 1,964 |
| `frame-win` | 146 | Direct3D windowed | 1,858 | 3,716 | 1,967 | 0 |
| `key-soft` | 147 | GOG software | 1,849 | 3,698 | 1,858 | 0 |
| `buf-repeat` | 147 | Direct3D flip | 1,855 | 3,711 | 3 | 1,961 |

Blt and Flip count adapter calls including setup. All returned zero.
The two scene dispatchers ran once per gameplay poll. In each
Direct3D run the direct and copied target checksums agreed at all
16 sample points. These readbacks precede final presentation.
There is no claim of displayed pixel parity or real device testing.

- Batch 146 matched 491 installs. The driver set movement after
  polling. All three device stages ran, but the keyboard status
  was zero and none of the three physical state readers ran.
- Batch 147 matched 494 installs. The driver supplied only synthetic
  movement data at the keyboard interface during polling, temporarily
  selecting source 1 and the specified bank. It supplied neutral
  values for the three special keys. Software ran 1,849 immediate
  reads in mode 0. Direct3D ran 1,855 buffered reads in mode 1 with
  1,576 repeated presses, 44 releases and 1,576 sequence calls.
  This tests movement through the merge and bindings. It does not
  establish that any terminal sequence callback ran.
- The first buffered trial `key-flip` sent a single press while
  holding a direction. I stopped it after 1,300 draws with the
  player stationary. The two 14-second controls `buf-control` and
  `buf-check` reproduced this. The first left the GOG event reader,
  merge, key read, clear and sequence functions in control (489
  installs) with a simulated GetDeviceData. The second used all
  494 installs. All 50 shared SIM records matched after removing
  wall time. Both had consumed the one press by frame 150.
  At `0x4F383A` the binding reader checks the mode and at
  `0x4F384B` clears a consumed key in nonzero modes. The successful
  run repeats movement events while held. This change affects only
  the external driver. The three stopped runs have exit 777 and
  are excluded from the mission results above.

The ordinary batch 147 DLL in `careKey147` passed all 19 Watcom
suites with the GOG sine table. Its SHA-256 is
`7790255b6036d8a2161df3c155a7606d89de3b08a958a7215990ccb15ca026a8`.
The diagnostic builds differ. Local receipts `phase2-display/frame-146.json`
and `phase2-display/keys-147.json` under
`OpenOutwars-work/build/native-7611ec5` record the source and binary
hashes, controls and per-run files. No diagnostic code is required
for the production DLL.

To repeat in this workspace, run these commands in a fresh PowerShell
session inside that directory's `wrappers-1212` folder. Use new output
names each time. The two controls stop by design.

```powershell
$env:OW_SHADOW = '0'
python -B play.py repeat-soft146 careRayFrameQA GOG 100 mik01 0 walk
python -B play.py repeat-flip146 careRayFrameQA DG 100 mik01 1 walk-flip
python -B play.py repeat-win146 careRayFrameQA DG 100 mik01 1 walk
python -B play.py repeat-soft147 careRayKeyQA GOG 100 mik01 0 walk
python -B play.py repeat-original careRayBufferControl DG 14 mik01 1 walk-flip
python -B play.py repeat-events careRayBufferQA DG 14 mik01 1 walk-flip
python -B play.py repeat-flip147 careRayBufferQA DG 100 mik01 1 walk-flip-repeat
```

Check `trace.txt` for ENTRY counters, PATH, PRESENT, FIXTURE, END
and RESULT, then `end.json` for the DLL identity, renderer and exit.
From the repository run `python -B tools/phase2_inventory.py --hook-log LOG`.
For a historical or control build add `--hook-source SOURCE` using
that build's saved `src/hook/dinput_proxy.c`. This compares the log
with the saved table and omits the current checkout's inventory.

### Input poll verification

The [batch 144 replacements](replacements.md) ran inside the GOG 1.0
host on 12 December 2026. Both runs reached Charlie on the
[same route](#reproducing-the-route), completed the countdown,
returned 4 and exited with code 0. Both recorded Z = 3179 at frame 51.
The [inventory](../tools/phase2_inventory.py) matched the 454 installed
entries in each log with comparisons disabled.

| Run | Renderer | Polls | Ticks | Key reads | Key sets |
| --- | --- | ---: | ---: | ---: | ---: |
| `input-soft` | GOG software | 1,858 | 3,716 | 182,208 | 1,562 |
| `input-dg` | dgVoodoo2 Direct3D flip | 1,849 | 3,698 | 181,331 | 1,553 |

The diagnostic build counted all twelve new entries. Ten ran in
each mission. The mode getter at `0x4DCFA4` and the reset at
`0x4DD008` saw no calls. The [offline tests](../src/hook/test_mission.c)
exercise the reset with modes -1 through 4. The driver lets the game
poll, clears the merged table and sets the movement keys through
`0x4DD09C`. This exercises the new setter but leaves physical keyboard
input unverified. Each of 16 Direct3D target samples matched its
surface copy. Final display parity is still open.

The ordinary build `careInputChecks` passed all 19 Watcom suites.
Its DLL SHA-256 is
`82d12197682cc8c6ec4f0f902367e82b15826e40d3d1cb41158f6d835b1c579a`.
The driver build `careRayInputQA` has DLL SHA-256
`ccc3d7075a7a2b1a1fbe7503161249b073062db2566154020577b1336bb128df`.
Under the local `OpenOutwars-work/build/native-7611ec5/` directory,
`phase2-display/input-poll.json` identifies both builds and logs.
To repeat the checks, run these commands in a fresh PowerShell
session from its `wrappers-1212` directory. Each run needs an unused
output name and the corresponding disposable game copy.

```powershell
$env:OW_SHADOW = '0'
python -B play.py repeat-soft careRayInputQA GOG 100 mik01 0 walk
python -B play.py repeat-dg careRayInputQA DG 100 mik01 1 walk-flip
```

Check the `INPUT`, `END` and `RESULT` lines in each `trace.txt` and
the exit in `end.json`. From the checkout, run
`python -B tools/phase2_inventory.py --hook-log PATH` on each new
`owhook.log` using the source revision that built the DLL.

### Running without original comparisons

At batch 143, all four Mik01 runs on 12 December 2026 reached Charlie,
returned mission result 4 and exited with code 0. The driver supplied
movement keys on the [same route](#reproducing-the-route) and kept
`OW_CD_FINDER=gog`. The inventory matched all 442 installed names
and their comparison flags to [the source](../src/hook/dinput_proxy.c)
for each run.

| Run | Mode | OW_SHADOW | Original comparisons enabled | Draws | Ticks |
| --- | --- | --- | ---: | ---: | ---: |
| `nocmp-soft` | Software | `0` | 0 | 1,858 | 3,716 |
| `nocmp-dg` | Direct3D flip | `0` | 0 | 1,863 | 3,732 |
| `default-soft` | Software | unset | 56 | 1,858 | 3,716 |
| `nocmp-win` | Direct3D windowed | `0` | 0 | 1,845 | 3,690 |

To repeat the comparison, start a fresh copy of the same build
with `OW_SHADOW=0` in its environment, then repeat with the variable
unset. Keep a separate `owhook.log` per launch. From the checkout
run `python -B tools/phase2_inventory.py --hook-log PATH` for each.
The command verifies installs against the current tables. It cannot
determine execution counts or prove a mission result. Check the
countdown and `RESULT` in `trace.txt` and the exit in `end.json`.
Only comparison calls are optional. The host and other original
dependencies in the [inventory](#phase-2-dependencies) remain.

The first three runs used `careRayOptionalQA2` (DLL SHA-256 prefix
`2c737e8900c21f3e`). In both runs with comparisons disabled,
`atoi` incorrectly logged a live comparison before checking its
original pointer. The final build conditions that message and four
similar messages on the pointer. Those five logging conditions were
the only changes between the two diagnostic source trees.
`nocmp-win` used `careRayCheckedLogQA` (`5e77a243342b0143`) and
reported no live comparison messages. The ordinary build
`careRayCheckedLog` passed all 19 Watcom suites with DLL SHA-256
`b9e7ea7c3dae96b2039db0c0c9655c1bf0e4615d5b7f5c72c0eb89b9f8ff0d88`.
Local receipts `comparison-option.json` and `comparison-log.json`
are in `OpenOutwars-work/build/native-7611ec5/phase2-ray/`.

### Segment and mission verification

On 12 December 2026 the [batch 143](replacements.md) diagnostic
build `careRayGeoCheck2` used the C sphere and clipping results
throughout Mik01. For each sphere call it checked the result against
GOG on the same inputs. For clipping it gave GOG copies of both
endpoints and compared acceptance and all six final coordinates,
including rejected segments.

| Run | Mode | Sphere tests | Clips | Clips editing a point | Differences |
| --- | --- | ---: | ---: | ---: | ---: |
| `geom-soft` | Software | 2,696,915 | 774,194 | 32,551 | 0 |
| `geom-dg` | Direct3D flip | 2,691,177 | 775,868 | 31,275 | 0 |

Both runs returned 4 and exited with code 0. After each mission,
the same 30,000 generated cases per routine also matched (seed 361,
sphere margin 0). The local `phase2-ray/geometry.json` records both
runs. The ordinary DLL in `careRayGeometry` has SHA-256 prefix
`ce6f65b77c071ee3`, the comparison build `4c24170ba6149004`.

After replacing the mission stores, `careRayStore` passed all 19
Watcom suites. Its ordinary DLL has SHA-256
`69c272860a2268c2e859552114bfe4bb2348eb8e80a57ba8818aa51da34f0943`.
The separate `careRayStoreQA` driver used the same C cores with
the extra walk, sort, sphere and clip comparisons removed. It used
the [route below](#reproducing-the-route) in all three modes.

| Run | Mode | Draws | Ticks | Result | Exit |
| --- | --- | ---: | ---: | ---: | ---: |
| `store-soft` | Software | 1,860 | 3,720 | 4 | 0 |
| `store-dg` | Direct3D flip | 1,858 | 3,716 | 4 | 0 |
| `store-win` | Direct3D windowed | 1,856 | 3,713 | 4 | 0 |

All three logs show 442 installs with the GOG CD option. Of these,
56 retain original code for checks. `tools/check_trampolines.py`
verifies their instruction boundaries. Check each adapter in
[dinput_proxy.c](../src/hook/dinput_proxy.c) to determine which
result is used and whether the original contributes side effects.
The [earlier walk comparison](#hierarchy-walk-verification) predates
the two additional installs. The new runs use the same wrappers
and private desktop. The diagnostic DLL has SHA-256
`dc3916e8be306564344ed45fed34eca357281d58c67b7d8768f46210e17f9f96`.
Local `phase2-ray/mission-stores.json` identifies the logs, samples
and builds under `OpenOutwars-work/build/native-7611ec5/`. The
session field checks use test data. Live multiplayer remains open.

### Hierarchy walk verification

On 12 December 2026, the repaired C walk at [0x4C8FD0](replacements.md#39-hierarchy_raycast-at-0x4c8fd0)
kept the player at Z = 3179 on frame 51 in five Mik01 runs. All five
used 440 installs with [the same steering procedure](#reproducing-the-route).
Each reached Charlie, finished the countdown, returned 4 and exited
with code 0. Software used GOG's wrapper. Direct3D used
[dgVoodoo2 2.87.6](renderer.md#direct3d-on-dgvoodoo2) on a private
desktop. Flip means the game used its fullscreen back buffer while
the wrapper kept the output windowed.

First, the diagnostic DLL in `careRayShadow` ran the C walk on a
separate copy of the result and scratch blocks and restored node
+0x10 before calling the original. The original controlled the game.
The first 0x34 result bytes and the distance at scratch +4 matched
on every call.

| Local run | Mode | Queries | Box hits | Terrain hits | Misses | Differences |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `ray-reference` | Software | 67,726 | 11,973 | 30,168 | 25,585 | 0 |
| `ray-d3d-reference` | Direct3D flip | 70,416 | 12,810 | 31,099 | 26,507 | 0 |

Neither comparison exercised type 11 or sibling search. Those have
[synthetic tests](../src/hook/test_heightfield.c). The comparison
does not cover every scratch byte or side effect.

Next, `careRayVerified` ran the C walk directly. The C texture sort
callback at `0x4D46B0` supplied the result while the diagnostic
checked each return value against the original. All 1,948 agreed.

| Local run | Mode | Draws | Ticks | C walk calls | Sort comparisons |
| --- | --- | ---: | ---: | ---: | ---: |
| `walk-release-soft` | Software | 1,858 | 3,716 | 70,088 | 0 |
| `walk-release-dg` | Direct3D flip | 1,857 | 3,714 | 66,594 | 942 |
| `walk-release-win` | Direct3D windowed | 1,849 | 3,698 | 69,956 | 1,006 |

All three Direct3D runs returned the expected render target at
16 sample points apiece. The direct and copied surface checksums
agreed at each sample. This checks the readback path. It does not
prove that every displayed pixel matches the original.

The ordinary DLL in `careRayFit` passed all 19 Watcom suites with
the GOG sine table. The table below identifies the builds separately.
The local receipt `phase2-ray/verification.json` under
`OpenOutwars-work/build/native-7611ec5/` records the sources,
builds and files for each run under `wrappers-1212/<run>/`.
Check `owhook.log` for install and comparison counts, `trace.txt`
for samples and mission result, and `end.json` for the exit code.

| Build | DLL SHA-256 |
| --- | --- |
| Ordinary | `5b0b3d62372c191a4ddec28552f0954567e1ee0dcbbe75907469e22e127a9414` |
| Original walk in control | `5dbb04ea4373d8ebf746077043130a0ac2cfa66120254e2ab558e5454e68e872` |
| C walk in control | `34516442758308a6158fed0bd30190b735303f327e3b76270b270072adb2e7d2` |

### Phase 2 dependencies

Run `python -B tools/phase2_inventory.py --details` from the root.
It compares the [map](../symbols/outwars_gog_1.00.csv) with the
[hook tables](../src/hook/dinput_proxy.c) and calls in the C sources.
At batch 170 the CSV has 1,190 records including 787 functions, 746
marked `reimplemented src/`. The map separates the `0x4984D4` object
reader from the file variant at `0x49858C`, folded into the loader.

- 718 potential installs include the optional CD finder. Each has
  a function row. The 28 marked functions without a separate install
  include two queue operations, `col_push`, field stores, three
  window getters, two viewport helpers, three display helpers,
  both bucket links at `0x4F3150` and `0x4F319C` and two coverage
  helpers at `0x4F9730` and `0x4F9780`.
  Callers in the original executable can still use these entries.
- The 41 unmarked functions include 22 network accessors, two save
  path or display accessors, three stubs, nine runtime or startup
  functions, the GOG help launcher and four mixer backends.
  The combined scan finds the four backends
  listed in the [sound checks](#mixer-and-runtime-dependencies), the launcher,
  `fopen`, `fgetc`, `ungetc`, `operator_new`, `sprintf`, `malloc` and `free`.
  Keep allocation and release in the same runtime.

The literal scan counts 1,225 calls, including the three packet
addresses passed to `send_packet`. The supplemental scan adds 69
references to 60 targets, 43 of them new. These include the three
original HUD callbacks and four timed switch bindings. It covers
selected local function bindings, argument positions, conditional
choices, dispatch tables and the CD finder macro. A binding counts
once even if the local is invoked many times. The imported targets
are two DirectDraw, two DirectPlay and four IMM32 thunks.

| Destination | Literal targets | Literal calls | Combined targets | Combined references |
| --- | ---: | ---: | ---: | ---: |
| Potential hook | 357 | 781 | 367 | 808 |
| Mapped function without a hook | 9 | 20 | 12 | 24 |
| Confirmed import thunk | 6 | 7 | 8 | 9 |
| No matching function or import thunk | 274 | 417 | 302 | 453 |
| Total | 646 | 1,225 | 689 | 1,294 |

Of the 689 targets, 322 lack a separate install and 310 lack a
function row. These sets overlap. Some targets may be runtime
services. The scan misses callbacks, some computed calls, calls
made entirely within the executable and direct import-table reads.
See the [latest measurements](#measured-dependencies-after-batch-170)
for evidence of which calls executed.

The original action handler at `0x41EFD4` remains registered at
`0x41EF03`. The 320 bytes at `0x5279F4` contain 33 distinct
zero-terminated sequences, each followed by an action ID. IDs 0
through 32 appear once each. The jump at `0x41F05D` indexes
`0x41EF50`. Entries 7, 17, 25, 26 and 27 go to the common tail at
`0x420177` after shared setup. Check the handler with simulated
inputs before replacing it.

The [software dispatcher comparisons](#original-comparisons-for-batch-167)
cover the twelve packet kinds. Preserve the coverage counters for the
[unexplained solid calls](#preliminary-runs-for-batch-167). If the gap
returns, record the kind, vertices, edge slot and Y range at the
first affected packet, then compare the same inputs with the original.

The [match settings](#match-settings-and-opening-motion) wrappers
fold three four-byte accessors. Other callers can still reach their
original entries. Keep the 22 mapped field accessors separate from
the wrappers.

Next, compare the 33 remaining mission calls in `targets-170.csv`
against their callers. The four calls at `0x453408`, `0x4A31D8`,
`0x4B59D0` and `0x4D03D4` each ran once per walk during the mission
interval. Check the associated setup and cleanup paths before
assigning names. For [landing](#landing-measurements), trace the
position changes within `0x42F8E0` between the addition at
`0x42BD75` and the copy at `0x42B1CB`. Keep the exact frame-51
check and preserve timing outliers.

Investigate the [new HUD and sound calls](#measured-dependencies-after-batch-163)
alongside `0x4E1750` and `0x4E427C`, each reached once per mission
poll. Retain the caller check at `0x432704` and its
verified return at `0x453F1F`.
The four mixer backends at `0x4D0BAC`, `0x4D1448`, `0x4D1870` and
`0x4D1AA8` still need a decision. The [movie checks](#movie-and-shutdown-checks)
cover the quit handoff to the original Watcom runtime.

### Earlier 439-entry checks

The runs below predate the repaired hierarchy walk. They retained
the original walk and compared individual terrain cells.

**Direct3D follow-up.** The [dgVoodoo2 comparison](renderer.md#direct3d-on-dgvoodoo2)
now shows a moving 3D scene through mission completion, recorded from
the game's RGB565 back buffer. A windowed Direct3D target rejected
with `0x887602EB` gets one video-memory retry. The GOG wrapper's final
display remains unverified. Keep the wrapper and recordings outside
the checkout. All 19 suites passed in `careDGValid`.

**Final verification after the palette correction.** Both 439-entry
runs reached Charlie, completed the countdown, returned 4 and
exited with code 0. Each logged 100,000 cell checks with zero
mismatches. The [render buffer comparison](#render-buffer-comparison)
explains the change and why the displayed Direct3D image still
needs checking.

| Mode | Local run | Polls / draws | Ticks | Health / armor | Test DLL SHA-256 prefix |
| --- | --- | ---: | ---: | --- | --- |
| Software | `careSoftProof` | 1849 | 3698 | 47 / 21 | `579ae701919b4853` |
| Windowed Direct3D | `careD3DProof` | 1858 | 3716 | 42 / 19 | `674585496f20dfb4` |

`care-receipt.json` under the local build directory below records
the file hashes. The ordinary DLL in `careDelivery` passed the
build and its companion suites. The playtests used separate
diagnostic DLLs.

### Recorded run

The [one-minute video](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88)
and the two README screenshots come from a separate native Windows
run on 12 December 2026 with the fixes in `6371f90`. The diagnostic
DLL loaded Mik01 directly and supplied movement keys as described
below. It recorded the game's windowed software surface at display
object +0x14 before each call to `0x4E74C0`. All 1,849 reads returned
success at 640 × 480 in RGB565. The MP4 contains every frame in order
at the measured average rate over 60.03 seconds. Audio was not captured.
The two PNGs were exported directly from the frame data before video
encoding. Game footage is from Outwars (SingleTrac / Microsoft, 1998).

| Evidence | Frame | SHA-256 |
| --- | ---: | --- |
| [Route instructions](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d) | 325 | `e37deabc6a6468fabd75ee8c3d45b261635a5f55dd12c91dd9697ba3de79b094` |
| [Mission complete](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1) | 1495 | `170476d4cd1807a7aa5bf967305e3a0ca81508ac13627da5e27a32f0791537fb` |
| [Full recording](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88) | 1–1849 | `07f17293178a086501fb363630d05997a7e95996eac167ef9ed327705e14cbac` |

In the local `careFilmed` run, `owhook.log` lists 439 installs and
100,000 cell comparisons with zero mismatches. At frame 1490 the game
queued the full 720-tick delay. These lines from `trace.txt` show the
event and the result after the countdown.

```text
SIM ms=51890 f=1490 ticks=2986 poll=1490 draw=1489 xy=42652,63599,4288 rot=0,0,1332 hp=47 armor=21 live=16384001 gate=0,0,0,0 q=1,720 win=1,1 key=1
END ms=63500 f=1849 ticks=3704 poll=1849 draw=1849 xy=42893,63453,4288 rot=0,0,1332 hp=47 armor=21 live=6553601 gate=0,0,0,0 q=0,0 win=1,1 key=0
RESULT ret=4 AL=4 setup=0
```

`end.json` records process exit 0 with no forced stop. The recording
DLL SHA-256 was `64fb570109c20705352cbacefeb8c46f6a9aa7a029f1762c0d4bfe60780cd491`.
The Direct3D results below come from different runs.

### Reproducing the route

These were instrumented runs in an isolated copy of GOG 1.0
(`outwars.exe` SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`).
The local test driver started Mik01 directly with `/g` and
`OW_CD_FINDER=gog`, kept the game active on a private desktop
and suppressed settings saves. It simulated Up, Left and Right
after polling. It did not set position, health, triggers or outcome.
The driver and game files are outside this repository.

From the start, wait 50 simulation ticks. Aim west of the dropship
at (36500, 48000) in game coordinates, turn toward (36400, 67200)
once Y exceeds 47300 and turn toward Charlie at (44224, 62720)
once Y exceeds 65700. Release the keys when the end event queues.
The direct approach stalled near the ship. Check trigger 0
(`ReachShip`) in `misn/Mik01.mis` with [mis_tool.py](../tools/mis_tool.py).
Unit 0 must reach navigation point 1 at (1382, 1960, 131), radius
50, in mission units. The success action in [mission.c](../src/hook/mission.c)
queues result 4 at `0x47AC6C` with a delay of `0x2D0` ticks.

### Before the palette correction

Each row used 640 × 480 at 16 bits and returned mission result 4
and process exit 0. Each poll count matched its draw count. The
six-entry controls retained settings load and save, display mode,
DirectDraw initialization, mission loading screen and mission loop.
The control therefore still includes the test driver.

| Renderer | Installed entries | Polls | Ticks | Final X, Y, Z | Health / armor | Local run |
| --- | ---: | ---: | ---: | --- | --- | --- |
| Software | 439 | 1849 | 3698 | 42897, 63456, 4288 | 47 / 21 | `careWest2` |
| Software control | 6 | 1857 | 3714 | 42866, 63478, 4288 | 37 / 17 | `careSoloControl` |
| Windowed Direct3D | 439 | 1858 | 3716 | 42871, 63476, 4288 | 47 / 21 | `careGameD3D` |
| Windowed Direct3D control | 6 | 1860 | 3720 | 42895, 63452, 4288 | 46 / 20 | `careGameD3DControl` |

The local evidence is under `OpenOutwars-work/build/native-7611ec5/<run>/`.
For each row, `trace.txt` records the first presentation, countdown,
final state and result, `owhook.log` lists installs and comparison
counts, and `end.json` identifies the binaries and exit status.
The software test DLL SHA-256 begins `8b01180528b91b50` and the
windowed Direct3D test DLL begins `0aa1c1b16be29925`.

### What changed and what remains open

- **Terrain.** In the idle comparison, restoring `0x4C8FD0` moved the
  frame 51 height from 2327 back to 3179 (`trial36` and `trial35`).
  The earlier replacement skipped its queued root and was disabled
  for those runs. The [repaired walk](#hierarchy-walk-verification)
  now visits the root and its children.
  With the original walk, the old cell test at `0x4CB48C` disagreed
  5,454 times in 10,000 comparisons (`careOff`). The corrected
  endpoint and triangle tests matched the first 100,000 comparisons
  in the 439-entry runs. The separate contact walk at `0x4E82E4`
  now unwinds the zero-based matrix stack child first. See
  [the ledger](replacements.md) entries 38, 39 and 138 and
  [test_heightfield.c](../src/hook/test_heightfield.c).
- **Display.** Both Direct3D runs recorded the renderer flag and
  nonzero device, viewport and surface at first presentation.
  The test requested windowed mode **in the game** (display object
  +0x70 set to zero). Changing only the wrapper presentation failed
  (`careWindow`). Fullscreen `0x4EF420` returned a mode error from
  DirectDraw (`0x8876024E`, unsupported mode, `careD3D`). The original
  routine also reached message 5 before the first frame
  (`careD3DControl`). See `flip112_cases` in
  [test_render.c](../src/hook/test_render.c). No production setting
  forces windowed mode.
- **Limits.** This establishes that the mission can finish in both
  renderers. Timing, position and damage varied. Compare like-for-like
  frames, visible messages, hit indicators, audio, physical input
  and a menu launch with the normal DLL on native Windows. The
  [paired session test](multiplayer.md#offline-session-test)
  still needs a live two-install comparison.

### Render buffer comparison

To compare the two builds in each renderer, two additional short runs
per build checked the game's own offscreen surface (display object
+0x14). They sampled frames 1–4, 10, 20, 30, 40, 50, 60, 80 and
100. The local driver in `careSoftTile/src/hook/qapixels.c` and
`careTileA/src/hook/qapixels.c` took 32-bit FNV-1a checksums of
the active bytes in each of 48 tiles of 80 × 80 pixels, omitting
pitch padding. The three reads around `0x4E74C0` and after
`0x4E7CCC` agreed within every sampled frame. The short probes
ended at their deadlines. No screenshots were saved.

**Software.** In `careSoftFull1`, `careSoftFull2`, `careSoftControl1`
and `careSoftControl2`, all 48 tiles changed over time. Ticks,
position, rotation, health and armor agreed through frame 60.
Across those ten samples, 130 of 480 tile comparisons were
repeatable within each pair and differed between pairs. Restoring
just `convert_palette_alloc` (`0x4FEE24`, `careSoftNoPalette`)
matched the control on all 130. The two corrected assertions in
`test_render.c` failed before the fix (`carePaletteRed/build.log`).
Passing the last push at `0x4FEE44` as stack slot zero in
`render.c` matched all 130 with the replacement enabled
(`careSoftProof`). This comparison excludes unstable tiles and
does not establish full-frame identity.

**Direct3D.** The player state matched through frame 100 in
`careTileFull1`, `careTileFull2`, `careTileStock1` and `careTileStock2`.
The latter two used the six-entry control. Only tiles 0–2 and 42–45
changed within each run (row-major, zero-based). Even successive
control runs had different raw checksums in every tile. The
readback did not capture a moving center scene. Check the final
displayed output separately before drawing any conclusion about
Direct3D image parity.

## PR #2 review by Coda

The review started from [Muse Code's batches 122-142](https://github.com/CodaLilitari/OpenOutwars/pull/2) at `823994b`. Commits `6be0528`, `3600b9c` and `0660653` incorporate the reviewed parts of Muse Code's follow-up and the fixes below. Batch 142 restored the player damage handler at `0x471C5C`. The text broadcast is the adjacent function at `0x471C2C`.

- **Mission loading.** Muse Code's follow-up correctly passes the table and size to `0x4F31E8` and the archive name and flag to `0x4CD344`. The review also restores all six stack words for `0x4E1444` (`ret 0x18` at `0x4E1494`) and the file buffer and limit for `0x4CE038` at `0x48BBAC` through `0x48BBB8`. Without the buffer, the ramp read returned zero bytes. Keep temporary diagnostics out of the hook table. The empty string at `0x52334D` sits beside another terminator and the logo path at `0x52334F`. It has no room for a mission name.
- **Mission loop.** `mission_run` (`0x47916C`) loads the briefing and runs the simulation. Its C string loader takes the handle stored at `0x12B20F8`. Text measurement uses the same device context to select, measure and restore the font (`0x4918C6`, `0x491954`). List controls reserve 56 bytes for the font metrics (`0x44A8D3`). The loop passes the world pointer, current player and view buffers and computes elapsed ticks. See `test_mission.c` and `test_spt.c`.
- **Rendering and motion.** See `test_render.c` for palette depth, sprite clip scratch space and the shared normal cursor. See `test_motion.c` for PRN reopen registers and independent 57-value frames. The [ledger](replacements.md) records the call sites.
- **Menu launch.** `mission_start` calls `net_session_update` even offline. At `0x4DA91F` the game reserves 0x84 bytes and passes ESP in EAX to `0x50C660`. The old replacement passed zero. The write at `0x50C66D` faulted with either version of `mission_start`. Restoring just the original session update let the same test finish. The fix supplies a writable local buffer before the gate. `sess115_cases` exercises both branches.
- **Register preservation.** The two-argument bridges in `regs.asm` must preserve EBX and ECX for their caller while loading the inner call's arguments. All five original cases in `test_regs.c` failed the EBX check before the fix. A sixth case covers `ret 4` because the original angle blend consumes one stack word (`0x415090`, `0x41511C`).
- **View transforms.** `0x4C6084` uses matrix rows, like `0x4C5FF8`. The two 32-bit paths take signed integers up to the calculation. See the asymmetric and large-coordinate cases in `test_vec.c`. The aggregate vector comparison changed from ten mismatches at 100,000 calls to zero in the controlled run.
- **Shutdown.** The original mouse initialization at `0x50FD38` can release interfaces without clearing their slots (see `0x50FE81` onward). Both versions of the mission loop reached the same second release at `0x50FD14` after a failed setup. The loading hook now clears only the two stale slots when the count stored at `0x4CDA49` and both state fields at `0x1355EE0 + 0x278/+0x27C` are zero. The suite includes a valid zero-button case.

### Verification

1. Run `src/hook/build.ps1 -Test -Watcom <toolchain> -Out <external-directory> -SinTable <path-to-sintab.dat>`. All 19 suites passed without warnings or skips. Run `python tools/check_trampolines.py` with Capstone. All 56 shadow trampolines pass. At `823994b` the pixel conversion trampoline split the instruction at `0x4E8143`. Copying seven bytes fixed the fault seen during `0x4DF338`.
2. In a private GOG 1.0 copy, the uninstrumented DLL with `/g` and `OW_CD_FINDER=gog` installed 440 distinct hooks. This option leaves the original CD finder in place. Windows reported the hidden process responsive at 5 and 25 seconds. The test stopped it at the deadline.
3. In a separate diagnostic build, selecting the main screen at `0x4C4ECC` loaded `shelldb\main.spt` and dispatched events 9 and 15. The active flag matters. `0x4D9905` can wait on an inactive window inside `0x4CDD80`. Skipping that wait can allow drawing while the simulation is paused. Count simulation calls at `0x47A816` independently of draws at `0x47A82E`.

### Controlled single-player comparison

On a disposable copy, the diagnostic adapter marked the private game window active internally (`0x1356468`), left input polling in place and suppressed the settings write at `0x46D6B8`. None of those changes belong in the distributed DLL. The two control runs kept the other replacements active and selectively used the GOG functions listed below.

| Launch | Original routines restored in the control | Observation in both runs |
| --- | --- | --- |
| Private `oasis1` literal on the direct path | `mission_run`, `hud_broadcast_text`, `player_take_hit` | Frame counter reached 150. AL returned 5. The replacement counted 159 polls, simulation steps, updates and draws. |
| Set `0xA045C8 + 0x40` to `oasis1` before `0x48B5DC`, then call `mission_start` (`0x48B728`) at shell dispatch | Same three plus `mission_start` and `net_session_update` | Frame counter reached 150. The result byte at `setup+0x5D` was 5 (`0x48B9B9`). |

In all four runs, at frame 20, sending the same test string twice put one copy in the first active player's queue. Count and write index both went from 0 to 1 and stayed there on the repeat. Hit mode -4 produced 60 at +0x461A. A second call with EDX=100, EBX=2 and ECX=1 changed health from 50 to 49, armor from 28 to 27 and the timer at +0xAA to 600. At frame 120 the adapter queued result 5 with delay 80 through `0x47AC6C`. All four processes exited with code 0.

### Interactive single-player check

The test used the normal 32-bit DLL with all 440 configured hooks on a disposable GOG 1.0 installation. The control used the same installation without the proxy. Both used `/g`, the GOG display wrapper and software rendering (`Renderer=0`) in an 800×600 Xvfb display under Wine 9. The proxy ran with `OW_CD_FINDER=gog`. The tested DLL had SHA-256 `08588ea1fcd99e94779dcb1838b8fc5901f0a5eb03751c802b642dc947d41940`. The driver sent keyboard and mouse events to the game window. It neither selected a mission in memory nor forced a result.

1. From Graphics, press Escape twice. Select Single Mission with Down and Return. Press Return on `ia01` (Exercise 1), then Return again in the briefing. Click Continue in the briefing and click Launch on the next screen.
2. Hold Right for about half a second, then Up for about a second. The view turned and the player moved. Press Alt+X, then Down and Return to leave the mission.
3. Click OK in the debrief, Back in the briefing and Exit in the main menu. No game was saved.

On the first pass the control used Escape to return to the briefing after OK. On the repeat, both runs followed the steps above. Seven full 800×600 comparisons on the first pass had zero differing pixels against the original game. They covered Graphics, the main menu, mission selection, briefing, the launch screen, debrief and the return to briefing. Four samples of the center HUD panel (360×90 at x=218, y=509) also matched exactly, at rest, after turning, after moving and while paused. These samples exclude the radar and player figure. Movement was visible in both runs. Frame timing and the rest of the 3D image were not compared pixel for pixel.

The [replacement ledger](replacements.md) gives the call sites and tests for the failures this route exposed. The shell needed file-mode picture loading (`0x4906EC`), separate hit and focus polygons (`0x49405C`, `0x493DA9`) and the white scrollbar color key (`0x48AC40`). The launch fault at `0x452D15` traced back to the missing angles pointer at `0x41359F`. The HUD needed group 6010 (`0x4215A6`). The player pose needed the skeleton table entry's address (`0x4157B7`).

A separate diagnostic run retained the original motion advance at `0x41580C` so the game called the individual samplers through their comparison hooks (439 hooks total). After fixing the angle blend call, the aggregate motion check still found one difference in 100,000 calls. At loop wrap, interpolation between equal endpoints returned 127 instead of 128. Preserving equal components in `motion.c` brought the repeat to zero differences in 100,000 calls. See `test_motion.c` for the boundary case.

On the first pass the Linux launcher reported signal 9 after Exit with and without the proxy. Its cause remains unresolved. For the repeat, a small Windows launcher started the game with `CreateProcessA`, waited on the game process handle and read `GetExitCodeProcess`. Both copies returned 0. The only pixel differences across the same eleven comparisons on this repeat were 4,577 pixels inside the animated emblem on the main menu (x=104–186, y=48–129). The emblem also changed between visits in the original game alone. The full main menu matched on return.

**Limits of the Wine check.** With `Renderer=1` the original game faulted at `0x4F0CF8` under this display. This comparison covered software mode only. See the [subsequent native check](#native-windows-mission-check) for mission completion, windowed Direct3D and remaining tests.

## 10 December pickup by Coda

Coda resumed from Muse Code’s [commit `40ed8cc`](https://github.com/CodaLilitari/OpenOutwars/commit/40ed8cc14a313abea0d48ad62f1eac1f2377a511). Commits `351cb71` and `bcb65bd` contain the corrections below. At that checkpoint batch 121 was disabled after an access violation. [PR #1](https://github.com/CodaLilitari/OpenOutwars/pull/1)

- **Hit direction.** In the GOG executable, `0x471D0B` sets the high word of a zero-X direction to one. At `0x471D16`–`0x471D1F` the game passes the negated low word as Y and the negated high word as X to `atan2_fixed`. The C core had those arguments reversed. A rear hit at heading zero failed three indicator assertions before the correction. The mission suite now checks that case, the direction writeback, and the enabled, disabled and suppressed hit-particle paths. Its particle table includes a complete record for kind 12.
- **Animation export.** The BVH exporter carries each joint's Euler angles across turn boundaries using the signed delta in `src/hook/motion.c`. Across 59 shipped motions on the scout skeleton, all 265,725 rotation values retained their keyed orientations and all adjacent deltas matched the sampler. There were 584 wrap crossings. The CLI also reports an unsupported model when the bone-0 transform is absent.
- **Symbol imports.** Quoting the 449 annotations containing unquoted commas restores their full text in standard CSV readers. At that checkpoint the map had 882 rows, 479 functions and 420 functions marked as reimplemented.
- **Local verification.** All 18 Watcom suites passed in an external build directory, using `build.ps1 -Test -Watcom <toolchain> -Out <directory> -SinTable <path-to-sintab.dat>`. The 38 shipped mission files also rebuilt byte-for-byte with `mis_tool.py`. The live shell observations below are Muse Code's earlier runs. The [interactive HUD check](#interactive-single-player-check) came later.

The pre-merge launch check found duplicate registrations for the scrollbar setter at `0x48ADC0`. The table now installs `scrollbar_store_27c` once, using the tested setter. On the private GOG 1.0 copy, the corrected DLL logged 411 distinct hook installs and no install warnings. All 18 Watcom suites passed with the game's sine table. In hidden-window launches, stock GOG, the DLL from `40ed8cc` and the corrected DLL each exited with code 0 after about three seconds. These runs verify installation of the hooks. They leave sustained menu and mission behavior unverified on this build.

## 10 December addendum by Muse Code

Muse Code completed the Phase 1 mapping checkpoint and submitted Phase 2 batches 1–120 in PR #1. The outstanding Phase 1 items are interactive two-install TCP/IP play, retail CD hashes and exact historical compiler flags. The [replacement ledger](replacements.md) records the per-batch evidence. Muse Code reported running the 18 Watcom suites and checking that the GOG shell stayed up for 25 seconds during earlier batch tests.

- Layout: OS-free 64-bit-clean C cores in `src/hook/*.c`, Win32 adapters + hook table in `dinput_proxy.c`, `__watcall` assembly thunks in `thunks.asm` (tail-jmp for stack-argument originals). The COM seam is `ow_d3d_ops`; game callees stay by VA through the register bridges in `regs.asm` until replaced.
- Follow-up in batches 122-142 includes sound, display, networking, texture handling, rendering, motion and mission setup. The windowed present is `0x4F2BF4`, the HAL enumeration callback is `0x4F2DFC`, and the motion converter begins at `0x415E54`. At PR #2 the symbol map had 450 direct replacements among 490 functions. The [ledger](replacements.md) distinguishes the individual tests from hook installation.
- Process notes learned the hard way: dump from the exact function VA (linear-sweep span dumps desync and poison hook signatures — the live log catches them); new `owhook.h` declarations go at the end (ops typedefs are declared late); test exes need new `.obj` deps added in `build.ps1` (test_render→cd_find, test_mission/test_spt→vec); watch C: free space before deploy copies (an ENOSPC copy once deleted the deployed DLL mid-batch — hash-verify after copying).
- Toolchain (all outside the checkout under `OpenOutwars-work\` next to it): Open Watcom (`tools\watcom`, set `WATCOM`), Python venv with pefile/capstone (`venv\`), GOG copies in `outwars-gog\` / `outwars-gog2\` (never commit game files).

## 9 December handoff from Red

The models and their textures are now readable end to end. What changed since the last note:

- **`.TPC` textures are decoded.** Each record is a PlayStation TIM image with SingleTrac's extra flag bits, 8 bits per pixel with a 256-colour palette or a palette borrowed from another texture in the file. Colours keep red in the high bits, unlike the PlayStation. `tools/tpc_tool.py` lists them and writes them as PNG files; all 96 shipped files parse.
- **`.DPC` meshes and polygons are decoded:** vertices, the vertex normals that smooth-shaded polygons index, and each polygon's texture coordinates, texture index, blend mode and repeat flag. The game adds a file's first texture slot to each polygon's index when it loads.
- **`dpc_tool.py --obj` exports textured models.** It writes an OBJ with an MTL and the PNG textures used. Rendered, the alien laborer and the levels `rag01` and `anub01` come out coherent, including the repeating wall textures.
- **18 new symbols** for the texture loader, the model fix-up, the renderer and the fog colour ([reverse-engineering.md](reverse-engineering.md#models-and-textures)).
- **Zones and scale nodes are decoded.** Opcode 11 draws a detailed inside child when the camera is inside one of its volumes and a coarse stand-in otherwise; opcode 12 rescales coordinates by powers of 2 from the shift in the `.dpc` header. With both applied, 40,866 of 40,916 bounding spheres sit inside their parents, and the exports come out whole.
- **The marines' animations are decoded.** `.mc` files hold a root position and 18 rotations a frame; a transform node's u16 at `+0x34` names the channel that drives it, and the rotation order matches the BioVision source that one leftover `.prn` file preserves. `tools/mc_tool.py` reads them, and `dpc_tool.py --obj … --motion file.mc --frame N` poses a model with one frame.
- **Vertical sprites and opcode 15 are read.** A polygon of type 1 is a sprite that turns only about z, sized by two signed half-extents; opcode-15 nodes draw their children as they are.
- **Fog, clip range and detail level are traced** from the `.MIS` atmosphere block to the renderer ([renderer.md](renderer.md#fog-clip-range-and-detail-level)), with 17 more symbols. The software renderer fogs each colour channel at its own rate, while the Direct3D path averages them. Andrei decided that classic mode comes in two versions, one for each of the original's renderers ([renderer.md](renderer.md#classic-modes-parity)). The player's detail level scales the fog and clip ranges by 0.5, 0.75 or 1 and moves where levels of detail switch.
- **Levels of detail are decoded,** and the OBJ export now takes each one's nearest band. 767 of the 3,060 in the GOG levels list their farthest band first, so the export used to draw those coarsely; `mik01` now has 6,020 faces where it had 2,671.
- **Optional HD sound packs are on the [roadmap](roadmap.md#phase-3-modernise-subsystems-milestone-3e-3--opt-in-bridge-implemented),** to start from the methods of Andrei's Jedi Knight sound work.
- **The DirectPlay application GUID is found:** `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}`, which both builds put in their sessions. Neither build reads a lobby's connection settings, so a `.reg` file for lobby launchers would not help ([multiplayer.md](multiplayer.md#sessions-and-lobbies)).

The details, with the evidence for each, are in [data-files.md](data-files.md#other-formats-preliminary). To check the work yourself, with your own copy of the game:

```
python tools/dpc_tool.py --obj out/rag01.obj path/to/structs/rag01.dpc
python tools/obj_preview.py out/rag01.obj out/rag01.png --zoom 1.6
python tools/tpc_tool.py --png out/textures path/to/structs/rag01.tpc
```

`obj_preview.py` draws the export with its textures (it needs numpy and Pillow). Or open the OBJ in Blender and set the textures to repeat. Unit models come out the same way once `tools/ff_tool.py` has extracted them from `units.ff`.

**Other agents.** Andrei can also run Kimi Code and Muse Code on jobs. Give each one its own branch and its own clone of the repo. These jobs split off cleanly:

- the ramp fields, by finding the code that reads `g_world + 0`;
- ~~the `.SPT` dispatch (open thread 2)~~ — done 9 December 2026 by Muse Code, see below;
- how the game samples and blends the marines' animation channels (`0x415134`), for an animation exporter;
- ~~sorting the 246 functions that differ between the trial and retail~~ — classified 9 December 2026 by Muse Code: 13 GOG patches, 5 string-provable trial gates, 5 layout-only, 223 ordinary changes between the March and April builds ([trial-vs-retail.md](trial-vs-retail.md#code)). The Watcom version question in the same area is also settled: 11.0, by byte-comparing the runtime against the library source Sybase open-sourced ([binary-notes.md](binary-notes.md#toolchain-watcom-cc32)).

Each needs the person's own copy of the game, and AGENTS.md applies to every agent.

## Red's earlier Phase 1 checkpoint

We are in phase 1 of the [roadmap](roadmap.md): mapping the binary. No game code has been reimplemented yet. So far the work is reverse engineering, documentation and Python tools.

Decoded and documented in [data-files.md](data-files.md):

| Format | State | Tool |
| --- | --- | --- |
| `.ff` archives | confirmed from the code | `tools/ff_tool.py` |
| `.SPT` shell scripts | tokenizer, the 87-keyword table, the whole dispatch and the `Screen`/control structures ([data-files.md](data-files.md#spt-shell-scripts)) | `tools/spt_tool.py`: summaries, `--json`, and `--check`, which all 21 shipped scripts pass with no warnings |
| `.MIS` missions | the whole layout. Every shipped mission decodes to the last byte, every field has the Mission Builder's own name, and the trigger and action kinds are mapped to the code that runs them | `tools/mis_tool.py`: `--script` prints a mission's logic, `--roundtrip` rebuilds every byte, and `--build` writes a mission from JSON |
| `.RPC` ramps and `.GPC` groups | layout and consistency checks; some field meanings are observations only | `tools/ramp_tool.py` |
| `outwars.mml` network mission list | the whole layout | `tools/mml_tool.py`: lists, checks (duplicates, missing missions, the 15-entry limit), rebuilds and writes lists |
| `.DPC` model databases | the header and node hierarchy, after the Mission Builder's loader; what the renderer reads from each node; meshes, vertex normals and polygons with their texture fields; the special ids, and the switch and volume nodes that missions name; zones, scale nodes, levels of detail, vertical sprites, the opcode-15 collision heightfields, and the last polygon fields (`+0x14` fog/sort bias, `+0x12` lighting selector) | `tools/dpc_tool.py`: summaries (with heightfield counts), `--ids` (with switch instances), `--check`, which tests a mission's structure and volume ids against its environment, and `--obj`, which exports a model or level as OBJ with its textures |
| `.TPC` textures | the whole layout: TIM records, shared palettes, the colour order, and the flags for see-through and unfiltered textures. Flags 0x20 and 0x40 are open | `tools/tpc_tool.py`: lists textures and writes PNG files |
| `.MC` motions | the whole layout, the bone numbers and the rotation order. Open: how the game samples and blends channels | `tools/mc_tool.py`, and `dpc_tool.py --obj … --motion` to pose a model |

Multiplayer in the GOG build is intact (DirectPlay 5). [multiplayer.md](multiplayer.md) covers how to play today and the plan for two transports.

The symbol map, `symbols/outwars_gog_1.00.csv`, has 619 rows. Each row carries a confidence: `confirmed`, `likely` or `guess`. `tools/owre.py` annotates its output with these names, and `tools/ghidra/ImportOutwarsSymbols.py` loads them into Ghidra.

## Setting up

- Use your own copy of the game, and never commit its files. The README shows how to unpack the GOG installer with `innoextract`. The trial, `OWTRIAL.EXE`, is a self-extracting zip ([trial-vs-retail.md](trial-vs-retail.md)). File hashes are in `data/known-files.json`, and the symbol map only loads for the GOG exe whose SHA-256 it names.
- `owre.py` and `func_diff.py` need `pip install pefile capstone`. The other tools use the standard library only.
- `owre.py` guesses where functions start and end, so a listing can run into the next function. For example, the `mission_load_world` listing includes `gpc_path` and `rpc_path`. Check the start address before relying on "the function containing X" or on a callers list.
- Watcom's register convention passes arguments in `EAX`, `EDX`, `EBX`, `ECX`, then on the stack. Callees save every register they use except `EAX`, which holds the return value.

## Language and build

The plan is C, the way OpenJKDF2 does it, and the finished port is 64-bit like OpenJKDF2's. Andrei has settled the goals, 64-bit and several platforms like OpenJKDF2; the toolchain details below are still a proposal.

- **One codebase, two widths.** The hook build has to be 32-bit, because Windows can't load a 64-bit DLL into the 32-bit original exe. The standalone build is 64-bit, for Windows, Linux and macOS. So the C has to be 64-bit-clean from the first line.
- **Phase 2, hook and replace.** A 32-bit DLL loaded into the original exe replaces functions one at a time. Small assembly thunks bridge Watcom's register convention. Build with CMake, using MinGW-w64 `i686` cross-compiled from Linux or WSL, or MSVC x86.
- **Phases 3 and 4, modernise and stand alone.** These are 64-bit and run on several platforms: Windows, Linux and macOS, on x64 and arm64. Everything OS-specific sits behind one platform layer, SDL2 by default: window, input, audio, files, time and networking. The renderer plan is in [renderer.md](renderer.md): OpenGL 3.3 first. The network plan is in [multiplayer.md](multiplayer.md): a modern transport that needs no port forwarding sits alongside the DirectPlay-compatible one. It is built on libdatachannel (WebRTC) so that browser and desktop players can meet.
- **Browser play, similar to jkweb,** is on the roadmap. It means a WebAssembly build of the same code, with WebGL 2, that reads the player's own game files.
- **A Zone-style lobby, similar to jediknight.zone,** is on the roadmap for later. It grows out of the modern transport's lobby and signalling service.
- **Tools.** Reverse-engineering scripts stay in Python. The modding tools are Rust: the mission editor with its CLI and MCP server, on one format crate that Python reaches through PyO3 ([roadmap](roadmap.md)).

Rules that keep the code 64-bit-clean and portable:

- Use fixed-width types (`int32_t`, `uint16_t`) for anything that mirrors the original's memory or a file format. Never use `long`, which is 32 bits on 64-bit Windows and 64 bits on 64-bit Linux.
- Read files field by field, and never copy file records over structs that hold pointers. The formats decoded so far (`.ff`, `.MIS`, ramps and groups) hold no pointers, so they port as they are.
- In the hook build, check the size of every struct shared with the original at compile time (`_Static_assert`), so that a layout drift breaks the build rather than the game.
- Serialize network messages explicitly, never as raw structs. Linux and macOS have no DirectPlay at all, so there the DirectPlay-compatible transport means speaking its protocol ourselves, and it still has to match 32-bit originals byte for byte.
- Game code never calls Windows directly; it goes through the platform layer. The file layer looks names up case-insensitively and translates `\` separators, because the data mixes case (`Rag01.MIS`, `ANUB03.MIS`) and the code builds paths with backslashes.
- Keep loops non-blocking: the browser build needs a main loop that returns to the browser every frame.
- Never bundle or host game files. The browser build reads the player's own copy, which stays on their machine.

## Open threads, roughly in order

1. **What's left in the models. Done (9 December 2026, Muse Code), including the animation exporter** (`mc_tool.py --bvh`; sampling/blending semantics in [data-files.md](data-files.md#other-formats-preliminary), verified against `fwait7.prn` and the game's own posing). Opcode 15's `+0x04` data is a collision heightfield (read by `hierarchy_collide`/`hierarchy_raycast`, never by the renderer); `dpc_tool.py` decodes it (`Dpc.heightfields`, a summary line). Polygon `+0x14` is a packed u16: bits 1-6 per-polygon fog index (63 = none), bits 6-12 signed depth-sort bias; `+0x12` bits 3-5 are the lighting selector (`light_accumulate` thresholds at 2); the remaining bits are unread on the PC. The 270 `rag02`/`rag2m` polygons need no normals: three colour words and lighting 0, so the stale table pointer is never dereferenced. Texture flag 0x20 = palette may be converted in place (software mode), 0x40 = never downscaled by `textures_fit_memory`. Switch instances are authored in the node at +0x04; only ids 4901-4912 register into the part table the switch action scans — which also settles what action kind 5 does (thread 3). The renderer can already be written against [data-files.md](data-files.md#other-formats-preliminary); its Direct3D path starts at `0x4F15B4`.
2. **`.SPT` dispatch. Done (9 December 2026, Muse Code).** The dispatch is one inlined compare tree in `spt_parse_file`; every keyword id now maps to its parser in [data-files.md](data-files.md#spt-shell-scripts), with the `Screen` (`g_screen`, `0xF84C18`) and base-control layouts. 44 symbols added. `tools/spt_tool.py` replays the parse (including the early-end rule, the BUTTON `SELECTED` no-op, `TEXTURE_FILE`'s unconsumed argument and the `FOCUS_AREA`→`RIGHT` fall-through); all 21 shipped scripts pass `--check` clean. Method, where the next agent wants to repeat it: Ghidra 12.2 headless (JDK 25) auto-analysis, the symbol CSV imported by a headless Java twin of `ImportOutwarsSymbols.py` (the repo script needs a GUI `askFile`), decompilation dumps of the parser family, `owre.py` disassembly for the compare tree and the allocation sizes.
3. **Smaller gaps. Done (9 December 2026, Muse Code).**
   - ~~the 19 effects of action kind 0 (switch at `0x484EA8`)~~ — mapped in [data-files.md](data-files.md#mis-missions) and named in `mis_tool.py` (`EFFECTS`): mostly `sound_event` modes and positional sounds, plus one-shot flags;
   - ~~what action kind 5 does exactly~~ — settled with the switch numbering above (part-table scan at `0x485736`);
   - ~~how the game uses the atmosphere fields at `0xA031CA`–`0xA031F6`~~ — fog and clip range are traced in [renderer.md](renderer.md); the loaded copies are write-only because `mission_start` copies them onward (background to the renderer, lantern/sensor values into the game-state struct behind `0x4843D4`, read at `0x42ED4B`/`0x472BF9`);
   - ~~the striker flag and byte `0xA03805`~~ — inert: that byte's only references are the Initialize store and the reset clear;
   - ~~the ramp fields~~ — the consumers are `world_group_at` (`0x4EC14C`) and `world_ground_at` (`0x4EBFEC`); every field is now named from them in [data-files.md](data-files.md#other-formats-preliminary) and `ramp_tool.py`.
4. **From the roadmap:**
   - a live TCP/IP test between two GOG installs;
   - ~~classifying the 246 functions that differ between the trial and retail~~ — done, see the classification in [trial-vs-retail.md](trial-vs-retail.md#code) (13 GOG patches, 5 string-provable gates, 5 layout-only, 223 four-weeks-later code);
   - hashes of the retail CD exe.
5. **Renderer entry point. Done (9 December 2026, Muse Code).** The whole chain hangs off `g_displayDevice` (`0x1353B38`): `ddraw_init` (`0x4EE4AC`) creates IDirectDraw, QueryInterfaces IDirectDraw2, enumerates modes; `d3d_query` (`0x4F05B8`) QueryInterfaces IDirect3D2; the enum callback (`0x4F2DFC`, via wrapper `0x4F2DE8`; `0x4F2BF4` is the windowed surface present, corrected in batch 128) FindDevices the HAL GUID per enumerated device; `d3d_create_device` (`0x4F08DC`) CreateDevices with the GUID at device +0x34. Addresses, GUIDs and vtable slots are in [renderer.md](renderer.md#where-to-cut-in); the renderer work starts there.
6. **Zone-style lobby, later.** Study the JK Zone client work for OpenJKDF2 as the template for the in-game side ([roadmap](roadmap.md)).
7. **Mission Builder and fan content.** Andrei keeps a local catalog of community files and notes, off GitHub on purpose; ask him for it. It includes SingleTrac's Mission Builder and two fan-made missions that rebuild byte for byte. None of it goes in the repo. `Builder.exe` has been read statically, never run ([reverse-engineering.md](reverse-engineering.md#the-mission-builder)), and its names for every `.MIS` field are now in `mis_tool.py`, data-files.md and the symbol map. The mission editor should use them.
8. **Modding tools, with agent hooks in everything (Andrei, 9 December).** Every tool gets a GUI for people and a headless CLI and MCP server for agents, over one schema-described operation registry with inspect, plan and apply, as in RED. First comes a desktop mission editor in Rust (egui for the GUI, rmcp for the MCP server), built on an `owformats` crate ported from `tools/`, whose Python tools stay as the byte-for-byte reference. Model tools follow, modelled on our Blender-Sith fork: a Blender extension, an MCP companion and audits that run without Blender, in a separate GPL repository, once `.dpc`, `.tpc` and `motion.ff` are decoded. The engine gets agent hooks too: headless runs, frame stepping, state queries, offscreen capture, and parity traces from the hook DLL ([roadmap](roadmap.md)).

## Gotchas

- **Unit orders.** `mission_load_entities` skips a unit's orders only when `unit_create` succeeds. A reimplementation must always consume the orders block.
- **Ramp and group copies.** `world_load_ramps` always copies the full 200 groups and 1000 ramps, whatever the counts say. With a small file it reads past the end, into the shared file buffer.
- **Leftover values.** Unused params in `.MIS` actions often hold leftover editor values such as 6940780. They mean nothing.
- **`.MIS` v1.8.** The loader has a branch for it, but no shipped file uses it, so it is untested.

## Housekeeping

- **Credits.** Credits live in `NOTICE` and `LICENSE-ADDENDUM.md`, and the addendum makes every derivative keep the AI credits. Per AGENTS.md, AI collaborators who contribute are named in `NOTICE`.
- **Open question for Andrei.** Which name goes on `NOTICE`'s copyright line.

Red
