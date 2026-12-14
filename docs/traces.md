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

## 2. Measured First Divergence (`origin/main` Standalone vs Original `outwars.exe`)

Measured with `tools/replay_traces.py` in exact mode (`tol=0`) against `openoutwars` (Linux GCC 15, `origin/main` baseline simulation) and retail GOG 1.0 data (`outwars-gog`). Every trace below was recorded with **`original_sim=1`** (only 8 observer trampolines installed; original `outwars.exe` simulation executing unmodified).

| Trace | Mission | OrigSim | Ticks | First Div Tick | Diverged Field(s) at First Tick | Delta | Orig Final (res/hp/z) | SA Final (res/hp/z) |
| --- | --- | ---: | ---: | ---: | --- | ---: | --- | --- |
| `Anub01_combat_jet.owtr` | `Anub01` | 1 | 560 | 0 | `triggers,unit[0].pos` | 1.0 | `r=0 hp=38 z=16096` | `r=0 hp=34 z=16096` |
| `ANUB03_death.owtr` | `ANUB03` | 1 | 346 | 0 | `player.pos,player.vel,player.mode,unit[0].pos` | 100.0 | `r=1 hp=50 z=-7114` | `r=5 hp=0 z=6361` |
| `ANUB03_glider.owtr` | `ANUB03` | 1 | 500 | 0 | `player.pos,player.vel,player.mode,unit[0].pos` | 100.0 | `r=0 hp=50 z=8499` | `r=0 hp=50 z=7774` |
| `ANUB05_idle.owtr` | `ANUB05` | 1 | 900 | 0 | `player.pos,player.heading,player.vel,triggers,unit[1].pos` | 100.0 | `r=0 hp=42 z=-7278` | `r=0 hp=42 z=-44288` |
| `Jug01_idle.owtr` | `Jug01` | 1 | 900 | 0 | `player.pos,player.armour,unit[1].pos` | 20.0 | `r=0 hp=44 z=-10937` | `r=5 hp=46 z=-10938` |
| `Mik01_route.owtr` | `Mik01` | 1 | 1877 | 0 | `player.pos,player.vel,player.armour,triggers,unit[3].pos` | 100.0 | `r=4 hp=40 z=4288` | `r=0 hp=47 z=608` |
| `oasis6_idle.owtr` | `oasis6` | 1 | 901 | 0 | `player.pos,player.heading,player.armour,triggers,unit[0].pos` | 32.3 | `r=0 hp=50 z=331` | `r=5 hp=0 z=272` |
| `rag02_idle.owtr` | `rag02` | 1 | 901 | 0 | `player.pos,player.heading,triggers,unit[0].pos` | 22.0 | `r=0 hp=40 z=37412` | `r=0 hp=0 z=37411` |

### Per-Category First-Divergence Breakdown (`-1` = matched every tick)

| Trace | `pos` | `hdg` | `vel` | `hp` | `armour` | `fuel` | `weap` | `gnd` | `mode` | `trig` | `unit` | `res` | Max Pos Error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Anub01_combat_jet.owtr` | 20 | 260 | 20 | 277 | 277 | 223 | -1 | 277 | -1 | 0 | 0 | -1 | `5,766.3 @ 367` |
| `ANUB03_death.owtr` | 0 | -1 | 0 | 329 | 329 | -1 | -1 | -1 | 0 | -1 | 0 | 329 | `13,487.7 @ 345` |
| `ANUB03_glider.owtr` | 0 | 25 | 0 | -1 | -1 | 300 | -1 | -1 | 0 | -1 | 0 | -1 | `15,826.0 @ 267` |
| `ANUB05_idle.owtr` | 0 | 0 | 0 | 72 | 72 | -1 | -1 | 72 | -1 | 0 | 0 | -1 | `37,010.0 @ 362` |
| `Jug01_idle.owtr` | 0 | -1 | -1 | 38 | 0 | -1 | -1 | -1 | -1 | 10 | 0 | 673 | `20.0 @ 0` |
| `Mik01_route.owtr` | 0 | 50 | 0 | 13 | 0 | -1 | -1 | 13 | -1 | 0 | 0 | 1517 | `52,253.9 @ 1344` |
| `oasis6_idle.owtr` | 0 | 0 | 167 | 167 | 0 | -1 | -1 | 167 | -1 | 0 | 0 | 860 | `286.9 @ 284` |
| `rag02_idle.owtr` | 0 | 0 | 42 | 42 | 42 | -1 | -1 | 42 | -1 | 0 | 0 | -1 | `54.8 @ 230` |

### Key Findings from the Original-Game Traces

1. **The four idle-outcome missions from [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md):**
   - **`Jug01` (30s idle):** Original `outwars.exe` stays **running (`result=0`)** at `(-15360, 3072, -10937)` with `hp=44, armour=25, grounded=1`. No unit trips a mission-failing alarm within 30 seconds; standalone's failure at tick 673 (`result=5`) is a standalone AI/trigger divergence.
   - **`oasis6` (30s idle):** Original `outwars.exe` stays **alive and unharmed (`hp=50, armour=28, result=0`)** at `(-9011, -10798, 331)`. Standalone's player death at tick 860 (`hp=0, result=5`) is a standalone combat/aggro divergence.
   - **`rag02` (30s idle):** Original `outwars.exe` takes light damage (`hp: 50 -> 40, armour: 35 -> 25`) and stays **alive and running (`result=0`)** at `(16480, 7168, 37412)`. Standalone dropping to `hp=0` while reporting running is a standalone combat/death divergence.
   - **`ANUB05` (30s idle):** Original `outwars.exe` drops **6,414 units** (`z: -864 -> -7278`) into the queen's chamber, takes **8 HP fall damage** (`hp: 50 -> 42, armour: 40 -> 38`), and lands grounded (`result=0`). The 43,324-unit drop (`z = -44,288`) seen on `origin/main` standalone is the pre-hierarchy-collision bug tracked in issue #9.
2. **Immediate tick-0 divergences identified for Item 5:**
   - Spawn height clearance (`+96/+100` Z offset in `outwars.exe` on `Mik01`, `ANUB03`, `ANUB05`) and tick-0 gravity/velocity timing (`vel=(0,0,0)` on tick 0 in original vs `-128` in standalone).
   - Starting armour values (`Mik01` Scout suit: `22` original vs `20` standalone; `Jug01`/`oasis6` Infantry/Scout: `28` original vs `25` standalone).
   - Glider-start missions (`ANUB03`, `mission_start=2`): original starts tick 0 already gliding (`mode=0x1`, forward velocity `745`) rather than falling un-deployed (`mode=0x0`).
   - Trigger timing on tick 0 (`triggers orig_n=0` while standalone fires initial triggers immediately on tick 0).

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

Because `src/hook/trace.{h,c}` and `src/hook/dinput_proxy.c` add the env-gated trace recorder, the rebuilt `dinput.dll` (`SHA-256 77eedecefaa8a105f2a6dc68c3864a43504f722262d48464a6e48e7be60843e2`) was re-verified on native Windows:

- **Open Watcom 2.0 (`build.ps1 -Test -SinTable .../sintab.dat`):** `0` warnings, `21/21` test suites passed (`19` `"all cases passed"`, `test_phase3_bridge: all checks passed`, `test_trace: all cases passed`).
- **Capstone trampoline audit (`tools/check_trampolines.py`):** `56 shadow trampolines checked, 0 errors`.
- **Static inventory (`tools/phase2_inventory.py`):** Unchanged (`965` potential hook sites / `964` with `OW_CD_FINDER=gog`, `2,935` combined references, `1,017` distinct targets, `351` static unresolved).
- **Live Phase 2 checks (`OW_SHADOW=0`, `OW_CD_FINDER=gog`):**
  - `OW_TRACE_OUT` unset: `Matched 964 logged installs, 0 with original comparisons`, `0` `[trace]` lines, `0` warnings/failures.
  - SW `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=0`): `Matched 964 logged installs`, tick 50 `(23090, 22241, 3179)`, `1,874` ticks, `final_result=4`, `final_pos=(42893, 63457, 4288)`, `hp=40, armour=18`, `0` warnings/mismatches.
  - D3D `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=1`): `Matched 964 logged installs`, tick 50 `(23090, 22241, 3179)`, `1,879` ticks, `final_result=4`, `final_pos=(42895, 63455, 4288)`, `hp=45, armour=21`, `0` warnings/mismatches.
  - Original-sim `Mik01` route (`OW_TRACE_ORIGINAL_SIM=1`): `8` observer hooks only, tick 50 `(23090, 22241, 3179)`, `1,877` ticks, `final_result=4`, `final_pos=(42894, 63456, 4288)`, `hp=40, armour=18`.
