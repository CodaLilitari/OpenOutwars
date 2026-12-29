# Original-Simulation Traces and Standalone Replay Diff

This document describes the numeric-only **OWTR v1** ground-truth trace format, the hook recorder in `src/hook/trace.{h,c}`, the standalone replayer/diff engine (`openoutwars --replay-trace`), the measured first-divergence results against the original GOG 1.0 `outwars.exe`, and [recordings made under emulation](#5-recordings-made-under-emulation), which need no Windows.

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

To compare tick by tick rather than only at the first divergence, `--trace-dump <out.owtr>` writes the standalone's own frames during the replay, in the same OWTR v1 line format as the hook recorder, so the two files line up line for line.

To see a moment of a recording, `--frames <N>` ends the replay after that many updates, and `--capture-png <out.png>` draws what is seen then, in the `--visual-mode` one asks for:

```bash
openoutwars --headless --game-dir /path/to/outwars-gog --replay-trace /tmp/whole/Jug01_fight6.owtr \
    --frames 90 --visual-mode classic_d3d --width 640 --height 480 --capture-png /tmp/jug01.png
```

## 2. Measured First Divergence (Standalone vs Original `outwars.exe`)

Measured with `tools/replay_traces.py` in exact mode (`tol=0`) against `openoutwars` (Linux GCC 15) and retail GOG 1.0 data (`outwars-gog`). Every trace below was recorded with **`original_sim=1`** (only the 8 observer trampolines of that build installed; original `outwars.exe` simulation executing unmodified).

### Current measurements

**26 December 2026.** The eight original recordings match on all 6,882 updates with the generator set just once at the start of each play. All eight loads match independently. After every frame with a following update the generator is already at its next recorded state (6,874/6,874). The absent eight comparisons are the final frames, one per play. `Jug01_idle` matches 900/900 updates and 899/899 boundaries. The controls, clock and eight files are unchanged.

```sh
python3 tools/replay_traces.py --exe build/openoutwars --game-dir "$GAME_DIR" --continuous
```

| Generator input | Synchronized starts | Exact plays | Matching frame boundaries |
| --- | ---: | ---: | ---: |
| Default, every recorded start | 6,882 | 8/8 | 6,874/6,874 |
| `--continuous`, first start only | 8 | 8/8 | 6,874/6,874 |
| `--free-run`, no starts | 0 | 3/8 | No reference states retained |

The original reseeds from `time_now_us` on spawn (`0x42EB0B`–`0x42EB10`), after loading. Removing the initial seed changes the experiment. With `--free-run` the first gameplay differences in this build are `Mik01_route` 1 (squad 16 position), `ANUB03_glider` 19 (squad 1 position), `rag02_idle` 39 (player HP and armour), `oasis6_idle` 54 (squad 1 position) and `Jug01_idle` 431 (player HP and armour). The earlier [19 December measurements](review-2026-12-19.md#original-recordings) used per-tick synchronization.

In the executable the switch is `--trace-continuous`. The [agent comparison hook](phase4.md#compare-a-recording) accepts `continuous: true`. Both keep the recorded mission clock. In the compact playback tests, set `OW_RECORDINGS_CONTINUOUS=1` as well as `OW_TEST_GAME_DIR` for the same one-seed check. On the 169 plays in `traces/emulated/` the stored update hashes and all 93,896 frame boundaries agree in both modes. These are compact checks of 94,065 updates. The full field comparisons above use the original OWTR files.

**29 December 2026.** `emulate_game.py compare` counts the numbers of whole frames as well: each update begins on the recorded state, and the engine has to reach the next one by itself. In 1,386 recordings ([what they play](reverse-engineering.md#whole-missions)) with 877,007 updates it does so in each of the 875,621 frames between two updates. (1,119 of them are different plays, with 731,344 updates. The others are the same plays, recorded again with more fields.) At first twelve frames in five of them had three numbers too few, because whoever dies in a fire has been offered to the radar before that.

### Earlier free runs

**Free runs.** `tools/replay_traces.py --free-run` leaves out the recorded per-tick states. Each replay then starts on the load's state and draws on its own stream to the end. First differing tick on 21 December, a dash for none:

| Recording | Squads | Triggers | Player |
| --- | ---: | ---: | --- |
| `Anub01_combat_jet` | — | — | — |
| `ANUB03_death` | — | — | — |
| `ANUB05_idle` | — | — | — |
| `Mik01_route` | 1 | 10 | — |
| `ANUB03_glider` | 15 | — | — |
| `Jug01_idle` | 24 | — | — |
| `rag02_idle` | 52 | — | health and armour, 121 |
| `oasis6_idle` | 54 | — | — |

All eight results agree, and `Mik01` is still won on tick 1514. The first three also match with bit 16 of every recorded state flipped, so their matches say nothing about the draws; the other five break then.

### Earlier measurements (Stage 11, Hunt, on the round 2 recordings)

Vespera recorded the eight traces again on 15 December ([#31](https://github.com/CodaLilitari/OpenOutwars/pull/31)) with a DLL that writes the game's generator state on every tick (section 3). She then recorded them once more ([#33](https://github.com/CodaLilitari/OpenOutwars/pull/33), "round 2") with a DLL that also writes the generator state on either side of the mission load and the mission clock on each tick. The tables below replay the round 2 recordings; the stage table further down keeps the results on the earlier recordings.

| Trace                  | Mission | OrigSim | Ticks | First Div Tick | Diverged Field(s) | Delta | Orig Final (res/hp/z) | SA Final (res/hp/z) |
| ---------------------- | ------- | ------- | ----- | -------------- | ----------------- | ----- | --------------------- | ------------------- |
| Anub01_combat_jet.owtr | Anub01  | 1       | 560   | 0              | unit[0].pos       | 18.4  | r=0 hp=38 z=16096     | r=0 hp=38 z=16096   |
| ANUB03_death.owtr      | ANUB03  | 1       | 346   | 0              | unit[0].pos       | 20.1  | r=1 hp=50 z=-7115     | r=1 hp=50 z=-7115   |
| ANUB03_glider.owtr     | ANUB03  | 1       | 500   | 0              | unit[0].pos       | 20.1  | r=0 hp=50 z=8498      | r=0 hp=50 z=8498    |
| ANUB05_idle.owtr       | ANUB05  | 1       | 900   | 0              | unit[1].pos       | 71.1  | r=0 hp=42 z=-7278     | r=0 hp=42 z=-7278   |
| Jug01_idle.owtr        | Jug01   | 1       | 900   | 15             | unit[4].pos       | 225.9 | r=0 hp=50 z=-10937    | r=0 hp=50 z=-10937  |
| Mik01_route.owtr       | Mik01   | 1       | 1874  | 0              | unit[15].pos      | 26.6  | r=4 hp=45 z=4288      | r=4 hp=45 z=4288    |
| oasis6_idle.owtr       | oasis6  | 1       | 901   | 0              | unit[0].pos       | 19.3  | r=0 hp=50 z=324       | r=0 hp=50 z=324     |
| rag02_idle.owtr        | rag02   | 1       | 901   | 0              | unit[0].pos       | 17.3  | r=0 hp=44 z=37412     | r=0 hp=50 z=37412   |

### Per-Category First-Divergence Breakdown (Earlier Stage 12, `-1` = matched every tick)

| Trace | `pos` | `hdg` | `vel` | `hp` | `armour` | `fuel` | `weap` | `gnd` | `trig` | `unit` | `res` | Max Pos Error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Anub01_combat_jet.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `ANUB03_death.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `ANUB03_glider.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `ANUB05_idle.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `Jug01_idle.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 15 | -1 | `0.0 @ -1` |
| `Mik01_route.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 196 | 0 | -1 | `0.0 @ -1` |
| `oasis6_idle.owtr` | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | -1 | 0 | -1 | `0.0 @ -1` |
| `rag02_idle.owtr` | 1 | -1 | -1 | 165 | 165 | -1 | -1 | -1 | -1 | 0 | -1 | `40.5 @ 5` |

### Stage-by-Stage Progression (Item 5 Hook Core Reuse)

Each stage moved one verified system from `src/hook/` into standalone (`ow_body_core`, `ow_proj_core`, `ow_units_core`, `ow_mission_core`) and re-ran `tools/replay_traces.py` across all 8 traces. Stages 0 to 6 were measured on the 14 December recordings (commit `c265a1f`), Stages 7 and 8 on the first 15 December ones, and the last column on the round 2 recordings:

- **Stage 0 (Item 3 `hierarchy_collide` + Item 4 baseline):** Replaced heightfield-only contact with `0x42F8E0`/`0x4E82E4` collision, keeping legacy standalone `780` u/s / `110` deg/s movement.
- **Stage 1 (`0x428980` `ow_body_core`, legacy `780`/`110` movement deleted):** Ported fixed-point body kinematics, jetpack thrust/fuel, glider flight/stall/retract, canyon killplane, and fall damage/armour; removed legacy movement completely.
- **Stage 2 (`0x4A9888` `ow_proj_core`):** Ported two-pass projectile tick, `0x475808` cooldown/regen, `0x451624` air drag, `0x451A80`/`0x48FF48` homing/ECM, `0x477AA0` swept actor hit (`inner_r` + world-ray occlusion), `0x4A8D28` bounce, and `0x4AB374` splash.
- **Stage 3 (`0x411E78` `ow_units_core`):** Ported 36-class stats (`0x452244`), formations (`0x4334B0`), LOD-9 selection (`0x412760`) with SP player wingman squads, target scoring (`0x413FE0`), abstract move/combat (`0x4124DC`/`0x4119C4`), and 3D waypoint acceptance (`0x411808`), eliminating the false `Jug01` alarm failure, `oasis6` false death, and `rag02` false `hp=0`.
- **Stage 4 (`0x433F70` `ow_mission_core`):** Ported `0x485B98` trigger matching, `0x4843FC` 1-second mission timer (first pulse at `1.0s` = tick `31`, clamping load spikes `>50ms`), exact `0x433F70` per-tick phase order, and 3D octahedral nav-point arrival.
- **Stage 5 (`0x42F8E0` probes, `0x485EB8` nav areas, end of mission):** The collision probes use the previous tick's integrated rotation (`obj+0xB4`, copied from `body+0x28C` by `player_sim_tick` `0x47117C` after the body tick) instead of the post-collision angles, which put Mik01's front probe 2 units short at tick `214`. The player's nav arrivals follow `trigger_player_area_tick` (`0x485EB8`): the navs of the player unit's point and point-list orders (`0x482940`), a Chebyshev box against the acceptance radius × 32, one-shot only for positive radii; the octahedral test never registered Charlie. Players keep simulating after a result is set, as the original does while the end is queued. `atan2_fixed` uses the exe's table at `0x52D7A4` (472 of 513 entries differ from rounded `atan()`; no trace change).
- **Stage 6 (destructible structures, `0x42671C`/`0x42649C`/`0x4260E4`):** The level walk (`hierarchy_walk_named` `0x4DFCE4` over every root, as `environment_dpc_setup` `0x4209A0` runs it; `ow_dpc_walk.c`) registers the structures in the original's order: up to 55 records at `0x647920` with the radius, hit points and armour of the callback arm that met them (`0x420B00`), the record index written into each node's `+4`, and the `0xFA5` nodes in their own list (`0x6483A0`). A projectile hit finds its record by special id and that index (`0x426674`); damage takes armour off and posts the attacked, damaged and destroyed trigger events (`0x42649C`); destruction switches the node to its last child and blasts actors and other structures (`0x4260E4`, `0x425F2C`, `0x426AFC`; `ow_structures.c`). In the `Anub01` replay the player's shots destroy record 13 at tick `130` (seven hits of 3 on 20 hit points), and its blast takes record 12 with it; at tick `302` the player walks through where record 13 stood. Not ported yet: the tower fall (`blow_tower_tick` `0x426C94`, `0x427324`), the world byte `+0x23F8` that lets `0xFAF` take damage (set by `0x423768`), and the unit classes' damage methods, so a blast takes armour off units as `ow_combat_explode` does.
- **Stage 7 (the generator state, new recordings):** The recorder writes the game's `rand()` state on every tick line; the standalone draws from the original's generator (`0x4C65D9`) and resets to the recorded state at the start of each tick. Vespera recorded the eight traces again with it on 15 December. The two recordings of a mission differ from tick 1, since the frame timing and the enemies differ from run to run, so the Stage 6 and Stage 7 columns measure different recordings. Stripping the states from the new recordings changes one result: without them `Jug01`'s health matches on every tick, and with them the standalone's enemies land a hit at tick `168`. The standalone's random draws are still its own AI's, not the original's code, so until the actors are ported the states change its results only by chance.
- **Stage 8 (member actors, `0x412760`/`0x41230C`):** Every squad's members are built at load with the original's draws (`ow_unit_setup.c`, `ow_unit_actors.c`). The level-of-detail selector and the visual pool follow the original, and the members of a standing Hydran squad run `hydran_move` ([Materializing the members](reverse-engineering.md#materializing-the-members)). Fed the original's recorded positions, the selector chooses as the original on every unit-tick of the eight recordings. In the replay, 41 of the 44 standing Hydran squads match on every tick while both games materialize them alike (`tests/phase4/test_unit_actors.c`). The `unit` column still diverges at tick `0` in all eight, through squads of the classes not ported yet. `Jug01`'s health now matches on every tick: the standalone's own AI no longer lands the hit at tick `168`, which is chance, not parity.
- **Stage 9 (the laborer's Patrol & Defend, `0x47DDCC`):** the laborer's rule machinery, targeting and Patrol & Defend run in the replay for laborer squads on that order ([The laborer's rules](reverse-engineering.md#the-laborers-rules)). A replay now makes the load's draws from the trace's `rng_at_load`, so the members get the original's drawn speeds and turn rates. The standalone's `vec3_distance` (`ow_proj_dist_approx`) is now the original's, and the nav arrivals of squads whose members the port runs ask every live member. Of the five laborer squads on Patrol & Defend materialized from tick 0 in the round 2 recordings, `Jug01`'s unit 1 and `oasis6`'s units 2 and 4 match on every tick, and the other three for 239 to 409 ticks. The columns do not change: `unit` still diverges at tick `0` in all eight, through squads of the classes not ported yet.
- **Stage 10 (the squads' tick, `0x411E78`; Hold, Patrol & Evade and the look, `0x44523C`, `0x47DB20`, `0x448740`):** unmaterialized squads follow their orders as `0x411B7C` does, with the original's abstract move, which overshoots and keeps no squad on the ground; the standalone used to lift them onto the terrain and stop them short. Every live squad runs the waypoint tick (`0x411808`), which posts "unit reaches nav point" as an event; the standalone's own checks of squads' nav arrivals are gone. Squads start on their first order, take an order from a trigger as `0x41427C` gives it, and scan for targets before their members tick, on the load's timer. Laborers run Hold and Patrol & Evade too, and every fifth frame they look at their target and post "unit is threatened" ([The squads' tick](reverse-engineering.md#the-squads-tick), [The laborer's rules](reverse-engineering.md#the-laborers-rules)). The eight unmaterialized squads that moved apart from the original on the first tick now match it, three for the whole recording. `Jug01`'s triggers now match on every tick (`trig` `-1`): the laborers of units 2 and 3 see the player and post on the original's ticks, and the Patrol & Evade those triggers give them matches the original to the end of the recording. In `Mik01` the Fodder squad posts at tick `22` as in the original, but the Hunt that follows is not ported, so its later posts (from tick `258`) are missing. `unit` still diverges at tick `0` in all eight, through the flyers, mortars and other classes not ported yet.
- **Stage 11 (Hunt, `0x47ECE0`; Fire On, `0x47EEF0`; the steering, `0x4182D8`; Hold at a point, `0x44541D`):** the steering object the walking orders use is ported, and so are Hunt with its hunt rule, Fire On, "avoid the cliff edge", and Hold's walk to a point ([The steering](reverse-engineering.md#the-steering), [The laborer's rules](reverse-engineering.md#the-laborers-rules)). Each matches the original under emulation (`tests/phase4/test_hy_steer.c`, `tests/phase4/test_hy_rules.c`). In `Mik01` the Fodder squad's Hunt now matches the original in position until tick `483`, and its "unit is threatened" events (trigger `24`, every five ticks from tick `258`) match the original's until tick `918`. `trig` now first differs at tick `196`, where "unit 16 receives damage" (trigger `13`) fires in the standalone; in the original it fires at tick `854`. The flyers that attack unit 16 are not ported, and the standalone's own flyers hit it at a tick that moves with every change to the draws before theirs: tick `417` before this stage, `397` with Hunt, `196` with Fire On. The berzerkers (types 1150 and 1160) run the laborer's rules on Patrol & Evade, Patrol & Defend and Fire On, so `Jug01`'s unit 6, which diverged at tick `0`, now matches on every tick, and `Jug01`'s `unit` first differs at tick `15`. There a walking assassin (type 1070, not ported) takes Search & Destroy from a trigger. `Jug01` is the first recording that matches in every category from tick `0` to tick `15`. The squad's second laborer stands past the edge of the heightfield. It falls from the first tick, and in the original it dies below the world's floor at tick `55`; the port does not kill it yet.
- **Stage 12 (Search & Destroy, `0x47E140`; Attack, `0x47EAD0`; Flee, `0x47E8DC`):** the laborer's Search & Destroy, Attack and Flee are ported and match the original under emulation (`tests/phase4/test_hy_rules.c`). The results do not change: no laborer squad on these orders is materialized in the original recordings. The port materializes `oasis6`'s unit 9 at tick `246`, where the original does not, because in the port the mortar squad (unit `1`, type 1030, not ported) has died by then. `oasis6`'s unit 2 is 2 units off at tick `315` only: its drive's tag, drawn by `rand()`, comes out as on tick `314` in the port, so the drive is not renewed, and the original's draw there differs because the draws made earlier in the tick are not the original's yet ([The laborer's rules](reverse-engineering.md#the-laborers-rules)).
- **Round 2 recordings (#33):** they carry the load states and the mission clock. Started from `rng_at_load`, the standalone's load ends on `rng_after_load` in all eight (`load: N draws, rng match`), which confirms the port of the load's draws. With the recorded clock, `ANUB05`'s first timer trigger ("mission time 0:00") fires on the original's tick, `31`. Without it the standalone's clock (the first frame clamped to 50 ms, then each tick's measured time) crossed one second at tick `32` with the first 15 December timing: the original accumulates its microsecond clock (`time_now_us` `0x4CC318`) in `triggers_update` (`0x4843FC`) from a baseline taken when the mission resumes (`0x484E94`), while a trace's `dt_us` comes from the frame timer (`0xF8FFF4`), so a replay cannot rebuild that clock exactly. When fed the recorded positions, the selector reproduces the recorded choices on every squad-tick. In the current simulation 42 of 44 standing Hydran squads match while both games materialize them alike.

- **19 December follow-up.** [The unit parity review](review-2026-12-19.md) covers the walking assassin, laborer Attack and Flee, and separate squad flag comparisons.
- **21 December, the shots.** Stage 2 had the movers and the contacts, but launched most weapons differently, took the blast's radius from the wrong column and pushed players away from it. [Every weapon's shots](reverse-engineering.md#projectiles) now match the original's code under emulation. All eight recordings still match on every tick. They show few of the weapons: 45 mortar shells, two of the marines' missiles and one grenade go off in them.

| Trace | Stage 0 (`pos`/`hp`/`trig`/`res`, max err) | Stage 1 (`0x428980`) | Stage 2 (`0x4A9888`) | Stage 3 (`0x411E78`) | Stage 4 (`0x433F70`) | Stage 5 (`0x42F8E0`/`0x485EB8`) | Stage 6 (structures) | Stage 7 (15 December recordings) | Stage 8 (member actors) | Stage 8, round 2 recordings | Stage 10, round 2 recordings | Stage 11, round 2 recordings |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `Anub01_combat_jet` | `20`/`277`/`0`/`-1` (`5,766.3`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`0`/`-1` (`140.0`) | `302`/`-1`/`-1`/`-1` (`140.0`) | `302`/`-1`/`-1`/`-1` (`140.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `ANUB03_death` | `0`/`287`/`-1`/`287` (`13,543.8`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `ANUB03_glider` | `0`/`-1`/`-1`/`-1` (`12,417.5`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `ANUB05_idle` | `0`/`64`/`0`/`-1` (`1,433.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`0`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`31`/`-1` (`0.0`) | `-1`/`-1`/`31`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `Jug01_idle` | `0`/`38`/`10`/`673` (`11.0`) | `-1`/`36`/`10`/`690` (`0.0`) | `-1`/`36`/`10`/`690` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) | `-1`/`472`/`10`/`-1` (`0.0`) | `-1`/`168`/`9`/`-1` (`0.0`) | `-1`/`-1`/`9`/`-1` (`0.0`) | `-1`/`-1`/`6`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `Mik01_route` | `0`/`15`/`0`/`1517` (`53,457.1`) | `214`/`260`/`0`/`1517` (`13,148.8`) | `214`/`260`/`0`/`1517` (`13,148.8`) | `214`/`260`/`0`/`1517` (`13,129.8`) | `214`/`260`/`23`/`1517` (`13,148.8`) | `-1`/`1352`/`23`/`-1` (`0.0`) | `-1`/`1352`/`23`/`-1` (`0.0`) | `-1`/`1621`/`23`/`-1` (`0.0`) | `-1`/`1621`/`23`/`-1` (`0.0`) | `-1`/`-1`/`22`/`-1` (`0.0`) | `-1`/`-1`/`258`/`-1` (`0.0`) | `-1`/`-1`/`196`/`-1` (`0.0`) |
| `oasis6_idle` | `0`/`207`/`0`/`-1` (`32.0`) | `1`/`169`/`0`/`862` (`30.6`) | `1`/`169`/`0`/`817` (`63.3`) | `1`/`-1`/`0`/`-1` (`27.1`) | `1`/`-1`/`-1`/`-1` (`27.1`) | `1`/`-1`/`-1`/`-1` (`27.1`) | `1`/`-1`/`-1`/`-1` (`27.1`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) | `-1`/`-1`/`-1`/`-1` (`0.0`) |
| `rag02_idle` | `0`/`42`/`0`/`-1` (`54.8`) | `44`/`43`/`0`/`830` (`57.3`) | `44`/`43`/`0`/`697` (`55.0`) | `-1`/`70`/`0`/`-1` (`0.0`) | `-1`/`70`/`-1`/`-1` (`0.0`) | `-1`/`70`/`-1`/`-1` (`0.0`) | `-1`/`70`/`-1`/`-1` (`0.0`) | `1`/`41`/`-1`/`-1` (`24.8`) | `1`/`41`/`-1`/`-1` (`24.8`) | `1`/`165`/`-1`/`-1` (`40.5`) | `1`/`165`/`-1`/`-1` (`40.5`) | `1`/`165`/`-1`/`-1` (`40.5`) |

### Findings and divergences at that stage

1. **The player, in the round 2 recordings:**
   - `Anub01_combat_jet`, `ANUB03_death`, `ANUB03_glider`, `ANUB05_idle` and `oasis6_idle` match on player state, triggers and result (`max_pos_err=0.0`). Anub01 needs the destructible structures: the player shoots one down at tick `130` in the replay and later walks through where it stood (the trace does not record structure state, so that tick is the port's).
   - `Mik01_route` matches the recorded player on all `1,874` ticks and wins on the original's tick, `1514`. `Jug01_idle` matches every compared category on all 900 ticks. The random state is synchronized at each tick and the end-state diagnostic still differs. The walking assassins (unit 4) first move on tick `24` in both runs.
   - `rag02_idle` differs in health from tick `165`, from enemy fire, and its player is pushed at ticks `1` and `5` (below).
2. **What still differed then.** Nothing has since 19 December ([Current measurements](#current-measurements)); this is how it stood on 15 December, and why.
   - **Units.** Every squad matches in all eight recordings since 19 December ([Current measurements](#current-measurements)); what follows is how they got there. Squads that are not materialized move by `0x411E78`'s abstract movement and match: Mik01's unit `4` matches exactly until it materializes at tick `94`. A materialized squad's position is its lead member's actor position (`mission.c:18887`), and members move by their class's tick through vtable `+0x28` (vtable at live object `+0x3C`, set by the factory at `0x452CAC`). The factory picks among 26 vtables (36 unit types) with 21 distinct tick functions; from the 172 slot functions of those classes and their Hydran and flyer bases, 590 functions are reachable through direct calls, 394 of them (107,095 instruction bytes) not reimplemented ([Unit actors](reverse-engineering.md#unit-actors), `tools/unit_class_map.py`). The actors also draw from the game's `rand()` (the Hydran setup slot `0x447C24` calls it at `0x447CB3` and `0x447D07`), which the original seeds from its microsecond clock when the mission loads (`0x48C023` calls `time_now_us` `0x4CC318`, then `srand` `0x4C65FD`); the header's `seed` cannot reproduce those draws, so tick lines now record the generator's state (section 3). The 15 December recordings carry it. The recorder also writes the state on either side of the load into the header (`rng_at_load`, `rng_after_load`), so that a port of the load can be checked draw for draw, and the round 2 recordings carry those. The port of the load's draws (`src/standalone/ow_unit_setup.c`) makes the same draws as the original's code run under emulation, for every class and all seven missions ([The load's draws](reverse-engineering.md#the-loads-draws)), and it ends on the recorded state in all eight round 2 recordings; `tools/replay_traces.py` prints the check for each trace (`load: N draws, rng match`, or `absent` without the states). The standalone now builds every squad's members at load and materializes them as the original does ([Materializing the members](reverse-engineering.md#materializing-the-members)), with member rules for the supported Hydran orders in `ow_ua_runs_rules`. Other classes still use tactical movement. At tick `0` the original's materialized squads sit exactly on their placement coordinates.
   - **Ground following.** The Hydran ground classes' `hydran_move` (`0x4481A8`) and its ground test (`0x437F04`) are ported (`src/standalone/ow_hydran.c`). Predicted one tick at a time from the recorded heights on the real levels, the port reproduces all 1,433 height steps of the 37 Hydran squads whose orders keep them standing while materialized in the round 2 recordings of the seven missions, 311 of which change height (`tests/phase4/test_hydran.c`). The check takes the squads by their orders: a squad with a moving order can start walking on a tick that leaves its x and y as they were. The replay runs it on the members of the standing Hydran squads: while both games materialize such a squad alike, 42 of 44 match on every tick (`tests/phase4/test_unit_actors.c`). The other two depend on squads of classes not ported yet ([Materializing the members](reverse-engineering.md#materializing-the-members)).
   - **Laborers.** Their rules run in the replay for Hold, Patrol & Evade, Patrol & Defend, Search & Destroy, Fire On and Hunt (Stages 9 to 12): of the seven laborer squads materialized from tick 0 that walk on the first three, `Jug01`'s units 1, 2 and 3 and `oasis6`'s unit 4 match on every tick (`tests/phase4/test_unit_actors.c`), and `Mik01`'s Hunt squad matches in position until tick `483`. Laborers also run Attack and Flee, and since 21 December an Attack on another squad follows that squad by the member rules too.
   - **Unmaterialized squads.** They move as the original does (Stage 10). Those that materialize later (`Mik01`'s unit 18, `oasis6`'s units 8 and 9) do so on another tick than in the original, because the squads of other classes that the selector weighs move differently.
   - **Unit triggers (`trig`).** Timer triggers match, and so does every trigger in `Jug01`, where the laborers' "unit is threatened" (triggers `4` from tick `6` and `0` from tick `15`) now comes from the ported look (Stage 10). In `Mik01` the Fodder squad's "is threatened" (trigger `24`) matches at tick `22` and, from the ported Hunt (Stage 11), every five ticks from tick `258` until tick `918`. Three flyer squads also reach their exit nav point 8 (triggers `3`, `10` and `14`), which the standalone's flyers never do, and "unit 16 receives damage" (trigger `13`) fires at tick `854` in the original and `196` in the standalone. The other unit events come from unit and damage code not ported yet (the callers of `trigger_event_fire` `0x485E2C` at `0x423768`, `0x433160`, `0x4478FC`, `0x453EA0` and `0x4767F4`; `0x448740` is ported for the laborer, and the structure callers `0x4260E4` and `0x42649C` are ported).
   - **Health (`rag02` `165`).** Enemy fire, from the same unit code.
   - **The early push (`rag02_idle`, `pos` at tick `1`).** With no input the original pushes the player `(-12, -20)` at tick `1` and `(-3, -17)` at tick `5` in the round 2 recording, and `(-12, -20)` at tick `1` and `(-4, +1)` at tick `4` in the first 15 December one. In the 14 December recordings the push was in `oasis6` instead (`(-17, +16)`, then `(-2, +2)`), and the later `oasis6` recordings have none, so it depends on the run. The standalone's probes touched only the floor. The cause was contact with the player's own squadmate, ported since ([marine suit contact](reverse-engineering.md#marine-suit-contact)).

## 3. OWTR v1 Format Specification

Plain ASCII, line-oriented, strictly numeric values plus fixed schema keys:

```text
OWTR 1 mission=<stem> original_sim=<0|1> tick_rate=<hz> seed=<u32> driver=<id> [rng_at_load=<hex>] [rng_after_load=<hex>] [whole=<hp>,<armour>] [net=<a network game>]
T <tick> <dt_ticks> <dt_us> <actions_hex> <mouse_dx> <mouse_dy> <px> <py> <pz> <yaw> <pitch> <roll> <vx> <vy> <vz> <hp> <armour> <fuel> <weapon> <grounded> <mode_hex> <result> | <trig_csv_or_-> | <units_semi_or_-> [| [r=<seed_hex>] [c=<clock_us>] [e=<seed_hex>] [p=<seed_hex>] [v=<view>] [s=<sounds>] [f=<sounds>] [m=<music>] [a network game's]]
E ticks=<count> final_result=<i32> final_pos=<x>,<y>,<z> final_hp=<i32> final_armour=<i32>
```

The bracketed parts are optional. The reader accepts a missing footer. When present it must be the final record and its tick count must equal the number of frames. Tick IDs are strictly increasing nonnegative signed 32-bit numbers. Each frame can list up to 64 triggers and 64 squads with unique, increasing, nonnegative IDs in each list. The replayer checks missing and extra squads as well as position and HP (`units`). It records the first differing flags independently (`unit_flags`). Both affect the frame match.

The fourth section holds any of `r=`, `c=`, `e=`, `p=`, `v=`, `s=`, `f=` and `m=`, in that order; the recorder writes `r=` and `c=`, and a replay's dump and the emulator write the others as well.

- **Keys (`actions_hex`):** A bit for each action, `OW_SIM_ACT_*` in `src/standalone/ow_sim.h`, up to 54 of them. Bits 0 to 5 each stand for two: what the player does on foot, and what the same key does on his wings (forward and nose up, back and nose down, aside and roll, turn and bank). Bits 29 to 34 are the latter alone.
- **Mouse (`mouse_dx`, `mouse_dy`):** How far it has gone since the last tick, in counts, to the right and towards the player. Each turns him by [two 4096ths](reverse-engineering.md#the-players-keys-and-mouse), or moves his nose or his aim.
- **Angles (`yaw`, `pitch`, `roll`):** Original 4096-step signed integers (`0x1000 = 360°`).
- **Mode bitmask (`mode_hex`):** `0x01` glider active, `0x02` jetpack thrusting, `0x04` underwater, `0x08` dead / death timer active, `0x10` mission end queued.
- **Triggers (`trig_csv_or_->`):** Sorted unique `.MIS` trigger indices fired on that tick, or `-` if none.
- **Units (`units_semi_or_->`):** Sorted ascending by numeric `.MIS` `unit_id`, each entry `unit_id,x,y,z,hp,state_flags_hex` separated by `;`, or `-` if none (`state_flags`: `0x01` active, `0x02` alive, `0x04` LOD materialized, `0x08` the player's own squad, squad `+0xA5`: his own loses it when it turns on him, and one that joins him gets it).
- **Generator state (`r=<seed_hex>`, optional):** The game's `rand()` seed (the per-thread dword whose address `0x4C65CF` returns) as the simulation tick began, read before the original's tick runs. `rand()` (`0x4C65D9`) is the C standard's sample generator: `seed = seed * 0x41C64E6D + 0x3039`, result `(seed >> 16) & 0x7FFF`. The standalone draws from the same generator (`ow_sim_next_rand`), and by default a replay sets its state to the recorded one at the start of every tick that has the section, so a draw the standalone does not make, or makes in another order, misplaces the others only until the end of that tick. A trace without the section replays from the standalone's own seed (`--seed`, default 1). The draws made while the mission loads (every unit actor's setup and weapons) come before tick 0 ([Unit actors](reverse-engineering.md#unit-actors)). `--trace-dump` writes the state each of the standalone's ticks started from. The header's `seed` is metadata (`OW_TRACE_SEED`); the original seeds from its clock (section 2).
- **Mission clock (`c=<clock_us>`, optional):** The original's mission clock as the simulation tick ends: the signed microsecond total at `0xA031A0` (offset `+4` of the objective block `0xA0319C`), read after the original's tick runs. `triggers_update` (`0x4843FC`, called from `mission_sim_tick`) adds the time since its previous call (`time_now_us` `0x4CC318`) to that total and fires the per-second time triggers when the whole seconds grow; the mission countdown advances by the same increment (`ow_triggers_update` in `src/hook/mission.c`). A replay of a tick with the token advances the standalone's clock and countdown by whatever ends the tick on the recorded total. Without it, the standalone's own clock runs: the first frame clamped to 50 ms, then each tick's `dt_us`. `--trace-dump` writes the standalone's total after each tick.
- **The draws (`e=<seed_hex>`, a replay's dump and the emulator)** mark the end of simulation, before the picture. `draws` checks an explicit `e=` on the same tick. Otherwise it compares the state after the picture, panel and sounds with the next `r=` where both starts are present. `frame_rng` always checks consecutive recorded starts, even when `e=` is present. Read `alike` against `compared`. `first_div` gives the preceding tick, -1 for agreement or -2 with no observations. Both checks precede any reset and are independent of gameplay matching.
- **The picture's draws (`p=<seed_hex>`, a replay's dump and the emulator):** The generator's state when `render_collect` (`0x4DF338`) has gone through the picture after the tick, and so through all that [moves by itself](reverse-engineering.md#parts-that-move-by-themselves). Those draws are the first after the tick, before the clouds and fragments take theirs, so `e=` and `p=` together say how many there were. The JSON report has them under `pictures`. After the last tick of a mission that is over there is no picture.
- **The view (`v=<pitch>,<roll>,<yaw>@<x>,<y>,<z>`, a replay's dump and the emulator):** How the picture after the tick is turned, and where it is seen from (`0x47A833`).
- **The sounds (`s=`, `f=`, a replay's dump and the emulator):** What is [asked of the sounds](reverse-engineering.md#what-is-heard) during the tick, and what in the frame after it, in the order in which that happens and with semicolons between. `41.0*67@1,-2,3` begins sound `0x41` of number 0, 67 loud, at that place; what is as it always is, is left out. With `>` before it a sound goes along to the place, and with `/` it ends (`/41` everybody's). Both stand there only if it has begun. `"cmders/h_o1a"` is a file below `voices/`, and `""` cuts off whoever speaks. A replay of a recording that has `s=` compares it (`sounds` in the JSON report). `emulate_game.py compare` compares `f=` as well.
- **The music (`m=`, a replay's dump and the emulator):** What the frame after the tick does with [the music and the ambience](reverse-engineering.md#music), in that order and with semicolons between. `c3-f200303` has the disc play from the beginning of track 3 to 3:32 and 15 frames of it: both places are hexadecimal, with a byte each for the frames, the seconds, the minutes and the track. `c/` stops it. `w3` begins the file for piece 3, and `w/` ends it. `a5` and `a/` do the same for the ambience. `c*18961`, `w*93` and `a*60` say how loud each is from now on, of 65,535 for the disc and of 127 for the files. The first tick has what the mission's beginning has done as well.
- **A whole player (`whole=<hp>,<armour>`, optional header key):** For as long as he lives he has so many hit points and so much armour before each tick, so that he lives longer.
- **The level of detail (`detail=<0..2>`, optional header key):** With how much detail it was played, 0 for low. What is drawn takes random numbers, so a replay has to do the same. `openoutwars --replay-trace` and `compare_trace` go by it, but for a `--detail` or `detail` of their own. Without it that is 2, high.
- **Load states (`rng_at_load=<hex>`, `rng_after_load=<hex>`, optional header keys):** The generator state as `mission_load_entities` (`0x483258`) begins and as it returns. The replay reads both states and the draw count from the actual actor build, before the tactical fire timers are set. Every squad's creation draws come in between ([Unit actors](reverse-engineering.md#unit-actors)), so a port of the load that starts from `rng_at_load` must end on `rng_after_load`; the replay reports whether the standalone's does (`load` in the JSON report). The load runs before `mission_run` (`0x47916C`), so the recorder keeps both and writes them into the header when the mission starts; draws made between the load and the first tick separate `rng_after_load` from tick 0's `r=`.

### Network games

`tools/emulate_network.py` writes a recording for every machine of [a network game](network-games.md). It has these keys more at the end of the header:

| Key | |
| --- | --- |
| `net=<slot>,<game>,<hex>` | whose machine this is, one of `all`, `assassin`, `cyborg`, `teams`, `flags` and `ball`, and the [word of rules](multiplayer.md#local-match-settings) |
| `wings=<0\|1>` | whether the key for the wings does anything (`0x71BE7C`) |
| `spawn=<hex>` | what the random numbers begin with when a body is made |
| `clock=<ms>,<us>` | the machine's clock when it had loaded the mission, and in the first update |
| `pictures=<n>` | how many pictures there have been until the first update, those of the waiting too |
| `delay=<n>` | after so many turns a message arrives. A picture is a turn for all |
| `players=<hex>;<hex>...` | what each has put on, from slot 0 on, who is the host |
| `waits=<ticks>[,<hex>];...` | the pictures of the waiting: how far each goes on, and the random numbers for it |
| `victims=<slot>,...` | with Assassin, whom each is after at the beginning, or -1 |
| `leaves=1` | after his last update he leaves the game, and the others hear of it |

and these fields at the end of each line:

| Field | |
| --- | --- |
| `q=<slot>,<x>,<y>,<z>,<pitch>,<roll>,<yaw>,<vx>,<vy>,<vz>,<hp>,<armour>,<motion>,<hex>;...` | the others as this machine has them, and the flags of their states |
| `b=<k\|s\|p><who><whom>:<n>,...` | the points that are not 0: kills, what shots have taken, and `p` with only one number for what somebody has got otherwise |
| `g=<blue>,<red>,<ball>;<shown><solid>,<falls>,<x>,<y>,<z>,<pitch>,<roll>,<yaw>;...` | who carries each, and then all three in the order of the mission |
| `n=<slot>.<hex>;...` | what came in, and from whom, in the order in which it was read |
| `o=<slot\|->.<hex>;...` | what went out, `-` for all. The bytes of both are the original's without the head: the kind, the sort and what it says |

A replay gives the engine what is in `n=`, and then compares `q=`, `b=`, `g=` and `o=`.

## 4. Recording Traces on Native Windows (`src/hook/`)

The recorder in `src/hook/trace.{h,c}` is gated strictly on `OW_TRACE_OUT`:

- **When `OW_TRACE_OUT` is unset:** `ow_trace_probe_env()` returns immediately; zero trace hooks, zero trace logs, and zero overhead. Normal Phase 2 (`964` hooks under `OW_CD_FINDER=gog`, `OW_SHADOW=0`) executes unchanged.
- **When `OW_TRACE_OUT=<path>` is set (default `OW_TRACE_ORIGINAL_SIM=1`):** `dinput.dll` installs **only 9 minimal observer trampolines** (`0x48BAF0` mission loading screen, `0x47916C` mission run, `0x433F70` mission sim tick, `0x485B20` trigger fire, `0x485B98` trigger match, `0x4D98D4` message pump, `0x4EED54` display set mode, `0x46D6B8` settings save, `0x483258` mission load entities). Every simulation function executes as unmodified original `outwars.exe` machine code. DLLs built before the load states were added install the first 8.
- **When `OW_TRACE_ORIGINAL_SIM=0`:** Installs the full Phase 2 hook set (`964` hooks) and wraps the same observation points so Phase 2 C replacements can be traced directly against original traces.

Every tick line carries the generator state (`r=`) when the DLL was built from the change that added it or later; the proxy registers a reader for the game's seed (`ow_trace_set_rng_reader`), and the recorder reads it in `ow_trace_pre_sim_tick`, before the original's tick runs. A DLL built with the later change also writes the mission clock (`c=`, read in `ow_trace_post_sim_tick`) and the load states: the adapter for `mission_load_entities` (`ow_entities_win32`) notes the generator state before and after the original load runs (`ow_trace_note_load_rng`), and `ow_trace_on_mission_begin` writes both into the header. The eight traces in `traces/original/` carry all three: Vespera recorded them with such a DLL, in round 2 of [handoff-vespera-2026-12-15.md](handoff-vespera-2026-12-15.md).

### Environment Variables

| Variable | Default | Purpose |
| --- | --- | --- |
| `OW_TRACE_OUT` | *(unset)* | Output `.owtr` file path. Recorder is 100% inactive when unset. |
| `OW_TRACE_ORIGINAL_SIM` | `1` | `1` = 9 observer hooks (original `outwars.exe` sim); `0` = full Phase 2 C hooks. |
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

## 5. Recordings Made Under Emulation

`tools/emulate_game.py` plays the original without Windows: `outwars.exe` runs in Unicorn from its first instruction, and Python answers for Windows, DirectDraw, DirectInput and the sound library (`tools/win32_emulator.py`). It writes the same format as the recorder in the real game, with [six fields more](#3-owtr-v1-format-specification): `e=`, the generator's state as the update ended, `p=`, the one after what [moves by itself](reverse-engineering.md#parts-that-move-by-themselves) in the picture, `v=`, that picture's view, `s=` and `f=`, what is heard, and `m=`, the music. It needs the Unicorn package for Python (`pip install unicorn`; 2.1.4 works) and the game's files, which it only reads. What it has found: [Whole missions](reverse-engineering.md#whole-missions).

Record a mission, or without a name all 27 of the campaign, and play the same in the engine:

```bash
python3 tools/emulate_game.py record /path/to/outwars-gog /tmp/rec Jug01 \
    --updates 900 --keys fight --seed 6
python3 tools/emulate_game.py compare /path/to/outwars-gog /path/to/openoutwars /tmp/rec/*.owtr
```

A second of play takes about two seconds. `--keys` picks one of ten ways to play (including `light` for two-update lantern presses), or takes a list of keys, `--mouse` moves the mouse as well, and `--step vary` an uneven frame rate. With `--whole` he is whole again before each update, for as long as he lives. `--detail low` or `medium` has him choose [less detail](renderer.md#fog-clip-range-and-detail-level) before the first picture. `--mission-file` takes a changed copy of the mission's file, for a player who starts beside a door or a script that plays an effect at once. The recording then has in a comment what is changed, as numbers, so everybody else needs only the game's own file.

**Against the real game.** `again` plays the recordings of `traces/original/` with their keys, their clock and their random states:

```bash
python3 tools/emulate_game.py again /path/to/outwars-gog traces/original/*.owtr
```

All eight come out the same in every field, on all 6,882 updates. An earlier run needed two corrections to `Anub01_combat_jet`. A 26 December run with the recorder's window and recorded clock needed no corrections after the first seed in any of the eight.

**Small recordings.** Whole ones of all missions take more than ten megabytes. `small` keeps what is needed to play them again and to see whether anything is not the same, which is about 5 KB for a mission: the keys, the steps, how many random numbers there are from one update to the next and how many of them the picture's moving parts take, and 16 bits of a hash of each line and of what every 30 updates ask of the sounds. They are in `traces/emulated/`:

| File | Missions | What he does |
| --- | ---: | --- |
| `fight.txt` | 27 | walks about and fights, for up to 29 seconds at an even 31 frames a second |
| `wild.txt` | 27 | presses everything at once, the keys for the jets and the wings too, at 11 to 60 frames a second |
| `arms.txt` | 18 | fires each of his six weapons: every rifle, heavy weapon and mine is in one of them, and every suit |
| `long.txt` | 6 | walks about and fights for up to four minutes, while nothing wears him down |
| `music.txt` | 16 | the same in missions that have been given the music of another one, or of a network game |
| `lock.txt` | 6 | fights as well, and keeps his targets with the key for it, or lets go of them |
| `aim.txt` | 9 | moves the mouse, on foot and on his wings and while a flyer carries him off, aims with it and with every key for that, takes and fires weapons by their numbers, and turns round |
| `near.txt` | 13 | begins beside each boss and others that he hardly meets otherwise: a dropship that brings a squad, spawns, a hopper, assassins that get hold of him; takes every item there is; and falls to his death |
| `special.txt` | 47 | goes through doors, those too that a [moving part](reverse-engineering.md#parts-that-move-by-themselves) of the level opens, tries the locks with and without the key, rides on the lift, throws napalm, has a script play each of its effects and switch what there is to switch in a level, is joined by La Diabla, shoots his own squad until it turns on him, dies on his wings, and comes to where something is to be heard that only one level has: thunder, comets, the calls of Oasis06, dishes, generators, water, shredders that run, crafts that come by, and structures that burst |

`network.txt` has 32 whole [network games](network-games.md#the-check) in it, of two to eight players: all eleven network missions, and each kind of game that can be played. Of the numbers above only the hash of each line and of the sounds is there, with a line for the net's keys, for `tests/phase4/test_network_games.c` lets the random numbers run free. `python3 tools/emulate_network.py small OUT.txt NAME_0.owtr NAME_1.owtr ...` writes one.

`tests/phase4/test_recordings.c` plays the others in the engine and compares every line, what is heard and the music, 94,065 updates. It plays `fight.txt` and `wild.txt` with less detail as well, 23,780 updates more. At 182 moments of these two it compares the picture, and [the polygons for a card](renderer.md#the-same-scene-on-a-graphics-card). All of that takes about a minute. `OW_RECORDINGS=Jug01,door` plays only those with one of these in their names. Without `OW_TEST_GAME_DIR` it checks only that the files make sense.

**When one is not the same,** write it out whole and compare that:

```bash
python3 tools/emulate_game.py again /path/to/outwars-gog traces/emulated/fight.txt --only Jug01 --out /tmp/whole
python3 tools/emulate_game.py compare /path/to/outwars-gog /path/to/openoutwars /tmp/whole/Jug01_fight6.owtr
```

`compare` names what is not the same and the first update in which it is not. `the numbers of the whole frame` are those that the engine has drawn from one update to the next, for the picture, the instruments and the sounds. For a closer look a script of one's own can watch any address of the program: `Game.watch(address, function)` calls the function each time that the program comes there.

### Checking a new recording

For an unchanged mission, `tools/replay_traces.py --emulated` accepts the emulator's extended frames. Add `--continuous` to use only the first recorded update seed. Ordinary validation still restricts hook recordings to their 32-bit action mask and the optional `r=` and `c=` fields. Emulation and standalone dumps use a 64-bit action mask, including bit 54 for the lantern. Use `tools/emulate_game.py compare` for recordings that change the mission file. It reconstructs the changed copy in a temporary folder.

**Two cases in the 38-mission idle sweep, 26 December 2026.** The original installs a clock-derived seed at spawn. For these two checks, give it the state reported by the standalone's `read_state` (`--json-control`, `rng_state`) just after loading the mission with seed 42, before sending any input. This controls a single external clock value. The load begins independently at 42 in both engines. No later state is supplied to the emulator. These are new controlled plays, separate from the eight hook recordings. Use a fresh output directory outside the checkout.

```bash
python3 tools/emulate_game.py record "$GAME" "$OUT" Oasis3 --keys idle --seed 42 \
    --updates 900 --step 33000 --rng-at-load 42 --rng-at-spawn 0x9754edc9
python3 tools/emulate_game.py record "$GAME" "$OUT" rag05 --keys idle --seed 42 \
    --updates 900 --step 33000 --rng-at-load 42 --rng-at-spawn 0xc2e78709
python3 tools/replay_traces.py --emulated --continuous --traces-dir "$OUT" \
    --game-dir "$GAME" --exe "$EXE" --json
python3 tools/emulate_game.py compare "$GAME" "$EXE" "$OUT"/*.owtr
python3 tools/idle_sweep.py "$EXE" "$GAME" 900 --seed 42 --check
```

| Mission | Load draws | Updates compared | Matching frame boundaries | Last update in the original |
| --- | ---: | ---: | ---: | --- |
| Oasis3 | 7 | 551 | 550/550 | Grounded, HP −1, armour 0, player dead, z 477 |
| rag05 | 188 | 900 | 899/899 | Glider still active, HP 50, armour 35, running, z 4444 |

The original stops at death. The installed sweep checks the state after 900 requested steps. It also checks speed, height and the start type in the mission file. See [the Python check](../tools/idle_sweep.py) and [its C counterpart](../tests/phase4/test_ai_campaign_all_missions.c).

## 6. Phase 2 Regression Verification for `src/hook/` Changes

Because `src/hook/trace.{h,c}`, `src/hook/dinput_proxy.c`, and the expanded `src/hook/test_mission.c` (`104` targeted cases across `0x428980`, `0x46E974`, `0x47117C`, and `0x433F70`) live under `src/hook/`, the rebuilt `dinput.dll` (`SHA-256 CE061D08408174110944601F3CFDA52F78A8A6454153E4F0E19F50AA5CB14DF1`) was re-verified on native Windows:

- **Open Watcom 2.0 (`build.ps1 -Test -SinTable .../sintab.dat`):** `0` warnings, `21/21` test suites passed (`19` `"all cases passed"` including all `104` expanded cases for `0x428980` (`28`), `0x46E974` (`26`), `0x47117C` (`24`), and `0x433F70` (`26`), plus `test_phase3_bridge: all checks passed` and `test_trace: all cases passed`).
- **Capstone trampoline audit (`tools/check_trampolines.py`):** `56 shadow trampolines checked, 0 errors`.
- **Static inventory (`tools/phase2_inventory.py`):** Unchanged (`965` potential hook sites / `964` with `OW_CD_FINDER=gog`, `2,935` combined references, `1,017` distinct targets, `351` static unresolved).
- **Live Phase 2 checks (`OW_SHADOW=0`, `OW_CD_FINDER=gog`):**
  - SW `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=0`): `964` logged installs, `0` warnings/mismatches, tick 50 `(23090, 22241, 3179)`, `1,878` ticks, `final_result=4`, `final_pos=(42864, 63478, 4288)`, `hp=45, armour=20`.
  - D3D `Mik01` route (`OW_TRACE_ORIGINAL_SIM=0`, `d3d=1`): `964` logged installs, `0` warnings/mismatches, tick 50 `(23090, 22241, 3179)`, `1,877` ticks, `final_result=4`, `final_pos=(42894, 63456, 4288)`, `hp=45, armour=20`.
  - Original-sim `Mik01` route (`OW_TRACE_ORIGINAL_SIM=1`): `8` observer hooks only, tick 50 `(23090, 22241, 3179)`, `1,877` ticks, `final_result=4`, `final_pos=(42894, 63456, 4288)`, `hp=40, armour=18`.
