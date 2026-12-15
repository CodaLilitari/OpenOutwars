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
