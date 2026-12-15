# Reverse-engineering setup

## Symbol map

`symbols/outwars_gog_1.00.csv` is the project's shared, tool-neutral record of what we know about the GOG exe. The first line names the exe's SHA-256: `owre.py` applies the map only to a matching exe, and the Ghidra script warns on a mismatch.

```
address,name,kind,confidence,comment
004CD344,ff_open,func,confirmed,"eax=Archive*, edx=path, ebx=entry-handle slots; ..."
```

Each symbol occupies one line with exactly five CSV fields. Enclose a comment containing a comma or double quote in double quotes, and write each literal double quote inside it twice. The command-line tool and Ghidra importer both read the complete annotation from the fifth field.

| Column | Meaning |
| --- | --- |
| `address` | hex VA in the GOG exe |
| `kind` | `func`, `data`, `thunk` (import thunk), `patch` (GOG patch site) or `comment` (annotation only) |
| `confidence` | `confirmed` (read from the code), `likely` (strong evidence, not every path checked) or `guess` |
| `comment` | register arguments use Watcom's order: `eax`, `edx`, `ebx`, `ecx`, then the stack |

When you learn something, change the CSV in the same commit as the docs that explain it.

## Command-line tools

`tools/owre.py` needs `pip install pefile capstone`. It annotates output with names from the symbol map.

```
python tools/owre.py strings outwars.exe "\.ff$"      # strings and the functions that use them
python tools/owre.py xrefs   outwars.exe 0x52A040      # who references an address
python tools/owre.py disasm  outwars.exe 0x4CD344      # disassemble a function
python tools/owre.py callers outwars.exe 0x49BA44      # call sites of a function
```

Cross-references come from the base-relocation table (every absolute address in this exe is relocated) plus direct `E8` calls, which makes them dependable for strings, globals, tables and function pointers.

Other tools:

- `tools/ff_tool.py` lists or extracts `.ff` archives.
- `tools/dpc_tool.py` reads `.dpc` model databases: the header, the node hierarchy and its special ids.
- `tools/func_diff.py` compares two builds function by function.
- `tools/ow_inspect.py` identifies an install.

## Ghidra

1. Import `outwars.exe` with the defaults (PE, x86 LE 32-bit, image base `0x400000`), then run auto-analysis.
2. Run `tools/ghidra/ImportOutwarsSymbols.py` from the Script Manager and pick the CSV. It names functions, labels data, and adds plate and end-of-line comments.
3. Calling convention: Ghidra's stock Windows x86 spec has no Watcom register convention, so parameter recovery will be wrong for most game functions. Until we add a custom convention, use custom storage on the functions you work on (`EAX`, `EDX`, `EBX`, `ECX`, then stack).

The same CSV can feed IDA, Binary Ninja or rizin importers later. Keep the CSV as the source of truth, not any one tool's database.

## What is labelled so far

| Area | Functions |
| --- | --- |
| `.ff` archives | `ff_init`, `ff_open`, `ff_close`, `ff_open_entry`, `ff_read`, `ff_compare_names`, `ff_set_current`, `ff_open_shell_archive`, `ff_close_shell_archive` |
| Shell scripts | `shell_screen_load`, `spt_parse_file`, `spt_read_token`, `spt_keyword_id`, `g_sptKeywords`, `main_menu_event_handler` |
| CD and drives | `drive_is_cdrom`, `cd_next_cdrom_drive`, `cd_find_drive_by_label` (GOG-patched), `cd_detect_discs`, `cd_get_drive`, `cd_require_disc` |
| GOG patches | `gog_help_shellexecute`, `gog_patch_cd_finder`, the 17 redirected help call sites |
| Missions | `mission_reset_state`, `mission_alloc_buffer`, `mission_read_file`, `mission_free_buffer`, `mission_load`, `mission_load_entities` (the whole `.MIS` walk, see data-files.md), `unit_orders_parse`, `mission_load_world`, `mission_run`, `player_take_hit`, `units_load`, `net_game_active`, plus the tables they fill (`g_triggers`, `g_actions`, `g_navPoints`, spawn lists) |
| World files | `world_load_ramps` (`.RPC` ramps and `.GPC` groups), `g_world` |
| Mission scripting | `triggers_update`, `trigger_match`, `action_run`, `voice_play`, `hud_broadcast_text` |
| Unit actors | `unit_actor_create`, `actor_ctor`, `hydran_actor_ctor`, `flyer_actor_ctor`, `actor_alive`, `actor_tick`, `actor_die`, `hydran_actor_tick`, `laborer_tick`, `hydran_move`; see [Unit actors](#unit-actors) and `tools/unit_class_map.py` |
| Structures | `structure_register`, `structure_hit_by_id`, `structure_damage`, `structure_destroy`, `structure_blast`, `destructible_splash_loop`, `destroy_all_structures`, `fell_list_add`, `fell_hit`, `pickups_reveal_near`, `env_walk_gate`; see [Destructible structures](#destructible-structures) |
| Units and objects (guesses) | `unit_create`, `unit_get`, `unit_activate`, `unit_kill`, `unit_set_invulnerable`, `unit_set_unarmed`, `unit_set_wounded`, `unit_join_player`, `unit_give_item`, `object_create`, `ctf_flag_create`, `cyball_create`, `pickup_create` |
| Runtime | `start`, `fopen`, `strcmp`, `strncpy`, `strrchr`, `sprintf`, `path_join`, and 268 import thunks |

## The Mission Builder

SingleTrac's Mission Builder came to players in the editor package `owedit.zip`: `Builder.exe`, SHA-256 `d057557c14a70b7fe1e118c4edc846ad595a475063fa30c240cdb2a61586dc0e`, 250,368 bytes, linked on 12 January 1998. It is not in the repo; Andrei's local catalog has it. Addresses in it are written `builder:0x…` (image base `0x400000`).

It is an MFC 4.0 program built with Microsoft's compiler, so it reads far more easily than the game. Its document class saves the mission through MFC's `CArchive`, and each dialog page moves its controls to and from the document through MFC's data exchange. It was read statically and never run: `pefile` for the dialog and string resources, `capstone` for the code. These are the places that name the `.MIS` fields; [data-files.md](data-files.md#mis-missions) uses the names.

| Address | What it is |
| --- | --- |
| `builder:0x412DD0` | the document's `Serialize`: writes the fields in file order; reads headers v1.4 to v1.9 |
| `builder:0x405BB0` | a text export with a label for each field. Per-record helpers: `0x401D50` trigger events, `0x401EA0` triggers, `0x402060` events (our actions), `0x402510` nav points, `0x4026C0` models (our objects), `0x402830` unit commands, `0x402D00` units |
| `builder:0x41AA40`, `0x41B7D0` | copy the mission into the dialog pages, and back |
| `builder:0x416B70`, `0x417310`, `0x417800`, `0x41A800`, `0x40AAC0`, `0x40F7E0`, `0x41D130` | data exchange of the General, Atmosphere, Map, Multi-Player, unit, pickup and time-trigger pages |
| `builder:0x401680`, `0x4018B0`, `0x401900`, `0x401C70` | names of formations, order targets, commands and unit flags |
| `builder:0x42E3E8`–`0x42E458` | names of suits, heavy weapons, mines, rifle attachments and squadmates |
| `builder:0x4030F0`, `0x4028C0`, `0x402730`, `0x402410` | defaults for a new mission, unit, order and nav point |
| `builder:0x40A230`, `0x409E30` | the `.dpc` loader, and the walker that fixes up the pointers in its node hierarchy |

The dialog templates give each control's label and position, which settles which of two boxes is which: minZ or maxZ, dimensions or offset.

## Models and textures

How the game loads and draws `.dpc` models and their `.tpc` textures. The formats are in [data-files.md](data-files.md#other-formats-preliminary).

| Address | What it is |
| --- | --- |
| `0x4D3BE8` `tpc_load` | checks a `.tpc` and adds its textures to `g_textures` (`0x12888F8`, 512 entries of 0x30 bytes); returns the file's first slot |
| `0x4D3F64` | clears the texture table |
| `0x48D3A8` | loads `NAME.DPC` and `NAME.TPC` by name and fills the texture table itself |
| `0x4DD470` `dpc_fixup` | fixes up a loaded `.dpc`'s pointers; passes each mesh to `0x4DD9C0` |
| `0x4DD9C0` `mesh_relocate_textures` | adds the file's first texture slot to each textured polygon |
| `0x4DDB1C` | walks the node hierarchy to draw it |
| `0x4D4EA4` | draws one mesh's polygons |
| `0x4E813C` `pixel16_to_rgb` | a 15- or 16-bit texel to `0x00RRGGBB` |
| `0x4E7DF0` `fog_set_colour` | sets the fog colour, `0x52D2AC` |
| `0x4F0D8C` | switches Direct3D's texture filters between linear and nearest |

`units_load` (`0x48C6A8`) loads each model's `.tpc` before its `.dpc`, and passes the slot `tpc_load` returns on to `dpc_fixup`.

## Fog and detail level

How a mission's atmosphere block and the player's detail level reach the renderer; [renderer.md](renderer.md#fog-clip-range-and-detail-level) has the whole picture.

| Address | What it is |
| --- | --- |
| `0x48B728` `mission_start` | reads the mission, loads its units and ramps, and sets the fog, the detail level and the settings |
| `0x46D580` `settings_load` | reads Delta Side, Detail Level, Resolution Index and Fog Enabled from the registry and applies them |
| `0x46D7A8`, `0x46D844`, `0x46D8D8` `detail_level_0` to `_2` | set the renderer for detail levels 0, 1 and 2 |
| `0x4E7DB4` `fog_set_enabled` | fog on or off, for the software or the Direct3D path |
| `0x4E7EA8` `fog_set_range` | the fog range; the Direct3D path divides it by `0x52D2B4` |
| `0x4E7F2C` `fog_set_factors` | the three channels' factors, 2/p each, and their mean over 2 at `0x52D2B4` |
| `0x4D4DEC` `render_set_clip_range` | the clip range, an integer kept as a float at `0x52D1D8` |
| `0x4DF874` `render_set_lod_divisor` | the levels of detail's divisor, `0x52D21C` |
| `0x4D9084` | blends two `0x00RRGGBB` colours by (a − b) / (c − b) |

## Destructible structures

The level walk registers the structures. `environment_dpc_setup` (`0x4209A0`) runs `hierarchy_walk_named` (`0x4DFCE4`) over each root of the level `.DPC` with the callback `env_walk_callback` (`0x420B00`), which calls `structure_register` (`0x42671C`, or `0x42693C` with no looping sound) for these special ids. The values are read from the call sites (`src/standalone/ow_structures.c` lists each site):

| Id | Radius | Hit points | Armour | Looping sound |
| --- | ---: | ---: | ---: | --- |
| `0xFA0` | first child's (320 if that is neither a mesh nor a group) | 10 | 0 | none |
| `0xFA1` | first child's (else 640) | 20 | 0 | `0x54` when the node's u16 `+4` is nonzero, else none |
| `0xFA2` | 320 | 30 | 10 | `0x8B` |
| `0xFA3` | 6400 | 50 | 20 | none |
| `0xFA6` | 720 | 60 | 10 | `0x8B` |
| `0xFAB` | 3200 | 160 | 40 | none |
| `0xFAC` | 1600 | 30 | 6 | `0x8E` |
| `0xFAF` | 1600 | 60 | 8 | `0x90` |
| `0xFB0` | 640 | 30 | 6 | `0x54` |
| `0x1004` | 640 | 25 | 8 | none |
| `0x1008` | 240 | 10 | 0 | none |
| `0x100B`, `0x100F` | 320 | 10 | 1 | none |
| `0x100C` | 320 | 2 | 0 | `0x84` |
| `0x100D` | 320 | 2 | 0 | `0x85` |
| `0x100E` | 320 | 1 | 0 | `0x83` |
| `0x1010` | 320 | 20 | 1 | none |
| `0x1011` | 320 | 30 | 1 | none |
| `0x1013` | 160 | 10 | 1 | `0x91` |
| `0x1014`–`0x1018` | 640 | 10 | 2 | none |
| `0x1019`–`0x101E` | 160 | 6 | 1 | none |
| `0x1022` | 3200 | 500 | 0 | none |
| `0x1023` | 320 | 16 | 0 | `0x98` |

`0xFA5` nodes go to their own list (`fell_list_add`, `0x4269D0`), and `0xFA9` sets up the tower (`0x426C40`).

A record is `0x2C` bytes, 55 of them at `0x647920` (count `0x64791C`): `+0x00` node, `+0x0C` maximum hit points (i16), `+0x0E` hit points (i16), `+0x10` armour (i16), `+0x14` radius, `+0x19` looping sound slot (i8, `-1` for none), `+0x1C` position, `+0x28` active byte. Registration writes the record index into the node's u16 `+4`, so a projectile's world ray, which reports the switch's special id (`+2`) and that u16 as its sub id, leads `structure_hit_by_id` (`0x426674`) back to the record. The `0xFA5` list writes its own index there the same way.

`structure_damage` (`0x42649C`) takes armour off (a `0xFAF` record takes no damage until `0x423768` sets the world byte `+0x23F8`) and posts trigger event kind 2 with the special id and `c` = 1 (nothing got through), 2 (damaged) or 3 (destroyed, from `structure_destroy`). `structure_destroy` (`0x4260E4`) sets the switch byte `+7` to the last child, and then, except for the tower pieces `0xFA2`/`0xFA6` and for `0x1008`, `0x100E` and `0xFA3`, runs `structure_blast` (`0x425F2C`) with radius 5 × radius / 3 and damage maximum hit points + armour: every live actor within `vec3_distance` radius + `0xA0` (for kind-2 actors, their model's radius) and in sight takes it, and `destructible_splash_loop` passes it on to the other records, so one structure can bring down its neighbours. Destruction also reveals the hidden pickups within its radius (`pickups_reveal_near`, `0x46E30C`).

In the shipped levels (`structs/*.dpc`) every one of these ids sits on a switch node except one `0x100B` in `oasis02.dpc`, which is on a rotate node; no level registers more than 50 records, and the 59 model `.dpc` files in `units.ff` and the other `structs/*.dpc` models carry none of these ids.

## Unit actors

A squad in the mission (`0xE8`-byte records at `0x530014`) is simulated by `0x411E78` as one point until it materializes; then each member is a live actor in the table at `0x71B878` (count `0x71BC60`, at most 250), and the squad's position is its first live member's (`ow_units_update_tick` in `src/hook/mission.c`, which also recounts the live members into byte `+0x3B`). `unit_actor_create` (`0x452CAC`) makes the actors: EAX unit type, EDX the side (passed to `0x482550`), EBX the squad index (`+0x14C`), ECX a position (`+0x24`), and a stack pointer to three angles (`+0x30`). A compare tree on the type picks the class block, which allocates the object, runs a constructor and stores the vtable at `+0x3C`; the common tail sets the type (`+0x14A`), calls vtable `+0x10`, and fills hit points and armour with `unit_stats_init_by_type` (`0x452244`).

`python3 tools/unit_class_map.py <outwars.exe> --markdown` prints the classes; the Label column is added here from the standalone's type table (`src/standalone/ow_units_core.c`):

| Type | Label | Size | Constructor | Vtable | Tick `+0x28` | Move `+0x20` | Act `+0x24` | Damage `+0x08` |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- |
| `0x0064` (100) | infantry_m | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x0096` (150) | infantry_f | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x00c8` (200) | combat_m | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x00fa` (250) | combat_f | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x012c` (300) | assault_m | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x015e` (350) | assault_f | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x0190` (400) | dreadnaut_m | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x01c2` (450) | dreadnaut_f | `0x4cc` | `0x4534d8` | `0x526268` | `0x49eec8` | `0x49ee1c` | `0x49eb14` | `0x4a1a0c` |
| `0x03e8` (1000) | master | `0x1f8` | `0x447ac0` | `0x525e78` | `0x41df94` | `0x41df8c` | `0x447eb4` | `0x41e08c` |
| `0x03fc` (1020) | laborer | `0x20c` | `0x447ac0` | `0x525dd0` | `0x444fc4` | `0x444fbc` | `0x447eb4` | `0x4451a0` |
| `0x0406` (1030) | defender_mortar | `0x20c` | `0x447ac0` | `0x525eb0` | `0x423ea8` | `0x423ea0` | `0x447eb4` | `0x4241a0` |
| `0x0410` (1040) | flying_berzerker | `0x210` | `0x432ae0` | `0x525d98` | `0x41cfa4` | `0x41cd70` | `0x432ea8` | `0x454900` |
| `0x0424` (1060) | flying_assassin | `0x208` | `0x432ae0` | `0x525d60` | `0x432870` | `0x432868` | `0x432ea8` | `0x454900` |
| `0x042e` (1070) | walking_assassin | `0x22c` | `0x447ac0` | `0x525f20` | `0x41a2a4` | `0x41a0a0` | `0x41a0a8` | `0x41a588` |
| `0x0438` (1080) | walking_baby_assassin | `0x22c` | `0x447ac0` | `0x526070` | `0x41a2a4` | `0x41c934` | `0x41a0a8` | `0x41a588` |
| `0x0442` (1090) | defender_missile | `0x20c` | `0x447ac0` | `0x525ee8` | `0x423ea8` | `0x451d24` | `0x447eb4` | `0x4241a0` |
| `0x044c` (1100) | turret | `0x170` | `0x4534d8` | `0x5261f8` | `0x453c1c` | `0x453798` | `0x453b08` | `0x454900` |
| `0x0456` (1110) | defender_small | `0x20c` | `0x447ac0` | `0x525f90` | `0x423ea8` | `0x451df0` | `0x447eb4` | `0x4241a0` |
| `0x0474` (1140) | rail_car | `0x390` | `0x447ac0` | `0x5261c0` | `0x47babc` | `0x47b554` | `0x47b5f0` | `0x47bca0` |
| `0x047e` (1150) | walking_berzerker | `0x204` | `0x447ac0` | `0x526118` | `0x44f948` | `0x44f940` | `0x44fc1c` | `0x44fe18` |
| `0x0488` (1160) | walking_sml_berzerker | `0x204` | `0x447ac0` | `0x526150` | `0x44f948` | `0x451e54` | `0x44fc1c` | `0x44fe18` |
| `0x0492` (1170) | queen | `0x1d8` | `0x475890` | `0x526d10` | `0x475d8c` | `0x475b94` | `0x475c08` | `0x475b28` |
| `0x04a6` (1190) | spawn | `0x1f8` | `0x447ac0` | `0x5260e0` | `0x48f7cc` | `0x48f7c4` | `0x447eb4` | `0x448128` |
| `0x04b0` (1200) | hydran_dropship | `0x218` | `0x432ae0` | `0x526000` | `0x49d53c` | `0x49d534` | `0x432ea8` | `0x454900` |
| `0x04ba` (1210) | walking_micro_assassin | `0x22c` | `0x447ac0` | `0x525f58` | `0x41a2a4` | `0x4a4984` | `0x41a0a8` | `0x41a588` |
| `0x04ce` (1230) | hopper_fire_support | `0x1fc` | `0x447ac0` | `0x525e08` | `0x439aac` | `0x439aa4` | `0x447eb4` | `0x439cec` |
| `0x04d8` (1240) | hopper_infighting | `0x170` | `0x4534d8` | `0x5261f8` | `0x453c1c` | `0x453798` | `0x453b08` | `0x454900` |
| `0x04e2` (1250) | shredder | `0x1f8` | `0x447ac0` | `0x525e40` | `0x48e8b8` | `0x48e8b0` | `0x447eb4` | `0x48eb08` |
| `0x04ec` (1260) | royal_guard | `0x208` | `0x447ac0` | `0x526188` | `0x478340` | `0x478338` | `0x447eb4` | `0x4785fc` |
| `0x04f6` (1270) | queen_jug | `0x1d8` | `0x446850` | `0x525a3c` | `0x446e90` | `0x446adc` | `0x446b50` | `0x446e38` |
| `0x0514` (1300) | hydran_strikecraft | `0x218` | `0x432ae0` | `0x526038` | `0x43a8c0` | `0x43a8b8` | `0x432ea8` | `0x454900` |
| `0x1394` (5012) | dropship | `0x20c` | `0x432ae0` | `0x525fc8` | `0x4283fc` | `0x4283f4` | `0x4284dc` | `0x454900` |
| `0x13a4` (5028) | strikecraft | `0x208` | `0x432ae0` | `0x5260a8` | `0x49dc24` | `0x49dc1c` | `0x432ea8` | `0x454900` |
| `0x13b0` (5040) | truck | `0x1fc` | `0x4534d8` | `0x526230` | `0x4a4f1c` | `0x4a4e90` | `0x4a4be8` | `0x454900` |
| `0x13ba` (5050) | launcher | `0x1fc` | `0x4534d8` | `0x526230` | `0x4a4f1c` | `0x4a4e90` | `0x4a4be8` | `0x454900` |
| `0x13c4` (5060) | big_tank | `0x1fc` | `0x4534d8` | `0x526230` | `0x4a4f1c` | `0x4a4e90` | `0x4a4be8` | `0x454900` |

Three base classes carry the rest. `0x4534D8` is the actor itself (vtable `0x5261F8`; types 1100 and 1240 use it unchanged), `0x447AC0` the Hydran ground class (`0x525A88`) and `0x432AE0` the flyer (`0x525828`, with three `0x410088` sub-objects at `+0x1BC`, `+0x1C4`, `+0x1CC`).

| Slot | Base | What it does |
| --- | --- | --- |
| `+0x00` | `0x4534F4` | destructor (frees when bit 2 of EDX is set) |
| `+0x04` | `0x433470` | alive: hit points (i16 `+0x20`) above 0; `structure_blast` and the splash damage test it |
| `+0x08` | `0x454900` | damage: EBX damage, ECX minimum, a stack pointer to an i16 direction (`structure_blast`, `proj_detonate`) |
| `+0x18`, `+0x20`, `+0x24` | `0x453714`, `0x453798`, `0x453B08` | called in that order with the frame's ticks by the base tick; the Hydran `+0x18` is an empty `ret` (`0x447EB0`) |
| `+0x28` | `0x453C1C` | the tick. The base tick sets the visual's water flag (`+0x168` = `0x14` when `world_point_query` reports `0x1644`); below the world's floor (world `+0x3BA0` × 32) the actor dies through `+0x30` when the world byte `+0x3BA9` is 2 and its class code (`+0x148`) is neither `0xC` nor 5, and is otherwise put back on the floor; a live actor then counts the timer at `+0x1C` down and runs `+0x18`, `+0x20`, `+0x24` |
| `+0x30` | `0x453EA0` | die: hit points to 0, one member off the squad's count (byte `+0x3B`, not for type 5012), vtable `+0x1C`, and for the squad's last member trigger event kind 1 (the squad's id byte `+0x20`, b 3) |

The Hydran ground classes tick through `0x448740`: it updates the sub-objects at `+0x178`–`+0x18C`, runs the base tick, and every fifth frame casts a world ray at the target (`+0x158`, within `0x7D00`) to set `+0x120` (in sight). It posts trigger event kind 1 with b 1 ("unit is threatened") when byte `+0x1A4` is set, when the target is within `0x280`, or when it is within `+0x164` and no more than `0x200` from the actor's heading. Their move slot is `0x4481A8` (the laborer's `0x444FBC` jumps there): 1,415 bytes that follow the ground with `ballistic_ground_test` (`0x437F04`) and call nothing but mapped helpers. That makes it the first piece to port.

The tool also counts what the slots reach: from the 172 slot functions of the 28 vtables (the 26 the classes use and the Hydran and flyer bases), 590 functions are reachable through direct calls, and 394 of them (107,095 instruction bytes) are not marked reimplemented in the symbol map. Some of that is shared code (sound, particles, drawing helpers), and calls through sub-object vtables are not counted.

## Names from the developers' logs

`units.ff` holds two debug logs that the developers left in the archive, `Brad.txt` and `Kirk.txt` (`tools/ff_tool.py list units.ff` shows them). The release exe prints none of these strings, so the logs are the only record we have of some original source names. Use them when naming the matching code, and record the source in the CSV's comment field.

| From | Names |
| --- | --- |
| `Brad.txt` | source file `winddraw.cpp`; `WinDDraw::initialize`, `WinDDraw::terminate`; `WinGame::OnActivateApp`; DirectDraw calls wrapped as `removeClipper` and `setCooperativeLevel`; "graphics update method" 0 and 4; "Sorted Display Modes" |
| `Kirk.txt` | game modes `GAME_MODE_REALTIME` and `GAME_MODE_SHELL`; keyboard mode `KEY_MODE_REALTIME`; `tweekInit`; `INPUTFIO` (input settings read from the registry); "MPC loading file" (what loads `.TPC` and `.DPC` files, and `sintab.dat` and `VGA8X8.FNT`, into RAM); `EnterMenuLoop`, `ExitMenuLoop`, `OnSysKeyDown` |

The developers' build sent this log to a monochrome monitor as well as to a file.

## Next

- `mission_load_world`: what `.GPC`/`.RPC` hold.
- The 19 effects of action kind 0 (the switch at `0x484EA8`), and action kind 5's structure table at `0xA0387C`.
- ~~The renderer entry points~~ — mapped: `ddraw_init` (`0x4EE4AC`) → IDirectDraw2 → `d3d_query` (`0x4F05B8`) → IDirect3D2 → `d3d_create_device` (`0x4F08DC`), all on `g_displayDevice` (`0x1353B38`); see [renderer.md](renderer.md#where-to-cut-in). The Direct3D drawing path that reads the texture table starts at `0x4F15B4`.
