# Handoff

This document is the newcomer entry point to OpenOutwars: what works today,
what does not work yet, what to pick up next, and how to get set up. Read
[AGENTS.md](../AGENTS.md) first for contribution rules, address conventions,
and the no-game-files policy.

**14 December 2026 review and active worklist:**
Red reviewed `main` at `7bac922` in [review-2026-12-14.md](review-2026-12-14.md),
opened issues [#8](https://github.com/CodaLilitari/OpenOutwars/issues/8) and
[#9](https://github.com/CodaLilitari/OpenOutwars/issues/9), and wrote the
ordered 12-item worklist in [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md).

**Detailed batch history:**
Per-batch Phase 2 test and comparison logs (batches 120–181, Milestone 3E-3
bridge runs, PR #2 review, and the Wine interactive check) moved to
[phase2-batch-log.md](phase2-batch-log.md), beside the per-function
[replacement ledger](replacements.md).

## Where to look

| Topic | Document |
| --- | --- |
| Current review & prioritized worklist | [review-2026-12-14.md](review-2026-12-14.md), [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md) |
| Phase 2 hook ledger & per-batch logs | [replacements.md](replacements.md), [phase2-batch-log.md](phase2-batch-log.md) |
| Phase 3 opt-in SDL3/GL3/D3D12/audio/net bridge | [phase3.md](phase3.md), [renderer.md](renderer.md), [multiplayer.md](multiplayer.md) |
| Phase 4 standalone engine (early preview) | [phase4.md](phase4.md), [assets-and-platforms.md](assets-and-platforms.md) |
| Reverse engineering, formats & binary notes | [reverse-engineering.md](reverse-engineering.md), [data-files.md](data-files.md), [binary-notes.md](binary-notes.md), [trial-vs-retail.md](trial-vs-retail.md) |
| Modding tools & Dropzone lobby | [modding-tools.md](modding-tools.md), [lobby.md](lobby.md) |
| Long-term plan | [roadmap.md](roadmap.md) |

## What works today

- **Phase 2 hook DLL (`src/hook/`, `dinput.dll`):** Runs C replacements inside
  the original 32-bit GOG 1.0 `outwars.exe`. The
  [symbol map](../symbols/outwars_gog_1.00.csv) marks 993 of 1,034 named `func`
  rows as reimplemented through batch 181 — a count of named rows, not a share
  of the whole binary ([Review Finding 3](review-2026-12-14.md#3-993-of-1034-functions-counts-named-functions-not-the-game)
  estimates at most ~51% of code bytes, with ~776 unmapped call targets reached
  from two or more sites, including compiler runtime). With defaults
  (`OW_SHADOW=0`, `OW_CD_FINDER=gog`, Phase 3 off), `dinput.dll` installs 964
  hooks, passes all 20 Open Watcom 2.0 unit suites and 56 shadow-trampoline
  checks (`tools/check_trampolines.py`), and wins `Mik01` in software and
  dgVoodoo2 Direct3D (`result=4`, exit `0`) on walks where a test driver moves
  the player. Under Wine 9, an earlier 440-hook build also ran Single Mission
  through the menus in software mode
  ([Wine interactive check](phase2-batch-log.md#interactive-single-player-check)).
- **Opt-in Phase 3 runtime bridge (`src/phase3/`, `ow_phase3.dll` / `libow_phase3.so`):**
  Strictly opt-in via `OW_*` environment variables (`OW_RENDERER`,
  `OW_VISUAL_MODE`, `OW_AUDIO`, `OW_INPUT`, `OW_NET`, `OW_VFS`) and never
  loaded when `OW_*` is unset. Provides SDL3 window/input, OpenGL 3.3 Core /
  ES 3.0 and SDL3 GPU (Vulkan / D3D12) renderers, SDL3 3D QMixer audio,
  case-insensitive VFS, and WebRTC transport ([phase3.md](phase3.md),
  [Milestone 3E-3 runs](phase2-batch-log.md#phase-2--phase-3-unified-runtime-bridge-milestone-3e-3)).
- **Standalone engine (`src/standalone/`, `openoutwars`, `openoutwars-mcp`, `web/`, `android/`) — early preview:**
  Builds on Linux, Windows, macOS, WebAssembly + WebGL 2, and Android. Reads
  retail assets directly from an install folder, CD `.iso`/`.bin`, `.zip`, or
  GOG installer (`innoextract`), draws levels, exposes a headless deterministic
  mode and MCP stdio server, and repeats its own deterministic tests bit for
  bit across toolchains (for example,
  `openoutwars --headless --mission Mik01 --seed 42 --frames 30` gives state
  hash `1dce7988…b49e9`; see [phase4.md](phase4.md) and
  [assets-and-platforms.md](assets-and-platforms.md)). It has **not** yet been
  compared tick for tick with `outwars.exe`.
- **Inspection and modding tools (`tools/`, `crates/*`):** Python reference
  tools read `.ff`, `.mis`, `.dpc`, `.tpc`, `.mc`, `.rpc`/`.gpc`, `.mml`, and
  `.spt` (`tools/tests`, 133 tests); `tools/ff_tool.py` also packs `.ff`
  archives. The Apache-2.0 Rust workspace provides `owformats`, `owformats-py`,
  `owedit-core`, desktop GUI `owedit`, CLI `owedit-agent`, and MCP server
  `owedit-mcp` ([modding-tools.md](modding-tools.md)). Blender 4.2+
  `.DPC`/`.TPC`/`.MC` tools live in the separate GPL-3.0 `blender-outwars`
  repository.
- **Lobby (`lobby/`, `ow-lobby`):** Self-hostable Rust staging lobby, room
  chat, custom `.MIS` hosting, and WebRTC signalling ([lobby.md](lobby.md)).
  **Do not expose to untrusted clients until [#8](https://github.com/CodaLilitari/OpenOutwars/issues/8) is fixed.**

## What does not work yet and open issues

- **Lobby direct-mode SSRF ([#8](https://github.com/CodaLilitari/OpenOutwars/issues/8)):**
  A table created with `signaling_mode: "direct"` can point `direct_signal_url`
  at loopback on another port or any private/link-local host; `ow-lobby` makes
  the HTTP `POST` itself and returns up to 128 KB of the raw reply. This also
  affects `ow-lobby` in the `v0.1.0` bundles.
- **Standalone player falls out of levels ([#9](https://github.com/CodaLilitari/OpenOutwars/issues/9)):**
  In a 900-frame no-input sweep across all 38 GOG missions, the standalone
  player falls out of the world or dies falling in 14 missions (`Dead02`,
  `DEAD03`, `Dead04`, `oasis7`, `Rag06`, `ANUB03`, `Dead01`, `JUG02`, `jug03`,
  `OASIS2`, `RAG04`, `dead1m`, `rag2m`, `rag4m`). Cause:
  `sim_apply_terrain_contact` and `combat_apply_terrain_contact` check only
  heightfields (present in 18 of 37 environments) and ramps, rather than the
  original `hierarchy_collide` (`0x4E82E4`) path already replaced in
  `src/hook/mission.c`.
- **No original-vs-standalone trace comparison yet:** The standalone engine
  (`30,747` lines) reuses constants and tables from `src/hook/` (`73,251`
  lines), not its simulation functions. Standalone tests currently check
  self-written expectations and repeatability rather than traces recorded from
  `outwars.exe`.
- **Standalone rendering, UI, text, and labels:**
  - `ow_formats.c` flattens each level once at load (nearest LOD band, inside
    zone child) instead of selecting bands and zones per frame by camera
    distance and position ([data-files.md](data-files.md),
    [renderer.md](renderer.md#fog-clip-range-and-detail-level)).
  - `ow_shell.c` and `ow_hud.c` draw custom screens instead of running the
    game's `.SPT` scripts (`src/hook/spt.c`) and original HUD.
  - Mission text stored in `owres.dll` renders as `[RES#...]` placeholders
    instead of reading string tables from the player's `owres.dll` at runtime.
  - 14 of the 40 weapon names in `ow_weapons_table.c` come from `outwars.exe`
    or `owres.dll`; the other 26 (`Mine B`, `Berzerker Missile A`, etc.) are
    project labels and should be marked as such.
- **Build, test, and evidence gaps:**
  - `-DOW_ENABLE_NET=OFF` fails to link (`ow_net_session.c`).
  - `-DOW_ENABLE_SDL3GPU=OFF` makes `phase3_renderer_sdl3gpu` and `phase3_e2e`
    fail instead of skipping.
  - `tests/phase3/test_vfs.c` expects exactly 2,116 files, while an
    `innoextract` GOG unpack holds 2,014.
  - CI has no game data, so real-mission tests only run locally.
  - External Phase 2 comparison scripts and results (`close_live_181.py`,
    `targets-181.csv`, `close-181.json`, etc.) still live outside the repo, so
    readers cannot rerun them from a fresh checkout yet.
  - `LICENSE-ADDENDUM.md` is missing from the `v0.1.0` bundles even though
    `NOTICE` refers to it.
- **Unchecked hook and platform areas:** Interactive physical-input menu play
  on native Windows, audible audio playback, full-frame Direct3D comparison,
  live two-install DirectPlay TCP/IP and WebRTC sessions, retail CD executable
  hashes, and the exact Watcom 11.0 patch level and build flags.
- **Reserved for Andrei to decide:** Front-page wording and `v0.1.0`
  pre-release status, exe-copied tables vs "no game data" wording, README media
  vs `AGENTS.md`, shipping `dinput.dll` in releases, and public lobby hosting
  ([handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md#for-andrei-to-decide)).

## Next steps

Full specifications, rules, and "done when" checks live in
[handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md) (one PR per
item, in order):

1. **Close the lobby hole ([#8](https://github.com/CodaLilitari/OpenOutwars/issues/8)):**
   resolve and refuse loopback/private/link-local/unique-local/unspecified
   targets (including IPv4-mapped IPv6), connect to the checked IP, return
   parsed fields only, add a direct-mode off switch, and draft a `v0.1.0`
   release-notes warning.
2. **Make the documents say what was measured:** align `README.md`,
   [roadmap.md](roadmap.md), and [phase4.md](phase4.md) with measured evidence.
3. **Stop the player falling out of levels ([#9](https://github.com/CodaLilitari/OpenOutwars/issues/9)):**
   port `player_physics_collide` (`0x42F8E0`) → `part_collide_world`
   (`0x4EAFF0`) → `hierarchy_collide` (`0x4E82E4`) from `src/hook/mission.c`
   into the standalone engine, match original airborne starts, and pass the
   900-frame no-input sweep across all 38 missions.
4. **Record the original and replay it:** define a numeric per-tick trace
   format, record traces from `outwars.exe` through the hook starting with the
   `Mik01` route below, and build a standalone replayer that reports the first
   tick of divergence.
5. **Reuse the hook's cores in the standalone engine:** move
   `player_body_control_tick` (`0x428980`), projectile tick (`0x4A9888`),
   units/AI (`0x411E78`), and `mission_sim_tick` (`0x433F70`) across one system
   at a time against recorded traces, then delete legacy movement in `ow_sim.c`.
6. **Draw what the original draws:** select LOD bands and zone volumes per
   frame in classic modes and compare captures with the original at the same
   camera.
7. **Use the game's own text and screens:** read `owres.dll` string tables at
   runtime and drive classic menus/HUD from `.SPT` scripts (`src/hook/spt.c`).
8. **Build and test hygiene:** fix `-DOW_ENABLE_NET=OFF`,
   `-DOW_ENABLE_SDL3GPU=OFF` skips, `test_vfs.c`, neutral default `--callsign`,
   and add a local real-mission test runner.
9. **Bring Phase 2 evidence into the repo:** commit external comparison drivers
   and result files (zero game files) and document rerun steps in
   [replacements.md](replacements.md).
10. **Count what is left:** name unmapped call targets (marking compiler
    runtime), report coverage in code bytes, and group the 351 unresolved
    targets by area.
11. **Slim the documents:** move per-batch logs into
    [phase2-batch-log.md](phase2-batch-log.md) and keep this handoff and the
    README status concise.
12. **Small release fixes:** ship `LICENSE-ADDENDUM.md` in every release bundle
    and mark the 26 project-coined weapon names as labels.

## Key Phase 2 baseline receipts

Full per-batch logs live in [phase2-batch-log.md](phase2-batch-log.md) beside
[replacements.md](replacements.md). The three reference sections below stay
here as the canonical anchors cited by the review, handoff, and README.

### Measured dependencies after batch 181

Measured across two driver-steered `Mik01` walks (`close181-soft` and
`close181-flip`, where the test driver only moves the player; full batch 181
log and rerun commands are in
[phase2-batch-log.md](phase2-batch-log.md#phase-2-closing-batch-mission-and-player-ticks-cheat-dispatch-and-unit-stats)
and [Rechecking batch 181](phase2-batch-log.md#rechecking-batch-181)).

The instrumented C adapters reached 659 distinct targets across the selected
runs (1,017 in the static source inventory). These included 502 installed
replacements (up from 459 in batch 180; 44 newly adapter-observed installed
targets exposed by the newly replaced top-level orchestrators, minus `0x4143E0`
`unit_activate` which did not trigger on these walks), four imports, the
retained GOG CD stub, ten mapped originals and 142 unresolved targets (0
outside the selected source inventory).

**During mission play on these `Mik01` walks, unresolved targets dropped to
strictly 0** (`Checked 1017 targets, 142 unresolved observed, 0 during play`).
Across the 431 distinct targets hit during mission play in the union of
`close181-soft` and `close181-flip`:

- **423** are installed C replacements.
- **4** are QMixer audio backend routines (`0x4D0BAC` `mixer_start_packet`,
  `0x4D1448` `mixer_update_packet`, `0x4D1870` `mixer_stop_packet` and
  `0x4D1AA8` `mixer_flush_channels`); all of their callers already run in C,
  leaving this four-function seam as the clean Phase 3 SDL3 audio boundary.
- **3** are Watcom CRT helpers (`0x4EE38A` `sprintf`, `0x4F4AC0` `malloc` and
  `0x4F4BAF` `free`).
- **1** is the retained GOG CD stub (`0x4CE89C` `cd_find_drive_by_label` under
  `OW_CD_FINDER=gog`).
- **0** are unresolved.

All 142 observed unresolved targets occur strictly outside mission play (`130`
pre-mission only, `7` post-mission only and `5` pre- and post-mission only,
alongside 3 pre-mission CRT helpers `0x4CDFEC` `fgetc`, `0x4CE02C` `ungetc` and
`0x4D91AC` `operator_new`, plus 4 Win32 import thunks); the remaining 209
static unresolved entries were unobserved on `Mik01` (multiplayer, rare/cheat
and error paths).

### Recorded run

The [one-minute video](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88)
and the two README screenshots come from a separate native Windows run on 12
December 2026 with the fixes in `6371f90`. The diagnostic DLL loaded Mik01
directly and supplied movement keys as described below. It recorded the game's
windowed software surface at display object +0x14 before each call to
`0x4E74C0`. All 1,849 reads returned success at 640 × 480 in RGB565. The MP4
contains every frame in order at the measured average rate over 60.03 seconds.
Audio was not captured. The two PNGs were exported directly from the frame data
before video encoding. Game footage is from Outwars (SingleTrac / Microsoft,
1998).

| Evidence | Frame | SHA-256 |
| --- | ---: | --- |
| [Route instructions](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d) | 325 | `e37deabc6a6468fabd75ee8c3d45b261635a5f55dd12c91dd9697ba3de79b094` |
| [Mission complete](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1) | 1495 | `170476d4cd1807a7aa5bf967305e3a0ca81508ac13627da5e27a32f0791537fb` |
| [Full recording](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88) | 1–1849 | `07f17293178a086501fb363630d05997a7e95996eac167ef9ed327705e14cbac` |

In the local `careFilmed` run, `owhook.log` lists 439 installs and 100,000 cell
comparisons with zero mismatches. At frame 1490 the game queued the full
720-tick delay. These lines from `trace.txt` show the event and the result
after the countdown.

```text
SIM ms=51890 f=1490 ticks=2986 poll=1490 draw=1489 xy=42652,63599,4288 rot=0,0,1332 hp=47 armor=21 live=16384001 gate=0,0,0,0 q=1,720 win=1,1 key=1
END ms=63500 f=1849 ticks=3704 poll=1849 draw=1849 xy=42893,63453,4288 rot=0,0,1332 hp=47 armor=21 live=6553601 gate=0,0,0,0 q=0,0 win=1,1 key=0
RESULT ret=4 AL=4 setup=0
```

`end.json` records process exit 0 with no forced stop. The recording DLL SHA-256
was `64fb570109c20705352cbacefeb8c46f6a9aa7a029f1762c0d4bfe60780cd491`. The
Direct3D results in [phase2-batch-log.md](phase2-batch-log.md#before-the-palette-correction)
come from different runs.

### Reproducing the route

These were instrumented runs in an isolated copy of GOG 1.0 (`outwars.exe`
SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`). The
local test driver started Mik01 directly with `/g` and `OW_CD_FINDER=gog`, kept
the game active on a private desktop and suppressed settings saves. It
simulated Up, Left and Right after polling. It did not set position, health,
triggers or outcome. The driver and game files are outside this repository.

From the start, wait 50 simulation ticks. Aim west of the dropship at (36500,
48000) in game coordinates, turn toward (36400, 67200) once Y exceeds 47300 and
turn toward Charlie at (44224, 62720) once Y exceeds 65700. Release the keys
when the end event queues. The direct approach stalled near the ship. Check
trigger 0 (`ReachShip`) in `misn/Mik01.mis` with
[mis_tool.py](../tools/mis_tool.py). Unit 0 must reach navigation point 1 at
(1382, 1960, 131), radius 50, in mission units. The success action in
[mission.c](../src/hook/mission.c) queues result 4 at `0x47AC6C` with a delay
of `0x2D0` ticks.

## Setting up and gotchas

### Environment and conventions

- **Game copy:** Use your own copy of Outwars and never commit game files.
  Unpack the GOG offline installer with
  `innoextract -e -d outwars-gog setup_outwars_1.0_(39823).exe`. File
  fingerprints live in `data/known-files.json`; the
  [symbol map](../symbols/outwars_gog_1.00.csv) targets the GOG 1.0 exe
  (`484c7dc1…f6a4c3`).
- **Python tools:** `owre.py` and `func_diff.py` need
  `pip install pefile capstone`; all other scripts in `tools/` use the standard
  library only. `owre.py` guesses function bounds, so check start VAs before
  trusting a callers list.
- **Calling convention:** GOG 1.0 was built with Watcom C/C++ 11.0
  (`__watcall`: integer arguments in `EAX`, `EDX`, `EBX`, `ECX`, then stack;
  callees preserve everything except `EAX`). Changes in `src/hook/` require
  rerunning the live comparisons.
- **64-bit cleanliness:** The hook DLL is 32-bit (loaded into `outwars.exe`)
  while the standalone engine is 64-bit. Use fixed-width integer types
  (`int32_t`, `uint16_t`, never `long`), serialize files and network packets
  field by field, `_Static_assert` shared hook struct sizes, resolve paths
  case-insensitively with `\`/`/` translation, and keep main loops non-blocking
  for WebAssembly.
- **Build and test commands:** Phase 2 (`src/hook/build.ps1`), Phase 3
  ([phase3.md](phase3.md#4-build--test-commands)), Phase 4
  ([phase4.md](phase4.md#2-build--test-commands)), Rust modding tools
  ([modding-tools.md](modding-tools.md)), and lobby ([lobby.md](lobby.md)).
  Keep all build outputs out-of-tree.

### Known format gotchas

- **Unit orders:** `mission_load_entities` skips a unit's orders only when
  `unit_create` succeeds. A reimplementation must always consume the orders
  block.
- **Ramp and group copies:** `world_load_ramps` always copies the full 200
  groups and 1,000 ramps regardless of the counts, reading past the end into
  the shared file buffer on small files.
- **Leftover `.MIS` values:** Unused parameters in `.MIS` actions often hold
  leftover editor values such as `6940780`; they mean nothing.
- **`.MIS` v1.8:** The loader has a branch for v1.8, but no shipped mission uses
  it, so it is untested.

### Housekeeping

- **Credits:** Add contributors to `README.md` and AI collaborators to
  [NOTICE](../NOTICE), which [LICENSE-ADDENDUM.md](../LICENSE-ADDENDUM.md)
  protects.
- **Open question for Andrei:** Which name goes on `NOTICE`'s copyright line.
