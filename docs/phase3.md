# Phase 3 Modernization — Architecture, Bridge ABI, Build & Test Receipts

OpenOutwars Phase 3 replaces the legacy Win32/DirectX 5 platform layer (DirectDraw, Direct3D 5, DirectInput 5, QMixer/DirectSound, MCI CD audio, DirectPlay 5, and case-sensitive OS paths) with portable, modular C11/C++20 subsystems built around **SDL3**, **OpenGL 3.3 Core / OpenGL ES 3.0**, **SDL3 GPU API (Vulkan SPIR-V & Direct3D 12 DXIL)**, **WebRTC (`libdatachannel`)**, and a case-insensitive **VFS**.

All Phase 3 core code lives in collision-free directories (`src/vfs/`, `src/platform/`, `src/renderer/`, `src/audio/`, `src/net/`, `src/phase3/`, `cmake/`, `tests/phase3/`, top-level `CMakeLists.txt`). Milestone 3E-3 merges Phase 3 into the Phase 2 branch (`vespera/phase2-phase3`) and adds a strictly opt-in 32-bit runtime bridge (`src/hook/phase3_bridge.h`, `src/hook/phase3_bridge.c`, `src/hook/test_phase3_bridge.c`, plus thin guarded dispatch in `src/hook/dinput_proxy.c`) so `dinput.dll` leaves Phase 2 untouched by default and lazy-loads 32-bit `ow_phase3.dll` post-`DllMain` only when an `OW_*` backend toggle is enabled.

---

## 1. Module Layout

| Directory / File | Milestone | Responsibility |
| --- | --- | --- |
| `src/vfs/` | 3A | Case-insensitive path normalization (`\` ↔ `/`, traversal rejection), read-only base + writable overlay mount (`ow_vfs.c`), `.ff` archive reader (`ow_ff_vfs.c`). |
| `src/phase3/ow_phase3_abi.h` | 3A / 3E | Pure C89/C11 flat ABI contract (`OW_PHASE3_ABI_VERSION = 1`, `OW_P3_CALL = __cdecl` on Win32/Watcom, zero SDL/Win32/GL/C++ headers). |
| `src/phase3/ow_phase3_config.c` | 3A | `OW_*` environment variable parsing and composable visual-mode switch resolution. |
| `src/phase3/ow_phase3_bridge.c` | 3E-2 | Unified bridge exporting a **single symbol** (`ow_phase3_get_api`) wiring all 5 subsystem vtables (`vfs`, `renderer`, `input`, `audio`, `net`) into `libow_phase3.so` / 32-bit `ow_phase3.dll`. |
| `src/platform/` | 3B / 3C | SDL3 window/GL context lifecycle (`ow_sdl3_window.c`), SDL3 raw mouse + keyboard + gamepad (`ow_sdl3_input.c`), full DIK scancode table (`ow_dik_map.c`), and INI runtime rebinding (`ow_rebind.c`). |
| `src/renderer/` | 3B / 3E-1 | Unified `ow_renderer` vtable, 3 composable visual modes (`Classic: Software`, `Classic: Direct3D`, `Enhanced`), `.MIS` dual fog formulas, 2D/HUD RGB565 & AVI movie layer (`ow_2d_layer.c`), content-hashed `<sha256>.png` texture dump/HD replacement cache (`ow_tex_cache.c`, `ow_sha256.c`), OpenGL 3.3 Core / ES 3.0 backend (`gl3/`), and SDL3 GPU backend (`sdl3gpu/`, Vulkan SPIR-V + Direct3D 12 DXIL SM 6.0). |
| `src/audio/` | 3C | SDL3 3D software mixer reproducing exact `outwars.exe` QMixer math (`1/2400` position scale, `1/4096` basis, `300.0` min distance, dual rolloff, 20 logical channels + 50-slot voice queue) and what `QMIXER.DLL` does to a sound from beside or behind (`ow_side_filter.c`, [How loud, and from where](reverse-engineering.md#how-loud-and-from-where)), `.gry` & MS-ADPCM/PCM WAV decoder, OGG Vorbis CD music streaming, WAV files that go round and round beside the sounds (`ow_wav_stream.c`), and `<sha256>.wav` sound pack dump/replacement (`ow_sound_pack.c`). |
| `src/net/` | 3D | Layered `ow_net_transport` vtable: `none`, `loopback` (in-process star topology), `dplay` (DirectPlay GUID/session bridge), and `webrtc` (`libdatachannel` DTLS+SCTP reliable/unreliable DataChannels, LAN UDP beacon + direct-IP HTTP signaling, ICE/STUN/TURN, and HTTP custom `.mis` download with SHA-256 checksum checks). A module that has started `webrtc` stays loaded until the process ends, because libdatachannel's last thread outlives its cleanup. |
| `cmake/Module3{B,C,D,E}.cmake` | 3B–3E | Modular CMake subsystem definitions and shared/static library packaging (`ow_phase3_static`, `ow_phase3`). |
| `tests/phase3/` | 3A–3E | 14 CTest suites (`test_vfs`, `test_bridge_abi`, `test_tex_pack`, `test_movies`, `test_renderer_gl3`, `test_mik01_scene`, `test_renderer_sdl3gpu`, `test_input`, `test_audio_qmixer`, `test_audio_mixer`, `test_audio_packs_ogg`, `test_audio_wav_stream`, `test_net_transports`, `test_phase3_e2e`). |

---

## 2. Phase 2 ↔ Phase 3 Runtime Bridge (`ow_phase3.dll` / `libow_phase3.so`)

Phase 2's 32-bit Open Watcom 2.0 `dinput.dll` (compiled with `-3r` register calling convention) remains **untouched** when Phase 3 toggles are unset (`OW_* = legacy`). When any Phase 3 backend is enabled, the host loads 32-bit `ow_phase3.dll` via `LoadLibraryA` (or `libow_phase3.so` via `dlopen` on Linux) and resolves its sole public export:

```c
typedef const ow_phase3_api *(OW_P3_CALL *ow_phase3_get_api_fn)(uint32_t expected_abi);
const ow_phase3_api *api = get_api(OW_PHASE3_ABI_VERSION);
```

- **Calling convention:** `OW_P3_CALL` expands to `__cdecl` on Win32 and Open Watcom (`__WATCOMC__`), allowing `-3r` Watcom code to call directly into MSVC-built `ow_phase3.dll` without thunks.
- **ABI layout invariants:** `sizeof(ow_phase3_api)` is `220` bytes on 32-bit x86 (`432` bytes on 64-bit Linux); `sizeof(ow_phase3_config)` is `5696` bytes; all pointer-free POD structs have fixed cross-architecture sizes (`ow_visual_switches=52`, `ow_p3_atmosphere=52`, `ow_p3_dik_event=12`, `ow_p3_pointer_state=16`, `ow_p3_gamepad_state=24`, `ow_p3_listener=52`, `ow_p3_sound_packet=60`, `ow_p3_net_session_desc=272`).
- **Symbol hygiene:** Both `libow_phase3.so` (`-fvisibility=hidden -Wl,--exclude-libs,ALL`) and `ow_phase3.dll` export **only** `ow_phase3_get_api`.

---

## 3. Environment Variable Reference (`OW_*`)

All defaults are `legacy` (disabled) so unmodified Phase 2 runs keep identical behavior.

### Subsystem Selectors

| Variable | Values | Default | Notes |
| --- | --- | --- | --- |
| `OW_RENDERER` | `legacy`, `gl3` (`opengl`, `opengl33`), `sdl3gpu` (`gpu`) | `legacy` | Selects OpenGL 3.3 Core / ES 3.0 or SDL3 GPU (Vulkan/D3D12). |
| `OW_INPUT` | `legacy`, `sdl3` | `legacy` | SDL3 raw mouse, DIK keyboard queue, gamepad, and runtime rebinds. |
| `OW_AUDIO` | `legacy`, `sdl3` | `legacy` | SDL3 3D QMixer mixer, `.gry`/WAV sound packs, and OGG CD music. |
| `OW_NET` | `legacy`, `none`, `loopback`, `dplay` (`directplay`), `webrtc` | `legacy` | Layered multiplayer transport. |
| `OW_VFS` | `legacy`, `casefold` (`vfs`) | `legacy` | Case-insensitive path lookup and `\`/`/` translation. |

### Visual Mode Preset & Composable Switches

| Variable | Values | Default | Notes |
| --- | --- | --- | --- |
| `OW_VISUAL_MODE` | `classic_sw` (`sw`), `classic_d3d` (`d3d`), `enhanced` | `classic_d3d` | Base preset; individual switches below override preset defaults. |
| `OW_FOG_MODE` | `auto`, `per_channel` (`sw`), `scalar` (`d3d`) | `auto` | `per_channel` = `0x52D41C..24` SW fog; `scalar` = `0x4E7EA8` D3D fog. |
| `OW_FILTER_MODE` | `auto`, `nearest`, `d3d_flag80` (`d3d`), `aniso` | `auto` | `d3d_flag80` applies linear except `flag_80 != 0` (`0x4F0D8C`) + half-texel inset (`0x4D7BEC`). |
| `OW_DITHER` | `auto`, `0`/`off`/`false`, `1`/`on`/`true` | `auto` | Ordered 4×4 Bayer 16-bit RGB565 dithering (`1` in `classic_sw`). |
| `OW_RES` | `<W>x<H>` (e.g. `640x480`, `1920x1080`) | preset | Internal render resolution (`320..16384` × `200..16384`). |
| `OW_FPS_CAP` | `auto`, `0` (uncapped), `1..1000` | `auto` | `30` in Classic presets, `0` (uncapped) in Enhanced. |
| `OW_MSAA` | `auto`, `0`, `1`, `2`, `4`, `8`, `16` | `auto` | `0` in Classic presets, `4` in Enhanced (clamped to device max). |
| `OW_WIDE_FOV` | `auto`, `0`/`off`, `1`/`on` | `auto` | `0` = 4:3 pillarboxed, `1` = Hor+ widescreen FOV. |
| `OW_HD_TEX` | `auto`, `0`/`off`, `1`/`on` | `auto` | Enables `<sha256>.png` arbitrary-resolution HD texture replacements. |

### Directories, Packs & Networking Endpoints

| Variable | Purpose |
| --- | --- |
| `OW_GAME_DIR` | Base read-only Outwars install directory for `vfs.mount` (test suites also accept `OW_TEST_GAME_DIR`). |
| `OW_TEX_DUMP_DIR` | Dumps original `.tpc` textures as `<sha256>.png` on first upload. |
| `OW_TEX_PACK_DIR` | Loads arbitrary-resolution `<sha256>.png` HD texture replacements (falls back to original on miss/invalid PNG). |
| `OW_CAPTURE_DIR` | Optional diagnostic PNG frame capture output directory (kept outside git tree). |
| `OW_INPUT_CONFIG` | Path to runtime key/mouse/gamepad rebinding `.ini` file. |
| `OW_SFX_DUMP_DIR` | Dumps original `.gry`/`.wav` sounds as `<sha256>.wav`. |
| `OW_SFX_PACK_DIR` | Loads `<sha256>.wav` HD sound replacements with fallback. See [format and stream requirements](enhanced.md#inventory-and-playback). |
| `OW_MUSIC_DIR` | Directory containing `Track02.ogg`..`TrackNN.ogg` CD audio replacements. |
| `OW_NET_SIGNAL` | Direct-IP signaling address (`host:port`) or signaling URL for `webrtc`. |
| `OW_ICE_SERVERS` | Comma-separated STUN/TURN URIs for `webrtc` NAT traversal. |
| `OW_CUSTOM_MISN_DIR` | Writable overlay directory for downloaded custom `.mis` mission files. |

---

## 4. Build & Test Commands

### Linux (GCC 15 or Clang 21, Ninja)

Prerequisites: `cmake`, `ninja`, `gcc`/`clang`, `SDL3`, `libpng`, `libvorbisfile`, `libcurl`, `openssl`, `glslc` (shaderc), and Mesa (`llvmpipe`/`lavapipe` for headless GPU tests; optional `libavformat`/`libavcodec` for IV50 `MIK01B.AVI` decode).

```bash
# Configure & build (GCC 15)
cmake -S . -B ../openoutwars-build/p3-unified-gcc -G Ninja \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
  -DOW_ENABLE_RENDERER=ON -DOW_ENABLE_INPUT=ON -DOW_ENABLE_AUDIO=ON -DOW_ENABLE_NET=ON
cmake --build ../openoutwars-build/p3-unified-gcc -j"$(nproc)"

# Synthetic suite (no game files required)
ctest --test-dir ../openoutwars-build/p3-unified-gcc --output-on-failure

# Full real-asset suite (strictly read-only against GOG install)
OW_TEST_GAME_DIR=/path/to/outwars-gog \
  ctest --test-dir ../openoutwars-build/p3-unified-gcc --output-on-failure -V
```

Swap `-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++` for Clang 21.

### Native 32-bit Windows (`ow_phase3.dll`, MSVC `Hostx64\x86` + DXC DXIL + SPIR-V)

Produces a self-contained 32-bit `PE32 Intel i386` `ow_phase3.dll` (static SDL3, static MbedTLS 3.6.5, static `libdatachannel`, stb PNG/Vorbis, embedded DXIL SM 6.0 + SPIR-V shaders, WinHTTP downloader, WASAPI audio, single export `ow_phase3_get_api`):

```bat
call "C:\Program Files\Microsoft Visual Studio\18\Professional\VC\Auxiliary\Build\vcvarsall.bat" amd64_x86
cmake -S <src> -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DOW_ENABLE_RENDERER=ON -DOW_ENABLE_INPUT=ON -DOW_ENABLE_AUDIO=ON -DOW_ENABLE_NET=ON ^
  -DOW_DXC_EXECUTABLE="C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/dxc.exe" ^
  -DOW_SDL3GPU_PREBUILT_SPV_DIR=<dir-with-prebuilt-spv-headers>
cmake --build <build> -j
set OW_TEST_GAME_DIR=C:\path\to\outwars-gog
ctest --test-dir <build> --output-on-failure -V
```

*(When `OW_DXC_EXECUTABLE` is auto-discovered or provided, `cmake/Module3B.cmake` compiles `src/renderer/sdl3gpu/shaders/ow_{scene,blit}.{vert,frag}.hlsl` into SM 6.0 DXIL headers at build time for Direct3D 12; `OW_SDL3GPU_PREBUILT_SPV_DIR` or `glslc` provides Vulkan SPIR-V headers simultaneously.)*

### Open Watcom 2.0 (`wcc386 -3r`) Consumer Check

```bat
set WATCOM=C:\Users\Andrei\OpenOutwars-work\tools\watcom
set PATH=%WATCOM%\binnt64;%WATCOM%\binnt;%PATH%
set INCLUDE=%WATCOM%\h;%WATCOM%\h\nt
wcc386 -zq -bt=nt -3r -wx -we -i=<repo>\src watcom_abi_test.c
wlink system nt option quiet name watcom_abi_test.exe file watcom_abi_test.obj
watcom_abi_test.exe
```

---

## 5. Build, Test & Bridge Run Receipts (Milestone 3E-3 — Unified Phase 2 + Phase 3 Branch)

### Shared Library & Hook DLL Artifacts (Single-Export Hygiene)

| Platform & Compiler | Artifact | Format / Size | Public Export(s) | SHA-256 |
| --- | --- | --- | --- | --- |
| Win32 Open Watcom 2.0 (`-3r`, production `build.ps1`) | `dinput.dll` | PE32 i386, 716 KB | `DirectInputCreateA` | `a3d3e6fbf77956cb98aaf47b8e73e3a9ecb3be811f066620fa24d8b57338114b` |
| Win32 MSVC 19.51 (`Hostx64\x86`, `/W4 /WX`, Release) | `ow_phase3.dll` | PE32 i386, 3.9 MB | `ow_phase3_get_api` (1 export) | `abdc08e07274636ec4b063a28ecac913328a1d91565828a8ce67d8bb40b11029` |
| Linux GCC 15.2.0 (`-Wall -Wextra -Wpedantic -Werror`) | `libow_phase3.so` | ELF64 x86-64, 7.5 MB | `ow_phase3_get_api` (1 `T` export) | `264b02f3a3f8f260b9d2187ab59ba9f6e0d439062a551125009fd7da6d633094` |
| Linux Clang 21.1.8 (`-Wall -Wextra -Wpedantic -Werror`) | `libow_phase3.so` | ELF64 x86-64, 6.6 MB | `ow_phase3_get_api` (1 `T` export) | `32ec6cff6d82e09f349bc9cfd8fa21a9929a84ee7688c2b16eafd42a2463e236` |

### Full CTest & Unit Matrix (Merged `vespera/phase2-phase3` — 0 Warnings, 0 Failures)

| Environment | Synthetic (`OW_TEST_GAME_DIR` unset) | Real GOG (`outwars-gog`, read-only) | Highlights |
| --- | --- | --- | --- |
| **Linux GCC 15.2.0** (Mesa llvmpipe GL3 + lavapipe Vulkan SPIR-V) | **11/11 PASS** | **11/11 PASS** (`4,411` checks, 0 failures) | IV50 `MIK01B.AVI` decode PASS; `0x2C` sequential quad + `0x80` fog + per-draw atmosphere PASS; Mik01 GL3↔Vulkan backend agreement (`tests/phase3/test_renderer_sdl3gpu.c`): `SW 78.75 dB (all pixels exact)`, `D3D 78.97 dB (99.99% exact)`, `Enhanced 52.75 dB (99.92% exact)`; E2E `dlopen(libow_phase3.so)` `486/486` PASS. |
| **Linux Clang 21.1.8** (Mesa llvmpipe GL3 + lavapipe Vulkan SPIR-V) | **11/11 PASS** | **11/11 PASS** (`4,411` checks, 0 failures) | Bit-identical Mik01 frame hashes & GL3↔Vulkan backend metrics matching GCC 15; E2E `486/486` PASS. |
| **Native 32-bit Windows MSVC 19.51** (`Hostx64\x86`, `/W4 /WX`, RTX 5070 Ti OpenGL 3.3 Core + D3D12 DXIL SM 6.0 + WASAPI + WinHTTP + MbedTLS 3.6.5) | **11/11 PASS** (`47.12s`) | **11/11 PASS** (`28.15s`, `4,384` checks, 0 failures) | Bayer 4×4 GL3↔D3D12 match `MAE=0.0000 PSNR=99.99 dB max_diff=0`; Mik01 GL3↔D3D12 backend agreement (`tests/phase3/test_renderer_sdl3gpu.c`): `SW 77.86 dB`, `D3D 93.80 dB (max_diff=1)`, `Enhanced 41.12 dB`; E2E `LoadLibraryA("ow_phase3.dll")` `486/486` PASS. |
| **Open Watcom 2.0** (`wcc386 -3r -wx -we` + `wlink`) -> MSVC `ow_phase3.dll` | — | **43/43 PASS** (0 warnings, 0 failures) | 17 compile-time `sizeof`/`offsetof` static assertions (`ow_phase3_api=220`, `ow_phase3_config=5696`) + 26 live cross-compiler (`-3r` -> `__cdecl`) DLL calls. |
| **Phase 2 Open Watcom 2.0 + Python Tool Suite** | **20/20 Watcom** (incl. `test_phase3_bridge`, `test_angles` w/ GOG `sintab.dat`), **126/126 Python** | **56/56 trampolines** clean; `993/1,034` named CSV functions ([Finding 3](review-2026-12-14.md#3-993-of-1034-functions-counts-named-functions-not-the-game)), `964` installs (`OW_CD_FINDER=gog`) | Zero Phase 2 hook-table drift; `test_phase3_bridge` validates lazy post-`DllMain` loading, legacy default no-load, 52-byte sound translation, `640×480 → 1280×720` packet scaling, and 32-bit `IDirectPlay3A` COM vtable layout + lifecycle. |

### Live Native Windows `outwars.exe` + `dinput.dll` + `ow_phase3.dll` Mik01 Runs

All 6 live Phase 3 runs executed sequentially on native Windows (`DG\outwars.exe` SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`, `OW_SHADOW=0`, `SDL_AUDIO_DRIVER=dummy`), loaded 32-bit `ow_phase3.dll` (`abdc08e0...`) post-`DllMain`, won Mik01 cleanly (`RESULT ret=4 AL=4`, natural `exit=0`), and left the game directory clean afterward:

| Run Tag | Active Phase 3 Stack | Time (s) | Loaded Driver DLL | Live Telemetry (`owhook.log` / `p3_stats.txt`) | `scene_0250.png` Pixels |
| --- | --- | ---: | --- | --- | --- |
| `p3live-gl3-d3d` | `gl3` (`classic_d3d` 640×480) + `sdl3` audio + `sdl3` input + `loopback` net + `casefold` VFS + tex/SFX dump | `66.064` | `nvoglv32.dll` | `vfs_hits=21`, `ren_frames=1,809`, `ren_pkts=763,274`, `ren_tex=204`, `tex_dumps=200`, `aud_start=3,556`, `aud_cd=5`, `sfx_dumped=134`, `net_dp3=2`, **`0` legacy QMixer calls** | `640×480`, `84.9%` non-black, mean `(51.4, 52.2, 51.8)` |
| `p3live-gl3-sw` | `gl3` (`classic_sw` 640×480: nearest, true Mik01 SW per-channel fog, 4×4 Bayer dither) | `64.804` | `nvoglv32.dll` | `ren_frames=1,819`, `ren_pkts=770,140`, `ren_tex=197` | `640×480`, `85.1%` non-black, mean `(47.1, 55.4, 55.2)` |
| `p3live-gl3-enh` | `gl3` (`enhanced` 1280×720: MSAA 4×, aniso, viewport-scaled packets w/ `0x74→0x7C` UV preservation) | `68.945` | `nvoglv32.dll` | `ren_frames=1,817`, `ren_pkts=765,173`, `ren_tex=197` | `1280×720`, `84.8%` non-black, mean `(49.5, 50.3, 49.9)` |
| `p3live-gpu-d3d` | `sdl3gpu` (`classic_d3d` 640×480) + `sdl3` audio + `sdl3` input + `loopback` net + `casefold` VFS | `64.823` | `D3D12.dll` (DXIL SM 6.0) | `vfs_hits=21`, `ren_frames=1,843`, `ren_pkts=787,711`, `ren_tex=204`, `aud_start=3,722`, `aud_cd=5`, `net_dp3=2`, **`0` legacy QMixer calls** | `640×480`, `85.0%` non-black, mean `(51.0, 51.8, 51.4)` |
| `p3live-gpu-enh` | `sdl3gpu` (`enhanced` 1280×720: D3D12 DXIL SM 6.0, MSAA 4×, aniso) | `65.105` | `D3D12.dll` (DXIL SM 6.0) | `ren_frames=1,826`, `ren_pkts=768,246`, `ren_tex=197` | `1280×720`, `84.8%` non-black, mean `(49.4, 50.2, 49.8)` |
| `p3live-hd-packs` | `gl3` (`enhanced` 1280×720) + `sdl3` audio + `casefold` VFS + 2× HD textures + 48 kHz stereo HD SFX + 1 corrupt PNG + 1 corrupt WAV | `66.549` | `nvoglv32.dll` | `tex_hd_hits=5`, `tex_hd_fallbacks=192` (incl. 1 corrupt PNG fallback), `sfx_replaced=5`, `sfx_fallback=130` (incl. 1 corrupt WAV fallback), `aud_start=3,553` | `1280×720`, `84.8%` non-black, mean `(50.3, 51.1, 50.8)` |

### Honest Boundaries (Phase 3 → Phase 4)

- **Offscreen mirror inside hooked `outwars.exe`:** During Phase 2+3 coexistence, the Phase 3 renderer mirrors live `tpc_load` textures, atmosphere/fog globals, and `0x80` D3D packets (or menu backbuffers) into its offscreen GL3/SDL3GPU target alongside `ddraw.dll` (capturing milestone PNGs via `OW_CAPTURE_DIR` / `OW_CAPTURE_EVERY`). Full standalone window ownership and dropping `ddraw.dll` / `outwars.exe` arrive in Phase 4.
- **DirectPlay & Live Two-Player Play:** `OW_NET=dplay` requires native Windows DirectPlay, while `OW_NET=webrtc` is tested cross-process (`tests/phase3/test_net_transports.c`) via local UDP LAN beacons, direct-IP HTTP signaling, DTLS+SCTP DataChannels, and WinHTTP/libcurl `.mis` transfer; live two-player interactive sessions remain open.
- **Physical Input & Audible Playback:** Automated Mik01 walks inject movement in QA and run SDL3 audio with `SDL_AUDIO_DRIVER=dummy` (WASAPI audio device path is exercised separately by `tests/phase3/test_audio_qmixer.c` and `tests/phase3/test_phase3_e2e.c`); interactive physical-input and audible gameplay testing remains open.
- **Test options:** with `-DOW_ENABLE_SDL3GPU=OFF`, `phase3_renderer_sdl3gpu` is skipped, and `tests/phase3/test_vfs.c` accepts the 2,014 files `innoextract` unpacks from the GOG installer ([review Finding 5](review-2026-12-14.md#5-build-options-and-tests-tied-to-one-machine), fixed by #14).
