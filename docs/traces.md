# Original-Simulation Traces and Standalone Replay Diff

This document describes the numeric-only **OWTR v1** ground-truth trace format, the hook recorder in `src/hook/trace.{h,c}`, the standalone replayer/diff engine (`openoutwars --replay-trace`), and the measured first-divergence results against the original GOG 1.0 `outwars.exe`.

All committed traces under `traces/original/` contain **numbers and fixed schema keywords only** — zero game binaries, assets, text strings, or screenshots (`AGENTS.md`).

## 1. One-Command Comparison

Run every committed original-simulation trace through the standalone engine with one command:

```bash
python3 tools/replay_traces.py \
    --exe /path/to/openoutwars \
    --game-dir /path/to/outwars-gog
```

To validate that every committed `.owtr` file strictly conforms to the numeric-only OWTR v1 schema without game data:

```bash
python3 tools/replay_traces.py --validate-only
```

To inspect a single trace directly via the standalone binary (exact mode by default, or with configurable tolerances and JSON output):

```bash
openoutwars --headless --renderer none \
    --game-dir /path/to/outwars-gog \
    --replay-trace traces/original/Mik01_route.owtr \
    --trace-json
```

Supported CLI tolerance flags: `--trace-pos-tol <N>`, `--trace-angle-tol <N>`, `--trace-stat-tol <N>`, `--trace-unit-tol <N>`, `--trace-no-vel`, `--trace-strict`, `--trace-json`.

## 2. Measured First Divergence (Standalone vs Original `outwars.exe`)

Measured with `tools/replay_traces.py` in exact mode (`tol=0`) against `openoutwars` (Linux GCC 15) and retail GOG 1.0 data (`outwars-gog`). Every trace below was recorded with **`original_sim=1`** (only 8 observer trampolines installed; original `outwars.exe` simulation executing unmodified).

### Current Measurements (Item 5 Stage 4 — Hook Cores Ported)

| Trace | Mission | OrigSim | Ticks | First Div Tick | Diverged Field(s) at First Tick | Delta | Orig Final (res/hp/z) | SA Final (res/hp/z) |
| --- | --- | ---: | ---: | ---: | --- | ---: | --- | --- |
| `Anub01_combat_jet.owtr` | `Anub01` | 1 | 560 | 0 | `unit[0].pos` | 18.4 | `r=0 hp=38 z=16096` | `r=0 hp=38 z=16096` |
| `ANUB03_death.owtr` | `ANUB03` | 1 | 346 | 0 | `unit[0].pos` | 20.1 | `r=1 hp=50 z=-7114` | `r=1 hp=50 z=-7114` |
| `ANUB03_glider.owtr` | `ANUB03` | 1 | 500 | 0 | `unit[0].pos` | 20.1 | `r=0 hp=50 z=8499` | `r=0 hp=50 z=8499` |
| `ANUB05_idle.owtr` | `ANUB05` | 1 | 900 | 0 | `unit[1].pos` | 71.1 | `r=0 hp=42 z=-7278` | `r=0 hp=42 z=-7278` |
| `Jug01_idle.owtr` | `Jug01` | 1 | 900 | 0 | `unit[1].pos` | 21.5 | `r=0 hp=44 z=-10937` | `r=0 hp=50 z=-10937` |
| `Mik01_route.owtr` | `Mik01` | 1 | 1877 | 0 | `unit[3].pos` | 9.2 | `r=4 hp=40 z=4288` | `r=0 hp=38 z=3387` |
| `oasis6_idle.owtr` | `oasis6` | 1 | 901 | 0 | `unit[0].pos` | 19.3 | `r=0 hp=50 z=331` | `r=0 hp=50 z=324` |
| `rag02_idle.owtr` | `rag02` | 1 | 901 | 0 | `unit[0].pos` | 17.3 | `r=0 hp=40 z=37412` | `r=0 hp=50 z=37412` |

### Per-Category First-Divergence Breakdown (Current Stage 4, `-1` = matched every tick)

| Trace | `pos` | `hdg` | `vel` | `hp` | `armour` | `fuel` | `weap` | `gnd` | `trig` | `unit` | `res` | Max Pos Error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Anub01_combat_jet.owtr` | 302 | 392 | 406 | -1 | -1 | 495 | -1 | 391 | -1 | 0 | -1 | `140.0 @ 309` |
| `ANUB03_death.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `ANUB03_glider.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `ANUB05_idle.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `Jug01_idle.owtr` | -1 | -1 | -1 | 472 | 472 | -1 | -1 | -1 | 10 | 0 | -1 | `0.0 @ -1` |
| `Mik01_route.owtr` | 214 | 217 | 217 | 260 | 260 | -1 | -1 | 216 | 23 | 0 | 1517 | `13,148.8 @ 1547` |
| `oasis6_idle.owtr` | 1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `27.1 @ 14` |
| `rag02_idle.owtr` | -1 | -1 | -1 | 70 | 70 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |

### Stage-by-Stage Progression (Item 5 Hook Core Reuse)

Each stage moved one verified system from `src/hook/` into standalone (`ow_body_core`, `ow_proj_core`, `ow_units_core`, `ow_mission_core`) and re-ran `tools/replay_traces.py` across all 8 traces:

- **Stage 0 (Item 3 `hierarchy_collide` + Item 4 baseline):** Replaced heightfield-only contact with `0x42F8E0`/`0x4E82E4` collision, keeping legacy standalone `780` u/s / `110` deg/s movement.
- **Stage 1 (`0x428980` `ow_body_core`, legacy `780`/`110` movement deleted):** Ported fixed-point body kinematics, jetpack thrust/fuel, glider flight/stall/retract, canyon killplane, and fall damage/armour; removed legacy movement completely.
- **Stage 2 (`0x4A9888` `ow_proj_core`):** Ported two-pass projectile tick, `0x475808` cooldown/regen, `0x451624` air drag, `0x451A80`/`0x48FF48` homing/ECM, `0x477AA0` swept actor hit (`inner_r` + world-ray occlusion), `0x4A8D28` bounce, and `0x4AB374` splash.
- **Stage 3 (`0x411E78` `ow_units_core`):** Ported 36-class stats (`0x452244`), formations (`0x4334B0`), LOD-9 selection (`0x412760`) with SP player wingman squads, target scoring (`0x413FE0`), abstract move/combat (`0x4124DC`/`0x4119C4`), and 3D waypoint acceptance (`0x411808`), eliminating the false `Jug01` alarm failure, `oasis6` false death, and `rag02` false `hp=0`.
- **Stage 4 (`0x433F70` `ow_mission_core`):** Ported `0x485B98` trigger matching, `0x4843FC` 1-second mission timer (first pulse at `1.0s` = tick `31`, clamping load spikes `>50ms`), exact `0x433F70` per-tick phase order, and 3D octahedral nav-point arrival.

| Trace | Stage 0 (`pos`/`hp`/`trig`/`res`, max err) | Stage 1 (`0x428980`) | Stage 2 (`0x4A9888`) | Stage 3 (`0x411E78`) | Stage 4 (`0x433F70`) |
| --- | --- | --- | --- | --- | --- |
| `Anub01_combat_jet` | `20`/`277`/`0`/`-1` (`5,766.3`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`-1`/`-1` (`140.0`) |
| `ANUB03_death` | `0`/`287`/`-1`/`287` (`13,543.8`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `ANUB03_glider` | `0`/`-1`/`-1`/`-1` (`12,417.5`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `ANUB05_idle` | `0`/`64`/`0`/`-1` (`1,433.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `Jug01_idle` | `0`/`38`/`10`/`673` (`11.0`) | `-1`/`36`/`10`/`690` (`0.0`) | `-1`/`36`/`10`/`690` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) |
| `Mik01_route` | `0`/`15`/`0`/`1517` (`53,457.1`) | `214`/`260`/`0`/`1517` (`13,148.8`) | `214`/`260`/`0`/`1517` (`13,148.8`) | `214`/`260`/`0`/`1517` (`13,129.8`) | `214`/`260`/`23`/`1517` (`13,148.8`) |
| `oasis6_idle` | `0`/`207`/`0`/`-1` (`32.0`) | `1`/`169`/`0`/`862` (`30.6`) | `1`/`169`/`0`/`817` (`63.3`) | `1`/`-1`/`0`/`-1` (`27.1`) | `1`/`-1`/`-1`/`-1` (`27.1`) |
| `rag02_idle` | `0`/`42`/`0`/`-1` (`54.8`) | `44`/`43`/`0`/`830` (`57.3`) | `44`/`43`/`0`/`697` (`55.0`) | `-1`/`70`/`0`/`-1` (`0.0`) | `-1`/`70`/`-1`/`-1` (`0.0`) |

### Key Findings & Remaining Divergences

1. **The four idle-outcome missions from [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md) now match original `outwars.exe` survival outcomes:**
   - **`Jug01` (30s idle):** Both original and standalone stay running (`result=0`, grounded at `z=-10937`). Standalone eliminates the false alarm failure (`res: 673 -> -1`); remaining HP gap (`orig hp=44` vs `sa hp=50`, first div tick `472`) and unit trigger tick `10` reflect AI patrol/engagement timing differences.
   - **`oasis6` (30s idle):** Both stay alive and unharmed (`result=0, hp=50`, `trig=-1` with both `GameStart`@31 and `FiveSeconds`@155 matching). Remaining `27.1u` position diff starts at tick `1` during initial sloped-terrain settling.
   - **`rag02` (30s idle):** Both stay alive and running (`result=0`, `pos/vel/trig/res=-1`, `max_pos_err=0.0`). Standalone eliminates the false `hp=0`; remaining HP gap (`orig hp=40` vs `sa hp=50`, first div tick `70`) reflects AI fire timing against the player.
   - **`ANUB05` (30s idle):** All 10 non-unit categories (`pos`, `hdg`, `vel`, `hp`, `armour`, `fuel`, `weap`, `gnd`, `trig`, `res`) match across all `900` ticks (`z: -864 -> -7278`, `hp: 50 -> 42`, `max_pos_err=0.0`).
2. **Remaining open divergences (not yet parity):**
   - **Tick-0 `unit[*].pos` offsets (`9.2–71.1u`):** Squad member initial formation/terrain snap still differs slightly from original `0x411E78` / `0x40A7E8` actor physics on tick 0 across all 8 traces.
   - **`Anub01_combat_jet`:** Player kinematics match for the first `301` ticks (`hp`/`armour`/`weap`/`trig`/`res` match all `560` ticks); a `140.0u` landing-contact difference appears at tick `302`–`309` during jetpack descent onto sloped geometry.
   - **`Mik01_route`:** Player route matches for `213` ticks (`pos=214, hdg=217, vel=217, hp=260`) before terrain-slope / obstacle collision nudges heading off the scripted path (`max_pos_err=13,148.8@1547`, standalone does not reach Charlie `r=4` at tick `1517`).

## 3. OWTR v1 Format Specification

Plain ASCII, line-oriented, strictly numeric values plus fixed schema keys:

```text
OWTR 1 mission=<stem> original_sim=<0|1> tick_rate=<hz> seed=<u32> driver=<id>
T <tick> <dt_ticks> <dt_us> <actions_hex> <mouse_dx> <mouse_dy> <px> <py> <pz> <yaw> <pitch> <roll> <vx> <vy> <vz> <hp> <armour> <fuel> <weapon> <grounded> <mode_hex> <result> | <trig_csv_or_-> | <units_semi_or_->
E ticks=<count> final_result=<i32> final_pos=<x>,<y>,<z> final_hp=<i32> final_armour=<i32>
```

- **Angles (`yaw`, `pitch`, `roll`):** Original 4096-step signed integers (`0x1000 = 360°`).
- **Mode bitmask (`mode_hex`):** `0x01` glider active, `0x02` jetpack thrusting, `0x04` underwater, `0x08` dead / death timer active, `0x10` mission end queued.
- **Triggers (`trig_csv_or_->`):** Sorted unique `.MIS` trigger indices fired on that tick, or `-` if none.
- **Units (`units_semi_or_->`):** Sorted ascending by numeric `.MIS` `unit_id`, each entry `unit_id,x,y,z,hp,state_flags_hex` separated by `;`, or `-` if none (`state_flags`: `0x01` active, `0x02` alive, `0x04` LOD materialized, `0x08` player-linked squad).

## 4. Recording Traces on Native Windows (`src/hook/`)

The recorder in `src/hook/trace.{h,c}` is gated strictly on `OW_TRACE_OUT`:

- **When `OW_TRACE_OUT` is unset:** `ow_trace_probe_env()` returns immediately; zero trace hooks, zero trace logs, and zero overhead. Normal Phase 2 (`964` hooks under `OW_CD_FINDER=gog`, `OW_SHADOW=0`) executes unchanged.
- **When `OW_TRACE_OUT=<path>` is set (default `OW_TRACE_ORIGINAL_SIM=1`):** `dinput.dll` installs **only 8 minimal observer trampolines** (`0x48BAF0` mission loading screen, `0x47916C` mission run, `0x433F70` mission sim tick, `0x485B20` trigger fire, `0x485B98` trigger match, `0x4D98D4` message pump, `0x4EED54` display set mode, `0x46D6B8` settings save). Every simulation function executes as unmodified original `outwars.exe` machine code.
- **When `OW_TRACE_ORIGINAL_SIM=0`:** Installs the full Phase 2 hook set (`964` hooks) and wraps the same observation points so Phase 2 C replacements can be traced directly against original traces.

### Environment Variables

| Variable | Default | Purpose |
| --- | --- | --- |
| `OW_TRACE_OUT` | *(unset)* | Output `.owtr` file path. Recorder is 100% inactive when unset. |
| `OW_TRACE_ORIGINAL_SIM` | `1` | `1` = 8 observer hooks (original `outwars.exe` sim); `0` = full Phase 2 C hooks. |
| `OW_TRACE_MISSION` | *(menu)* | Direct-load mission `.MIS` stem (e.g. `Mik01`, `ANUB03`). |
| `OW_TRACE_DRIVER` | `manual` | `idle`, `mik01_route`, `script`, or `manual`. |
| `OW_TRACE_SCRIPT` | *(none)* | Path to numeric input CSV (`traces/drivers/*.csv`). |
| `OW_TRACE_MAX_TICKS` | `0` | Optional clean exit cap by simulation frames (`0` = unlimited). |
| `OW_TRACE_MAX_SIM60` | `0` | Optional clean exit cap by elapsed 60 Hz ticks (`1800` = 30.0s). |
| `OW_TRACE_WINDOWED` / `OW_TRACE_D3D` | `1` / `0` | Display mode flags for unattended private-desktop capture. |

### Recording Command (Native Windows)

Build `src/hook/dinput.dll` with Open Watcom 2.0 (`src/hook/build.ps1 -Test -SinTable <GOG>\sintab.dat`), then run against an isolated copy of GOG 1.0 `outwars.exe`:

```powershell
python -B tools/record_original_traces.py `
    --game-copy C:\path\to\isolated-outwars-copy `
    --dinput-dll C:\path\to\dinput.dll `
    --mission Mik01 --driver mik01_route --original-sim 1 `
    --out traces/original/Mik01_route.owtr --timeout 150
```

## 5. Phase 2 Regression Verification for `src/hook/` Changes

Because `src/hook/trace.{h,c}`, `src/hook/dinput_proxy.c`, and the expanded `src/hook/test_mission.c` (`104` targeted cases across `0x428980`, `0x46E974`, `0x47117C`, and `0x433F70`) live under `src/hook/`, the rebuilt `dinput.dll` (`SHA-256 CE061D08408174110944601F3CFDA52F78A8A6454153E4F0E19F50AA5CB14DF1`) was re-verified on native Windows:

- **Open Watcom 2.0 (`build.ps1 -Test -SinTable .../sintab.dat`):** `0` warnings, `21/21` test suites passed (`19` `"all cases passed"` including all `104` expanded cases for `0x428980` (`28`), `0x46E974` (`26`), `0x47117C` (`24`), and `0x433F70` (`26`), plus `test_phase3_bridge: all checks passed` and `test_trace: all cases passed`).
- **Capstone trampoline audit (`tools/check_trampolines.py`):** `56 shadow trampolines checked, 0 errors`.
- **Static inventory (`tools/phase2_inventory.py`):** Unchanged (`965` potential hook sites / `964` with `OW_CD_FINDER=gog`, `2,935` combined references, `1,017` distinct targets, `351` static unresolved).
- **Live Phase 2 checks (`OW_SHADOW=0`, `OW_CD_FINDER=gog`):**
  - SW `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=0`): `964` logged installs, `0` warnings/mismatches, tick 50 `(23090, 22241, 3179)`, `1,878` ticks, `final_result=4`, `final_pos=(42864, 63478, 4288)`, `hp=45, armour=20`.
  - D3D `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=1`): `964` logged installs, `0` warnings/mismatches, tick 50 `(23090, 22241, 3179)`, `1,877` ticks, `final_result=4`, `final_pos=(42894, 63456, 4288)`, `hp=45, armour=20`.
  - Original-sim `Mik01` route (`OW_TRACE_ORIGINAL_SIM=1`): `8` observer hooks only, tick 50 `(23090, 22241, 3179)`, `1,877` ticks, `final_result=4`, `final_pos=(42894, 63456, 4288)`, `hp=40, armour=18`.
