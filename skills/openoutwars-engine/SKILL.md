---
name: openoutwars-engine
description: Drive the 64-bit OpenOutwars standalone engine, headless deterministic replay runner, and MCP server (`openoutwars-mcp`) to load missions, step frames, inject inputs, verify triggers/victories, run fan-made missions, and capture offscreen GL3 PNG receipts.
---

# OpenOutwars Engine & MCP Skill

Use this skill when testing, debugging, or verifying Outwars missions (shipped GOG or fan-made `.mis` files) with the 64-bit standalone engine (`openoutwars`) or its MCP stdio server (`openoutwars-mcp`).

## Rules & Safety
- Treat the player's Outwars installation (`--game-dir`, e.g., `outwars-gog/`) and community mission packs (`owup/`) as **strictly read-only**. Never modify or write inside game data directories.
- Write all build trees, PNG captures (`capture_frame`), and temporary replay files **outside the git repository** (e.g., `/root/openoutwars-build/p4/` or `/tmp/`). Never commit PNGs, binaries, or game assets.

## Binaries & Interfaces
1. **`openoutwars`** — 64-bit standalone game & deterministic headless runner:
   - Windowed: `openoutwars --game-dir <dir> --mission Mik01 --renderer gl3|sdl3gpu --visual-mode classic_sw|classic_d3d|enhanced`
   - Headless deterministic: `openoutwars --headless --game-dir <dir> --mission Mik01 --seed 42 --frames 600 [--replay inputs.csv] [--capture-png /tmp/out.png] [--print-state]`
   - A moment of a recorded play: `openoutwars --headless --game-dir <dir> --replay-trace play.owtr --frames 90 --visual-mode classic_d3d --capture-png /tmp/out.png`
   - External/fan mission: add `--mission-file /path/to/abyss.mis` (still resolves `structs/*.dpc/.tpc/.gpc/.rpc` from `--game-dir`).
   - Plain JSON control CLI: `openoutwars --json-control` (reads JSON-RPC 2.0 or flat `{"cmd":"..."}` lines on stdin).
2. **`openoutwars-mcp`** — JSON-RPC 2.0 MCP stdio server (supports both newline-delimited JSON and `Content-Length:` LSP framing).

## MCP Tools (7 Hooks)
| Tool | Arguments | Output / Receipt |
| --- | --- | --- |
| `load_mission` | `game_dir`, `mission_name`, `mission_file?`, `seed?`, `headless?`, `detail?` | Mission metadata, entity/heightfield/DPC counts, initial `player_pos`, initial `state_hash` |
| `step_frames` | `count`, `dt_ms?` (default `33`) | `tick`, `sim_time_ms`, `mission_result` (`0`=running, `1`=he is dead, `4`=victory, `5`=failed), `player_pos`, `state_hash` |
| `send_input` | `keys?` (`["W","SPACE"]` or DIK ints), `mouse_dx?`, `mouse_dy?`, `actions?` | `actions` (all bits together), `mouse_dx`, `mouse_dy`, and `unknown` with each name that there is not |
| `read_state` | `{}` | JSON snapshot including `seed`, `rng_state`, unit type, active order index and materialization, `tick`, `player` (XYZ, vel, angles, HP/armor, grounded, jets, heightfield contact), `target` (his target or null), `squad` (his squadmates, their order, cease fire), `flags`, `counters`, `fired_triggers`, `units`, `text_log`, `state_hash` |
| `run_replay` | `replay_csv` (inline CSV text or `.csv` file path), `seed?`, `dt_ms?`, `stop_on_end?`, `detail?` | `frames_executed`, `mission_result`, `victory`, `fired_trigger_count`, `final_pos`, `state_hash`, `trajectory[]` |
| `capture_frame` | `out_png`, `visual_mode?` (`classic_sw` \| `classic_d3d` \| `enhanced`), `width?`, `height?` | PNG via CPU for a native Classic Software mission view, otherwise the configured renderer, plus `sha256`, `width`, `height`, `non_black_pct`, `mean_rgb` |
| `compare_trace` | `game_dir`, `trace_path` (local OWTR file), optional boolean `continuous` and `detail?` | Exact CLI `report` and `rng_coverage`. Runs in a separate headless game. |

Choose `detail` when starting a play. The eight original recordings use `high`. Lower settings can change draw counts. For original recordings use `compare_trace` directly. Check `report.matched`, first differences, load RNG and draw agreement independently. Divide `report.draws.alike` by `rng_coverage.recorded_ends + rng_coverage.next_starts` only when nonzero. Report the count of synchronized ticks. To check continuity, set `continuous` to true and verify that `report.frame_rng` shows one synchronized start when frame zero supplies a seed, and `alike == compared` with nonzero coverage. The default restores each recorded start. For examples see the [agent protocol](../../docs/phase4.md#drive-the-simulation).

`keys` are the original's ([the table](../../docs/phase4.md#keys)), but W, A, S and D walk and X detonates a remote charge. G opens and folds the wings (only in the missions that begin on them), 1 to 6 take a weapon, 7 to = fire one, and ENTER and BACKSPACE lock on to a target and let it go. On the wings UP and W put the nose down. C opens the menu of commands to the squad, where A, E, R, H, W and F mean attack, hunt, rejoin, hold, withdraw and cease fire. F3 and F4 go to the next view and the one before, and F5 to F9 pick one (`player.view` in `read_state`). Without the menu, pass `"actions":["squad_attack"]`, `squad_hunt`, `squad_rejoin`, `squad_hold`, `squad_withdraw` or `squad_fire`, each once per command, and `lock_target` or `unlock_target`. Named and numeric keys share the engine mapping. To turn the player by an angle, `mouse_dx` is easiest: 5.7 for each degree to the right, up to 1,000 in one frame, but a single 1 does nothing. `mouse_dy` moves his aim up and down, 11.4 for each degree, and more is down. `aim_center` sets it straight again.


## CSV Replay Format
Keyframe rows hold `actions_hex` until the next row; `mouse_dx`/`mouse_dy` apply only on that exact frame, in counts (each turns him by 360/2048 degrees):
```csv
frame,actions_hex,mouse_dx,mouse_dy,dt_ms
0,0x01,840,0,33
2200,0x00,0,0,33
```
Action bitmask (`OW_SIM_ACT_*`): `0x01` forward, `0x02` back, `0x04` strafe left, `0x08` strafe right, `0x10` turn left, `0x20` turn right, `0x40` jump/jets, `0x100` primary fire, `0x200` secondary fire, `0x400` the next view (first person, near, far, helicopter, drop camera and round again), `0x200000` squad attack, `0x400000` hunt, `0x800000` rejoin, `0x1000000` hold, `0x2000000` withdraw, `0x4000000` cease fire, `0x8000000` lock on a target, `0x10000000` let it go. On the wings bits 29 to 34 count and not the first six: nose down, nose up, bank left, bank right, roll left, roll right. Bits 35 to 41 aim, 42 to 47 take a weapon and 48 to 53 fire one (`src/standalone/ow_sim.h`).

## Recommended Verification Workflow
1. Call `load_mission` with `headless: true` and a fixed `seed`.
2. Call `run_replay` twice with the same `seed` and assert identical `state_hash` and expected `mission_result` (`4` for victory).
3. Inspect `read_state` to verify specific triggers (`fired_triggers`), flags, counters, and unit alive/active states.
4. After a change to the simulation play the small recordings of the original: `OW_TEST_GAME_DIR=<game> ./test_recordings` in the build directory. Repeat with `OW_RECORDINGS_CONTINUOUS=1` to check uninterrupted draws. Use `test_polygons` with the same game directory for the ordered draw lists, and `test_card_picture` for how Classic: Direct3D gets on the screen. They compare what is heard and [the music](../../docs/reverse-engineering.md#music) as well ([what is heard](../../docs/reverse-engineering.md#what-is-heard)): ask for a sound with `ow_sound` and the original's number, and take it along or end it where the original does. To see what is not the same, or to record something new, use `tools/emulate_game.py` ([how](../../docs/traces.md#5-recordings-made-under-emulation)). After a change to what players do to one another, run `./test_network_games` and `./test_peers` as well: whole [network games](../../docs/network-games.md#the-check), with an engine for each machine.
5. For a CPU capture, load a mission, advance at least one frame and use the player camera with `visual_mode="classic_sw"`, `width=640`, `height=480`. No graphics context is required for that combination. The PNG includes text and any active in-game overlays. See `docs/renderer.md` for the pre-text reference tests.
6. For visual regression checks (with `SDL_VIDEODRIVER=offscreen` on headless Linux), call `capture_frame` across `classic_sw`, `classic_d3d`, and `enhanced` into an out-of-tree temp directory and record the returned SHA-256 receipts.
