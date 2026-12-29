# Phase 4 — 64-bit Standalone Engine (Early Preview), Agent/MCP Hooks, WebAssembly + WebGL 2, Android APK & Multi-Platform Releases

OpenOutwars Phase 4 is an **early preview** of a pure 64-bit C11 standalone executable (`openoutwars`) running directly from the player's own Outwars game data with **no `outwars.exe` required**, alongside a JSON-RPC 2.0 / MCP stdio control server (`openoutwars-mcp`), an Emscripten **WebAssembly + WebGL 2 + WebRTC** browser build (`openoutwars.js` + `openoutwars.wasm`), an **Android** project (`android/`, `arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0), an 8-job CI matrix (`.github/workflows/ci.yml`), and a multi-platform GitHub Release workflow (`.github/workflows/release.yml`) that every push to `main` rehearses.

**Current status and known gaps** · [19 December unit parity review](review-2026-12-19.md) · [14 December project review](review-2026-12-14.md)
- **All eight recordings match.** The [current replay table](review-2026-12-19.md#original-recordings) covers 6,882 exact ticks with per-tick RNG synchronization and all eight mission loads. The [unit parity goal](roadmap.md#goal-unit-parity-in-the-eight-traces) covers recorded gameplay. [Continuous playback](traces.md#current-measurements) also matches every recorded update and all 6,874 frame boundaries using just the first tick's seed.
- **[Solo Campaign](campaign.md).** Start the native front end with `--shell`. The [verification ledger](campaign.md#mission-verification) covers 26 story missions from Mik01 through Dead04 and IA01 separately. [Movie support](campaign.md#verifying-the-decoder) uses FFmpeg.
- **Mission comparisons.** `outwars.exe` runs all 27 single-player maps in an emulator, and the engine does the same with the same keys: walking, fighting, jets and wings, every weapon in every suit, doors, keys and the lift, and what a script sets going ([Whole missions](reverse-engineering.md#whole-missions); `tools/emulate_game.py`, `tests/phase4/test_recordings.c`). What [moves by itself](reverse-engineering.md#parts-that-move-by-themselves) in a level does so too, and where that opens a door or drops a shield the way is free. [What is heard](reverse-engineering.md#what-is-heard) in all this is the original's as well, sound by sound, and that includes what a level has of its own and whoever comes by. So are [the music](reverse-engineering.md#music), which goes by what happens, and what is all around him. The menus have theirs as well.
- **Collision is ported from the hook.** `ow_collide.c` carries `hierarchy_collide` (`0x4E82E4`), `part_collide_world` (`0x4EAFF0`) and `player_physics_collide` (`0x42F8E0`); `ow_body_core.c` and `ow_proj_core.c` carry the player body (`0x428980`) and projectile (`0x4A9888`) steps; `ow_units_core.c` (`0x411E78`) and `ow_mission_core.c` (`0x433F70`) are partial. All of the campaign's 411 squads run the original's rules on all of their 611 orders (`ow_ua_runs_rules`, `tests/phase4/test_rule_coverage.c`; [the goal](roadmap.md#goal-the-whole-campaign-on-the-originals-rules)). Only a unit of a class that the original does not know would move by the standalone's own AI. At `7bac922` the heightfield-and-ramp shortcut let the idle player fall out of 14 of 38 GOG missions ([issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)); with the port none fall in 900 idle frames, and the three glider starts (`ANUB03`, `anub3m`, `DEAD03`) are still airborne at 900 frames (`python3 tools/idle_sweep.py <openoutwars> <game dir> 900 --check`).
- **Nobody walks through anybody.** Hydrans, turrets, vehicles, dropships and marines stop the player's body, each by the solid part of its model. The original gives the same contacts with 43 models and at 22,800 places in the levels (`tests/phase4/test_player_body.c`; [What stops the player's body](reverse-engineering.md#what-stops-the-players-body)).
- **LOD bands and zones are chosen per frame** (`ow_dpc_eval_frame`), with the original's divide-first distance arithmetic and the three detail levels' fog and clip ranges (`tests/phase4/test_lod_zones_detail.c`).
- **The game's own screens in the classic modes.** The two classic visual modes run the `.SPT` menus, draw the HUD from the sprite tables in each level's `.DPC` (special groups 6000, 6010, 6020) and take text from `owres.dll` (`tests/phase4/test_owres_spt_hud.c`). Enhanced mode uses the project's own Shell and HUD by default; `--hud classic|enhanced` chooses the HUD in any mode.
- **Every weapon's shots are the original's.** How they are made, fly, land and burst equals the original's code under emulation, and so do whom they pass through and what stops them on all 38 levels (`tests/phase4/test_projectiles.c`; [Projectiles](reverse-engineering.md#projectiles), with what is left out). So is whom the player's missiles go for: his target, which he has by himself or locks on to with a key ([The player's target](reverse-engineering.md#the-players-target); `tests/phase4/test_target_lock.c`).
- **Every marine is the original's**, in the player's squad and in the campaign's: what he does on each order, how he finds his way, what he fires at, how he takes a hit and what he says ([Marines](reverse-engineering.md#marines); `tests/phase4/test_marines.c`). The player's shots hit his squadmates, who warn him and in the end turn on him. He commands them as in the original: attack my target, engage at will, rejoin, hold, withdraw, cease fire ([The player's commands](reverse-engineering.md#the-players-commands); [the keys](#keys)).
- **The Hydran ground troops are the original's**: all thirteen classes run all their orders, hunts and fights by its rules, bite and claw as it has them, and are heard.
- **Everything that flies is the original's**: the flying berzerker, which carries off whom it catches, the flying assassin, and the dropships and strikecraft of both sides ([Those who fly](reverse-engineering.md#those-who-fly)).
- **So are the turrets and the vehicles**: a turret turns to its target and shoots straight ahead, and a truck, a launcher or a tank finds its way to where its order sends it and shoots on the way ([The turrets and the vehicles](reverse-engineering.md#the-turrets-and-the-vehicles)).
- **And so are the four bosses**: the master, the rail car with its six guns, and the two queens, who open when they are hurt, and burn, burst and sink in the end ([The bosses](reverse-engineering.md#the-bosses)). Whole squads of all 28 classes that are not marines keep the same state as in the original over 440,832 updates under emulation ([Whole squads](reverse-engineering.md#whole-squads); `tests/phase4/test_hydran_squads.c`).
- **Every member of a squad is there to be seen and hit.** The renderer draws each of them where he is, turned as he is, and the radar shows each by the original's rule. Marines and Hydrans go through their motions, and wings beat ([Switches in the units' models](reverse-engineering.md#models-and-textures)). Squads [end and come back](reverse-engineering.md#how-squads-end-and-come-back) as the scripts want them to.
- **Weapon labels.** `ow_weapons_table.c` has every field that the game loads from its 40 weapon rows (`0x529364`); 14 weapon names come from `outwars.exe`/`owres.dll` and 26 are project labels ([review Finding 1](review-2026-12-14.md#1-the-standalone-engine-is-not-the-verified-code-and-its-parity-is-untested)).

All Phase 4 C code stays strictly within C11 (`-std=c11 -Wall -Wextra -Wpedantic -Werror` on GCC/Clang/Emscripten/Android and `/W4 /WX` on MSVC), uses zero 32-bit pointer casts, and executes through a single non-blocking frame step (`ow_game_step(game, dt_ms)`) shared identically by desktop interactive play, deterministic headless CLI runs, MCP agent automation, Android, and browser `emscripten_set_main_loop`.

---

## 1. Architecture & Module Layout

| Path | Responsibility |
| --- | --- |
| `src/standalone/ow_formats.{h,c}` | Pure 64-bit read-only data loaders over `ow_vfs`: `.MML`, `.MIS` (v1.8 & v1.9, zero trailing bytes), `.DPC` (hierarchy, meshes, opcodes 0–15, scale nodes, switches, convex volumes, and heightfields — LOD bands and zones chosen per frame by `ow_dpc_eval_frame`), `.TPC` (8-bit paletted RGB555 + flags + shared palettes), `.GPC`/`.RPC` (`world_ground_at` ramp math), `.MC` (`motion.ff` skeletons + shortest-arc 4096-step interpolation), `units.ff`, `shelldb/*.spt`, and mission briefing text (`misn/<name>a.txt`). |
| `src/standalone/ow_sim.{h,c}` | Deterministic fixed-timestep simulation core (`ow_sim_step`): the game's `rand()` generator (`0x4C65D9`, resynced per tick in trace replays), shift-delta heightfield contact math + `.GPC`/`.RPC` ramp fallback (mesh collision goes through the `hierarchy_collide` port in `ow_collide.c`), trigger & action evaluator (kinds 0–6 triggers, kinds 0–7 actions, cascading flag/counter/switch/unit events, countdowns, Effect 12 `TurnOffJets`, mission victory `result=4` / failure `result=5`), AI nav-point route stepping, pickups, projectiles, the keys for the player's [views](reverse-engineering.md#the-players-camera), canonical SHA-256 state hash, and JSON snapshot serializer. |
| `src/standalone/ow_body_core.{h,c}`, `ow_camera.h` | The player's body on foot and on the wings, and [his camera](reverse-engineering.md#the-players-camera) in each of its views (`ow_body_camera`). `ow_camera` is what a picture is seen with: a place, three axes and the lens, the same for the scene and for the marks of the display. |
| `src/standalone/ow_dpc_walk.{h,c}`, `ow_structures.{h,c}` | The level-setup walk (`hierarchy_walk_named` `0x4DFCE4` over every root of the level `.DPC`, as `environment_dpc_setup` `0x4209A0` runs it) and the destructible structures it registers: the 55 records of `0x647920`, the `0xFA5` knock-down list, projectile hits, damage, destruction, blasts and splash (`0x42671C`, `0x426674`, `0x42649C`, `0x4260E4`, `0x425F2C`, `0x426AFC`, `0x427FF8`). Structure state is the switch byte in the raw `.DPC` image, which collision reads; `ow_sim_reset` puts the image back as loaded. Two towers that fall and a machine that goes round are in it as well ([how](reverse-engineering.md#towers-that-fall-and-a-machine-that-goes-round)). |
| `src/standalone/ow_doors.{h,c}` | A level's doors, the key and the lift ([how they work](reverse-engineering.md#doors-the-key-and-the-lift)), and what his place tells the script. `tests/phase4/test_levels.c` tries them in small levels of our own. |
| `src/standalone/ow_anim.{h,c}`, `ow_picture.{h,c}` | [What moves by itself](reverse-engineering.md#parts-that-move-by-themselves) in levels and models, and the commands from one such part to another; and the way that the original's drawing goes after each update, which keeps them going. Nothing is drawn there. `tests/phase4/test_anim.c` compares 160 models and levels with the original (`tools/emulate_anim.py`). |
| `src/standalone/ow_sounds.{h,c}` | [What is heard](reverse-engineering.md#what-is-heard): how the simulation asks for a sound, takes it along and ends it, the game's table of sounds, the level's bank and the files of the voices. `ow_audio_bridge.c` takes that to the mixer of `src/audio/` by the original's rules, and to the browser, which makes tones of its own. `tests/phase4/test_sounds.c` tries both. |
| `src/standalone/ow_music.{h,c}` | [The music](reverse-engineering.md#music) of the missions and [the menus](reverse-engineering.md#the-menus), and [what is all around him](reverse-engineering.md#ambience): which piece there is in each frame, when it begins and how loud it is. `ow_audio_bridge.c` plays it, from `music/TrackNN.ogg` and the files beside those. `tests/phase4/test_music.c` compares every row of the game's table with the original (`tools/emulate_music.py`). |
| `src/standalone/ow_script_fx.{h,c}` | What a script sets going besides orders and texts: a nuke, bombs, lightning, force fields, comets ([The script's effects](reverse-engineering.md#the-scripts-effects); `tests/phase4/test_effects.c`). |
| `src/standalone/ow_hydran.{h,c}` | The Hydran ground actors' body (`body_tick` `0x451F30`: angular and local velocity into the actor's angles and position) and behavior stack (`behavior_push` `0x4179EC`, `behavior_stack_tick` `0x417DB0`) with the handlers of all behavior states and what each ground class registers for them, the motions that the models show (`track_update` `0x416BBC`), and the ground following (`hydran_move` `0x4481A8` with `ballistic_ground_test` `0x437F04`), ported from the original ([Hydran brain and body](reverse-engineering.md#hydran-brain-and-body)). On the real levels the ground following reproduces every height step of the standing Hydran squads in the traces of all seven recorded missions (`tests/phase4/test_hydran.c`). In the simulation (`ow_unit_actors.c`) the members of the ground classes run all of it under their class's rules. |
| `src/standalone/ow_unit_setup.{h,c}` | The mission load's `rand()` draws: `unit_create`'s squad word, every class's setup (vtable `+0x10`) with the actor fields its draws set, and the marine weapon choices, in the original's order (`ow_unit_load_draws`; [The load's draws](reverse-engineering.md#the-loads-draws)). For every class and all seven recorded missions it makes the same draws as the original's code run under emulation (`tools/emulate_unit_load.py`, `tests/phase4/test_unit_setup.c`). The trace replay reports whether a recorded load's states agree; in all eight round 2 recordings they do. |
| `src/standalone/ow_unit_actors.{h,c}` | The squads' member actors: built at load at their spawn positions (`unit_spawn_pos` `0x413E50`) with the values their setups drew, the pool of 48 visuals with the original's owner bytes, and `squad_materialize` (`0x41230C`) and its reverse, run in the passes of the level-of-detail selector (`ow_units_core_lod9_select_ops`, `0x412760`; [Materializing the members](reverse-engineering.md#materializing-the-members)). The members follow the ground and run the supported orders in `ow_ua_runs_rules`. How members are hurt, die and come back is there too ([How squads end and come back](reverse-engineering.md#how-squads-end-and-come-back); `tools/emulate_squad_ends.py`). With game data, `tests/phase4/test_unit_actors.c` checks the selector against the original's choices on every unit-tick of the eight recordings, and the standing Hydran squads against the original: all 46 match on every tick. |
| `src/standalone/ow_marine.{h,c}` | The marines: `marine_tick` (`0x49EEC8`) with all 13 orders, the way around obstacles, sight, steps, jets and gliders, four weapon slots, idle motions, wounds, remarks, the answer to friendly fire and the player's commands (`0x486394`; [Marines](reverse-engineering.md#marines)). `tests/phase4/test_marines.c` gives the same 54,360 records as the original under emulation (`tools/emulate_marines.py`), and `tests/phase4/test_squads.c` plays with squads inside the game: whom a shot meets, what the scripts do to them, and what is shown and heard. |
| `src/standalone/ow_target_lock.{h,c}` | The player's lock on a target: whom he finds by himself (`0x436554`) and with the key (`0x436390`), and how long he keeps him (`0x44F21C`), the same as the original under emulation in 20,000 updates (`tools/emulate_target_lock.py`, `tests/phase4/test_target_lock.c`; [The player's target](reverse-engineering.md#the-players-target)). |
| `src/standalone/ow_hy_rules.{h,c}` | The Hydran ground actors' AI rules: the priority and order lists (`0x417398`, `0x4174B8`), the rules as each class's setup registers them ([The rules by class](reverse-engineering.md#the-rules-by-class)): the laborer's targeting, Patrol & Defend (`0x47DDCC`), Hold (`0x44523C`), Patrol & Evade (`0x47DB20`), Search & Destroy (`0x47E140`), Attack (`0x47EAD0`), Flee (`0x47E8DC`), Fire On (`0x47EEF0`) and Hunt (`0x47ECE0`) with its hunt rule (`0x445CBC`, `0x445EE8`, `0x4466EC`), "avoid the cliff edge" (`0x47F1BC`), the damage roll and the look that posts "unit is threatened" (`0x448740`), and the vector helpers they use (`vec3_normalize`, `vec3_to_angles`), checked against the original under emulation (`tests/phase4/test_hy_rules.c`, `tools/emulate_laborer_rules.py`; [The laborer's rules](reverse-engineering.md#the-laborers-rules)). The laborers, the three defenders (types 1030, 1090 and 1110, with their own Hold, Freeze and hunt) and the three walking assassins (1070, 1080 and 1210, with their own Hold and hunt and [the grab at the player](reverse-engineering.md#the-walking-assassin)) run every order they have. `ow_hy_fire_tick` is the classes' [firing slot](reverse-engineering.md#actor-scans-and-primary-weapons), with one or two weapons. All 24 squads that move on ported orders from tick 0 match for as long as they stay on them (`tests/phase4/test_unit_actors.c`). |
| `src/standalone/ow_hy_ground_rules.c` (with `ow_hy_rules_int.h`) | The rules of the berzerkers (1150, 1160), the spawn (1190), the hopper (1230), the shredder (1250) and the royal guard (1260): their Hold (`0x47E3D8`), their fights, the guard's Defend and what their ticks add ([The other ground classes](reverse-engineering.md#the-other-ground-classes)). `tests/phase4/test_hydran_squads.c` plays whole squads of all classes but the marines against the original under emulation (`tools/emulate_hydrans.py`; [Whole squads](reverse-engineering.md#whole-squads)). |
| `src/standalone/ow_hy_flyer_rules.c`, `ow_fly_steer.{h,c}` | The rules of all who fly (1040, 1060, 1200, 1300, 5012 and 5028): their orders, their fights, the flying berzerker's grip and the flying assassin's chase after a glider, their tick (`0x433160`) and move (`0x433090`), and their steering in three dimensions (`0x419248`) ([Those who fly](reverse-engineering.md#those-who-fly)). |
| `src/standalone/ow_hy_vehicle_rules.c` | The turret (1100), the infighting hopper (1240), the truck (5040), the launcher (5050) and the tank (5060), which have no rules: `actor_tick` (`0x453C1C`) with its slots, and the vehicles' orders, way, move and guns (`0x4A4F1C`, `0x4A4E90`, `0x4A4BE8`; [The turrets and the vehicles](reverse-engineering.md#the-turrets-and-the-vehicles)). |
| `src/standalone/ow_hy_boss_rules.c` | The master (1000) and the rail car (1140), with the rules that only they have, and the queens (1170 and 1270) with their tick (`0x475D8C`, `0x446E90`), their shell and their gun ([The bosses](reverse-engineering.md#the-bosses)). |
| `src/standalone/ow_hy_steer.{h,c}` | The Hydran ground actors' steering object (`+0x18C`, `0x417FE8` to `0x4182D8`): progress checks and evasion, the wander modes, the probe and the ground test at its end. It matches the original on every tick of a scripted run under emulation (`tools/emulate_steering.py`, `tests/phase4/test_hy_steer.c`; [The steering](reverse-engineering.md#the-steering)). The rules for walking orders, hunts and fleeing steer with it. |
| `src/standalone/ow_ai.c` (the squads' tick) | `units_update_tick`'s order for each squad (`0x411E78`): the target scan first, on the load's timer; the unmaterialized orders (`0x411B7C`) with the original's abstract move (`0x4124DC`, in `ow_units_core.c`); the waypoint tick (`0x411808`), which posts "unit reaches nav point" as an event; the order records as `unit_orders_parse` (`0x4829C8`) leaves them; and, in `ow_sim.c`, `orders_on_trigger` (`0x41427C`) ([The squads' tick](reverse-engineering.md#the-squads-tick)). Single-player levels use the actor scan (`0x413FE0`), including live actors from squads that left the map. |
| `src/standalone/ow_replay.{h,c}` | Deterministic keyframe CSV replay parser & runner (`ow_replay_run`) reporting state hash, sampled trajectory, fired triggers, and mission victory/failure. |
| `src/standalone/ow_updater.{h,c}` | Pure-C11 GitHub Release auto-updater: SemVer 2.0.0 comparator, HTTPS-only allowlisted fetcher with manual `<= 5`-hop redirect validation, mandatory `SHA256SUMS.txt` constant-time digest check, hardened ZIP + pure-C11 streaming `tar.gz` extraction, atomic binary swap with rollback and `.old` cleanup, and non-blocking background Shell UI banner. |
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
| `src/standalone/ow_proj_core.{h,c}` | A shot's flight: how `projectile_create` (`0x4AA084`) makes each weapon's shots, the four movers (`0x41E59C`, `0x451A80`, `0x451624`, `0x48FF48`), what the ground and the level do to them (`0x4A8D28`), and the tests for the ground below (`0x438070`), the level (`0x4A8C4C`), an actor's model (`0x477AA0`) and a blast's reach (`0x4AB374`). The flight, the landings and the tests on the level match the original under emulation (`tools/emulate_projectiles.py`, `tests/phase4/test_projectiles.c`; [Projectiles](reverse-engineering.md#projectiles)). |
| `src/standalone/ow_weapons_table.c`, `ow_combat.{h,c}` | Stage 2 combat (`OW_STAGE2_HAVE_COMBAT=1`): the 40 weapon rows as the game loads them from `0x529364` (names are read from the player's `owres.dll` by string ID, never stored; see Section 1.1), 5 marine suits (Infantry / Scout / Combat / Assault / Dreadnaut), jetpack + glider + fall-damage + armor absorption, the pool of shots and mines with its tick (`0x4A9888`), whom a shot spares, hurts and blasts, the player's [update](reverse-engineering.md#the-players-update), his hits and his [death](reverse-engineering.md#hits-and-death), [pickups](reverse-engineering.md#pickups) and [fires](reverse-engineering.md#fires). The rules of a network game are in the next row. |
| `src/standalone/ow_peers.{h,c}`, `ow_peers_rules.c` | [Network games by the original's rules](network-games.md#in-openoutwars): its messages, the others' bodies and shots, points, flags and the ball, assassins, who comes back and when it is over. `tests/phase4/test_network_games.c` plays 22 games of the original again with an engine for each machine, and `test_peers.c` needs no game files. The menus and the lobby do not use this yet. |
| `src/standalone/ow_raycast.c`, `ow_ai.{h,c}`, `ow_campaign.{h,c}` | Stage 2 AI & campaign (`OW_STAGE2_HAVE_AI_CAMPAIGN=1`): DPC+ramp world raycaster, 36-class unit table, 8 formations, LOD-9 targeting & 13 orders, `.CMP` campaign progression, briefings, and atomic profile saves. It still moves the squads whose class or order does not run the original's rules yet (`ow_ua_runs_rules`). |
| `src/standalone/ow_skeleton.c`, `ow_render_scene.{h,c}`, `ow_audio_bridge.c`, `ow_shell.{h,c}`, `ow_hud.c`, `web/shell_hud_audio.js` | Stage 2 animated rendering, audio, Shell & HUD (`OW_STAGE2_HAVE_RENDER_SHELL=1`): animated `.DPC`+`.MC` skeletons, dynamic switches/FX across 3 visual modes, 3D QMixer + WebAudio JSON drain, Shell with First-Run Asset Setup, pilot slots, equipment selection and timed campaign presentations, and tactical HUD (`vga8x8.fnt` glyphs, radar, 3D target bracket, 6-slot weapon strip, radio ticker). |
| `src/standalone/ow_net_proto.{h,c}`, `ow_net_session.c`, `ow_game_net.c`, `ow_room_menu.c`, `ow_lobby_client.c`, `ow_lobby_relay.c`, `src/wasm/ow_wasm_mp.c`, `web/mp_client.js`, `tests/phase4/dogfood_e2e.mjs` | [Network games](multiplayer.md#playing-it-in-openoutwars) (`OW_STAGE2_HAVE_MP_PROTO=1`): the waiting room and its messages, which the host passes on (protocol 4, all of it over `ow-rel`), the engine's side of it, its menus, the lobby's client and relay, and the page for the browser. |
| `src/vfs/ow_iso9660.{h,c}`, `ow_zip_extract.c`, `ow_asset_setup.{h,c}`, `ow_vfs_iso_bridge.c`, `src/wasm/ow_wasm_assets.c`, `web/asset_picker.js`, `android/` | Stage 2 retail asset targeting & Android (`OW_STAGE2_HAVE_ASSETS=1`): zero-extraction pure-C11 ISO 9660 + Joliet / raw 2352-byte `.bin` VFS, pure-C11 RFC 1951 DEFLATE/STORE `.zip` extractor, GOG Inno Setup importer (`innoextract`), atomic `config.ini` + auto-detect, universal Android APK (`arm64-v8a` + `armeabi-v7a`, SDL3 + OpenGL ES 3.0 + SAF pickers + touch/gamepad HUD). See [docs/assets-and-platforms.md](assets-and-platforms.md). |
| `cmake/Stage2_*.cmake` | Modular plugin hooks auto-loaded by desktop, Emscripten WASM, and Android CMake (`Stage2_Combat`, `Stage2_AiCampaign`, `Stage2_RenderShell`, `Stage2_MpDogfood`, `Stage2_Assets`). |
| `.github/workflows/{ci,release}.yml` | 8-job multi-platform CI (`hook-dll`, `linux`, `windows`, `macos`, `wasm-webgl2`, `rust-workspace`, `python-tools`, `android`) and the release workflow (the same targets plus the hook DLL zip), rehearsed on every push to `main`. `tools/release_audit.py` checks its bundles for every platform, the tag's version in each client, the license files (in the APK under `assets/`) and the absence of game files, and writes `SHA256SUMS.txt` ([releasing.md](releasing.md#each-release)). |
| `skills/openoutwars-engine/SKILL.md` | Agent skill guide for driving `openoutwars` and `openoutwars-mcp`. |

### 1.1 Weapon Names (`src/standalone/ow_weapons_table.c`)

The retail weapon table in `outwars.exe` (VA `0x00529364`, file offset `0x117164`, 40 × `0x28` bytes) stores **only numeric fields** (10 × `int32_t` per row) and no name strings. The game's weapon names live in the Win32 string tables of `owres.dll` (1,698 entries in the GOG copy). OpenOutwars does not copy them: each row stores `ow_weapon_spec.name_res_id`, the `owres.dll` string ID, and the HUD and shell read the name from the player's own copy at run time. The table's `name` column holds OpenOutwars' labels, shown only when `owres.dll` is not loaded.

| Rows | Count | `name_res_id` | `name` label |
| --- | --- | --- | --- |
| Player weapons `0`–`7`, `9`–`11`, `13`, `16`, `18` | **14** | Loadout IDs `100`–`123` or library ID `1301` (rows also list the matching library entry `1302`–`1316`) | `Weapon N` |
| Player and special weapons `8`, `12`, `17`, `19` | **4** | `111`, `107`, `123`, `25`: the names the HUD and shell show for these slots | Project labels: Mine B, Anti-Jump Missile, Plasma Cannon, Outball |
| Special weapons `14`, `15` | **2** | `0` (the game has no name for them; the HUD and shell show placeholder string `197`) | Project labels: Target Designator, Flare |
| Enemy and turret weapons `20`–`39` | **20** | `0` | Project labels coined from the `0x529364` numeric rows and unit-weapon callers (`uc_weapons`), such as Enemy Light Laser and Tank Main Cannon |

None of the 26 project labels is a string in `outwars.exe` or `owres.dll`. `tests/phase4/test_combat_parity.c` checks the IDs and labels; with `OW_TEST_GAME_DIR` set, `tests/phase4/test_owres_spt_hud.c` also checks that every ID resolves and that no label in the table matches any `owres.dll` string, ignoring case.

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

### Local Real-Mission Verification (`tools/run_local_tests.py`)

CI has no retail/GOG game data, so the real-mission CTest suites only run locally. Run the single local verification script against your own read-only Outwars install and paste its Markdown summary block into pull requests that touch the engine:

```bash
python3 tools/run_local_tests.py --game-dir /path/to/outwars-gog
```

Useful flags:
- `--build-dir /path/to/build` — custom out-of-tree CMake build directory (defaults to `<tempdir>/openoutwars-local-tests`)
- `--compiler gcc|clang` — select GCC or Clang explicitly
- `--sdl3gpu auto|on|off`, `--net on|off`, `--webrtc on|off` — match custom subsystem toggles (`--sdl3gpu auto` enables SDL3 GPU only when `glslc` or `dxc` is available)
- `--skip-cmake`, `--skip-python`, `--skip-rust`, `--skip-lobby`, `--keep-going`, `--markdown-out summary.md`

---

## 3. Standalone CLI & MCP Agent Protocol

### CLI Usage

See [Enhanced picture and local sound packs](enhanced.md) for a desktop setup with replacement audio, the full sound inventory, and checks across rendering backends.

```bash
# Solo Campaign via the main menu
openoutwars --shell --offline --game-dir /path/to/outwars-gog --visual-mode classic_sw

# Interactive windowed mode (all 3 visual presets, GL3 or SDL3 GPU)
openoutwars --game-dir /path/to/outwars-gog --mission Mik01 \
  --renderer gl3 --visual-mode enhanced

# Deterministic headless simulation + CSV replay + offscreen PNG capture
openoutwars --headless --game-dir /path/to/outwars-gog --mission Mik01 \
  --seed 42 --replay mik01_walk.csv --capture-png /tmp/mik01.png --print-state

# Classic software after the first update, at its native size
openoutwars --headless --game-dir /path/to/outwars-gog --mission Mik01 \
  --visual-mode classic_sw --frames 1 --seed 42 --capture-png /tmp/mik01-sw.png

# External / fan-made mission (read-only)
openoutwars --headless --game-dir /path/to/outwars-gog \
  --mission abyss --mission-file /path/to/owup/netmisn/abyss.mis --seed 99 --frames 60
```

### Keys

The keys are the same on the desktop, in the browser and with a keyboard on Android, and they are the original's ([the whole table](reverse-engineering.md#the-players-keys-and-mouse)), but for W, A, S and D. They cannot be changed yet: the standalone reads the file of `--input-config` but does not use it.

| Key | What it does |
| --- | --- |
| Mouse | turns him, and moves his aim up and down; with his wings out it banks him and moves his nose |
| Left button, Ctrl | fire |
| Right button, Space | jump, and the jets while it is held |
| W, A, S, D | walk and step aside; with his wings out dive, pull up and bank |
| Arrows, End, Page Down, keypad | walk, turn, and step aside; with his wings out dive, pull up, bank, and roll |
| Shift | walk and not run |
| / | turn round |
| Wheel, middle button, . and , | the next weapon and the one before (also Delete and Insert) |
| 1 to 6 | take that weapon |
| 7, 8, 9, 0, -, = | fire that one, whatever he has in his hand |
| Tab, Caps Lock | only aim with the mouse and do not turn: as long as Tab is held, or until Caps Lock is pressed again |
| E | aim straight ahead again |
| G | the wings, in the missions that begin on them |
| L | toggle the lantern in Anub04 and ANUB05, once per press |
| Enter, Backspace | lock on to whoever is nearest to the middle of the view, and let him go |
| C | the menu of commands to the squad. Then A attack my target, E engage at will, R rejoin, H hold, W withdraw, F cease fire or fire at will |
| X | set off the remote mine |
| T, N, Escape | chat, scores, pause menu; where there are no menus Escape ends the game |
| F3, F4 | the next view and the one before |
| F5 to F9 | first person, near, far, helicopter, drop camera ([The player's camera](reverse-engineering.md#the-players-camera)) |
| F10 | the next way to draw: classic software, classic Direct3D, enhanced |
| F11 | the next level of detail: low, medium, high; not in the browser |

While he plays, the desktop's window keeps the pointer. The menus and the pause menu let it go again, and take its clicks. In the browser a click on the picture gives it to the game and Escape takes it away. The browser has uses of its own for F3 to F9 and Tab, so there they reach the game only while it has the mouse. While the menu of the commands is open its letters do nothing else, but one that was down before goes on with what it did. A key or a button that a menu or the chat has taken does nothing in the game until it is let go (`ow_game_read_keys`, `ow_game_press_mouse`).

**The page for the controls** (Options, then Controls; in the original's menus the button for the input devices) sets how fast the mouse turns him and how fast it goes up and down, each from 1 to 10 as on the original's sliders, where 5 is one for one. There W, A, S and D can be made to aim, which is what they do in the original. `config.ini` keeps it (`[controls]`: `mouse_x`, `mouse_y`, `letters_aim`).

**A pad:** the left stick does what W, A, S and D do, and the right one what the mouse does. The lower button jumps, the right one and the right trigger fire, the left one and the left trigger fire the second weapon, the upper one opens the wings, the shoulders change the weapon, and a press on the right stick aims straight ahead.

**Time.** The desktop, Android and the browser play as many frames in a second as the original, 31 at the most, and each update goes on by the time that has passed, in microseconds. In the browser a frame ends with the picture of the screen that is nearest to that.

### Client Auto-Updater (GitHub Releases)

The standalone client includes a GitHub Release auto-updater (`src/standalone/ow_updater.{h,c}`) targeting `CodaLilitari/OpenOutwars` releases. A released client's version is its tag; a build from source reports the next release's, marked `-dev` (`OW_CLIENT_VERSION` in `CMakeLists.txt`). Interactive desktop runs check for a newer release at startup unless that is turned off (`update_check_enabled` defaults to `1` in `config.ini`); nothing is installed without confirmation:

```bash
# Print current client version and detected platform asset target
openoutwars --version

# Check GitHub Releases without downloading or modifying local files
openoutwars --check-update
openoutwars --check-update --update-channel prerelease

# Download, check the signature and SHA256SUMS.txt, and install after explicit [y/N] confirmation
openoutwars --install-update
openoutwars --install-update --yes   # non-interactive explicit opt-in

# Opt out of startup background checks
openoutwars --no-update-check
openoutwars --offline
OW_NO_UPDATE_CHECK=1 openoutwars --shell
```

**Security model and opt-out controls:**

- **Explicit user consent:** Updates are never installed silently. Interactive desktop launches check GitHub Releases asynchronously on a background thread and surface a dismissible main-menu banner offering **Download & Install**, **Later**, or **Disable Checks** (persisted under `[updates]` in `config.ini`). Background checks are automatically disabled under `--headless`, `--offline`, `--no-update-check`, `OW_NO_UPDATE_CHECK=1`, `--json-control`, `--replay`, `--frames`, and `--capture-png`.
- **Allowlisted HTTPS & manual redirect inspection:** Only `https://` URLs (port `443`, zero userinfo `@`, zero backslashes) on exact hosts `api.github.com`, `github.com`, `objects.githubusercontent.com`, `release-assets.githubusercontent.com`, and `github-releases.githubusercontent.com` are permitted. Automatic redirects are disabled (`CURLOPT_FOLLOWLOCATION=0` / `WINHTTP_DISABLE_REDIRECTS`), TLS peer/host certificate validation stays enabled, and every redirect hop (up to 5) is re-validated against the allowlist. Builds with `-DOW_ENABLE_NET=OFF` compile cleanly with an offline stub returning `OW_UPDATE_ERR_NET_DISABLED`.
- **Mandatory `SHA256SUMS.txt` check:** Before extraction or touching any target directory, the updater downloads `SHA256SUMS.txt` over the same allowlisted HTTPS transport, parses the matching platform archive entry, and compares the streamed download digest in constant time. Missing or mismatched checksums immediately abort and delete staged files.
- **Signed releases:** the updater installs a release only if its `SHA256SUMS.txt` carries a minisign signature, `SHA256SUMS.txt.minisig`, from a release key built into the client (`src/standalone/ow_release_keys.h`), and it checks the signature (`src/standalone/ow_release_sig.c`, Monocypher Ed25519) before it reads any checksum. No key is built in yet, so for now the updater only reports a newer release: the menu banner's button opens the release page, `--check-update` prints its address, and `--install-update` refuses. An unsigned release, a signature from an unknown key or a signature that does not verify also stop an install. The keys stay with the release signer and never go to GitHub ([releasing.md](releasing.md)). Every name the updater looks up in the signed file carries the release tag, so an old signed checksum file cannot vouch for a newer release.
- **Safe extraction & atomic install without shell calls:** Archives extract into a unique private temporary staging directory (`mkdtemp` / atomic Win32 temp dir) using hardened ZIP extraction (`src/vfs/ow_zip_extract.c`) and a pure-C11 streaming RFC 1952/1951 `tar.gz` extractor that rejects absolute paths, `..` traversal, backslashes, colons/ADS, symlinks, hardlinks, device/FIFO entries, Windows DOS reserved names (`CON`, `NUL`, `AUX`, `PRN`, `COM1..9`, `LPT1..9`), setuid/setgid bits, and zip/tar bombs. Binaries are swapped atomically via `rename()` (POSIX) or `MoveFileExW()` (Windows) with `.old` backups cleaned on next startup and automatic rollback on mid-swap error. If the install directory is read-only, the downloaded archive and extracted payload are staged under user cache (`$XDG_CACHE_HOME/openoutwars/updates/<tag>`, `~/Library/Caches/OpenOutwars/updates/<tag>`, or `%LOCALAPPDATA%\OpenOutwars\updates\<tag>`) with manual copy instructions.
- **Android & WebAssembly:** `OutwarsActivity.java` runs a non-blocking allowlisted HTTPS startup check (plus an `Update` toolbar trigger and `SharedPreferences` opt-out), evaluates metadata via `ow_android_main.c` JNI entrypoints, and offers an `AlertDialog` to download and `SHA256SUMS.txt`-check the APK into app cache or open the GitHub Release page; `web/app.js` validates GitHub Release JSON through `_ow_wasm_updater_evaluate_release_json` and displays a dismissible top banner with `localStorage` opt-out.

### MCP Server (`openoutwars-mcp`) & `--json-control`

`openoutwars-mcp` implements MCP `2024-11-05` over stdio (auto-detecting newline-delimited JSON and `Content-Length:` framing) with Draft 2020-12 JSON Schemas for all seven engine hooks:

1. `load_mission(game_dir, mission_name, mission_file?, seed?, headless?, detail?)`
2. `step_frames(count, dt_ms?)`
3. `send_input(keys?, mouse_dx?, mouse_dy?, actions?)`
4. `read_state()`
5. `run_replay(replay_csv, is_path?, game_dir?, mission_name?, mission_file?, seed?, dt_ms?, stop_on_end?, detail?)`
6. `capture_frame(out_png, visual_mode?, width?, height?)`
7. `compare_trace(game_dir, trace_path, continuous=false, detail?)`

Set `detail` to `low`, `medium` or `high` **before** advancing the game. Changing what the picture draws can change the next random number. `load_mission` defaults to `high`, and so does `compare_trace` unless the recording's header names [another level](traces.md#3-owtr-v1-format-specification). An inline or file replay keeps the current setting unless given another one. The replies to these three calls and `capture_frame` include the selected level. A capture reads the picture collected by the last update.

For a CPU capture, use the mission camera after at least one update, outside the menus. Request `classic_sw` at 640 × 480. A different size, an explicit camera override or another visual mode uses the general renderer. PNG captures include the standalone text layer. See [the raw frame checks](renderer.md#drawing-the-cockpit) for comparisons before text.

#### Drive the simulation

Use `openoutwars-mcp` as a local stdio server, with no required arguments. The same dispatcher accepts one flat JSON command per line through `openoutwars --json-control`. Use paths visible to the engine process. A typical session looks like this.

```jsonl
{"cmd":"load_mission","game_dir":"/games/outwars","mission_name":"Mik01","seed":42,"detail":"high"}
{"cmd":"send_input","keys":["W","G"]}
{"cmd":"step_frames","count":3,"dt_ms":33}
{"cmd":"send_input","keys":[]}
{"cmd":"read_state"}
{"cmd":"capture_frame","out_png":"/tmp/mik01-sw.png","visual_mode":"classic_sw","width":640,"height":480}
{"cmd":"compare_trace","game_dir":"/games/outwars","trace_path":"traces/original/Jug01_idle.owtr"}
{"cmd":"read_state"}
```

Physical key names in `keys` use the same controls as numeric DirectInput scan codes, and `actions` takes names (`forward`, `nose_up`, `aim_left`, `weapon_3`, `fire_weapon_2`, `quick_turn`), names of keys, or a number with the bits `OW_SIM_ACT_*`. The schema has all of them. To switch the lantern, send the action `light` or the key `L`, then release it before the next press. `read_state` reports `player.lantern_on` as a boolean in Anub04 and ANUB05 and `null` when the player has no lantern. The name preserves bit 54 even in clients with limited JSON number precision. `mouse_dx` and `mouse_dy` are counts of the mouse, to the right and towards the player: each turns him by 0.176°, or moves his aim by half of that. They count for one frame. `send_input` returns all bits together as `actions`, and under `unknown` each name that there is not. The snapshot includes the original `seed`, current `rng_state` and each unit's `type_id`, `active_order` index, `is_player` and `lod_materialized`.

`player.view` in the snapshot is the player's view: `first`, `near`, `far`, `helicopter`, `drop` or `close`. The action `camera` goes on to the next of the first five, and from the last to the first.

`target` is the player's target, or null: its `unit` or `player`, where he is, whether he is `locked` with the key and whether the weapon in use reaches him (`in_range`). `squad` has how many squadmates there are and live, the player's `order` to them, `cease_fire`, and whether the `menu` is open. An agent needs no menu: `actions` takes `lock_target`, `unlock_target`, `squad_attack`, `squad_hunt`, `squad_rejoin`, `squad_hold`, `squad_withdraw` and `squad_fire`.

#### Compare a recording

`compare_trace` reads a local OWTR recording and loads the header mission in a separate headless game. No prior load is needed. It uses the CLI's default seed 1 and exact comparison settings, honors recorded load and per-tick RNG when present, and leaves the active game and its input alone. It writes no dump. For MCP send a request like this.

```json
{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"compare_trace","arguments":{"game_dir":"/games/outwars","trace_path":"traces/original/Mik01_route.owtr","continuous":true}}}
```

Read `result.structuredContent` in MCP or the top-level object in plain JSON. A successful comparison can report `report.matched=false`. Inspect `report.first_div_tick`, `first_div_detail` and `category_first_div` in the [CLI report](traces.md). Parse, mount and execution errors return an error message.

Check `report.load.rng` and `report.draws` separately. `rng_coverage.synchronized_ticks` counts starts from recorded `r=` values. By default the replayer sets every available start. With `continuous` true, it takes only the first frame's `r=` if present. Both modes check the frame's final state before the next tick. Verify `report.frame_rng.continuous`, `synchronized_ticks`, `alike`, `compared` and `first_div` to establish agreement. The denominator for `report.draws.alike` remains the sum of `rng_coverage.recorded_ends` (explicit `e=`, before rendering) and `rng_coverage.next_starts` (the next `r=` when there is no `e=`). A frame without a following start has no boundary check.

For a negative control, compare `traces/original/Jug01_idle.owtr` with `continuous` true and `detail` set to `medium`. The recording uses high detail. The first RNG disagreement precedes the first gameplay disagreement. Repeat at high detail to check all 900 ticks and 899 boundaries. See `test_mcp_real_gog_mik01_and_capture` in `tests/phase4/test_mcp_server.c`.

---

## 4. Measured Build & Repeatability Receipts

All tests below ran strictly read-only against `outwars-gog/` and community fan missions `owup/netmisn/{abyss.mis, anub1-sml.mis}` (zero game assets or binaries committed). Apart from the single-point heightfield contact check below, these runs test cross-platform build hygiene and **self-repeatability** (`tests/phase4/`). The tick-by-tick comparison with `outwars.exe` is in [traces.md](traces.md).

### Single-Point Shift-3 Heightfield Contact Check (`structs/mik01.dpc`)

Re-runnable via `tests/phase4/test_standalone_sim.c` (`OW_TEST_GAME_DIR=<GOG install>`). Querying world `(23072, 22240, 3179)` with feet mover 4 `(0, 0, -96)` against `mik01.dpc` heightfield node `0x7B074` (`node_shift=3` under `root_shift=5`, `shift_delta=-2`):

- `local_pt = (5768, 5560, 770)`
- `plane = (2220, 634, 3383), D = -4625`
- `depth_hf = -3`, `world_depth = 12`, `push = (+6, +1, +9)`

Matches the single-point contact calculation recorded from `outwars.exe` in [the batch log](phase2-batch-log.md#landing-contact-resolution) across all four toolchains. This checks one heightfield node only; mesh collision is checked by the trace replays ([traces.md](traces.md)).

### Cross-Architecture Build & Repeatability Receipts (all 5 `OW_STAGE2_HAVE_*=1` active)

The hashes below are receipts from the commits that recorded them (the table from `67eccc2`). Later ports change the state hash (the collision and body-core ports, the destructible structures, the game's `rand()` generator), so a current build prints other values; what the receipts show is that each run repeated bit for bit on every toolchain. `python3 tools/run_local_tests.py` prints the current `Mik01` hash.

| Target / Toolchain | Suite Result | Repeatable Scripted `Mik01` Replay (`seed=42`, `frames=1382`, `result=4`, `pos=(44408,61142,4288)`) | 60-Frame Repeatability Across 40 Missions (`abyss` / `anub1-sml`, `seed=99`, `60f`) |
| --- | --- | --- | --- |
| **Linux x64 (GCC 15.2.0, `-Wall -Wextra -Wpedantic -Werror`)** | **18/18 PASS** (synthetic `1.80s` & GOG+fan `40/40`; ASan+UBSan+`float-cast-overflow`+LSan `7/7` clean, `0` OpenOutwars leaks) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **Linux x64 (Clang 21.1.8, `-Wall -Wextra -Wpedantic -Werror`)** | **18/18 PASS** (GOG+fan `40/40`, `70.91s`; `0` warnings) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **Native Windows x64 (MSVC 18 `19.51.36260`, `/W4 /WX`, RTX 5070 Ti)** | **17/17 PASS** (`10.52s`, `0` warnings; `phase3_renderer_sdl3gpu` `direct3d12` GL3 vs D3D12 `PSNR=93.80 dB` + 4 live GPU PNGs visually inspected) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | `40/40` (`7,776/7,776`); `ad1f57b3...` / `0e053002...` |
| **WebAssembly + WebGL 2 (Emscripten + Node v22)** | **PASS** (`42/42`, `0` warnings; `openoutwars.js` `115 KB` `6881a86e...`, `openoutwars.wasm` `405 KB` `c99232fe...`; synthetic `d8157d34...`) | `70a335093f71d7ce73e62e72cab6538326482dc20ac12e813cf3f3146348ac3f` | tested via MEMFS & ISO VFS (`tests/phase4/test_wasm_smoke.js`) |

Additional repeatable build and test receipts across toolchains:
- **Live RTX 5070 Ti Hardware GPU Renders (`openoutwars.exe --headless --mission Mik01 --seed 42 --frames 30`, `hash=1dce79883ff74f7d634806d9e73b9767928c500f7732cf37c890a287fdeb49e9` at `7bac922`; the collision and body-core ports of 15 December changed the state hash, visually inspected for textured 3D terrain, forward-facing animated Infantry marine, radar/target/weapon HUD, and radio ticker):**
  - `--renderer gl3 --visual-mode classic_d3d` (`640×480`, `non_black=80.11%`): `3fe6020814274003f5779dba12b0ba8104881173a4e6fd39c810f11ca2b553e2`
  - `--renderer gl3 --visual-mode enhanced` (`1280×720`, `non_black=73.33%`): `6538763d9d8eecc3c14007abb8e5b1966c0c3b4577a7ea7f697e12caeb3892a5`
  - `--renderer sdl3gpu --visual-mode classic_d3d` (D3D12 DXIL SM 6.0, `640×480`, `non_black=80.11%`): `f874da4d7e2a076f5e7bfc8ccefaa3204a7d3ab6fecbcbeea4a75b0722147152`
  - `--renderer sdl3gpu --visual-mode enhanced` (D3D12 DXIL SM 6.0, `1280×720`, `non_black=73.33%`): `417fc5a410d058f03e6a082ef7c288056bfed584b1853028d8a239fced7eaca6`
- **Live All-5-Modules Dogfood E2E (`node tests/phase4/dogfood_e2e.mjs`, Google Chrome `158.0.8127.107`).** On 29 December, with the new [network games](multiplayer.md#playing-it-in-openoutwars) and the WebAssembly bundle that CI had built of `3d86c969`, the page came into the waiting room through the lobby, brought the mission that it lacked, was ready, and in the game it walked 807 units, saw the host in his place and talked. What follows is from before:
  - (a) `owedit-agent` custom `.MIS` (`dropzone_dogfood.mis`, `2,960 B`, SHA-256 `83c80c5a...`) → live `ow-lobby` → unified `openoutwars --headless` (`tick=60`, `sim_state_hash=8fb2391c...`).
  - (b) Unified native `openoutwars` ↔ Chrome `158` WASM WebGL 2 via Dropzone WebRTC relay (`gm_faa9055dbb641134`, `slot=1`, `players=2`, `inputs_tx=37`, `snapshots_rx=41`, `moved=619u`, `chat_echo="Hello native host from Chrome WASM!"`, MEMFS `.MIS` SHA-256 matched).
  - (c) `/root/blender-outwars` real GOG `scout_ma.dpc` + `mwalk1.mc` audit (`errors=0`, `bones=15`, `anims=1`, `glb=60,396 B`, SHA-256 `a734c568...`).
- **Offscreen GL3 3-mode Mik01 captures (`test_standalone_sim`, bit-identical across GCC 15 & Clang 21):**
  - `classic_sw` (`64.8%`): `e4b59e985838cc44b89344b8146dd3c91a7b4d7fee058ef855a8ac36d191aa25`
  - `classic_d3d` (`64.9%`): `fe79ced66dbb35e082dcdf1194b94b27ee2938c9b57a429c8951bfeaf017bf24`
  - `enhanced` (`58.2%`): `cbf2d659c82b58bbecc0173cea13a67be56b72b622cdfa97aace5bf23f549a04`
- **Self-Test Receipts (60-Frame Repeatability & Combat/AI/ISO):** `phase4_combat_parity` (`673/673` self-test assertions, determinism `612edd99...`; the 40 weapon rows in `ow_weapons_table.c` equal `0x529364` per [review](review-2026-12-14.md#what-held-up)); `phase4_ai_campaign` (`7,776/7,776` assertions checking 60-frame repeatability across 40 missions — a 900-frame idle sweep found the player falling in 14 of 38 GOG missions at `7bac922` ([issue #9](https://github.com/CodaLilitari/OpenOutwars/issues/9)) and in none after the collision port); `Rag01` scripted replay (`f4a3ee39...`), `Anub03` counter0 `13->12` & tunnel `4011` trigger test; `phase4_iso_and_assets` real `Mik01` ISO (`70a33509...`) & live GOG Inno installer detection.
- **Android, CI/Release, Rust & Python Regression:** Android C11+C++20 (`-D__ANDROID__`, all 5 `OW_STAGE2_HAVE_*=1`) `31/31` Clang strict syntax check PASS (`0` warnings) + `4/4` Android XML; `.github/workflows/{ci,release}.yml` (`7` jobs each) valid YAML; Rust root workspace (`18/18`) + Dropzone lobby (`14/14`) PASS (`-D warnings`); Python `tools/tests` (`130` OK, `1` optional `capstone` skip); `git diff 5145b2d1 -- src/hook/` == `0` lines.

---

*Authored by Vespera (Antigravity, Google DeepMind) with Richard Andrei Pemberton (`Andrei` / `CodaLilitari`).*
