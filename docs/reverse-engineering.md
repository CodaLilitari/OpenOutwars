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

**Switches in the units' models.** A ground Hydran's model has no bones. The joints (opcode 5) that some of its frames have, and a tank's for its turret, turn and move only what is below them. A switch whose id is the type plus 1 picks its motion, and below each choice a switch with id type + 2 + k picks the frame: the laborer (1020) has 1021 for the motion and 1022 to 1029 for the frames, up to 33 of them. The switches of the two flyers with wings, 1041 and 1061, show nothing at 0. At 1 their wings beat in ten frames, and at 2 the flying berzerker's are spread while the flying assassin's take one of four frames at random. These frames are animations of the model itself ([Those who fly](#those-who-fly)). A queen's switches say how much is left of her and how far her shell is open ([The bosses](#the-bosses)). The suits have joints, and `0x49E128`, the callback that draws a marine, sets their switches with `selector_set` (`0x4CCBC4`): 0 the jets, 1 the glider, 2 the flash of the first weapon, 3 the body that walks or glides, 4 whether he has less than 25 hit points left. A model without joints looks along +y, a suit's skeleton along -y, and in the standing motion a marine's feet are 98 units below his place. The port turns and places every member that way, and moves the marines by theirs, the ground Hydrans by [their motions](#hydran-brain-and-body) and the flyers' wings as their models do.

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

`structure_damage` (`0x42649C`) takes armour off (a `0xFAF` record, which is the goal of rag02, takes no damage until the script has set the mission's first flag, `0xA01A18`) and posts trigger event kind 2 with the special id and `c` = 1 (nothing got through), 2 (damaged) or 3 (destroyed, from `structure_destroy`). `structure_destroy` (`0x4260E4`) sets the switch byte `+7` to the last child, and then, except for the tower pieces `0xFA2`/`0xFA6` and for `0x1008`, `0x100E` and `0xFA3`, runs `structure_blast` (`0x425F2C`) with radius 5 × radius / 3 and damage maximum hit points + armour: every live actor within `vec3_distance` radius + `0xA0` (for kind-2 actors, their model's radius) and in sight takes it, and `destructible_splash_loop` passes it on to the other records, so one structure can bring down its neighbours. Destruction also reveals the hidden pickups within its radius (`pickups_reveal_near`, `0x46E30C`).

In the shipped levels (`structs/*.dpc`) every one of these ids sits on a switch node except one `0x100B` in `oasis02.dpc`, which is on a rotate node; no level registers more than 50 records, and the 59 model `.dpc` files in `units.ff` and the other `structs/*.dpc` models carry none of these ids.

### Towers that fall, and a machine that goes round

**Anub02's tower** (the node `0xFA9`) falls once the structure `0xFA2` or `0xFA6` at its foot is destroyed (`blow_tower_tick`, `0x426C94`). That takes 60 updates, however long they are, with bursts around it that come ever faster. Then the tower breaks into eight pieces, for which 12 numbers are drawn, and the foot shows its last picture.

**oasis6's tower** comes down when the script says so ([effect 5](#the-scripts-effects); `blow_tower`, `0x427B88`, and `structure_collapse_tick`, `0x427324`). It is a second picture of the switch `0x1B89`, made of nine parts, `0x1B80` to `0x1B88`, each of which has a speed and a way to turn. Three fly off at once, three more after 120, 130 and 135 ticks, when the rest tips over as well. After 300 ticks there is a last burst, and the switch shows its third picture.

**OASIS2's machine** (the node `0x100B`; `patrol_mover_tick`, `0x427D84`) goes round for as long as the structure `0x100D` stands: from one of four places (`0x427CF0`) to the next in twenty seconds, always looking ahead. A player within 448 units of it is shoved aside by 64 in every update.

## What a level does

The walk through a level finds its doors, keys, lifts and towers by the ids of their nodes. What happens at a place goes by volumes (opcode 13). In every update the player's body and every actor with a figure ask in which ones they are (`world_point_query`, `0x4E32A0`). The port has the places in `src/standalone/ow_body_core.c`, doors and the lift in `ow_doors.c`, the towers and the machine in `ow_structures.c`, what a script sets going in `ow_script_fx.c`, and what moves by itself or by a command in `ow_anim.c`. `tests/phase4/test_levels.c` and `test_effects.c` try them in small levels of our own, and [whole missions](#whole-missions) compare them with the original.

### Places

`player_physics_collide` (`0x42F8E0`) goes by the first two volumes that it finds around the player:

| Id | In it | Levels |
| --- | --- | --- |
| `0x1644` | Water. He is heard when he comes in and when he goes out (`0x5B`), moves his limbs half as fast, and loses a third less by every hit | anub04, dead02, dead2m, oasis01, oasis02, oasis1m |
| `0x1648` | Acid, which counts as water. One update in 16 it hurts him by 1, but a third less than 1, cut off, is 0 (`0x471DBF`). So nobody has ever lost a point to it | anub04, anub05 |
| `0x1647` | Lava: `ticks / 2 + 1` points in every update, whatever his armour at least `ticks / 4 + 1` | dead04, dead2m, mik01, rag02 |
| `0x15E1` | A chasm: 500 points, and he is gone from the picture | dead02, jug01, oasis01, oasis1m, rag04 |
| `0x1649`, `0x164A`, `0x164B` | A current that pulls: his speed downward grows by 16, 32 or 48 in every update | jug01, rag04 |
| `0x164C` | An updraft: with his wings out he rises, as fast as he can move in the air | anub03 |
| `0x1645` | The [close view](#the-players-camera) | anub04, anub05 |
| `0x164E`, `0x164F` | The script hears that he was there (event 1, his unit, 5, the id), once for each | dead03 |
| `0x1B63`, `0x1B68`, `0x1B69` | [Doors, the lift and the lock](#doors-the-key-and-the-lift) | |
| `0xC21`, `0xC22` | The two bases for Capture the Flag | the network maps |

Nothing in the program asks for the four others that the levels have, `0x15E0`, `0x1646`, `0x164D` and `0x170C`.

All volumes of a level hang from a group with the id 6, which the walk through the level keeps (`0x420C04`, at `0x12D7368`). If there are several, only the last one counts. Two of the network maps have one before it, `anub3m` with an updraft and `rag2m` with lava, and neither of these does anything.

### Doors, the key and the lift

**A door** is a switch, 7012 or, when it is locked, 7014. Its pictures lead from shut to open and are as solid as they look. Its number (the u16 at `+4`) is its place in a table of 20 (`0x647754`, 20 bytes each; `door_add`, `0x42327C`). dead01 has 14 doors, dead02 5, dead04 1, rag04 13 and a locked one, oasis04 two and a locked one, and three of the network maps have some.

- A player in the volume 7011 with that number opens it (`door_open`, `0x4232C4`). It opens by a picture in every update, however long that is, stays open until 120 ticks after the last one has left the volume, and shuts the same way (`door_anim_tick`, `0x4235A0`). It is heard in the middle of the volume, which the volume has at `+0x70`: `0x58` as it opens, `0x6E` as it shuts.
- The door of dead02 whose middle is (0, 640, -26080) hums as long as it is open (`0x5C`). Once the player has what he came for, the script plays effect 17, which sets `0xF8C1CB`, and from then on it neither opens nor stays open.
- A locked door has a volume of its own, 7017. Without the key a line of text comes, string 180, and `0x67` is heard, once each time that he walks in. With it the door opens, and `0x5A` is heard as well.
- The key is a switch, 7013. He takes it by walking into it (`key_take`, `0x474C3C`): sound `0x68`, string 28413, and the switch shows its second picture. In a network game it stays there for the others.

**The lift** of oasis04 is a translation, 7015, and the volume 7016 is where he stands on it (`lift_ride`, `0x423768`). As long as he does it rises by a unit a tick, and it waits where it is when he steps off. Past 960, 3,520 and 6,080 and at 10,784 it sets one of the mission's first four flags, by which the script goes. Past 8,320 the doors 0 and 1 open and never shut again, and 10,816 is the top. In the mission oasis7 he needs the key to get there, and at the top he has won.

### Parts that command others

Volumes, switches and animations can name another node and a command for it (`node_command`, `0x4DF204`): 0 shows the node's first picture, 1 the next one, and after the last the first again, 2 the last.

| Who | When | The command, and the node |
| --- | --- | --- |
| a volume | in every update in which somebody is in it, the player or an actor with a figure (`0x42F93B`, `0x453C6A`) | `+0x06`, `+0x08` |
| a switch | as it comes to the picture at `+0x09` | `+0x08`, `+0x0C` |
| an animation | as it comes to the frame at `+0x05` | `+0x13`, `+0x1C` |

Two levels have such volumes. In oasis04 there are four, in the corridor to the lift: the inner two show the lift and its shaft (7018 and 7019), and the outer two take them away again, so that nobody sees them from afar. The water of oasis02 sets a splash going. One switch commands another, in rag02. Everything else is animations. Most only set off the next burst of an explosion, but some decide where one can go. Frame 26 of the first picture of Anub01's door, 4901, shows its last one, which is open. dead03 opens a shaft that way, dead04 takes down its shields, and anub02, rag01 and rag02 have others. What is solid there goes with the picture, for whoever walks as well as for a shot.

Most of these begin with a script, which can set a switch itself. The port's `test_levels.c` has each of the three kinds, and [small recordings](traces.md#5-recordings-made-under-emulation) have Anub01's door, dead03's shaft, dead04's shields and the bases of anub02, in which the script does so at once and the player then walks there.

### Parts that move by themselves

An animation is a node with several pictures, of which it shows one ([what it holds](data-files.md#other-formats-preliminary)). It goes on to another when its time has come, but only while the game draws, and only when the drawing comes by. So what the player looks at decides what goes on. That is more than looks: some of these parts [command others](#parts-that-command-others), and most draw how long they rest from the generator that everything else draws from.

**After each update** `render_collect` (`0x4DF338`) goes through what there is to see, with the camera as that update has left it. Its numbers are therefore the first that are drawn after the update. The order is this:

1. the level;
2. the figures and other visuals, the one made last first: the squads' members from place 47 down to 0, then shots and a pickup, which have nothing of the kind, then the player and his shadow. The shadow is his model again, on the ground below him (`0x42B670`), and it is drawn if he was himself to be seen in the picture before;
3. the animations with the byte at `+0x12`, which go on wherever they are (`0x4DF970`, at most 100 of them). Among the units these are the wings of the [two flyers](#those-who-fly).

Each has two marks, at `+0x10` and `+0x11`, and gets one or the other by turns. So it goes on once in a picture, however many share its model. All who have the same model, such as a squad, share its state too.

**What the drawing comes by** goes by `render_hierarchy` (`0x4DDB1C`), the last child first. A group whose sphere is out of view ends the way there (`0x4DE950`), and so does a level of detail that shows something else, a switch on another picture, or a zone that the camera is not in. The view is 70° across and 47° up and down, 404 of the picture's 480 lines (`0x4E0D04`, `0x4E1750`), and as far as the mission's clip range. The place of the camera counts to the unit, and its turn without any rounding of its own.

**Whoever breaks into pieces** (`0x4E4B08`) gives them the shapes of his model, or of a part of it. That goes the same way (`0x4DF6CC`), in the middle of the update and with everything in view, so what moves in there goes on once more.

**The figures' switches** are set just before. The suits have theirs at the ids after their own:

| Id after the suit's | Shows | The player (`0x474640`) | A marine (`0x49E128`) |
| ---: | --- | --- | --- |
| 2 | the folded or the open wings | open, or on their way (`+0x5E`) | in a glider |
| 3 | the jets' flame, one of eight pictures at random | on his jets | on his jets |
| 4 | the flash of the first weapon | it has fired (`+0x4609`) | it has fired (`+0x254`) |
| 5 | how far the wings are open | `+0x5E` | 8 in a glider, else 7 |
| 8 | the torso, whole or damaged | below half of his hit points | below 25 |

A switch without a picture of that number stays as it is (`0x4CCBC4`).

**In the port** `src/standalone/ow_anim.c` does this, and `ow_picture.c` has the order. The simulation goes the way of the drawing itself after every update, with the original's view, whether anything is drawn or not. It does so only where there is an animation below, and it draws nothing. A wider window, another renderer or none at all makes no difference to the game. The picture of the level shows what has come of it: Anub01's door opens by itself, and so does dead03's shaft. The units' models still show the first picture of each of their animations, but for the wings ([roadmap](roadmap.md#goal-the-picture-is-the-originals)).

**The check.** `tools/emulate_anim.py` puts together 160 levels and models at random, of all the kinds of nodes that have children. It has the original go through them for 24 pictures each, with commands and with something that breaks, and `tests/phase4/test_anim.c` gets the same pictures, times, marks and numbers. In [whole missions](#whole-missions) the pictures themselves are compared as well: how many numbers each takes for its moving parts, before the clouds and fragments take theirs (`p=` in [traces.md](traces.md)). After the 70,858 updates of the small recordings these are 13,789 numbers, in 12,836 of the pictures, and in the port each picture takes as many. Without the squads' own figures, for example, it would not.

### The empty cells

A level's file has a grid of cells at `+0x1C` of its header, all measured in units of 32: the lowest corner, the size and the length of a cell, which is 64, and then a bit for each cell that has something solid in it. `voxel_grid_set` (`0x4DFA10`) takes it when the file's time stamp is later than `0x33847421`, as it is in all 37 environments. `part_collide_world` asks it for each of the player's [six points](#what-stops-the-players-body), and one in an empty cell meets nothing of the level (`0x4DFB18`), even if a solid reaches into that cell a little. Rays and the search for the ground do not ask it. Until 22 December the port looked for the grid at `+0x18`, where there is always 0, and took it that no level had one.

### The script's effects

An action of kind 0 plays one of nineteen effects (`action_run`, `0x484F30`; [all of them](data-files.md#mis-missions)). What takes its time goes on in `triggers_update` (`0x4843FC`), after the player's update and before the squads', in the order of this table. It takes most of its random numbers from the generator that the squads share, so whatever it draws, they go another way.

| Effect | Missions | What comes of it |
| --- | --- | --- |
| 0, a nuke | Dead01, Dead04, oasis6, Rag06 | A burst within 4,096 units of him in every update. After two seconds he loses 4 points in each, and the mission is lost; after four seconds it is 20 |
| 6, bombs | Rag03 | Up to three in an update, for 180 ticks. An update without one, one in four, does not count |
| 7, lightning | DEAD03 | Bolts from one of five pylons to the next, or along one (`0x5299FC`). Each has 17 points that jump about, and lasts two seconds. The mission's first counter times 8, and 0 to 15 ticks more, is the time to the next |
| 8, force fields | Dead04 | The same bolts, across the shaft at the first of six heights (`0x529A9C`) that is less than 100 meters above him and whose counter is still below 2 |
| 11, comets | DEAD03 | One in 16 updates: a shot of kind 40, from (0, 0, 39,040), that hurts nobody. They come for a minute, says the action, but its counter stops at 1, so they never end |
| 1, everything breaks | Dead01, Rag06 | All structures are destroyed, one after the other (`0x427FF8`) |
| 5, a tower | oasis6 | [It falls](#towers-that-fall-and-a-machine-that-goes-round) |
| 10, no more mines | Rag01, ia01 | `0x4750EC` loads both places for mines anew, with none in them |
| 12, no more jets | Mik01 | His fuel and the size of his tank become 0 at once (`0x485184`) |
| 17, 14, 18 | Dead02, DEAD03, Anub01 | A sound: `0x68`, and the humming door stays shut; `0x9E` and `0x8C`, each at its place |
| 2, 3, 4, 9, 13, 15, 16 | oasis04, oasis06, Jug01, RAG04, Rag06, Anub02, ANUB03 | [Other music](#music), or a sound (`0x4AEC04`) |

## What is heard

The game asks for its sounds in the middle of whatever makes them, in the update or in the frame that is drawn after it. The port asks for the same ones in the same order (`src/standalone/ow_sounds.c`), and `ow_audio_bridge.c` does with them what the original's mixer does. [Under emulation](#whole-missions) all of it is compared: which sound, whose it is, how loud, and where. So are the [music](#music) and [what is all around him](#ambience): what begins, what ends, and how loud it is.

### Sounds

**A request** (`0xFA265C`) names a sound, whose it is (`+0x04`, -1 for nobody), how loud (`+0x0C`, 0 to 99, or -1 for as loud as it is) and a place (`+0x28`; without one it is heard everywhere). One can ask for three things:

- `sound_play` (`0x4AE6B4`) with 0 in AL begins it. If that sound of the same one is still heard, it goes on from the new place instead. So the jets, which ask again in every update, make one sound and not sixty.
- With AL set it only moves what is heard. A shot's sound flies along with the shot, and a cry falls with whoever cries.
- `sound_stop_request` (`0x4CD044`) ends it, and when it is nobody's (-1), everybody's.

There is one request in the whole program. Whoever wants something fills it in, and `sound_play` clears it. The marines' two crafts (types 5012 and 5028) fill it in as well while they get faster, and then do not ask (`0x428405`, `0x49DC2D`). Their number and their place stay in it for whoever asks next, as far as he does not say his own: a sound that should be heard everywhere comes from the craft then. The port keeps that (`ow_sound_left`).

Twenty can be heard at once (`0xFA2690`), and of each sound as many as its row in the table at `0x52BE80` allows (`sound_submit`, `0x4CCDE0`). There are 164 rows of 24 bytes: the bank and the place in it (two u16), how many at once (i32), the distance up to which it is as loud as it can be and the one at which it is silent (i32; -1 for the mixer's own), and how fast it fades in between (f32). `sound_play` has other numbers for a few. Somebody else's jets carry less far. `0x77` ends within 1,100 units, or 600 in anub05, and how fast it fades is left over from the request before it, even from one that only moves a sound that has not begun. Once one of the sounds of a last fight has been heard in jug01 (`0x93`, `0x94`, `0xA0` to `0xA3`), the shots `0x22`, `0x28` and `0x2B` carry farther there. And `0x49` is not heard in the depths of oasis02. In 5,794 requests of six recordings the port told the mixer the same as the original (at `0x4CCDE0` and `0x4CCCD8`).

**Where they are.** The first 131 sounds are in `gry/oc.gry`, which is always loaded. A level can have one more bank, by its name (`sound_load_named`, `0x4B63B4`):

| Bank | Sounds | Levels |
| --- | --- | --- |
| `o2` | `0x83` to `0x86` | oasis02, oasis05, anub03 |
| `o5` | `0x87` | oasis01, oasis1m |
| `o7` | `0x88` to `0x8A` | oasis04, oasis06, oasis07, dead02, dead2m |
| `a2` | `0x8B`, `0x8C` | anub01, anub02 |
| `r1` | `0x8D` | rag01 |
| `r2` | `0x8E` to `0x90` | rag02 |
| `r6` | `0x91`, `0x92` | rag04, rag4m, rag06 |
| `d4` | `0x93` to `0x9E` | dead03, dead04 |
| `j1` | `0x9F` | jug01 |
| `q` | `0xA0` to `0xA3` | anub04, anub05, jug02, jug03 |

Before that the mission's loading (`0x48B93E`) has given oasis05 the name of oasis04, and oasis04 that of oasis07.

### Voices

Voices are files below `voices/`. All share one channel of the mixer, on which they wait for each other (`sound_play_named`, `0x4B631C`; `0x4D32E0`). `voice_play` (`0x487A10`) has a list of 45 for the player, one for a man (`0x529B68`) and one for a woman (`0x529AB4`), and from number 50 on one of 81 for everybody else (`0x529C1C`). The script plays from these. The [marines' lines](#marines) have files of their own. When the player dies, `0x4D34F0` cuts off whatever is being said before he cries or speaks.

### Shots

Each shot takes the next number from 0 to 249 as it is launched (`0x4B6814`), also one that makes no sound, and its sounds are that number's. They begin where it is launched, are moved after its flight in every update, and end like this:

| Weapons | |
| --- | --- |
| 0 `0x41`, 1 `0x35`, 4 `0x39`, 13 `0x44`, 17 `0x3C`, 19 `0x36`, 20 `0x24`, 21 `0x23`, 30 `0x2B`, 32 `0x45`, 38 `0x28`, 39 `0x2B`, 40 `0x9D` | are heard to their end |
| 2 `0x3A`, 3 `0x3D`, 5 `0x43`, 10 `0x34`, 11 `0x37`, 12 `0x3B`, 18 `0x3F`, 22 `0x2D`, 23 `0x26`, 24, 36 and 37 `0x22`, 25 `0x27`, 26 `0x2A`, 27 and 29 `0x29`, 28 and 33 `0x2C`, 31 `0x28`, 35 `0x97` and `0x9B` | end as the shot goes off |
| 6 `0x46`, 7 and 8 `0x40`, 9 `0x42` | the mines' are nobody's and stay where they are; as one gets to the ground it is heard once more (`0x3E`) |
| 34 `0x4A` | is heard everywhere |
| 16 `0x38` | only the flame that is nearest to the listener, once in a frame |
| 14, 15, and a cluster grenade's bomblets | make none |

Then the burst is heard, for most of them `0x4F`. A cluster grenade whose time is over whistles first (`0x74`), and what bounces (2, 10, 11, 19, 31) is heard when it is faster than 650, the louder the faster (`0x62`, `0x4A94C4`). The two napalm fires that are nearest to the listener crackle (`0x59`, `0x433874`).

### The player

- His jets are `0x52`, from where he was before the update. They end when he lets go, and when he lies dead on the ground. Those of the others, and his own while somebody holds him, are number 10 and their place in the game. They are told to end in every update without them (`0x42A225`, `0x42B12A`), while his own end once (`0x42AAE7`). So jets that were on when he came free are heard until somebody seizes him again.
- His wings `0x53` as they open and `0x6C` as they fold, at the end of the update (`0x4B5F28`). As long as they hardly hold him, `0x80` warns, once they are all the way open.
- As he comes down `0x49` is the louder the harder he does, and it comes before the cry if that hurts him. Another player's is a third softer.
- Without anything left to fire each update with the trigger pulled asks for a click (`0x7A`), of which there can be one at a time. That makes a steady clicking.
- What he takes and his cries go along with him (`0x470DB8`), and a fall's cry ends as he lies there. Where there is nothing to lie on it goes on for as long as the mission does (`0x470CF8`). Every now and then there is a sound as he stands (`0x64`, `0x47130A`).

### Doors, the lift, the force fields

Doors and what they do are [above](#doors-the-key-and-the-lift). The lift of oasis04 hums (`0x88`) where the listener is, as long as it moves, and the frame after its last step has `0x89`. The force fields of dead04 crackle (`0x99`) at the listener's x and y and at the height of the one that has bolts just now, as long as there are any. That swells and falls again in 255 ticks. Once he is past the last of them, the bolts that are left crackle at a height that a register happens to hold: as many meters as there have been frames, up to 301 (`0x484B27`, `0x47A9D5`).

### Around him

What goes on and on is asked for again after each update, as the frame is drawn (`sound_frame`, `0x4AE960`, ported as `ow_sounds_frame`). First the listener takes the camera's place, and there he stays for the update that follows. Then these are heard, in this order:

1. **The flamethrower's** nearest flame (above).
2. **The level's structures** (`0x4AF288`), up to 50 that have a sound of their own, in the order in which the level has them. What goes on ends as the structure is destroyed (`0x4B6B40`).

   | Structures | |
   | --- | --- |
   | `0x83` (oasis02, oasis05) | begins again whenever its animation shows picture 1, 49 or 97, and goes on otherwise |
   | `0x84` (oasis02) | has `0x85` begin in every other frame in which picture 5 shows |
   | `0x85` (oasis02) | runs like an engine (`0x56`, below), and begins when picture 1 comes after picture 0 |
   | `0x91` (rag04, rag06) | is heard at both dishes |
   | `0x8E`, `0x90` (rag02) | the first as long as it stands, and only when it is gone the other |
   | `0x8B` (anub02), `0x98` (dead03) | only the nearest one that stands, and that only if it is one of the first five |
   | `0x54` (anub01, anub04, oasis06) | nothing before it bursts, and that is heard everywhere |

3. **What the level itself has**, by its name:

   | Level | |
   | --- | --- |
   | oasis01 | `0x87` at the nearer of its two falls, a third as loud (33 for 99) while he is under water |
   | mik01 | `0x59` at the nearest of seven fires |
   | rag02 | `0x8E` at the nearest of nine pipes and `0x8F` at the generator, until that is destroyed. Low down at the western end `0x8F` is not heard |
   | dead04 | `0x98` at a pylon, and `0x95` in the nearest of the four walls of its shaft, at the listener's height but not below the shaft's floor |
   | dead03 | once the script has set them off (effect 14), a comet far away (`0x9A`) at one of eight places, every two to nine frames |
   | jug01 | `0x9F`, once the script has set it off (effect 4) |
   | rag04, rag06, dead01 | `0x81` at one place |
   | dead02 | `0x77` in the deep, and around him while he is under water |
   | anub04, anub05 | `0x77` at the nearest of six pools, 60 loud, and around him while he is under water |

4. **The script's.** The nearest point of its lightning thunders (`0x9C`). After effect 3, as in oasis06, a call (`0x82`) follows the listener, twelve times and more than 400 ticks apart, and `0x8A` stands at one place.
5. **Whoever comes by.** Of each of these sorts only the nearest is heard, and it has told so in its own update (`0x4AECC4` to `0x4AEF70`): the vehicles `0x56`, the marines' dropship `0x51`, the Hydran one `0x75`, the marines' strikecraft `0x55`, the Hydran one `0x57`, and the two nearest shredders that run `0x6F`.

The network maps oasis1m, dead1m and rag4m have the same as oasis01, dead01 and rag04, rag4m at a place of its own.

### Music

A mission has up to three pieces of music, and what happens in it says which of them plays. One of them is on the disc. The others are files in `music/` that go round and round. `cd_track` in the mission's file is a row of a table for that, 28 rows of `0x10C` bytes at `0xF89E00`, which `0x4B0480` fills. What a piece is for goes by its place in the row (`0x20` bytes each): 1 the wings, 2 a fight, 3 the calm, 5 the last fight, 6 something tense, and 0 is silence.

`music_mission_tick` (`0x4B5008`) chooses in each frame. What it goes by most is who is after somebody. A Hydran that has a target tells the music how far it is from the camera (`0x4B5FCC`, `0x4B6024`, `0x4B60A0`, `0x4B60F0`), unless it is a turret, a vehicle or a queen. Closer than the range of its class it is *near*, closer than half of that *nearer*, and closer than a third *very near*, and then there are those who *see* their target, which no flyer says of itself. The *big* ones, berserkers and royal guards, count for three each, and hoppers and walking assassins, but for the smallest, for two. A dead player's music stays as it is.

| Row | Mission | On the disc | From files | Which of them plays |
| --- | --- | --- | --- | --- |
| 0 | Mik01 | track 3, the fight | `mm0_18l`, the calm | the fight at first, with more than three near or more than two nearer, and then until nobody is near |
| 1, 3 | OASIS1; Oasis3, ia01 | 4; 6, the calm | | always the same |
| 2 | OASIS2 | 5, the fight | `om2_23l`, the calm | always the calm |
| 4 | oasis4 | 7, the fight | `om4_9l`, the calm | the fight from effect 2 of the [script](#the-scripts-effects) on, as the invasion begins |
| 5 | OASIS5 | 8, the fight | `om5_12l`, the calm | the fight with two near or two who see, and then until there is nobody of either. Not in the first 500 ticks |
| 6 | oasis6 | 9, the calm; 10, the fight | | track 10 as the countdown runs (effect 3), and nothing after it |
| 7 | oasis7 | 11, the fight | `om7_7bl`, the calm | the fight with more than two nearer while one sees, and then until nobody is very near and nobody sees |
| 8 | Anub01 | 12, the fight | `am1_1s`, tense | the fight with two who see, or two near while one sees, and then until nobody is nearer. The other swells and falls in 8,000 ticks |
| 9 | Anub02 | 13, the fight | `am2_2l`, the calm | the fight once no more than one of its machines (`0x8B`) stands. The calm is not heard before effect 15, a minute before the end |
| 10 | ANUB03 | 14, the wings | `am3_4l`, the calm | the wings' as long as they are open |
| 11 | Anub04 | 15, the fight | `am4_1al`, the calm | as row 5. Below -43,000 there is silence, or the calm with two near or two who see |
| 12 | ANUB05 | 16, the last fight | `am4_1al`, the calm | silence until one of the queen's sounds (`0xA0` to `0xA3`) has been heard, then the last fight. The calm with somebody very near, above -19,000 |
| 13 | Rag01 | 18, the fight | `rm1_6s`, tense | the fight with three nearer, and then until nobody is |
| 14 | rag02 | 19, the calm | `rm2_6h`, the fight | the calm while the generator stands, and it dies away low down at the western end. The fight once the generator is gone |
| 15 | Rag03 | 20, the fight | `rm3_7al`, the calm | the fight at first, with three nearer, with five near of whom two are nearer, or with eight near while seven see, and then as long as somebody is very near |
| 16 | RAG04 | 21, tense | `rm4_8l`, the calm | tense at first. The calm with two nearer while one sees, and then until nobody is nearer, and for good once a big one is near while one sees |
| 17 | rag05 | 22, the wings | `rm5_11w`, the fight | the wings' as long as they are open, or with the flying assassin nearer |
| 18 | Rag06 | 23, the fight | | silence until the countdown (effect 13), and nothing after it |
| 19 | Jug01 | 24, the fight | `jm1_15l`, the calm | the fight with an assassin nearer or a big one near, or once there is the alarm (effect 4) |
| 20 | JUG02 | 25, the wings | `jm2_17w`, the calm | the wings' as long as they are open |
| 21 | jug03 | 26, the last fight | | always the same |
| 22 | Dead01 | 27, the fight | `sm1_19l`, the calm | the fight with two nearer while one sees, and then as long as two are near |
| 23 | Dead02 | 28, the fight | `dm2_16l`, the calm | silence before the first fight. The fight with somebody near while one sees |
| 24 | DEAD03 | 29, the wings | `dm3_21h`, the fight; `dm3_21l`, the calm | the wings' as long as they are open. The fight with three near, and then until nobody is |
| 25 | Dead04 | 30, the last fight | `dm4_22h`, the fight; `dm4_22l`, the calm | the fight with more than three near or more than two nearer. Once the rail car has come (`0x47BBC7`), the last fight, for which the program takes the first two minutes of track 14 instead of track 30 |
| 26 | [the menus](#the-menus) | 2 | `sfmshell`, `om4_9l`, `spshell`, `owcredit`, `smshell` | the one that the screen wants |
| 27 | a network game | `cd_track` | | that track, again and again. A mission file with a 0 at `0xF8C098` (`sound_use_special_id`) takes this row |

**A change** takes its time (`0x4B4A24`). Each piece lets some frames pass before it begins, from none to 127 (`+0x08`), and as many again each time that the wish for it has come and gone. In the last six of them three sounds tell that it will (`0x5D`, `0x71`, `0x72`), as they do when a piece on the disc has a second left. Then `0x4B380C` ends the one and begins the other.

**The disc** goes on without being heard while a file plays, so that its piece is somewhere in the middle when it comes back. After silence it begins anew. Its pieces do not end with their tracks: most are two minutes long and end as the table says. A thread (`0x4F8A98`) looks every half second whether the disc has stopped, and then has the piece begin again (`0x4B5C9C`), but for two that come only once. The program that GOG has put in the disc's place counts 30 tracks where the disc has 31, because it leaves out what is shorter than four seconds. When there is no player for a disc at all, a mission has no music, not even what comes from files (`0x52BC1D`).

**How loud** a piece is says the table as well, up to 127, and in a few missions that changes (`+0x0C`). The files are at `loud * fade * 48059 / 0x7EFF81` of 127 and the disc at `loud * fade * 30583 / 0x3F01` of 65,535, as the installation sets the options. The three sounds are as loud as the files before a change (`0x4B4B83`), and as loud as the disc before its end (`0x4B50F6`), whatever the options say of the others. In Jug01 and JUG02 it is 100 of 127 parts of that.

### The menus

The menus take row 26 as the program starts (`0x48E1AF`). Each screen writes the number of the piece that it wants (`0xF8C2D8`) and has the sounds made once (`0x4AE960`) before its own loop begins. A change is there at once, and the disc stops when a file plays.

| Piece | Screens |
| --- | --- |
| 1, `sfmshell` | the main menu (`0x4B705D`), the player's name, single missions (`0x4B873D`), the options (`0x4B8B47`) with those for the picture and the keys. The solo screen wants nothing, so it goes on there |
| 4, `spshell` | the briefing (`0x4BF61C`) and the debriefing (`0x4C12BE`) |
| 6, `smshell` | on the ship (`0x4C17A7`): the team, the armour (`0x4C2E36`), the weapons (`0x4C3BA6`) and the library; and all that is about network games (`0x46BA5C`) |
| 3, `om4_9l`, and 2, the disc | the sound options, to hear how loud the two are (`0x4BA014`, `0x4BA023`) |
| 0, silence | before a film |

Nobody asks for piece 5, `owcredit`.

### Ambience

One more file at a time goes round and round for what is all around him (`ambient_sound_tick`, `0x4B3BA0`). A row has up to three (`+0xC4`), and of those that have their reason now the first in this order is heard:

| | Missions | |
| --- | --- | --- |
| `queenamb` | Dead04 | once the last fight has begun |
| `ulysamb`, `hydrnamb`, `queenamb`, `phnxamb`, `gausamb` | RAG04, Jug01, JUG02, Dead01, Dead04 | always. Each dies away for 1,000 ticks and comes back in as many. RAG04's is the fan's, and ends with it (effect 9) |
| `cordamb` | Rag06, Dead02 | as long as there is no music |
| `junamb` | OASIS1, OASIS5 | in the jungle, softer at its edges and above it, and not under water |
| `tunelamb` | Anub04, ANUB05, rag02 | down in Anub04, the louder the deeper; in ANUB05 only above -19,000; low down at rag02's western end |
| `wndamb` | Anub01 | the wind, but not within 4,200 of one place. It dies away and comes back |
| `articamb` | Anub02, ANUB05, Rag01 | in Anub02 while two of its machines stand, in ANUB05 below -19,000, and in Rag01 always, dying away and coming back |
| `h20amb` | OASIS1, OASIS5, Anub04, ANUB05, Dead02, every network game | under water |

It is at `loud * fade * 65535 / 0x7EFF81` of 127, and a file with one side is heard straight ahead, 0.7 on each side.

### How loud, and from where

The program only tells its sound library, QSound's `QMIXER.DLL`, how loud a sound is, how near it is at its loudest, how fast it fades and where it is, in 2,400ths (`0x4D0BAC`), and how the listener is turned (`0x4D07E0`). The rows of the view go to the right, down and ahead, and the library gets the one ahead and, turned round, the one down. `python3 tools/emulate_mixer.py <game folder>` runs the library by itself and measures a tone that comes out of it. The addresses that begin with `0x1800` are the library's own.

- Straight ahead and as near as it says, a sound has 0.7 of its file on each side. For most sounds that is 159 300ths, which are 1,272 units in the game. Farther away it has `near / (near + fades * (distance - near))` of that.
- A voice is heard like that as well, straight ahead, wherever he looks (`0x4D32E0`). A file with two sides comes out as it is.
- Of a tone of 441 Hz that comes from the side or from behind:

  | Degrees to the right | 0 | 15 | 30 | 60 | 90 | 120 | 150 | 180 |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | on the left | 0.70 | 0.55 | 0.40 | 0.24 | 0.86 | 0.58 | 0.28 | 0.19 |
  | on the right | 0.70 | 0.85 | 0.90 | 1.00 | 1.00 | 0.75 | 0.47 | 0.21 |

**From which side** it comes is all that counts, in whole degrees, and not from how high (`0x180089B0`). A sound takes four ways, straight to each ear and to each through a filter, and a table says how much of it takes which (`0x1801B688`). The table has a place for every six degrees, `(degrees + 3) / 6`. That is rounded towards zero, so ahead of him is everything from eight degrees to the left to two to the right, and what comes from farther left is taken for something six degrees nearer to the front.

| Place, from ahead to the side | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| the ear on that side | 0.7 | 0.8 | 0.85 | 0.85 | 0.9 | 0.9 | 0.95 | 0.95 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| the other one | 0.7 | 0.65 | 0.6 | 0.55 | 0.5 | 0.4 | 0.3 | 0.2 | 0.1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| through its filter, when that is the right one | 0 | 0 | 0.000 | 0.001 | 0.001 | 0.003 | 0.005 | 0.011 | 0.031 | 0.142 | 0.261 | 0.465 | 0.623 | 0.747 | 0.898 | 1 |
| and when it is the left one | 0 | 0 | 0.000 | 0.001 | 0.001 | 0.003 | 0.006 | 0.011 | 0.031 | 0.145 | 0.280 | 0.465 | 0.623 | 0.747 | 0.869 | 1 |

From the side to behind him it goes round, three degrees `a` for each place: straight to the ear on that side and through the filter to the other one `cos a`, and the other way about `sin a`. Straight behind him all four are the same.

**The filter** turns a sound round and lets through what is between about 100 and 4,500 Hz, for each ear a little differently. So something behind him sounds hollow. Between 300 and 1,000 Hz what comes straight and what comes through the filter take more than half of it from each other, and at 600 Hz nine tenths, while below 150 Hz and above 1,500 Hz it is about as loud as ahead of him. The filter is made of four parts. Each makes `y = b0 x + b1 x' + b2 x" - a1 y' - a2 y"` of what comes in and of what it has made one frame ago and two, in 16,384ths for the first three (`0x1800DC50`) and in 8,192ths for the last one (`0x1800E290`), at the 22,050 frames a second that the game asks for (`0x4CF9F0`). There is one for each ear, and all sounds go through it together.

| | `b0` | `b1` | `b2` | `a1` | `a2` |
| --- | ---: | ---: | ---: | ---: | ---: |
| to the left ear | -6649 | | | -13357 | 7591 |
| | 6649 | | | -9240 | 12606 |
| | 6649 | | | -25862 | 11234 |
| to the right ear | -5898 | | | -17730 | 11341 |
| | 5898 | | | -10412 | 13627 |
| | 5898 | | | -27642 | 12627 |
| both, at the end | 7996 | -15993 | 7996 | -15988 | 7805 |

**When something changes**, a sound is as it should be after 728 frames, a thirtieth of a second, and until then goes there in a straight line. That is so for its side and for how loud it is.

- The library remembers where each sound is. In the first request of a frame the program tells it where he is and how he looks (`0x4D07E0`), and then everything that is heard turns with him, one that nobody asks for any more as well.
- A sound without a place begins where he is (`0x4D0B31`). When he goes on and nobody moves it, it stays behind.
- Just where he is there is no side, and the library goes by the signs of its zeros. So a sound there is behind him as long as he looks to the south-west (both x and y below zero) and not down, and else ahead.
- For the one sound with an end of its own, `0x77`, the program reckons itself how loud it is and does not tell the library how it fades (`0x4D0D09`). So it fades besides as the last sound did that had its channel.

### The port's own

- The mixer makes 44,100 frames a second, as many as the disc has and twice as many as the original. The filters are the library's all the same (`src/audio/ow_side_filter.c`): each has two halves that take turns.
- It reckons with fractions. The library has whole numbers, and what the last part of its filters leaves over each time adds a faint rumble to what it makes, most of it below 200 Hz and at most some hundreds of 32,768. A sound that moves changes with each frame, and not in steps of eight.
- The browser has no samples yet. It gets the requests as JSON and makes a tone of its own for each sort of sound.
- The browser has no music.
- The disc is the real one here, with 31 tracks, and files play without one as well.

**The check.** `tools/emulate_game.py` writes down what each update and each frame asks for (`s=` and `f=` in [traces.md](traces.md#5-recordings-made-under-emulation)), and the test `phase4_recordings` compares it in 169 small recordings: 830,811 requests, with 147 of the 164 sounds. Most of the others belong to the menus. Dead03's comets go by the last two random numbers of a frame, so they come at the right time and place only if the picture and the instruments have drawn as many as the original's. Since 29 December the 66 of the recording are compared as well. `tests/phase4/test_sounds.c` has each weapon's shot, the player's sounds and the voices in small levels, compares the tables with the program's own, the places in the levels too, and plays into the mixer without a device: how many of a sound there are at once, what goes on and what ends, who waits for whom, and what the music plays.

What the mixer makes of the requests is compared with the library itself. `tools/emulate_mixer.py --golden` has that play noise from sixty directions, and then for nine seconds up to three sounds at once that come and go, move, and get louder and softer, while whoever listens turns, looks up and down and walks about. `tests/phase3/test_audio_mixer.c` does the same with ours, at 22,050 frames a second, at twice and at four times as many. From one frame to the next it is within 12 of 32,768 of the library's, and within 260 while something moves.

The recordings say what each frame does with the music as well (`m=`), and there the test compares all of it. Not every mission gets to every piece while somebody plays it, so `tools/emulate_music.py` also has the program choose in frames that are made up: 9,150 for each of the 28 rows. Whatever the music goes by comes and goes in them, in every other scene it stays for a while now and then, and the last 150 go along the edges of all the places that matter. `tests/phase4/test_music.c` makes the same ones, and compares which piece each frame wants as well. Who counts for how much is compared for each class, in [whole squads](#whole-squads).

## Unit actors

A squad in the mission (`0xE8`-byte records at `0x530014`) gets its members when it is created. `mission_load_entities` (`0x483258`) calls `unit_create` (`0x412CC0`, ported to C as `ow_unit_create` in `src/hook/mission.c`) for each squad. That draws `rand() & 0x1F` into the squad's `+0xE0`. Then for each member it calls the factory below, the actor's slot `+0x14` with the squad and member index, and the weapon setup. So every member is a live actor in the table at `0x71B878` (count `0x71BC60`, at most 250) from the mission's load, and the members' setup draws come before the first tick, as do the weapon setup's (`uc_weapons` draws by type): a trace's state at tick 0 is the state after them. The generator can be stepped back (`seed = (seed - 0x3039) * 0xEEB9EB65`, the multiplier's inverse mod 2^32). So a port that makes the load's draws in the original's order can recover them from the tick-0 state. While a squad is not materialized, `0x411E78` moves it as one point. Once it is, the squad's position is its first live member's (`ow_units_update_tick` in `src/hook/mission.c`, which also recounts the live members into byte `+0x3B`), and `squad_materialize` (`0x41230C`) attaches the visuals. `unit_actor_create` (`0x452CAC`) makes the actors: EAX unit type, EDX the side (passed to `0x482550`), EBX the squad index (`+0x14C`), ECX a position (`+0x24`), and a stack pointer to three angles (`+0x30`). A compare tree on the type picks the class block, which allocates the object, runs a constructor and stores the vtable at `+0x3C`; the common tail sets the type (`+0x14A`), calls vtable `+0x10`, and fills hit points and armour with `unit_stats_init_by_type` (`0x452244`).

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

The Hydran ground classes tick through `0x448740`: it updates the sub-objects at `+0x178`–`+0x18C`, runs the base tick, and every fifth frame casts a world ray at the target (`+0x158`, within `0x7D00`) to set `+0x120` (in sight). It posts trigger event kind 1 with b 1 ("unit is threatened") when byte `+0x1A4` is set, when the target is within `0x280`, or when it is within `+0x164` and no more than `0x200` from the actor's heading. Their move slot is `hydran_move` (`0x4481A8`; the laborer's `0x444FBC` jumps there). Its 1,415 bytes keep the actor on the ground and tilted to it, but do not move it across the ground: that is the body's job, driven by the brain ([below](#hydran-brain-and-body)).

The tool also counts what the slots reach: from the 172 slot functions of the 28 vtables (the 26 the classes use and the Hydran and flyer bases), 590 functions are reachable through direct calls, and 394 of them (107,095 instruction bytes) are not marked reimplemented in the symbol map. Some of that is shared code (sound, particles, drawing helpers), and calls through sub-object vtables are not counted.

### The load's draws

These are the only `rand()` draws `mission_load_entities` makes. Through direct calls it reaches `rand()` only in `unit_create`. The only indirect calls it reaches are these: the factory's calls to the setup slot `+0x10` (at `0x452D66`) and, for types above `0x1C2`, to `+0x34` (at `0x452D93`); `unit_create`'s call to `+0x14` (at `0x4135CD`); `body_ctor`'s call through the body's vtable; and the allocator's handlers. The bind slots (`+0x14`, `+0x34`) make no draws. So the load's draws are, in `.MIS` order:

1. For each squad `unit_create` makes, the squad word `+0xE0` (the draw at `0x413401`), before anything else. A type of 0 or less gets the word and no members. The 65th squad is refused before its draw.
2. For each member, the class's setup (`+0x10`). Each setup is straight-line code, so its number of draws is fixed per class. The values land in the actor's `+0x1BC`–`+0x204` (rows in `symbols/outwars_gog_1.00.csv`).
3. For each member of a non-player squad of type 200 to 450, the weapon choices: 2 draws for types 200 and 250, and 3 or 4 for 300 to 450 (the first pick is a cascade of two).

| Setup draws | Types |
| ---: | --- |
| 0 | the marines (100 to 450, `0x49E3D4`), 1100 and 1240 (`0x453584`), 1270 (`0x446920`), 5040 to 5060 (`0x4A4A24`) |
| 1 | 1170 queen (`0x475960`; the value goes to the global `0x74852C`) |
| 6 | 1000 master, 1250 shredder |
| 7 | 1030 defender mortar, 1090 defender missile, 1140 rail car, 1190 spawn, 1200 Hydran dropship, 1300 Hydran strikecraft, 5012 dropship, 5028 strikecraft |
| 8 | 1040 flying berzerker, 1070 walking assassin, 1080 baby assassin, 1210 micro assassin, 1230 hopper, 1260 royal guard |
| 9 | 1020 laborer, 1060 flying assassin, 1150 and 1160 berzerkers |
| 11 | 1110 defender small |

The Hydran ground setups start with `hydran_setup`'s 2 draws, and the flyers with `flyer_setup`'s (`0x432C3C`) 4. The player's squad (the `.MIS` unit flagged `0x20`) is created only when the dword at `0xA0462C` is above 0, and its low byte is the squad's size. Its members are marines, so it costs only its squad word. In the recordings, the player's squad (unit 0) exists at tick 0 in exactly the traces of the four missions that list a squadmate (`Anub01`, both `ANUB03` traces, `oasis6` and `rag02`).

`tools/emulate_unit_load.py` runs this code of the original under emulation (Unicorn), with `rand()` replaced by the same generator on a seed it holds. Each class's setup, run as the factory calls it, makes the draws above. `mission_load_entities`, run on the `.MIS` with `0xA0462C` set to the number of squadmates, makes these draws:

| Mission | Draws | Squads | Actors |
| --- | ---: | ---: | ---: |
| `Mik01` | 641 | 27 | 77 |
| `Jug01` | 267 | 14 | 29 |
| `oasis6` | 326 | 20 | 39 |
| `rag02` | 470 | 40 | 57 |
| `ANUB05` | 142 | 9 | 17 |
| `Anub01` | 255 | 20 | 29 |
| `ANUB03` | 146 | 15 | 23 |

The port, `src/standalone/ow_unit_setup.c` (`ow_unit_load_draws`), makes the same draws in the same order. Under emulation, every class's drawn values match the port's on 40 seeds, and so do the weapon picks on 40 seeds per type. `tests/phase4/test_unit_setup.c` checks the port against tables printed by the tool (`c-golden`) and, with game data, the seven missions' counts. A trace that carries `rng_at_load` and `rng_after_load` checks the same thing against the live game: started from the first state, the load must end on the second. `tools/replay_traces.py` reports this for each trace (`load: N draws, rng match`), and `tests/phase4/test_unit_setup.c` checks it with game data. In all eight round 2 recordings the load ends on the recorded state.

### Materializing the members

The units update (`0x411E78`) starts with `units_lod_materialize` (`0x412760`). Its one focus point is the player actor's position (`0x472714`, `+0x24`) after the player's tick. It works in five steps:

1. Each squad's cooldown (i16 `+0x42`) counts down by the tick's dt, to no less than 0.
2. The squad's score is `|dx| + |dy| + (|dz| >> 2)` from its position (`+0x48`) to the nearest focus point, in 32-bit arithmetic. While the cooldown runs, a materialized squad's score is shifted right by 2 and an unmaterialized squad's left by 2.
3. A squad that is not the player's (byte `+0xA5`) and is inactive (`+0x40`) or has no one alive (signed byte `+0x3B` below 1) scores at least `0x2000000`. It stays a candidate.
4. The first nine squads are chosen. Each later squad that scores below the worst of the nine replaces it; the worst is the first of the highest.
5. Each materialized squad that is not chosen is dematerialized. Then each chosen, active, unmaterialized squad is materialized. Each pass goes in squad order, and both set the cooldown to `0x5A`.

So a dead squad keeps its place while fewer than nine others are candidates, and a chosen squad that has gone inactive stays materialized.

`squad_materialize` (`0x41230C`) gives every member, live or dead, the first free visual of the 48 at `0x533A14`:

- **Owner bytes.** A slot's owner byte (`0x533AD4`) holds the low byte of the member's actor index. The slot counts as free while that byte is negative as a signed byte (`0x412366`); the pool's setup (`0x411764`) writes `0xFF`.
- **Actor index.** It is the member's place in the table at `0x71B878`. The factory returns the count from before it adds the actor (`0x452D76`), and `unit_create` keeps member 0's index at `+0x3C` (`0x4135AF`). Only `unit_create` calls the factory, and the load empties the table before `mission_load_entities` runs (`0x4521B4`, called at `0x48C32D`).
- **From index 128 on**, a member's slot still reads free, so the next member takes the same visual. Dematerializing compares each byte sign-extended with the member's index (`0x412B0E`), so it never frees that slot. The recorded missions have at most 77 actors.
- **No free slot:** `squad_materialize` returns before it sets `+0x3F` and the cooldown, and the members before keep their visuals.
- **Placement.** Each live member is placed at the squad's position plus its formation offset (`formation_offset_world`, spacing `0x100`, by rank among the live members), with the squad's angles.
- **Angles.** Neither the attach (`0x453464`, `0x4824B0`) nor `squad_materialize` writes a visual's angles, so a visual keeps the angles its last owner left on it. `hydran_move` reads them for its first probe.

Dematerializing calls `unit_release_link` (`0x453490`) for each member, then sets to `0xFF` every owner byte that matches the member's index.

`src/standalone/ow_unit_actors.c` builds the members at load, at their spawn positions (`unit_spawn_pos`, `0x413E50`) and with the values their setups drew. It keeps the pool, and the selector's passes (`ow_units_core_lod9_select_ops`, `src/standalone/ow_units_core.c`) materialize and dematerialize the members. `tests/phase4/test_unit_actors.c` checks the selector against the recordings (with game data). It feeds the selector the original's own recorded positions: the squads where the last tick left them, and the player where this tick leaves it. A squad that shows dead and no longer materialized counts as killed before the selection. Fed that, the selector chooses as the original did on every unit-tick of the eight round 2 recordings (149,248) and of the first 15 December ones (149,383).

In the replay, members of a standing Hydran squad (first order Hold, Freeze or Fire On, or none) run `hydran_move` and the squad takes its first live member's position. The [19 December review](review-2026-12-19.md#original-recordings) records 46 of 46 squads matching throughout the standing check. Materialization agrees on all eight recordings. When the final member of rag02 unit 3 dies on tick 839, unit 4 gains a visual on that tick.

### Ground route orders

The mortar (`0x423910`), spawn (`0x48F310`) and hopper (`0x439540`) register Patrol & Evade (`0x47DB20`). Mortar and hopper also use the shared Search & Destroy route handler (`0x47E140`). The dispatch in `ow_ua_runs_rules` covers these routes. The active handler reads a member's own route step, heading, speeds and turn rate. Its first tick selects the order before the action starts. Turning states 7 and 8 can take precedence over state 0. These actors then use `hydran_actor_tick` (`0x448740`), including the existing ground follower and HP roll.

| Type | Tick | Steering width | Probe length | Range | Close range |
| --- | --- | ---: | ---: | ---: | ---: |
| 1030 | `0x423EA8` | 224 | 640 | 32000 | 22400 |
| 1190 | `0x48F7CC` | 96 | 960 | 3200 | 1600 |
| 1230 | `0x439AAC` | 128 | 960 | 25600 | 6400 |

All three start with remembered HP 25. A mortar draws again at `0x423F6E`, even without a target. It stores the low six bits at `+0x1F4` for the sound decision. The spawn draw at `0x48F924` requires an Attack order and does not run during Patrol & Evade. See `test_route_members` and the exact original comparisons in `tests/phase4/test_unit_actors.c`. The class-specific hunts and individual weapons are separate from these route handlers.

### Mortar hunt

Type 1030 selects a hunt at `0x4243E0`. For a close visible player, after the low-HP retreat check, `0x4244E6` compares the primary magazine (`+0x66`) with its capacity (`+0x64`). The loaded mortar starts with three rounds out of three. A partial clip selects kind 6. A full clip selects kind 3 with four random calls.

1. At `0x424518` the radius is `100 + 32 * (rand() % 20)`.
2. At `0x424581` and `0x4245BB` the two horizontal offsets each use a separate angle. Multiply the radius by the fixed-point cosine and divide by 1024, truncating toward zero. Keep the target's Z.
3. At `0x42460A` the stored wait is `(500 + rand() % 500) / dt`.

The action at `0x424690` faces the visible player in place for kind 3 and drives toward the saved point on loss of sight. The end test at `0x424EC8` ignores the stored wait for this kind. It checks for a change of target type, displacement of at least 1,650 from the saved target, arrival within 640 of the point without sight or an empty magazine. Kind 6 ends on a full magazine. The shared checks for a missing target, falling and low HP also apply.

Run `python3 -B tools/emulate_laborer_rules.py "$GOG/outwars.exe" --mortar-hunt` to reproduce the 42 reference calls in `tests/phase4/test_hy_rules.c`. The cases include partial magazines, retreat and the turn boundary in both directions. The rule inputs support different magazine values. The escort rifle now damages individual defenders. Mortar ammunition and reload feedback remain open. See [oasis6](review-2026-12-19.md#ground-routes) for the combat and retreat sequence.

### Flying assassin

Type 1060 setup (`0x4323F0`) writes 49 to the remembered health field at `+0x19C`. In four recordings its initial current and maximum HP are both 22. Its update (`0x432870`, vtable slot `+0x28`) calls `flyer_tick` (`0x433160`). For a live actor the calls are three rule lists (`+0x178/17C/180`), steering (`+0x188`), the behavior controller (`+0x184`, when `+0x14` is zero) and `actor_tick`. Then the signed HP check at `0x4331DB` proceeds as follows.

* A drop below the remembered value stores the new HP and draws once at `0x43320A`. It sets the byte at `+0x1A0` if the low ten bits are **below** 256 for a drop of 1 to 4, or **below** 896 for a drop of 5 or more.
* Equal or higher HP clears the byte without changing the remembered value. Dead actors skip this block.
* The next byte (`+0x1A1`) records current HP strictly below maximum HP shifted right by one. An unattached actor can draw separately at `0x433257`. Test the attached path with a visual for every member.

Run `python3 -B tools/emulate_flying_assassin.py "$GOG"` to check the boundaries, initial draws and lead positions. [The isolated results](review-2026-12-19.md#first-flyer-draw) include the first differences beyond the tested five ticks.

In ANUB03 the ten missile defenders (1090) share mortar setup and draw for sound at `0x423F6E` even with no target. At tick 2 unit 14 takes six route draws before unit 1's seven steering draws. Its rules, its steering and its hunts, and those of the other five that fly, are in [Those who fly](#those-who-fly).

### Sound range and defender mortars

The sound checks for walking assassins, flyers, laborers and mortars use the listener at `0xF8C2B8`, which is where [the camera](#the-players-camera) was in the frame before. It starts at zero. Squad targeting still uses the actor position. Of the camera's transforms both Q12 ones around the clamp affect rounding. Its angles, which turn the muzzles of the player's guns, are part of the body (`view`).

An external diagnostic synchronized input, clock and RNG to the first 899 frames of Mik01 on a private copy of the GOG executable. The instrumented game reproduced all 899 original `T` lines. The standalone calculated all 899 listener coordinates independently. At tick 159 the listener is `(24067, 24224, 3315)` while the player is at `(24293, 24692, 3178)`. This distinction changes the flyer sound timer, then the fourth mortar's turn. The laborer's hunt draw at `0x445DB4` on tick 520 belongs in slot 43 (zero based). It now moves `(+7, -13, -2)` on tick 521. None of the diagnostic data is an input to the standalone.

The defender mortar uses weapon 27. Its non-bouncing linear mover includes gravity. The first shell on Mik01 moves from `(42616, 35214, 5490)` on tick 133 to `(42476, 35365, 5474)` on tick 134 and detonates on tick 184. The explosion selects particle 2 or 3 at `0x4AB8EB` before splash. The renderer approximates the variants with two flash colors. The mortar sound roll at `0x423F6E` happens every update. On an audible zero roll, `0x42403A` and `0x424041` rearm the delay.

### Marine Hold and inherited facing

On Hold and Escort, `0x413FE0` scores individual actors using their positions. The motion contribution at `0x453D5B` uses the Manhattan displacement of the **visual** divided by the frame delta before scaling by 25 and capping at 400. The base is 200. The previous signature decays by the delta down to the new value. A weapon signal adds 300 (`0x453AF5`). The actor keeps its last signature and position while detached.

Mik01 unit 2 scans on tick 13. Under the observed member positions, the fourth laborer wins with score 396. A clear sight test at `0x49EA18` lets `0x4A09A4` aim on the following update. The visual keeps the pre-turn yaw. At tick 124 the first mortar in unit 7 inherits the slot after the marine's scripted death. The ground probe with yaw −1178 samples the slope near (42468, 35162), giving the recorded Z 5421 then 5396. The trace contains only squad positions, so the actor selection is a reconstruction checked against GOG routines and the resulting trajectory.

Stationary marine animation selection at `0x49E8D0` tests a fresh 600–1111 tick threshold even if the motion has ended. The ordinary stand and nine wait clips use the male motion lengths and delays for type 100. For the laborer's Fire On, `0x447F21` checks the previous sight result before the new staggered look. Mortar setup also registers the Fire On callbacks at `0x423E2F`.


### Player idle motion and the world floor

Run `python3 -B tools/emulate_player_posture.py "$GOG"` with Unicorn and pefile. The test verifies the GOG executable, sine table and `motion.ff`. It supplies frame counts from the two motion sets, zero root poses and no keyboard input. It calls `0x414E5C`, `0x416434` and `0x41580C`. It checks timing and selection only. The standalone uses the original frame counts for the one-shot slots. The body input gate uses resolved actions and mouse deltas. Raw device state and busy voice channels are outside this test.

The body starts on slot 24 with no delay. The incoming slot must be looping or finished (`0x415B0C`) for an idle variation. Airborne clearance strictly above 160 selects slot 11. In the opening Mik01 test the next update selects slot 22. Three calls at `0x41672D`, `0x416767` and `0x4168C9` return 5061, 25749 and 21980. The middle value adjusts the idle limit before the last call overwrites it with 647. The dry bubble roll then leaves `0x365612AC`. The grounded and clearance-160 controls stay on 24. At 7200 idle ticks variation 7 can use a fourth draw for the male voice.

For players, fall damage at `0x471C5C` precedes posture and the bubble test. Hits restart the 600-tick idle timer at `0x471DA6`. Player and actor impacts share the same free slots. A fall suppresses the spark after its position rolls. Scripted OWTR drivers inject merged actions without live keyboard activity. The device gate at `0x4CDC6C` leaves the timer running in this case. After the Mik01 landing on frame 260, the next posture rolls appear on frames 559 and 730. A live key press still resets the timer.

On the ground Hydran path, `0x4487C5` calls `actor_tick` after steering and before weapon and ground movement. `0x453CAB` compares incoming Z with the sixth world bound times 32. At or above the floor, movement continues. Below it a nonlethal bound clamps the body and visual. Mode 2 kills a member through `0x453EA0` except for classes 5 and 12. Flight uses a separate update. In Mik01 the second member of unit 27 starts ticks 54 and 55 at −3180 and −3436 in the standalone. The floor is −3200. The original squad HP drops from 16 to 8 on tick 55.

The isolated floor fixture in `tools/emulate_rifle_hits.py` uses a real two-member laborer squad, synthetic visual data and stubbed triangle collection. A free shatter slot (`0x4E4B08`) gives two sets of four fragment velocities. Each set shares the magnitudes of X and Y and draws four vertical speeds. The actor then checks lost HP at `0x4487F9`. The test checks the final seed with and without a model. The standalone tracks slot life and fragment motion for attached models. Other death effects and rendering are outside this check.

The flying assassin shares this fragment pool. On Mik01 tick 1229 the rifle takes the last HP of a member of squad 11. Squad HP goes from 45 to 44. The attached model uses 12 fragment draws (`0x4E4BC5`) before three hit effect draws (`0x45498A`) and three particle velocity draws (`0x433B89`). Omitting the fragments left only one impact roll for this seed. `test_flyer_death` checks the first fragment, effect allocation, order and detached control. The replay regression checks the simulation end seed `0x93fbf150`.

### Escort rifle and defender hits

The projectile ground sample at `0x438070` probes 320 below the projectile. A miss still runs the segment test at `0x4A8C4C`. On Mik01 tick 1111 the defender shell reaches `(33410, 70165, 4319)`. Ground height is 4317 in both builds. The original ray part at `0x135379C` centers the segment on `(33346, 70245, 4315)`. Its matrix at `0x1353850` has diagonal 4095. With a signed shift of 12, the first local probe `(64, -80, 4)` becomes `(63, -80, 3)`. The game reports object 1 at `(33409, 70165, 4318)`. Using 4096 instead gives a zero plane distance, misses the slope and delays the explosion until 1133. That changes the rifle choice and can leave unit 4 at 62 HP instead of 64 on tick 1148.

`0x477D12` computes the projected distance with `d0 · (d1 − d0)`, where each vector points from an endpoint to the visual. The code skips negative projections at `0x477D6D`. The test exercises both signs with both endpoints outside the sphere.

The marine weapon slot (`0x49EB14`) selects a weapon after checking sight, ammunition, burst delay and cooldown. The muzzle offset (`0x475628`) uses the previous yaw. The fire routine (`0x49F194`) draws spread before the direction and speed calculations at `0x4AC080` and `0x4AC123`. A projectile retains its squad and shooter identity.

For every attached member `0x477AA0` checks the end of a rifle segment first, then its start and then a projected distance. Inside half the radius a hit is guaranteed. In the outer region it casts a ray through the hierarchy. The standalone reads the radius from the root in `units.ff`, shares a collision scene between squads using the same model, and transforms the segment into the visual's local coordinates. This covers the oasis6 mortar hit on tick 112. The test uses the attached visual's position and rotation. In a suit it goes down the skeleton, whose joint 1 stands as the last wearer of the same suit left it (`0x4159AC`). `ow_ua_member_hits` lists the classes whose members the port hits one by one.

A ground hit rolls for a ricochet at `0x4A939B`. A world hit does so at `0x4A9846` for object 1 and IDs 4000–4499. Rifles 0 and 1 request sound `0x50` when the low four bits are 0 or 1. This runs before the escort chooses its next shot. On oasis6 an automatic round hits the ground at tick 49. Omitting its sound roll changes the next weapon decision and produces a false model hit at tick 65.

After the weapon update, both Escort and Hold run `0x49E708`. The idle threshold roll at `0x49E8D0` runs when the previous and current yaw agree and the displacement projected into the visual's basis has no horizontal component. At oasis6 tick 115 this leaves the mortar's retreat with probe heading −587 instead of 50. The following turn then matches the recorded X. These headings are standalone diagnostics. OWTR records the resulting positions.

The mortar callback (`0x4241A0`) reaches the shared hit routine (`0x448128`). Damage (`0x454900`, `0x4548DC`) accounts for armour and minimum damage, capped at the member's remaining HP. At `0x45498A` a hit can request zero to two particles. Each available slot consumes three velocity draws. The simulation tracks the 20 slots, gravity and lifetime for subsequent draws. The lift at `0x448166` then adds `64 + 32 * (rand() & 3)` for raw damage up to five or 160 for larger hits. The visual catches up during movement. This covers the Z change at the first oasis6 hit. [How squads end and come back](#how-squads-end-and-come-back) has the other classes and the deaths.

Run `python3 -B tools/emulate_rifle_hits.py "$GOG"` to reproduce the isolated GOG cases in `tests/phase4/test_unit_actors.c`. The fixture places a stationary shooter and target at synthetic coordinates, intercepts projectile insertion and stubs notifications. It checks the two firing modes, cooldown and stationary motion, 28 impact and sound cases, and three seeded defender hits independently of the full replay.

### Actor scans and primary weapons

`0x413FE0` scores live opponents in actor order. An actor retains its last position and radar signal when its visual is released. The squad moves independently while detached. Equal scores preserve the earlier candidate. The current actor gets a 20-point bonus and the scripted Attack target gets 200. The standalone uses the member scan in single-player levels. Multiplayer and simulations built without a level still use the tactical radar for squad selection.

The update calls the move slot at `0x453D47` before the weapon slot at `0x453D51`, the class's vtable `+0x24`. Each actor has two weapon slots (`+0x58` and `+0x90`; the weapon's id, `+0x0E` rounds, `+0x10` cooldown, `+0x18` recharge), and these functions fire them (the marines have [their own](#marines)):

| Slot | Types | Fires at | Takes its second weapon |
| --- | --- | --- | --- |
| `0x447EB4` | 1000, 1020, 1030, 1090, 1110, 1190, 1230, 1250, 1260 | what it sees (`+0x1D4`), or a destructible that hides it (`+0x1EA`) | one time in four, when the weapon in use (`+0x1E9`) cannot fire, for want of rounds, cooldown or range, and the other can; it then keeps that one |
| `0x41A0A8` | 1070, 1080, 1210 | what it sees | while the first has no rounds and the second has some |
| `0x44FC1C` | 1150, 1160 | what it sees | as the assassins |
| `0x432EA8` | 1040, 1060, 1200, 1300, 5028 | what it sees (`+0x1AC`) | by a draw each time |
| `0x4284DC` | 5012 | what it sees | has none |
| `0x453B08` | 1100, 1240 | straight ahead ([The turrets and the vehicles](#the-turrets-and-the-vehicles)) | by a draw each time, but has none |
| `0x4A4BE8` | 5040, 5050, 5060 | what is in its sight, by the vehicle's own look | the first of the two that is ready, in range and wins a draw |
| `0x47B5F0` | 1140 | its target | it has [six guns](#the-bosses) |
| `0x475C08`, `0x446B50` | 1170, 1270 | her target, while she is open | 1170 never, 1270 as well as the first |

The first five: all but the dropship's update both cooldowns (`0x475808`), then need hit points, a target, its facing flag (`+0x19C`, or `+0x198` on a flyer), sight and `+0x45` clear, and only then roll `rand() & 1`, before they look at the weapon and the range. The dropship's turret rolls nothing, ignores the facing and needs at least two hit points. A weapon is ready (`0x4753BC`) with rounds and no cooldown. Its range must be above the distance; a flyer also fires at exactly its range, and the turret compares a signed wrapping sum of squares with the squared range. The shot (`0x4539A0`) makes two spread draws, 6 bits of pitch and 7 of yaw. Weapons 22, 23, 25, 28, 33 and 34 then launch with the target to steer at (`0x475418`), the others without (`0x475628`). When the projectile pool is full the weapon keeps its round and its cooldown (`0x4757BF`), but the shot still adds 300 to the signal at `0x453AF5`.

`+0x1EA` comes from the look. When something hides the target, `hydran_actor_tick` sets it if that has a special id from 4000 to 4999, the destructibles, and clears it otherwise (`0x448A04`). So a laborer or a defender keeps shooting at the thing the player hides behind, and an assassin does not.

`unit_create` loads the slots with pairs of calls to `0x453608`. The first weapon of types 1040, 1090, 1150 and 1260 goes by the mission's ammunition type (`0x4137D9`, `0x413799`, `0x41383D`, `0x41387D`): 26, 23 or 25, with four, two and one rounds, the last two guided. The ANUB03 fixture covers all three for type 1090. DEAD03 gives them to its walking berzerkers, who had 26 in the port until 22 December. The dropship 5012 shares the mortar's branch but joins it at `0x41377A`, after the `mov ebx, 1Bh` that loads the mortar, so it gets the 0 that `0x4135D4` has just tested: a pulse rifle. The hook and the port both gave it the mortar until 21 December.

**The check.** `tools/emulate_laborer_rules.py --shots` creates an actor of each of eleven types with `unit_create`, calls its firing slot on 400 scenes of eight ticks with the weapons in random states, and records the draws, both slots, the signal, and what reaches the function that makes the projectile (`0x4AA084`, replaced by a stub). `test_class_shots` in `tests/phase4/test_hy_rules.c` gives the same records for all eleven, 5028 among them, and compares every class's two weapons. How the shots then fly: [Projectiles](#projectiles).

`0x4119C4` attacks one selected actor when at least one squad is detached. The minimum and raw damage rolls precede the member's damage callback. Its particle draws precede the shooter's cooldown. The flyer uses armour and particles without a ground defender's lift. The Python fixture supplies the target and entry seed, checks flyer HP and the shooter's final cooldown, and leaves notifications stubbed. The original recording contains squad totals, so it cannot identify the shooter or the selected member on its own.

### Projectiles

A shot is a record of `0x44` bytes in a pool of 90 at `0xF85454`. It borrows what it is drawn with and what moves it from smaller pools, and when one of those is full nothing is fired. The port has the flight in `src/standalone/ow_proj_core.c` and the pool, the contacts and the blasts in `ow_combat.c`.

**The weapon's row.** `player_set_field` (`0x4750EC`, from `0x4752E8` on) loads a weapon slot from the 40 rows at `0x529364`. The third field × 32 (slot `+0x1C`) is how near a shot must pass to touch somebody, and the fourth × 32 (`+0x1E`) is the radius of its blast: 96 and 224 for the frag grenade, 640 and 1600 for the timed mine. Weapons 12, 16, 19, 24, 29, 36, 37 and 39 touch from a distance but have no blast. Until 21 December the port took the first number for the blast and the second for the strength of a push. The original pushes nobody sideways: a hit that leaves 25 or more after armour sets the player's vertical speed to `0x230` and jolts the camera (`0x471F5E`).

**The launch.** `weapon_launch` (`0x475628`) turns the slot's muzzle offset by a matrix and adds the shooter's position. The shooter's velocity goes the same way, multiplied by the frame rate (`0x475753`), which his own movement (`0x42BBCC`) is not: a grenade thrown on the run keeps exactly his speed at 20 frames a second, and three times his speed at 60. `projectile_create` (`0x4AA084`) then makes the shots by the weapon:

| Weapons | What leaves |
| --- | --- |
| 0, 1, 16, 17, 20, 21, 24, 32, 35, 37, 39 | one straight shot along the launch angles; 36 is fired as 24 (`0x4756CD`) |
| 4, 30 | four, each turned by two more draws |
| 2, 10, 11, 18, 19, 31, 38 | one, `0x80` (11 degrees) above the launch angles, with gravity (1,152 a second squared) and the shooter's velocity |
| 27, 29 | the same, along the launch angles |
| 3, 5, 12, 13, 23, 25, 26, 28, 33, 34 | a missile at half its speed, which gains a third of it a second |
| 22 | four seekers |
| 6 to 9 | a mine that falls, with the shooter's velocity only |
| 14, 15 | nothing |

**The target.** The player launches 3, 12 and 13 at [his target](#the-players-target), the Hydrans and vehicles 22, 23, 25, 28, 33 and 34 (`0x453A29`), and the marines nothing: their missiles fly straight (`0x49F22D`). Such a missile turns toward the target at 300 to 540 of the 4,096 steps of a circle a second (`0x451770`), and 13 and 34 stray while they do. A seeker (`0x48FF48`) goes straight for it, and on top of that strays at three eighths of its speed along angles that turn and now and then change their spin. The shot's record points at the target's position, whatever becomes of the target. A decoy grenade (10) in the air takes over every guided missile and seeker within 9,600 units, for good: they now follow the grenade's record, and once it has ended they go on to where it was, or after the next shot that gets the record. When a Hydran prefers the player's squadmate (`0x47D9D7`), the squad's record keeps the index of the target before him, and the guided shots go after that one, often the player.

**An update** (`0x4A9888`). The missiles move first (`0x451A80`), then the mines (`0x451624`), then the seekers, each kind in the order of its own pool. Then, record by record, a straight or falling shot moves (`0x41E59C`), meets what is in its way (`0x4A8D28`) and loses the frame's 60ths of a second from its life. At the end of its life a shot with a blast goes off; the others vanish.

**What it meets.**

1. *Somebody* (`0x4A8E6D`). A shot passes through whoever fired it. A Hydran's or a vehicle's passes through everybody of the same type, and through nobody else. A marine's passes through the player and nobody else, so the player's own shots hit his squadmates, who [take it badly](#marines). On the network a player's shots pass through nobody. The proximity mines (7 and 8) spare everybody of their owner's side, vehicles too, in single player, Team War and CTF; they notice nobody in the first two seconds (until less than `0xD98` of their 3,601 ticks are left). The other two mines never notice anybody. The ball (19) can be caught by its thrower after two seconds. A contact puts the shot halfway to him. Without a blast it hurts him alone.
2. *The ground* (`0x438070`). Weapons 2, 10, 11, 19 and 31 bounce, with 0.8 of their speed sideways and 0.75 up, and go off once they would leave the ground at less than 1 a second; the ball never does. A mine lies still. The rest go off.
3. *The level* (`0x4A8C4C`). The decoy and the ball bounce off it, a mine stops, the rest go off. The search ends at the first solid volume around one of up to nine points between the two positions, and that volume's id decides which structure is hit.

The shot goes off where its last step took it, which can be under the ground or behind the wall it hit.

**The blast** (`0x4AB374`) does its full damage, whatever the distance, to everybody whose distance along each axis is within the radius plus his own size, if the level is not in the way. So the ground hides him from a shell that went off under it: none of the 45 mortar shells in the recordings hurts anybody. A Hydran's blast spares its own type. A human's spares nobody, himself included. A mine's rises by 32 units with everybody near enough, before the next one is tested. Weapons 11 and 29 also burst into eight bomblets (`0x4AD57C`), each with a small blast of its own.

**The bolt that pulls** is weapon 34, which only the queen of `jug03` has. It never goes off. When it meets something, or when its time is up, it comes back (`0x4A9AAC`, `0x4A9B96`), does no more harm on the way and lasts another 15 ticks at a time. Whomever it touches comes along, a squad's member or a player (`bolt_drag_victim`, `0x43883C`): in every update the bolt goes 12,800 units a second towards the place where it left, and then its own way as well, and takes him to where the first of the two has ended. Shots meet the player where his last update has left his figure, so this one does not always meet him again. Once the bolt is there he takes 20 damage, whatever his armour, and is free. It is heard everywhere when it gets hold of somebody (`0x4B`) and when it arrives with him (`0x0F`), with a cry each time if that is a player. In the port that is `shot_comes_back` (`src/standalone/ow_combat.c`).

**The player's shots** leave from the hands (slots 0 and 1), the shoulders (2 and 3) and the hips (4 and 5), by the offsets that `player_set_field` keeps for them. The hands and shoulders turn with the chase camera of the frame before, but for the guided missiles; those and the mines turn with the body. For other players in multiplayer the aim replaces the camera (`0x471992`). Swarm missiles leave one an update until five have gone (`0x4755EC`). A remote mine is laid by one press and set off by the next (`0x4AD4C0`).

**The check.** `tools/emulate_projectiles.py` launches every weapon in 16 scenes with random places, turns, speeds and frame times and flies it for 50 frames; fires up to nine random weapons before each frame until the pools are full; lets 4,000 shots choose among six others near them, alone and on the network; lands each weapon 48 times; and sets each off 24 times among eight bystanders. It does the same for the chase camera over 720 frames. For every one of the 38 missions it loads the level (without the ramps of its `.gpc` file), takes 400 steps near the squads, and asks the original for the ground below, what stands between the two ends, and whether somebody nearby would see a blast there. `tests/phase4/test_projectiles.c` repeats all of it and gets the same numbers, the generator's state after every frame included. How near is near enough for a model is not in these runs (`0x477AA0`; `tools/emulate_rifle_hits.py` has cases for it).

Two things came up there. The game computes in double precision (its runtime loads the control word `0x127F` at `0x5072B2`), while the emulator starts in single. And an angle of exactly −4096, or another negative full turn, makes `sin_cos` (`0x4C5440`) read the words on either side of its table. The one after it, which it takes for the cosine, holds the address of a font, so a seeker whose yaw came to that number would jump. The port takes the sine and cosine of a full turn there, and the tool puts the same cosine behind the table.

**Not ported:** the clouds, lights and trails of the explosions, which the renderer approximates. One contact is an approximation: a player in another suit than the mission's, as there can be in a network game, is hit by his size and not by his model.

### The player's keys and mouse

**What does what** stands in a table at `0x527CAC`: 74 rows of five bytes, each with an action, a key, what the mouse does, what a stick does, and a second key. The game goes by copies of it, `0x1355BC4` with two keys for each action and `0x1355DC8` for the mouse. Its menu changes those, and the registry keeps them. Of the mouse it knows seven things: to the right, to the left, towards him, away from him, and three buttons. `player_body_control_tick` (`0x428B0C` to `0x428C1C`) and `player_local_actions_tick` ask for one action after the other. The mouse counts before a stick there, and a stick before a key.

| Actions | What he does | Keys | Mouse |
| --- | --- | --- | --- |
| `0x22`, `0x23` | on foot: forward, back | Up, Down; keypad 8, 2 | |
| `0x24`, `0x25` | on foot: turn left, right | Left, Right; keypad 4, 6 | to that side |
| `0x26`, `0x27` | on foot: step to the left, right | End, Page Down; keypad 1, 3 | |
| `0x28`, `0x29` | on his wings: nose down, up | Up, Down; keypad 8, 2 | away from him, towards him |
| `0x2A`, `0x2B` | on his wings: bank left, right | Left, Right; keypad 4, 6 | to that side |
| `0x2C`, `0x2D` | on his wings: roll left, right | End, Page Down; keypad 1, 3 | |
| `0x2E` | jump, and the jets | Space; keypad 5 | right button |
| `0x2F` | walk and not run | either Shift | |
| `0x30` | [the wings](#the-players-wings) | G | |
| `0x31` | fire | either Ctrl | left button |
| `0x32`, `0x33` | the next weapon, the one before | . and Delete; , and Insert | middle button; none |
| `0x34` to `0x39` | take one of the six weapons | 1 to 6 | |
| `0x3A` to `0x3F` | fire one of them | 7, 8, 9, 0, -, = | |
| `0x40`, `0x41` | [a target](#the-players-target), and none | Enter, Backspace; keypad Enter, * | |
| `0x42` to `0x45` | aim up, down, left, right | W, S, A, D | away from him, towards him, left, right |
| `0x46` | aim straight ahead | E | |
| `0x47` | only aim, as long as it is down | Tab | |
| `0x48` | only aim, until it is pressed again | Caps Lock | |
| `0x5B` | [the commands](#the-players-commands) to his squad | C | |
| `0x61` | turn round | / | |

The next section has the keys for the views. The rest of the 74 are for the display, the chat, the camera and the menu of the commands.

**How far the mouse has gone** since the last update is multiplied by 0.2 and by a speed, and what comes after the point is lost (`0x51001C`, `0x510058`). There is one speed for sideways (`0x1356178`) and one for up and down (`0x135617C`). The slider goes from 1 to 10 and stands at 5, which leaves the number as it is. Each direction has a byte (`0x1355EC8`), and whoever reads it empties it (`0x4F3C7C`), so what has turned him does not move his aim as well. A byte is taken for a number up to 127. More than that turns him by something else: 300 counts are 44.

**On foot** (`0x42D930`) each count turns him by two 4096ths at once, and what a key has set turning stops. One count alone turns nobody (`0x42A408`). He leans to that side by a degree for each count: up to 42 when he runs, up to 85 in the air, and not at all when he walks or stands or when one sees with his eyes.

**On his wings** (`0x42BF94`) it is one 4096th for each count, and up to a third less the faster he flies. He banks up to 85°. Up and down the mouse moves his nose by one for each count (`0x429460`, `0x429551`), and one alone does nothing there either (`0x429457`). Upside down he turns over again when the mouse goes away from him, but not for 50 counts or less (`0x429208`).

**Where he aims** can lie away from where he looks, by up to 1,000 4096ths to each side (`0x46F2C5` to `0x46F658`; player `+0x560` is down, `+0x568` to the right). On foot nobody else has read how far the mouse has gone up or down, so that moves his aim without any key. The keys do it by 8 in each 60th of a second (`0x47119B`). While he only aims, the mouse does nothing else. His shots go there and the camera looks there. Death changes nothing about it, and neither does the next life (`0x4732C0`). Who looks around like that does not get bored, though one whom the mouse turns does (`0x42B61B`). How far it went last stays where it was written (`0x428A64`), so somebody who stops aiming while the mouse still moves never gets bored after that.

**A weapon by its number.** Of the keys that take one the first that is down counts (`0x46EBAB`), as long as neither of those for the next one and the one before is. An empty weapon can be taken too. Where he has none it clicks. The keys that fire one do so whatever he has in his hand.

**Turning round** (`0x42A9A5`) happens at once. For 100 ticks his feet do it too, he cannot do it again, and the camera follows him more slowly (`+0x388` is 6, and `+0x38C` is 2).

**How long a frame lasts.** At its end `mission_run` waits until 1,000,000, divided by the microseconds since it has begun, is 30 or less (`0x47AB22`; the 30 is at `0x5299C8`, and nothing changes it). In whole numbers that is 32,259 microseconds at least, 31 frames in a second. `frame_clock_update` (`0x4CC38C`) then takes the time since it was called last, and the next update goes on by that.

**In the port** `ow_sim_resolve_actions` has the table and `ow_body_control_tick` the rest. The desktop, the browser and Android read the mouse, its buttons and a pad in the same way (`ow_game_move_mouse`, `ow_game_press_mouse`, `ow_game_read_gamepad`), and their frames last as long as the original's (`src/standalone/ow_frame_timer.h`), as closely as a browser's pictures allow. This is not as there, and meant so:

- W, A, S and D walk, as everybody is used to today, and with his wings out they dive, pull up and bank. A line on the page for the controls has them aim.
- What is left after the point waits for the next update, and so does a count alone that would do nothing. A slow hand turns him too.
- More than 127 counts turn him as far as they say, up to half a turn.
- A wheel changes his weapon by one for each notch. The original does not know any.
- X sets off the remote mine.

**Not ported:** the routines for a stick (`0x42DAD4`, `0x42C108`, `0x42CA2C`, `0x42CFE4`), which turns him the faster the further it is moved. A pad's left stick does what W, A, S and D do and the right one what the mouse does. The keys cannot be changed. And the picture does not show yet where he aims: in the original his upper body turns that way (`0x474640`).

**The check.** The tool below moves the mouse and presses all of these keys in the original, and the port does the same with them in every mission ([Whole missions](#whole-missions)). `tests/phase4/test_controls.c` reads the table out of the original's program, if it is there, and asks the port for each key. It also goes the whole way from SDL, with a window that nobody sees: the pointer, clicks, the wheel, keys and a pad, in the menus and in a mission. What a single count, a turn or an aim does is in `tests/phase4/test_player.c`, which needs none of the game's files.

### The player's camera

`camera_tick` (`0x4A690C`) moves the camera at the end of every update, for whoever sits at the computer. It is a part of his body, with the view at byte `+3`, its place at `+0x364` and its turn at `+0x35C`. It goes by the place where his body is at that moment (`+0x254`), but by the way he aims (`+0x268`), which only his own update sets (`0x46F625`). So when somebody [takes him along](#the-walking-assassin) it is an update behind with the turn.

| View | Key | Where the camera wants to be |
| --- | --- | --- |
| `0x0A`, first person | F5 | 96 above his middle, turned as he aims |
| `0x0B`, near | F6 | 480 behind him and 160 above, or 64 when it looks more than 75° up or down |
| `0x0C`, far | F7 | 768 behind and 256 above, or 32 from 60° on |
| `0x0D`, helicopter | F8 | 3,200 behind and 960 above; it looks 15° over him |
| `0x0E`, drop camera | F9 | where it is; it looks 5° over him |
| `0x0F`, close | none | 320 behind and 128 above, or 32 from 75° on |

The names and the keys are those of the reference card. F3 goes on to the next view and F4 back to the one before, and both stop at the ends. All seven (actions `0x49` to `0x4F`) have one latch (`0x434022`, `0x527C3C`), so none counts while another is held. The dead have no keys, and leave the first person (`0x434007`). View `0x10` is for watching others in a network game and for the cheat that flies with a missile.

**A life begins** with the near view and with the camera at his own place (`0x472CBE`, `0x4734CC`, `0x42EB18`), so in the first second it draws back out of him. Nothing of his inside shows, because faces that look away are not drawn ([What the original draws](renderer.md#what-the-original-draws)).

**From behind.** The place turns with his aim, and in a twentieth of a second the camera covers a part of the way to it: 40 percent, one more in seven of eight updates and 90 in the end, but 26 near a wall or while he is on the wings, and 2 when he is dead. Up and down it is 26, 18 in the close view and 2 for the dead. In the near view it never falls back further than 480. It looks where he aims, 1° lower, or 2° in the far view. In the air, 320 above the ground and more, it leans half as much as he does, and as much as he does while he rolls or flips. In a quick turn it looks at him. When he dies it goes to the far place, or 1,920 behind and 320 above him when he was on the wings, and looks at him too.

**Walls** (`camera_wall_clip`, `0x4A8458`). A look goes from him to the place that the camera wants, through the level only. When something is in between it wants to be 96 in front of that, but at least 128 behind him, and as long as he stands not lower than 96 above him.

**Places.** In a volume with the id `0x1645`, two in `Anub04` and one in `ANUB05`, he has the close view, unless he looks from his own eyes, and when he comes out the view that he had before (`0x42FB3B`, `0x430243`). In the level that is called `anub05` such a place also changes how far the fog and the picture reach: 300 and 400 meters in there, 150 and 200 once he is in water or acid, 300 and 400 when he leaves that, and 1,400 and 1,500 outside, where the mission itself says 1,000 for both. The level of detail does not shorten these. The player of `ANUB05` begins in such a place.

**The picture** (`hud_prepare_inner`, `0x442030`, with `view_setup_4e1498`) takes in 70° from the left to the right. While the panel is shown only the upper 101/120 of the screen belongs to it, so its middle lies above the screen's.

**The crosshair.** `player_camera_update` (`0x474CC0`) projects a point 32,000 ahead of him along his aim, and `hud_reticle` (`0x4ADB58`) draws four strokes around it, each from a 60th to a 120th of the picture's height away, in every view (`0x47AA95`, `0x47AB00`). One that would not be whole in the picture is left out (`0x4ADDCC`). The camera follows his turns a little late, and so the crosshair runs ahead of the middle.

**The ear.** Sounds are heard from the camera, as it is turned (`0x4D07E0`). After drawing, `sound_frame` (`0x4AE960`) copies its place to the listener (`0xF8C2B8`), and the actors of the next update [go by that](#sound-range-and-defender-mortars).

**From his own eyes** he is not drawn (`0x470664`), and he does not lean when he turns by the keys (`0x42DDEC`).

**In the port** the picture, the display and the ear have this one camera (`ow_body_camera` in `src/standalone/ow_body_core.h`, `ow_sim_camera`, `src/standalone/ow_camera.h`). On a wide screen the enhanced mode shows more to the sides. An action for touch screens and agents goes round the five views that have a key.

**The check.** `tools/emulate_camera.py` runs `camera_tick` for 3,600 updates in the open, on foot and on the wings, with the views changing, quick turns, hits, somebody else who turns him, and a death in it, and for 600 more in the level of each of the 38 missions, through walls and all. It also runs what changes the view, for 6,000 updates of a player who presses the keys and goes through places at random. `tests/phase4/test_camera.c` gets the same everywhere.

**Not ported:** the keys that turn the camera about him (`0x50` to `0x55`), watching others (`0x63` and `0x64`), and the missile's view.

### The player's wings

The key for the wings (action `0x30`, G on the reference card; `0x43448B` to `0x434722`) does something only in a mission that begins on them, with "Glider Wing" as its start (`0xA026D4`). Those are ANUB03, DEAD03, JUG02, jug03, rag05 and the multiplayer mission anub3m, and there every suit has wings. In a network game the host decides in his dialog (`0x71BE7C`, from `0x46619E`), where the port goes by the mission. They open at any time. They do not fold while he is upside down, rolls, flips or looks more than 70° (`0x320`) up or down. How far they are open (`+0x5E`) goes up to 8, by one at the end of each update, and down again when he has folded them (`0x4713F1`); a mission begins with 6 (`0x472D14`). While they are open the camera's near place is 32 higher and its far one 64. `tools/emulate_camera.py` presses this key as well.

### The player's target

A part of `player_local_actions_tick` (`0x46F6AD` to `0x46FBB0`), which runs only for whoever sits at the computer, keeps his target or finds him another. It does so twice in an update, before and after the camera moves (`0x474CC0`). The record is at player `+0x45EC`, and `0x44F1F4` sets it up: the side that is spared, the range in units of 32 (`+6`, always 2,000), whether there is a target (`+8`), his place in the list of actors (`+0xA`), the actor (`+0xC`) and his position (`+0x10`).

1. *Who shows.* Somebody can be a target as far away as he shows: his signature (`+0x12`) times 32, times the mission's percentage (`0x748508`, from world `+0x3BC8`). With the sensor pickup it is 50 times his signature more. (The radar goes by the same percentage, and shows a player with the pickup everybody.)
2. *Keeping him* (`target_validate`, `0x44F21C`). He lives and is on the map, shows and is within the range, both measured along the longest axis here, and nothing of the level is in between. The look goes 480 units above a turret (1100).
3. *By itself* (`auto_target_scan`, `0x436554`). Of everybody on another side who shows, and who is at least eight times as far ahead as he is from the middle of the view (across and up together), the one nearest to the middle. If the level hides that one there is no target, whoever else is there.
4. *With the key* (action `0x40`, `0x436390`): whoever is nearest to the middle, however far to the side, as long as he is ahead. Such a target stays until he is lost or the other key (`0x41`) lets him go; the byte `+0x460B` tells the two kinds apart. Sound `0x47` is heard when it takes hold of somebody and `0x66` when he is gone. The game's reference card has Enter and Backspace for them.

A dead player finds nobody new. The spared side is 0 in single player, even when his squad has turned on him, and in a network game his team. Where each plays for himself it is 0 too, and the others count as side 1; in Assassin and Smear the Cyborg (`net_mode` 1 and 2) everybody has side 0, and only the key finds another player.

**What comes of it.** The guided missiles fly at him, and the squad [attacks him](#the-players-commands) when it is told to. The reticle is red while he is within 0.95 of the range of the weapon in use (`0x46FB51`, `reticle_state_set`), and green otherwise. One chosen with the key has a marker (`hud_marker_add`).

**In the port** (`src/standalone/ow_target_lock.c`) every player's target is worked out this way, since the simulation launches everybody's missiles; in the original each computer knows only its own player's. A unit of a class that the original does not know can be a target as a whole.

**The check.** `tools/emulate_target_lock.py` runs that part of the original in 1,000 scenes of 20 updates, with up to twelve actors, most of them near the middle of the view, some just where they stop to show or at the end of the range, who come, go and move, as the player does. `tests/phase4/test_target_lock.c` gets the same 20,000 records: the target, whether it is by the key, whether the weapon reaches him, the sounds, and what is asked of the level.

### The player's update

**Where it stands in the whole.** `mission_sim_tick` (`0x433F70`) is one update of everything: the pickups that come back (`0x46E01C`), the shots and the fires (`0x4A9888`), the doors (`0x4235A0`), the machine (`0x427D84`), the players (`0x47117C`), the script (`0x4843FC`), the squads (`0x411E78`) and last the towers (`0x426C94`, `0x427324`). So whoever is shot dead no longer stands in the player's way in that same update, and a squad looks for a player who has moved already. Explosions (`0x433BE8`) and fragments (`0x4E409C`) age only after that, with the picture.

`player_sim_tick` (`0x47117C`) goes through this, in this order: what his pickups still have left; his body (`0x428980`), which takes the keys, moves him, and then meets the [places](#places) and the walls; his motion; how clearly he shows; the edge of the map (`0x470EA4`); [what lies in reach](#pickups); the script's areas; and his hands (`player_local_actions_tick`, `0x46E974`): the keys for his weapons, [his target](#the-players-target), the trigger, a [fire](#fires), and his last words. At the end his signature sinks and an anti-jump rocket burns his fuel (`0x471720`).

**Pairs of keys.** What reads a pair of opposite keys takes both of them, but is called once for each that is down: `0x42C314` and `0x42DD84` for turning, `0x42CAE4` for the nose, `0x42D094` for rolling. So left and right all but cancel each other out, and with up and down together the nose goes up twice as fast.

**Weapon keys.** The key for the next weapon and the one for the weapon before share a latch (`+0x55E`): both must be up before either works again. They pass over what is spent (`0x4753F0`), though never over the first weapon. There are [others](#the-players-keys-and-mouse) that take or fire a certain one. An empty weapon clicks (`0x7A`). A swarm launcher goes on until five have left (`+0x460A`), even when he dies in between.

**His motions.** `0x416434` picks one and `0x41580C` moves it on, by 8 a tick, 11 while he goes sideways and half of that in water. Whoever dies in the air (14) goes over to 15 within 96 units of the ground.

**How clearly he shows** (`0x4713FC`) goes by his speed as well: at least 12, and 100 more when he moves at all, 50 from half his running speed on, 50 at all of it, 50 at one and a half times and 100 at twice as much. It sinks by a point a tick.

**The first step.** A mission's first update has no time: 0 microseconds, two ticks, and a frame rate of 20. He begins with the mission's own angles, 0 to 4,095, where everything else goes from -2,048 to 2,047, and with (0, 0, 0) for the place where he was before (`+0x278`).

**Ramps** (`terrain_height_at`, `0x4EBFB4`). A ramp of the `.gpc` file counts when it is at most 160 above a place. One that is higher counts too if it is lower where another step like the last one would lead, or if the ramp that the last query found is. For that a query remembers its last two places and the last ramp. The player has a query of his own (body `+0x398`), but the squads, the shots and all that falls share one (`0x657278`), so what a shot meets can depend on who has asked before it.

**Leftovers.** Two things in `player_physics_collide` read what something else has left. The push out of a narrow place (`0x6488DC`) is never set back to 0, so it goes on in the next one. And with his wings out and something under him (`0x43134A`), the normal at the front probe tips his nose, whether that probe has met anything or not. If it has not, the number is what the last shot of the same update has left on the stack. Every shot looks for the ground below it (`0x438070`) and then along its way (`0x4A8C4C`). These two run 84 bytes apart, so the first leaves a cell of the terrain there, how steep it is and its distance (`0x50EFAB`), and the second how far its last point is from one side of a solid (`0x4E8801`). A mine that lies on a slope goes on doing so in every update. The port keeps both.

In a network game the calls of Windows that read and send the messages use that stack after the shots, so nothing is left of those. But after each other player comes the ray for [his name](network-games.md#an-update) (`0x47247C`, `0x441340`), and the next player reads what this one leaves: how far the middle of the last group of the level that it looked into is from where it began, along x (`0x4C8637`), or how far its end lies over the second triangle of the last cell of terrain (`0x4CB67A`), as the bits of a float. After the one who sits there himself it is what his look for a target leaves. The ray to the one whom he has (`0x44F37D`) leaves an address, and the ray to somebody whom he has just found by himself (`0x4366F3`) the square of the distance to the last thing with [levels of detail](data-files.md) on its way (`0x4C9E4D`), if it has come to one. Only the sign matters, for more than 113 has the nose go one way and less than -113 the other.

### Hits and death

**A hit** (`player_take_hit`, `0x471C5C`) costs what his armour leaves of it, but at least the weapon's minimum, and wears the armour off by a fifth of it. In water both are a third less, and the minimum one more. From 25 points on it throws him up, and he cries out if he still lives (`0x31`, a woman `0x30`), as he does after every fall. His hit points go below 0 and stay there; only the gauges stop at 0. Nothing hurts the dead any more.

**A crash.** With his wings out, a wall that he meets head on costs him 20 points and the wings (`0x4314C1`): they burst, he cries out, and the camera comes down to its height for people on foot. If they had stalled, the next ones that he opens begin in a stall.

**His death** (`0x472047`) depends on where he is:

- On the ground he takes one of six motions, 15 to 20, by a draw; 16 if the hit was a heavy one, 20 in water. For 18 four more numbers are drawn, for something that flies off him.
- In the air it is motion 14. With his wings out (`0x42F494`) he tumbles on, or in 10,000 cases of 32,768 he stops, is gone from the picture until the next update, and then flies straight on, dead, until he hits something. He was to break into pieces there, but the piece is a node with the id 110 (`+0x108`, set at `0x420C5F`), and none of the game's files has one.
- In a [chasm](#places) he is gone. Shots still meet him where he was (`0x477B17`), as they meet any dead player.

He is heard (`0x4E`) and bursts only when he is not in water.

**His last words.** Half of those who die by a hit cry out at once: `0x33`, or `0x2F` more than 96 units above the ground, and a woman `0x32` or `0x2E`. The others say something ten ticks later, one of the voices `0x1B` to `0x1E`. Whoever falls out of the world does one or the other as he does so. The mission is over 500 ticks after a death, 180 ticks after such a fall, and 600 after he has left the map, if he does not come back.

### Fires

Napalm (weapon 18) leaves a fire where it goes off (`0x4AB4BD`, `0x433814`). There is room for 16, 0x20 bytes each at `0x64A60C`. One reaches 480 units and burns for 20 seconds (`burn_pool_tick`, `0x433874`), and when all 16 burn, the next grenade lights none. `burn_zone_check` (`0x433A14`) is asked in every update:

- by the player, alive or dead (`0x4706C6`). He loses a point, whatever his armour, and every other time three numbers are drawn for a flame. In a network game it counts for whoever threw the grenade;
- by every other actor who lives, at the end of `actor_tick` (`0x453E16`): three numbers for a flame, and a hit of 1 that no armour stops. What his class does after that, such as to look whether he has lost any points, comes later.

### Pickups

At the end of his update the player, alive or dead, takes the first pickup that is near enough, 96 units and 32 for each unit of its range (`0x4715A7`, `0x46E2B0`), and no other. If he has no use for that one he is told so (string 28404), and whatever lies beside it has to wait. As long as the first pickup of the mission is hidden he finds none at all, because `0x46E2E2` always looks at that one's byte.

`player_give_item` (`0x473B9C`) gives half of the most in health or armour. Ammunition fills up the one weapon that it fits, by the table at `0x4739B0`; if there are several that are not full, the first two get half of what they hold. A script that issues supplies gives them to every player the same way.

In a network game one of those that are gone comes back every 20 seconds or so (`powerup_respawn_tick`, `0x46E01C`), if [the host's rules](network-games.md#who-dies-comes-back) have it. In a mission for one none ever does (`0x4357EC`).

### Marines

The eight marine types (100 to 450) share one class (vtable `0x526268`, setup `0x49E3D4`): the player's squadmates and the 15 marine squads of the campaign. It has none of the Hydrans' rules, brain or steering. `marine_tick` (`0x49EEC8`) carries out the squad's order itself and then runs the common actor tick (`0x453C1C`) with its own slots for sight (`0x49EA18`), movement (`0x49EE1C`) and weapons (`0x49EB14`). The port has all of it in `src/standalone/ow_marine.c`.

**Who they are.** When a single-player mission lists squadmates, the load makes a squad of the player's unit, with order 9, Escort, about that unit (`0x48435E`), and sets its `+0xA5`: this is how everything else knows the player's squad. The squad is created with type 100, but each member has his type, his motions and his model from the player's roster (28 bytes each from `0xA04634`; the player comes first): the id, the sex, the suit, five weapons and, at `+0x14`, the hit points. The suit is the mission's, and ids 2 and 4 are women (`0x48B67E`). `0x4122A8` makes the type of the two, and in the heaviest suit everybody counts as a man. All have 50 hit points, and armour 2, 2, 3, 3 or 4 by the suit. A script can add a squad to the player's (`unit_join_player`, `0x4146A0`): it sets that squad's `+0xA5` and writes 4 to `0xA04650`, the first squadmate's id, so whoever joins is La Diabla. Only Rag01 does so.

A squad of the campaign gets the pulse rifle and the automatic rifle. From type 200 on it draws the second and the others ([the load's draws](#the-loads-draws)). [Escort weapons](#escort-weapons-and-target-lifetime) has the squadmates' slots.

**A tick.** After the timers and, for the player's squad, the remarks:

1. *The order* (`0x49F644`) gives a goal and says whether he may fire. Without leave he looks where he goes, otherwise at whom he sees.

| Order | Goal | Fires |
| --- | --- | --- |
| 0 Patrol & Evade | the nav point of the squad's step | no |
| 1 Patrol & Defend | the same. Once somebody is in sight they take turns of 45 to 74 ticks: whoever's turn it is stops (`0xF852AC`), and so does whoever has arrived | those who stop |
| 2 Search & Destroy | the same | yes |
| 3 Attack | the unit or point it names, to within 960 units | yes |
| 4 Defend | 1,600 units from what he defends, on the side of whom he sees | yes |
| 5 Hold | a nav point, or where he is | yes |
| 6 Freeze, 7 Exit | where he is | no |
| 8 Hide Behind | 1,600 units beyond the thing, seen from whom he sees | no |
| 9 Escort | in the player's squad his place in its formation, 640 units apart, which the player leads, turned with him and at his height (`0x49F378`); in any other the squad it names | yes |
| 10 Fire On | where he is | at the point |
| 11 Hunt | the squad's target, to within 960 units | yes |
| 12 Flee | 4,095 units away from it | no |

   When there is nobody and nothing the order could be about, the player's squad goes back to Escort (`0x486364` resets the order of `0xA026DC`), and any other stays where it is.

2. *The way* (`0x4A05E8`). He goes straight on when nothing hides the goal from a point 96 above him and, on foot, when there is ground 320 units ahead or at the goal (`0x4A08B0`). Otherwise he follows the detour he has found, up to 160 units from its end. Without one he stands and tries one direction a tick (`0x4A04B8`), 10 degrees (`0x71`) further to either side each time, up to 90, and then again half as far.
3. *The heading* (`0x4A09A4`), then the distance to the others: within 64,000 units of the player he makes way for comrades nearer than 160 units (`0x4A0A2C`).
4. *Sight*: a ray to the squad's target, from 96 above him.
5. *The step* (`0x4A0CE4`): 19 units a tick forwards and 9 any other way, three times that with the jet, 32 and 16 in a glider, or 48 and 9 when the mission began in the air. A quarter of the new step is mixed with three quarters of the last. On foot and with the jet he turns by up to 24 of the circle's 4,096 steps a tick, after he has moved. A glider turns by its roll, before.
6. *The ground* (`0x4A170C`, `0x4A1620`, `0x4A19C0`). He takes to the jet when his next place has no ground within reach or he is more than 480 units above it, and walks again below that. Only the player's squad, and only in a mission that began in the air, spreads its gliders where there is no ground at all. Marines have no fuel.
7. *The weapons* (`0x49EB14`). One roll in four ends it, unless the automatic rifle is in use. The first of the four slots that is ready, has the target within seven eighths of its range and wins a roll comes into use. He fires with the target within three or four fifths of the range and no more than 256 steps to the side, and then draws his next wait from the weapon's `ttl`. Only the player's squad heeds his order to cease fire (`0xA026E8`), and no marine ever looks at a unit's "unarmed" flag.
8. *The motion* (`0x49E708`), which draws for the idle gestures.

**Steps without a divisor.** `marine_steer` divides a step by a quotient that it computes only for a step longer than allowed. For a shorter one it finds whatever the register or the stack holds:

| | Forwards | Any other way |
| --- | --- | --- |
| On foot | 0 | with nobody to look for, the timer `+0x4B0` (0 or `0x10` in a tick with a remark); with the target hidden, 0; with it in sight, an address |
| Jet | the frame's ticks | an address. With nobody to look for, what `[esp+0x100]` holds at `0x4A1124`: an address if the point query at the beginning of his tick (`0x4E32A0`) met a node of kind 5, else what the one before him has left (below) |
| Glider | 1 with the target hidden, else an address | his x |

0 leaves the step as it is, and an address is so much longer than any step that nothing is left of it. The original's code on real levels (Mik01, JUG02, Anub01, oasis6 and ia01) agrees with this table.

What an actor's update leaves in that place goes by how deep the routine of its class lies on the stack:

| Before him came | The word |
| --- | --- |
| a marine | the frame's ticks when his weapons have only counted (`0x475809`, `0x4C68B9`). An address after a draw for them (`0x4C65DA`), after one whose motion is still on the way to its first frame (`0x41514D`), and after a squadmate, whose name goes to the display last (`0x441385`) |
| most Hydrans on the ground | the address behind a call of the radar's (`0x4723E1`), but 1 in an update in which he has looked for his target, or 0 if something hid it (`0x4C9239`, `0x4CAD8E`). An address again after a sound |
| a master or a fire support hopper (1000, 1230) | 0, and an address after such a look (`0x4C922B`) |
| a walking assassin (1070, 1080, 1210) | his y (`0x472318`), an address after a look (`0x4C9549`), and 1 after a sound |
| one who flies, over terrain | in which of its rows that is (`0x4CA7A8`), 0 after a shot (`0x4AA086`; an address for 5012), and something far off after a look |
| a vehicle | the number of rows of the terrain that it stands on (`0x4CA7C7`) |
| one of type 1100 or 1240, or somebody dead | what was there before him |
| a squad that has just got its models | an address (`0x412340`) |
| nobody in this frame | 0, or -1 if the script has just played the sound of a nuke or a bomb (`0x4843FC`) |

For one who flies where there is no terrain below, the port takes an address. In seven recordings of Mik01, JUG02, Oasis3 and Rag03, with 12,169 updates of marines, the port had the same word as the original each time, but for 49 behind the marines' own craft (5028) in Rag03. There the sound library has been at work since, and nobody can know what that leaves.

**The dead** stay with their squad. `units_update_tick` goes on ticking every attached member, whether he lives or not. A dead marine does nothing but take motion 19, sink by 10 units a tick and draw once for his idle motion, but he keeps his turn on Patrol & Defend. `0x4A0A2C` and the squad's mean position (`+0x54`) look at as many members as live, from the first on, so they can count a dead one and leave out one who lives. If he died on his feet his body stays to be seen where he fell; in the air he is gone. Nothing meets it any more: `actor_die` takes away the byte that makes a visual solid (`+0x10`, at `0x45451D`), and both shots (`0x477B0B`) and the player's body (`0x4EB21A`) ask for it.

**Being shot at** (`marine_notice_hit`, `0x4A1B54`; called for a shot that touches him, `0x4A915D`, and for one with a blast before it goes off, `0x4A9229` and `0x4A9312`; whoever is only near the burst is hurt without taking offence). A mine makes anybody complain. The rest is for the player's squad and his own shots. Each hit is an insult, or two if it comes more than 120 ticks after a warning while the grudge lasts (1,200 ticks). At one insult, five and seven he warns the player, each time more sharply, and with the seventh every squad with `+0xA5` turns on him (`player_squad_turns`, `0x414804`): it leaves his side for side 2, gets the order to attack his unit and looks for a target at once. Shots pass through a dead comrade, so nobody can offend by that.

**What they say.** `0x4A2B8C` begins a line unless the one being spoken goes before it; one line at a time is spoken in the whole mission, and `mission_voice_timer_tick` (`0x4A2AEC`) counts its time at the end of the frame. `0x4A2518` plays and shows it:

- Its text is string 20000 + 1000 · speaker + 10 · line + variant of `owres.dll`, behind the speaker's name (210 + speaker) and string 185, a colon. Lines 5 and 18, a last cry and the shock of a mine, are only heard.
- Its sound is `voices\teammate\` with three letters for the speaker (`0x523888`), the line's code (`0x4A1E6C`) and the variant from 1 on. Speakers 10 and 11 are the player himself (`voices\judd`, `voices\jet`, with codes of their own at `0x4A2480`), who speaks when he gives his squad [a command](#the-players-commands) and whose lines are only heard.
- Lines 1 to 4 comment on wounds: at 25 hit points or fewer, 12 or fewer, and death, or when he has not spoken of one for 900 ticks. 0 asks for leave to fire after 1,800 quiet ticks, 16 breaks 5,400 quiet ticks, 15 says that there is nobody to attack.
- The campaign's other marines only cry out: sound `0x31` (a woman's is `0x30`) at a hit that costs 25 or more, `0x33` or `0x32` when they die.

**What the player sees of them.**

- *Gauges.* `0x49F11F` gives the first squadmate's hit points to gauge 1 and everybody else's to gauge 2, from 0 to 50 (`0x441754`).
- *Names.* `0x49F11A` puts a marker over each squadmate's head, drawn 128 units above him (`0x43F438`) when he is within 1,000 meters and 80 degrees of the player's heading and nothing hides him (`0x4413F3`).
- *The radar.* `actor_tick` offers every living, attached actor (`0x4722FC`). He shows when his distance divided by 32 is at most his signature (`+0x12`) times the mission's sensor degradation, a percentage (world `+0x3BC8`, 50 to 250 in the campaign), and from anywhere for a player with the sensor pickup. The scope keeps the twenty nearest. The marker comes before the fires (`0x453E0F`, `0x453E16`), so it has one more of somebody who dies in one.
- *Lines of text* wait in a queue (`0x4740E4`): eight at most, and one that equals the last one waiting is dropped. Three are shown, and the first leaves after 240 ticks (`0x474354`).

**The check.** `tools/emulate_marines.py` makes squads with `unit_create` and runs `units_update_tick` on them in a world made of arithmetic, where the coordinates decide what hides whom and how high the ground is. For each of the 13 orders there are 24 squads of 130 ticks, the player's and others, on foot, with jets and in gliders, whose targets come and go and who are shot at. The player shoots at 24 more of his own until they turn on him, six rest for 900 ticks, and he commands 48 for 150. `tests/phase4/test_marines.c` makes the same 54,360 records: places, angles, goals, weapons, motions, sounds, lines and the generator's state. `tests/phase4/test_squads.c` checks how the rest of the game treats them.

`tools/emulate_marine_escort.py` runs one squadmate against two recordings, with the recorded player pose and delta and no hits. His position matches all 346 samples of ANUB03_death and all 500 of ANUB03_glider. In the port's own replays the squadmate matches in all five recordings that have one, on every tick (`tests/phase4/test_unit_actors.c`).

**Not ported:** the sound that stands in for a missing line (`hdsetmsg.wav`); the split of a text of more than 78 characters into two lines; and the exact radar scope, for which the port draws its own.

### The player's commands

`player_squad_command` (`0x486394`) writes what the player wants of his squad to the world's order (`0xA026DC`), and the squad takes that over at the end of its next update (`0x41221D`).

| In the menu | Action | Order | Line |
| --- | --- | --- | --- |
| A, Attack Target | `0x67` | 3 Attack, on the squad of [his target](#the-players-target); 11 when he has none | 7 |
| E, Engage at Will | `0x68` | 11 Hunt | 8 |
| R, Rejoin Formation | `0x6C` | 9 Escort | 9 |
| H, Hold Position | `0x6B` | 5 Hold | 10 |
| W, Withdraw | `0x6A` | 12 Flee | 11 |
| F, Cease Fire, and then Fire at Will | `0x69` | none; it turns the byte `0xA026E8`, which Attack and Hunt clear as well | 12, 13 |

The player says the line, and the first of the squad who lives (`0x41494C`) answers with the same one in his own voice. When none of them lives, nothing happens. How a marine carries out each order is in [the table above](#marines). With nobody to attack, to hunt or to flee from, the squad comes back to the player by itself.

**The menu.** The key for it (action `0x5B`, "Team Command", C on the reference card) opens it and closes it (`0x46F084`), but not in a network game. `mission_hotkeys_poll` (`0x46E714`) looks for the letter that is down and, while the menu is open and until the letter is let go, takes it from whatever else it would do. The lines are strings 30200 to 30205 of `owres.dll`, with 30206 for the last while the squad holds its fire. `countdown_draw` draws them at x 40 and y 60, 80 and so on.

**A mistake of the original's.** A line has three wordings, drawn with `rand() % 9` (`0x4A2B30`). It looks as if the player, speaker 10 or 11, was to have a draw of his own, `rand() % 3`. But the test is on the place in the list of actors that the line comes from, so whoever speaks from above place 9 has that draw. The player's lines come from place 0.

**In the port** (`ow_marine_command`, `src/standalone/ow_sim.c`) the letters A, E, R, W and F move the player or do something else when the menu is not open. One that is down when it opens goes on with that and chooses nothing. `tools/emulate_marines.py` and `tests/phase4/test_marines.c` compare the commands with the original among the marines' scenes, the order and the lines included, and `tests/phase4/test_squads.c` gives each of them in the game, by its letter and by its action.

### Escort weapons and target lifetime

The direct mission setup at `0x48B677` supplies the squadmates' weapon indices as well as their suits. At `0x412BAB`–`0x412C3A` the first slot is the pulse rifle. Slot 1 uses the mission's rifle index (`weapons[4]`) and suits 2–4 take the heavy index (`weapons[0]`) in slot 2. Slot 3 requires the suit to equal both 3 and 4 and stays empty. The `escort_slots` fixture in `tools/emulate_rifle_hits.py` reconstructs the roster before calling the GOG entity loader. It checks the first four assignments for rag02 (`0,4,5,-1`), oasis6 (`0,1,-1,-1`), Anub01 (`0,16,5,-1`) and ANUB03 (`0,1,3,-1`).

The marine turns into clip 2 for a nonzero signed yaw difference below 2048, including negative differences (`0x49E760`). A larger positive turn uses clip 1. Idle clip lengths come from the mounted motion archive. In rag02 the female `fstand1.mc` contains 326 frames against 221 in `mstand1.mc`. Using the shorter clip caused an early variation draw at tick 267.

Type 1080's setup (`0x41C8E0`) uses the walking assassin's rules. For Hold at the current location, including the implicit default, the facing and motion draws are at `0x41A742` and `0x41A7F2`. The primary roll (`0x41A110`) checks incoming sight and current facing. Weapon 21 uses a strict range test (`0x41A26C`), 12 rounds and a 30-tick cooldown. The growl (`0x41A468`) uses the previous update's clip, saved before the behavior handler changes it. At rag02 tick 13 squad 22 gets draw 30 (zero-based) for its next scan at `0x4120D5`. The resulting interval of 117 leaves it moving through tick 72. Squad 2's second member takes the first pulse hit on tick 52. The shot uses the attached visual and the ground damage lift at `0x448166`. The player's assault suit has a bound of 373. Testing bolts around the suit origin reproduces the six hits on ticks 165, 224, 266, 696, 802 and 832.

For `0x477AA0` the endpoint test uses half the model bound plus projectile radius for the inner sphere and the full bound plus projectile radius for the outer one. The inner endpoint test is strict. After a hit, `0x4A8D28` averages the endpoint with the struck actor's current position (`+0x24`). See `src/hook/mission.c` around 20351. `test_defender_hits` separates the second member's visual and body and tests a rocket at both sides of the inner boundary.

The weapon choice roll at `0x49EC37` precedes the burst check. While waiting, the heavy slot skips the roll at `0x49EC69`. The rocket uses mover 2 (`0x451A80`) with acceleration and no guidance. Steering and ECM require a nonzero guidance byte at `+0x14`. On tick 691 the rocket starts at `(16230,7936,37492)` with pitch 4, yaw 2877, speed 3200, target speed 6400, acceleration 2133 and radius 96. It reaches `(10193,6070,37435)` on tick 733 and strikes the flyer one tick later. The explosion rolls at `0x4AB67A` before the actor impact at `0x45498A`. Splash tests each attached member at `0x4AB374`. Flechette salvos on ticks 801, 817 and 835 use shared firing angles (`0x49F194`) and two additional spread draws per pellet (`0x4AC043` and `0x4AC063`) before the next wait. Three pellets land at 822 and four at 839.

Life, activation and selection have different effects.

* `0x453EA0` removes the last member and preserves the active bit. The attached flyer shatters before `0x454020` raises its body by 160 for the explosion. On rag02 tick 839 its body reaches Z 38300, while the squad retains Z 38140 and flags `0x1`. The marine's selected actor remains addressable for aiming and firing until the next scan. This accounts for the weapon draws before the replacement mortar squad's first update.
* `0x413FE0` scans from squad `+0x48`, the player's position on Escort. The reported marine centroid is at `+0x54`. The actor life check at `0x414025` uses the vtable's `+0x04` slot. For a flyer (`0x433470`) the test is HP greater than zero. On Mik01 unit 4 leaves the map on tick 1479 with flags `0x2`. Actor 7 still has 22 HP at `(46289,57836,5778)`. The marine's tick 1500 scan keeps actor 7. Filtering out the inactive squad selected actor 35 and changed the random stream.

The [diagnostic comparison](review-2026-12-19.md#three-ways-to-check-random-state) uses independent synchronized runs of the GOG executable. The committed OWTR rows verify the resulting gameplay. Member heights, selected actors and individual random call addresses come from the diagnostic runs.

### What stops the player's body

`player_physics_collide` (`0x42F8E0`) hands the six points of his body (`0x431A60`) to `part_collide_world` (`0x4EAFF0`). That looks for them in the level first. With the points that nothing has stopped there it goes through the visuals in the list at `0xF90014`, the one made last first: the 48 of the squads' members from the last to the first, and then those of the players. A visual counts when it is shown (`+0x0C`) and solid (`+0x10`), and is not his own. `squad_materialize` makes it solid for whoever lives at that moment (`0x41248D`), a death takes that away again (`0x45451D`), and a hit that somebody survives gives it back (`0x4547EF`). The first that stops a point keeps it. What he does then is what he does at a wall: he is pushed out and turned along it. Nothing happens to the other.

**What is solid.** Most models have one box. The launcher and the tank (5050, 5060) have six, the large craft from four to 46 (5012, 1200, 1300), and the marines' strike craft (5028) none. A suit's box hangs from [joint 1](#marine-suit-contact). A queen's shell is solid as long as she has it, and so is the gun in it once it is all open. A visual keeps the place and the turn that its actor had a step ago.

**The turrets of ANUB03.** The loader's walk binds each group (opcode 1) with a unit's id to the row for that unit (`selector_bind_by_id`, `0x442B00`), and the last one stays. In every model that is the root, except in `turret2.dpc`, where a group inside it has the same id and nothing but the picture below it. So nobody bumps into these five turrets, and a shot meets them only within half of their size.

**How far it looks.** A group's sphere is tested with the square of its own radius plus the square of the player's (`0x4EB159`), which is that of his model's root: 373 in every suit. Before any of that, a point in one of [the level's empty cells](#the-empty-cells) is known to meet nothing of the level.

**In the port** the list is made at the end of the units' step (`ai_crowd` in `src/standalone/ow_ai.c`) and asked after the level (`ow_col_collide_crowd` in `src/standalone/ow_collide.c`). An infighting hopper (1240), whose visual the original never places nor shows, can be seen in the port, and so it is in the way there.

**The check.** `tools/emulate_player_body.py` has the original look for the six points in 20,000 scenes, on foot and in the glider, among up to four of 43 models that its own loader has made: turned and tilted, the suits bent, the queens shut, open, burning or gone, and some hidden. It does the same at 600 places near the squads of each of the 38 missions, in the level. `tests/phase4/test_player_body.c` gets the same everywhere: which points are stopped, the normals, the depths, the ids and the materials. In the eight recordings only squadmates touch the player, so they say nothing about the rest. `tests/phase4/test_squads.c` has him walk into somebody in the game.

**Not ported:** in a network game the players are in the list as well, and stop each other.

### Marine suit contact

The direct launcher (`src/hook/mission.c` near line 10335) sets the player model at `0xA04635` from `rand() & 1`. At `0x483258` the load snapshot already contains that roll. Reading bit 16 selects the same model without an extra draw. At `0x48B677` escorts use the mission suit and IDs 2 and 4 take the female variant. In rag02 the player and mate have separate assault skeletons (`0x539694` and `0x5397C4`). In Anub01 and oasis6 both use the same variant.

`motion_apply` (`0x4159AC`, `src/hook/motion.c`) writes shared joint matrices. The player can overwrite a marine's pose at draw time (`src/hook/mission.c` around 4592–4659). The next walking collision therefore sees the last written root. The headless simulation stores that root and the pre-turn visual angles for the next update. This covers the observed on-foot contacts. One who glides writes no pose (`0x49E1CB`), and is solid with the one that the model has.

Several who wear the same suit share one pose: whoever is drawn last leaves his. Drawing goes from the visual that was made last to the first, and the player's comes at the end (`render_collect`, `0x4DF338`). The port keeps that order without a renderer too (`ai_marine_poses` in `src/standalone/ow_ai.c`).

Where a motion puts joint 1 is in [data-files.md](data-files.md) (`.MC` motions). The port has it for every motion at every time, but for a unit that the original's rounding loses now and then on the way back from the last frame.

It does not matter where the camera looks. `render_collect` has a test for who is in view (`0x4CC630`, `+0x16A`), but `mission_run` turns it off for the whole mission (`0x4DF88C` sets `0x12D6A54`), so everybody writes his pose.

* At rag02 tick 1 the escort's identity root gives a foot push of `(-12, -20, 0)` at depth 23. The alternative shared player root from `fwait7.mc` also matches the first root of `fstand1.mc`. Its depth-2 contact has normal Z 1452 and is rejected at `0x43072A`.
* The switch to clip 9 (`0x49E7F4`) starts playback without advancing it (`0x49E9DD`). During negative time the translation moves halfway to the first frame per update and angles move 35 percent. The joint before ticks 3, 4 and 5 progresses through `(2,100,216)`, `(3,150,324)` and `(5,200,432)`. The last is `frun2.mc` frame zero.
* At tick 5 probe 2 produces `(-2, -16, -6)`. The player adds the arithmetic right shift by eight of each component on the same tick (`src/hook/mission.c` around 22682 and 22812). The resulting XY change is `(-3, -17)`. Run `python3 -B tools/emulate_marine_contact.py "$GOG"` for the isolated collision, filter and displacement checks.
* At tick 22 the short lateral jet path reads `[esp+0x100]` at `0x4A1124` without storing the usual distance quotient. The preceding sight ray left `0x49EAB4` in this word, 52 bytes below the caller's stack pointer. The displacement divided by this value vanishes before velocity smoothing. The second test in `tools/emulate_marine_escort.py` varies just the target kind, yielding XY `(16203, 8066)` without the ray and the recorded `(16201, 8077)` with it.

### Hydran brain and body

The Hydran ground classes walk through two parts that the slot table does not show: a brain that runs behaviors, and a body that moves the actor.

**Body** (`actor + 0xCC`, built by `body_ctor` `0x451E60` from `actor_ctor`, vtable `0x525B64`). `hydran_bind_body` (`0x447E9C`, slot `+0x34`) points it at the actor's position (`+0x24`) and angles (`+0x30`). Each tick `body_tick` (`0x451F30`) adds its angular velocity (three i16 at `+0x3C`) to the angles, rotates its local velocity (three i32 at `+0`) by the new angles and adds the result to the position. Behaviors move the actor by setting those two velocities.

**Brain** (`actor + 0x188`, 0x334 bytes, `hydran_brain_ctor` `0x417F04`). A stack of at most five behaviors kept in priority order: state ids at `+8`, priorities at `+0x1C`, tags at `+0x30`, 0x28-byte entries at `+0x44` and the count at `+4`. `behavior_push` (`0x4179EC`) inserts a behavior after every entry of equal or higher priority. It does nothing if the same state, priority and tag are already there. With five entries it overwrites the one at the insertion place, or drops the new behavior when it ranks below all five. `behavior_stack_reset` (`0x417978`) empties the stack and the handler table, and `behavior_clear_below_120` (`0x41792C`) drops the behaviors below priority 120. A class registers a handler and an animation for each state with `table10c_2d0_set_417f98` (`0x417F98`, tables at `+0x10C` and `+0x2D0`).

**A Hydran's tick** (`hydran_actor_tick`, `0x448740`):

1. It updates the sub-objects at `+0x178`, `+0x17C`, `+0x184` and `+0x180` (method `+4` of the vtable at their `+0xC`), then `+0x18C` (method `+0xC` of the vtable at its `+0x94`).
2. Unless byte `+0x14` is set, it runs `hydran_brain_tick` (`0x417FA8`). That passes the top state's animation to the sequencer at `+0x174` and runs `behavior_stack_tick` (`0x417DB0`), which calls the top handler with the body and the top entry, pops the entry when the handler returns 1, and then runs `body_tick`, with or without behaviors.
3. It runs `actor_tick` (`0x453C1C`), which calls think (`+0x18`, empty for Hydrans), move (`+0x20`, `hydran_move`) and act (`+0x24`), then does the fifth-frame target ray and the "threatened" event described above.

**`hydran_move` in detail.** With byte `+0x14` set it only copies the actor's position and angles to the model. Otherwise it queries `ballistic_ground_test` (`0x437F04`) 5 tiles up and 20 down (150 when `+0x11C` is set). The query is at the actor's position, or `(+0x1D8) × 32` ahead of it when the value it stored at `+0x130` on the last tick (the negated z of the ground normal, `+0x1000` on a level floor) is `-0x800` or less.

- **Falling:** the actor is at least `(+0x154) × 32 + 0x2580` above the ground (`+0x154` a signed byte). It sets bytes `+0x134` and `+0x1B8` and counts frames at `+0x1EC`; `+0x1F0` turns on from 45.
- **Too steep:** the normal's z is above the limit, a level floor being `-0x1000`. The limit is `-0x400` when the ray hit a heightfield (the query's `+0x10`, set when `hit & 5` is 5) and `-0x60E` otherwise. It sets the same two bytes, the frame count goes to 0, and the normal is replaced by a level one.
- **On the ground:** both bytes and the frame count go back to 0.

The height then moves only when `+0x11C` is 0. The target is the ground plus `(+0x154) × 32`. Below the target, the actor rises halfway to it each tick. While falling, it drops by the square of the frame count over 8, at most `0x100` a tick. Otherwise, above the target, it snaps down to it. Unless `+0x11C` is 1, pitch and roll (`+0x30`, `+0x32`) approach the slope of the ground (`angle_approach_i16`, rate 6), taken from the ground normal's cross products with the model's forward and right axes.

**Setup.** `hydran_setup` (`0x447C24`, slot `+0x10`) sets the defaults, makes two `rand()` draws and creates the sub-objects. The draws are `+0x1D0 = r % 5`, the phase of the fifth-frame ray, and `+0x1CC = ((r % 10 + 20) << 12) / 360`, 20 to 29 degrees. A class's own setup calls it first. `laborer_setup` (`0x444A50`) then makes seven more draws, the last of which it never uses (`+0x1F4 = r & 7` is the sixth). So each laborer takes nine numbers from the generator when it is created, and the order in which actors are created decides every later draw.

**Laborer behaviors**, as `laborer_setup` registers them. A behavior's entry (0x28 bytes) holds a target local velocity (three i32 at `+0`), a turn rate (`+0xC`), an easing rate (`+0x10`), target angles (three i16 at `+0x14`, of which the handlers use the yaw at `+0x18`), a frame count (`+0x1C`) and a duration (`+0x20`). Easing is `approach_i32` (`0x4C650C`); the body keeps its current easing rate at `+0x28`.

| State | Handler | Animation | Bytes | Does |
| ---: | --- | ---: | ---: | --- |
| 0 | `0x4102FC` | 1 | 162 | Eases the body's rate toward the entry's (rate 10), then the velocity toward the entry's at that rate, counting frames; done when the velocity is reached and the count reaches the duration minus 1. Stops any turning. |
| 1 | `0x410574` | 0 | 182 | Eases to a stop the same way; done when stopped and the duration has passed. Stops any turning. |
| 2 | `0x4106C0` | 1 | 130 | Turns right toward the entry's yaw. It eases the yaw rate (`+0x40`) toward the turn rate (rate 6), never past the angle left, and is done when aligned. It wraps the actor's angles and the entry's in place first. |
| 3 | `0x410648` | 1 | 120 | The same, turning left. |
| 4 | `0x410744` | 1 | 69 | Turns the short way, by 3 or 2. |
| 5 | `0x4108F8` | 3 | 200 | Eases the velocity to zero (rate 60) while turning right as 2. |
| 6 | `0x410838` | 3 | 190 | The same, turning left as 3. |
| 7 | `0x4109C0` | 3 | 76 | Stops while turning the short way, by 6 or 5; clears body `+0x50`. |
| 8 | `0x410798` | 1 | 160 | Turns the short way while easing the velocity as 0 does; done when aligned. |
| 9 | `0x410574` | 0 | (state 1's) | As 1. |
| 21 | `0x4115EC` | 1 | 508 | A jolt, for two updates. The first sets body `+0x50` to 1, draws once for nothing, turns the body by up to 4 degrees to either side (two draws) and lifts it, by `0x20` or `0x40`, or by `0xA0` to `0xE0` when the entry's duration is above 5 (one draw). The second stops the turn, sets `+0x50` to 0 and is done. |

- **Bytes** run to the next function start in a linear sweep.
- **`rand()`:** only `0x4115EC` draws from it.
- **Mapping:** the symbol map names the handlers (`beh_drive` to `beh_stop_turn` for 0 to 8, `beh_jolt` for 21).

**The other ground classes' behaviors.** They register states 0 and 2 to 8 with the same handlers. What differs:

| State | Types | Handler | Animation | Does |
| ---: | --- | --- | ---: | --- |
| 1 | 1150, 1160, 1190, 1230, 1250 | `0x4104CC` | 0 | Is done at once when the body is at rest, and eases it there otherwise, without counting frames. |
| 5 to 7 | 1070, 1080, 1150, 1160, 1210, 1230, 1260 | as above | 1 | As above. The shredder shows 0 for these and for 0, 2, 3, 4 and 8. |
| 9 | 1150, 1160 | `0x4104CC` | 6 | As its state 1: the berzerkers' bite. |
| 9 | 1190; 1030, 1070, 1080, 1090, 1110, 1210; 1230 | `0x410574` | 6; 5; 1 | As the laborer's. |
| 10 | 1070, 1080, 1210, 1230 | `0x410EF4` | 6 | A leap. It ends when a ray to `0x140` ahead of the body or `0x280` above it hits anything. The body is put `0x280` above the ground with the entry's velocity, rises 10 slower each update, then falls 15 faster each update until it is `0x440` above the ground. |
| 11 | 1030, 1090, 1110 | `0x410574` | 4 | The pose that they take on Freeze. |
| 11 | 1070, 1080, 1210; 1250 | `0x4103A0` | 4; 1 | A dash: eases the velocity to the entry's for its duration. Nothing pushes it for the assassins. |
| 11 | 1230 | `0x410E38` | 5 | The crouch before a leap: as the dash, while pitch and roll go to 0. |
| 12 | 1230 | `0x410420` | 7 | The landing: puts the body `0x180` further on and `0xA0` above the ground, and stays there for the entry's duration. |
| 13, 16, 17 | 1250 | `0x4102FC`, `0x4109C0`, `0x410798` | 2 | States 0, 7 and 8 at a run. |

The spawn has no state 21. In the other classes only the shredder's wounds push it.

**Motions.** The sequencer at the brain's `+0x174` (`0x416A60`) takes the actor's model through its motions. A setup registers eight of them with `0x416AD4`, each with a number of frames and a pace. While the top behavior's animation differs from the current motion (`+0x14C`), `0x416B54` keeps it waiting at `+0x150`. The actor's slot `+0x1C` (`0x448730`, `track_update` at `0x416BBC`) runs once for each frame that shows him. It begins the motion that waits, sets the model's two switches ([Models and textures](#models-and-textures)), and moves on to the next frame (`track_step`, `0x4169B8`):

- Motions 1 and 2 go forward or back with the body's speed, and skip a frame for each time that the speed contains the pace. The rail car's (1140) never go back.
- Motion 3 goes back while the body turns right.
- Motions 4, 6 and 7 stay on their last frame, and of the rail car's 1 and 5, too. The types 1030, 1150, 1160 and 1190 start 4, 6 and 7 over, as the other motions do in every class.

A death moves the motion on once more (`0x453F1C`). The port has all of this (`ow_hy_motion_step` in `src/standalone/ow_hydran.c`), and `ow_render_scene.c` draws the model with its switches set that way. `tests/phase4/test_hydran_squads.c` takes 400 single steps in each class, from any frame of any motion and at speeds around its pace, and they end where the original's do.
- **Other classes:** ten classes register behaviors with animations, 10 to 15 each (123 calls of `table10c_2d0_set_417f98`). Six more register 9 each without animations (54 calls of `table10c_set_417efc`, `0x417EFC`).
- **Pushes:** 50 unmapped functions push behaviors (133 calls of `behavior_push`). One is in the laborer's code (`0x44523C`), and twelve sit together at `0x47F1BC`–`0x481D80`.

**AI rules.** What a Hydran does is chosen by named rules in the sub-objects at `+0x178` to `+0x184` (built by `0x4177F4`, `0x417738` and `0x417624`, each keeping its list at `+0x10`). There are two kinds of list:

- **Priority lists** (`0x41730C`): at most 19 rules, each a function, a priority and a name, kept in descending order of priority (a new rule goes after equal ones).
- **Order lists** (`0x417470`): at most 9 rules, each a name and three functions (at `+0x28`, `+0x50` and `+0x78`). While no rule is active, the list's tick (`0x4174B8`) starts the first rule whose first function returns nonzero. Then it calls that rule's second function every tick and counts its frames (`+0xAC`). [The laborer's rules](#the-laborers-rules) decodes when the third function runs and how a rule ends.

The laborer's rules, as `laborer_setup` registers them (the names are the game's strings):

| Sub-object | Rule | Functions | Priority |
| --- | --- | --- | ---: |
| `+0x17C` | get target from script | `0x47D700` | 110 |
| `+0x17C` | target the closest player | `0x47D91C` | 100 |
| `+0x17C` | target other stuff | `0x47DA6C` | 80 |
| `+0x180` | avoid the cliff edge | `0x47F1BC` | 100 |
| `+0x184` | hunt | `0x445CBC`, `0x445EE8`, `0x4466EC` | |
| `+0x178` | patrol and evade | `0x47D2CC`, `0x47DB20`, `0x47D2EC` | |
| `+0x178` | patrol and defend | `0x47D31C`, `0x47DDCC`, `0x47D33C` | |
| `+0x178` | search and destroy | `0x47D36C`, `0x47E140`, `0x47D38C` | |
| `+0x178` | hold | `0x47D45C`, `0x44523C`, `0x47D47C` | |
| `+0x178` | flee | `0x47D4AC`, `0x47E8DC`, `0x47D4CC` | |
| `+0x178` | attack | `0x47D3BC`, `0x47EAD0`, `0x47D3DC` | |
| `+0x178` | hunt | `0x47D4FC`, `0x47ECE0`, `0x47D51C` | |
| `+0x178` | fire | `0x47D6B0`, `0x47EEF0`, `0x47D6D0` | |

The `+0x178` rules carry the squad orders' names. For "hold", the first function (`0x47D45C`) is true while the squad's current order is command 5, Hold: the order index is the signed byte at squad `+0xA7`, and the orders are 16-byte entries from `+0xAC`, command first. The third (`0x47D47C`) ends the rule once the order changes, after calling the actor's slot `+0x2C`. The second, `0x44523C`, branches on the order's target type (byte `+0xAD`, 5 for the current location). With a target (`+0x158`) within `+0x164` it draws `rand()` and, on an odd value, calls `0x47F0F8`, then works out the angles to the target. Most of their functions are shared by other classes: `0x47F1BC` ("avoid the cliff edge") is registered by six setups. "hold" runs the laborer's own `0x44523C`, which pushes behaviors.

**What a laborer port needs:**

- The body, which moves it across the ground (ported in `src/standalone/ow_hydran.c`).
- `hydran_move` with `ballistic_ground_test`, for its height and tilt. Both are ported in `src/standalone/ow_hydran.c` (`ow_hy_move`, `ow_hy_ground_test` on the standalone's ramps and raycast). Predicted from each recorded height on the real levels, the port reproduces every step of the Hydran squads whose orders keep them standing, in the round 2 traces of all seven recorded missions: 1,433 steps of 37 squads, 311 of which change height (`tests/phase4/test_hydran.c`, with game data). It does so with each class's height (`+0x154`), which its setup sets after `hydran_setup`: 4 for the laborer, 3 for the master, 5 for the mortar, 2 for the spawn, 10 for the walking assassin and the baby assassin.
- The brain with its handlers, which decide what it does. The behavior stack and all handlers are ported in `src/standalone/ow_hydran.c` (`tests/phase4/test_hydran.c`).
- `hydran_actor_tick`.
- The setups, with their draws in the original's order.
- Its AI rules above, whose functions push its behaviors. In the seven missions of the eight traces, the laborer squads start on Hold (16 squads), Patrol & Defend (7), Fire On (5), Attack (4), Search & Destroy (4), Patrol & Evade (2) and Freeze (1) (`tools/mis_tool.py --json`). The machinery, the targeting, Patrol & Defend, Hold, Patrol & Evade, Search & Destroy, Attack, Flee, Fire On, Hunt and the look that posts "unit is threatened" are decoded and ported ([below](#the-laborers-rules)). Mik01's unit 4, which accelerates from rest, is a flyer (type 1060).

### The laborer's rules

**The sub-objects.** `hydran_setup` allocates two 8-byte objects for the rules' arguments: A at `+0x170`, whose `+4` is the squad record, and B at `+0x174`, whose `+4` is the actor. It then builds the four sub-objects with them (`symbols/outwars_gog_1.00.csv` names each function below):

| Field | Constructor | Vtable | Holds |
| --- | --- | --- | --- |
| `+0x178` | `0x4177F4` | `0x5257AC` | an order list (the squad's orders) |
| `+0x17C` | `0x417738` | `0x5257B4` | a priority list (targeting) |
| `+0x180`, `+0x184` | `0x417624` | `0x5257BC` | a priority list at `+0x10` and an order list at `+0x14` |

`hydran_actor_tick` ticks them (vtable `+4`) in the order `+0x178`, `+0x17C`, `+0x184`, `+0x180`, then the object at `+0x18C`, then the brain unless byte `+0x14` is set, then `actor_tick`. A sub-object ticks only while its byte `+8` is set. The constructors clear it, and `laborer_setup` sets it on `+0x178` alone (`0x417614`); the rules switch the others on and off. Each rule function takes A in EAX and B in EDX.

- **A priority list's tick** (`0x417398`) calls its rules in order of priority until one returns nonzero.
- **An order list's tick** (`0x4174B8`) starts the first rule whose condition holds and returns. From the next tick on it calls the rule's run, counts a frame, then calls its end, and the rule stops when the end returns nonzero or after `0x7FFF` frames.

**The squad's orders.** The order rules' conditions and ends (`0x47D2CC` to `0x47D6D0`) read the squad's current order: the signed byte `+0xA7` indexes 16-byte entries from `+0xAC`. An entry is the command, the target type, then the `.MIS` order's parameters as bytes, so for a list of points `+0xAE` is its length and `+0xAF` onward its nav points. A condition holds while the command is its rule's. Once the command changes, the end calls the actor's vtable `+0x2C` (`0x448B94`: `behavior_clear_below_120`) and returns 1. The laborer has rules for commands 0, 1, 2, 3, 5, 10, 11 and 12, so a laborer squad on Freeze (6) starts none and goes on with what its last order left it. [The rules by class](#the-rules-by-class) lists what every class registers.

**Targeting** (`+0x17C`, off until an order rule turns it on). The target is a pointer to a position at `+0x158` (and one to angles at `+0x15C`); the squad keeps its kind at `+0xDA` (1 a unit, 2 the player) and an index at `+0xDC`. The three rules, in order of priority:

1. "get target from script" (`0x47D700`) acts only on an Attack order whose target type is 0. It targets the order's unit: the player, or a squad with anyone alive.
2. "target the closest player" (`0x47D91C`) targets the player within `+0x164` (`0x7D00` for the laborer) when the player's side (record `+0x18`) is not the actor's.
3. "target other stuff" (`0x47DA6C`) keeps a remembered unit while it stays within `+0x164`. Otherwise there is no target.

The first two prefer the player's squadmate (`0x414A94`: the first live member of the squad linked to the player) when it is in range, of another side and much nearer: within a quarter of the player's distance for the first rule, two thirds for the second.

**Patrol & Defend** (`0x47DDCC`) runs each tick:

1. It turns the targeting on and `+0x180` and `+0x184` off.
2. Each member keeps its own route step (`+0x16B`). It copies its nav point's position to `+0x190`, and once it is within the nav's radius (the distance taken at the nav's height), it moves on to the next nav and wraps at the list's length.
3. One tick in four, it runs the aim check (`0x47F0F8`), which only sets `+0x19C` when the target is within 227 of the heading.
4. It aims a drive (state 0, priority `0x69`, a tag of `rand() % 0x1000`, easing rate `0x3C`) at the nav point. The speed is `ticks * 19 * (+0x1C0) / 100`, the drawn `+0x1C0` being 28 to 37, along `vec3_normalize` of the way to the nav, turned into the body's frame. It goes on the stack through `behavior_push_replace` (`0x417B64`), which overwrites an entry rather than inserting one.
5. When the heading is 227 or more off the target (within `0xC80`) or else the nav point, it pushes a stop-and-turn (state 7, tag `0x1E`, turn rate `+0x1CC`).

The run makes two `rand()` draws a tick, and the positions do not depend on them. A member that comes close to a nav point below it slows down by itself: the drive points into the ground, and the ground following takes the height back.

**Hold** (`0x44523C`) turns the targeting on and clears `+0x19C`. For the current location (target type 5, every Hold in the recordings) it turns `+0x180` and `+0x184` off. Then, with a target within `+0x164`, it draws `rand()` and on an odd value runs the aim check. When the target is within `0xE3` of the heading it stands (state 1, priority `0x64`, tag `0x14`); otherwise it turns to face it (state 7, priority `0x64`, tag `0xA`, turn rate `+0x1CC`). For any other target type (`0x44541D`) it reads the order's first nav point (`+0xAF`). Beyond that point's deviation radius it walks there with the steering object ([The steering](#the-steering)):

1. It points the steering at the nav point in mode 0, sets `+0x168` and turns the cliff rule (`+0x180`) on.
2. Unless the steering is blocked or the top behavior is standing, it clears the behaviors below 120.
3. Unless it is already turning, it turns to the steering's heading: state 7 past `0x38`, else state 8 (priority `0x69`, tag `0x32`).
4. It drives at `19 * (+0x1C8) * ticks / 100` (state 0, priority `0x64`, tag `0x3C`).

Inside or on the deviation radius (`0x445627`) it depends on the target:

- **None within its range:** it stands (state 1, priority `0x69`, tag `0x14`, rate 10) and leaves the steering and the other rules as they are.
- **One inside the radius too:** it resets the steering, turns the cliff rule off and faces the target on the spot.
- **One in range but outside the radius** (`0x445784`): it guards the point from a post on the target's side of it, kept at `+0x1AC`. The post lies three quarters of the radius out, up to 89 degrees to either side of the target's bearing (two draws). The actor walks there as it would to the point, and within `0x140` of it stands and faces the target. The byte `+0x1E8` is 0 on the way and 1 on the post. Once the target is `0x400` or more round the point from an actor on its post, `+0x1FC` is set, and the next tick draws another post. Both bytes start at 1, so the first tick of this kind draws one.

None of the branches for a point touches the `+0x184` rule, so a squad that was hunting goes on hunting while it holds.

The defenders (`0x4250F4`) and the assassins (`0x41A680`) hold in the same three ways, with their own odds, times and turn rates, and they stand where the laborer walks on when the steering has no heading. `tools/emulate_laborer_rules.py --hold` runs one script of 399 steps on all three functions, and `tests/phase4/test_hy_rules.c` matches it on every step.

This branch also runs for one tick whenever the order changes from Hold, because the run reads the squad's current order and its end comes only after it. An order with no target type the parser knows, such as `Mik01`'s Hunt (target 255), keeps nav 0 in `+0xAF`. The branch's behaviors go with the end (`behavior_clear_below_120`), but the steering, `+0x168` and the cliff rule stay on until the next order's run changes them.

**Patrol & Evade** (`0x47DB20`) leaves the targeting off, so the laborer ignores the player. It keeps its route as Patrol & Defend does. Unless a turn (state 7 or 8) is already on top of the stack, it turns toward the nav: state 7 past `0x38`, else state 8, which turns while driving at `19 * (+0x1BC) * ticks / 100` (priority `0x69`, tag `0x32`). Then it always drives forward at `19 * (+0x1C0) * ticks / 100` (state 0, priority `0x64`, tag `0x3C`). It makes no draws.

**Search & Destroy** (`0x47E140`) sets `+0x168`, clears `+0x19C`, and turns the targeting, the cliff rule and the steering on. A laborer that has a target and is threatened (`+0x16A` equal to 1) turns the hunt rule on, and the run does nothing else. Otherwise it keeps its route as Patrol & Defend does, measuring with the nav's own height, and points the steering at the nav of the step it came in with, in mode 0. Unless a turn is already on top of the stack, it turns to the steering's heading: state 7 past `0x38`, else state 8, at `19 * (+0x1BC) * ticks / 100` (priority `0x69`, tag `0x32`). Then it always drives at `19 * (+0x1C8) * ticks / 100` (state 0, priority `0x64`, tag `0x3C`). It makes no draws. The berzerkers, the mortar (`defender_mortar_setup`, `0x423910`) and the walking assassin register the same run.

**Attack** (`0x47EAD0`) is Hunt's run but for the speed it drives at, `19 * (+0x1C0) * ticks / 100`: with a target it turns the hunt rule on, and without one it wanders with the steering in mode 1.

**Flee** (`0x47E8DC`) clears `+0x19C` and turns the targeting, the steering and the cliff rule on; it leaves `+0x168` and the hunt rule as they are. With a target it points the steering at it in mode 3. `0x418238` stores the target's pointer, so the steering follows that target as it moves, even after the targeting picks another. Without a target it wanders in mode 1, and the steering keeps what it pointed at before. Unless a turn is already on top of the stack, it turns to the steering's heading (state 7 past `0x38`, else state 8), then drives (state 0, priority `0x64`, tag `0x3C`); the turn and the drive both move at `19 * (+0x1C8) * ticks / 100`. It makes no draws. The berzerkers, the mortar and the walking assassin register the same Attack and Flee.

**Fire On** (`0x47EEF0`) turns the targeting, the cliff rule and the hunt off, sets `+0x168`, and makes the order's nav point the target (`+0x158`), so the look and the aim check measure against the point. The laborer turns on the spot toward the point (state 7, priority `0x64`, tag `0xA`) until its heading is exact. Facing it, it stands (state 1), or takes state 9 when `rand() % 0x400` is above `0x200`, for 28 or 56 frames (`rand() % 2`); either way it then checks its aim. Once facing, it draws twice a tick.

**The look** (`hydran_actor_tick` from `0x44893D`) comes every fifth frame: when the frame counter (`0xF8FFF0`, zeroed at the loading screen by `0x4CC210`) plus `+0x1D0`, which `hydran_setup` drew as `rand() % 5`, is a multiple of 5. In the recordings the counter agrees with the tick index modulo 5. A target within `0x7D00` is seen when nothing of the world lies between the actor and `0xA0` above the target (`world_raycast`). Seen within `0x280`, or within range and `0x200` of the heading, or seen on a tick the damage roll came up, it posts "unit is threatened" (event 1, the unit, 1) and marks the actor threatened (`+0x16A`). A threatened actor that does not post counts its looks in `+0x1DC` and stops being threatened after 300 of them. What hides a target decides `+0x1EA` ([the weapon slots](#actor-scans-and-primary-weapons)). Without a target in range the look forgets all of it. The triggers act on the event at once, so a member's event can change the order of the members ticking after it.

**The damage roll** (`0x4487CA`) runs after the move. When the hit points are below `+0x1A0`, it sets `+0x1A0` to them and `+0x1A4` to `rand() % 0x400 < 0x200` (a drop under 5) or `< 0x380`; otherwise `+0x1A4` is 0. `laborer_setup` leaves `+0x1A0` at `0x19` and a laborer has 8 hit points, so every laborer draws once on its first tick.

**Hunt** (`0x47ECE0`) turns the targeting on and sets `+0x168`. With a target it turns the cliff rule and the `+0x184` "hunt" rule on. Without one it turns the hunt off and wanders with the steering in mode 1. Unless it is already turning, it turns to the steering's heading (state 7 past `0xE3`, else state 8; priority `0x69`, tag `0x32`), and it always drives at `19 * (+0x1BC) * ticks / 100` (state 0, priority `0x64`, tag `0x3C`).

**The hunt rule's condition** (`0x445CBC`) needs a target. It clears the behaviors below 120 and sorts the case into `+0x1E8`:

- **0**, a target beyond the range plus `0xC80`. It resets the steering and turns the cliff rule and `+0x168` off.
- **3**, a target that is not the player (the squad's `+0xDA`).
- **1**, the player beyond `+0x1A8` plus `0x640` (`0x1F40` for the laborer) or out of sight (`+0x1D4`).
- **2**, otherwise. It keeps the target's position in `+0x200` and draws a point in `+0x1AC`. On each axis the point lies `(rand() % 20 * 32 + 100) * cos(rand() % 0x1000) / 1024` from the target: the original takes the cosine for both axes. It also draws a wait, `(rand() % 100 + 100) / ticks` frames, into `+0x1E4`.

For kinds other than 0 it turns the steering and the cliff rule on and sets `+0x168`.

**The hunt rule's run** (`0x445EE8`) clears `+0x19C`, then by kind:

- **0** (and any kind above 3) stands (state 1, priority `0x64`, tag `0x14`).
- **1** copies the target's position to `+0x1AC` and steers for it: the steering's target goes to `+0x1AC`, in mode 0.
- **2** steers for the point while more than `0x280` from it. At the point it faces the target: it stands (priority `0x69`) when the target is within `0xE3` of the heading, else it turns on the spot. Either way it counts a frame in `+0x1E0`.
- **3** faces a unit within `0x640` that it sees: within `0xE3` it takes state 9 one time in 32 and stands otherwise, and beyond that it turns. A unit farther off or out of sight it steers for, as kind 1 does.

Steering drives toward the steering's point (the last clear probe's end, copied to `+0x190`) at `19 * (+0x1C8) * ticks / 100`. It faces the target when it sees it within `+0x1A8`, else the point. At least `0xE3` off it pushes a stop-turn, else a drive-turn, and when the heading is exact a drive through `behavior_push_replace` with a tag of `rand() % 0x1000`. Several branches draw `rand()` for an aim check.

**The hunt rule's end** (`0x4466EC`) ends the rule without a target, while falling, or after damage unless the kind is 3. Then:

- kind 0 ends back within the range minus `0xC80`;
- kind 1 ends once the target is no longer the player, or is within `+0x1A8` minus `0x640` and seen;
- kind 2 ends once the target is no longer the player, after the wait, when the target has moved `0x672` from where it was, or at the point with the target out of sight;
- kind 3 ends once the target is the player.

When the rule ends, the condition sorts the case again on the next tick.

**Avoid the cliff edge** (`0x47F1BC`, the cliff rule at `+0x180`) acts while the actor is falling (`+0x1B8`, set by `hydran_move`). It clears the behaviors below 120 and the actor's mode, and unless the actor has fallen for 45 frames it pushes three behaviors at priority `0x78`: back up, turn round (`+0x800`) and drive on.

**Arrivals.** `squad_waypoint_tick` (`0x411808`) checks all surviving members of a materialized squad. `live_unit_arrived` (`0x454A34`) remembers each member's arrival inside the radius at `+0x46`. Members can leave again before the last one arrives. The standalone clears this history when the waypoint or order changes. On materialization `0x412494` copies squad `+0x98` to actor `+0x16B`.

**The port** (`src/standalone/ow_hy_rules.c`, with `behavior_push_replace` in `ow_hydran.c`) runs the ground classes on every order they have, with the damage roll, the look, the hunt rule and the cliff rule; the events go to the standalone's triggers at once. An Attack on another squad follows that squad: `tests/phase4/test_ai_campaign_all_missions.c` stands a mortar and a laborer on solid ground and checks that they pass a nearer target, stop within `0x640` of the one they were given and, for the mortar, shell it until it dies. Its regression 7 keeps the tactical route's check, on a truck. `tests/phase4/test_hy_rules.c` compares 221 steps against `tools/emulate_laborer_rules.py`, and then each class's rules ([The rules by class](#the-rules-by-class)). The members get the values the original drew, because a replay now makes the load's draws from the trace's `rng_at_load`. `vec3_distance` (`0x4C68B8`), `vec3_normalize` (`0x4C67F4`) and `vec3_to_angles` (`0x410010`) give the original's values on cases run under emulation (`tests/phase4/test_hy_rules.c`). The standalone's `ow_proj_dist_approx`, which claimed to be `vec3_distance`, matched none of 4,002 such cases before; it now matches all of them.

The round 2 recordings have eight laborer squads materialized from tick 0 that move on the supported orders (`tests/phase4/test_unit_actors.c`, with game data):

- `Jug01`'s units 1, 2 and 3 match on all 900 ticks, and `oasis6`'s unit 4 on all 901. Jug01's unit 1 is the laborer that walks to the alarm: it comes to rest beside it without setting it off, as in the original. Units 2 and 3 stand on Hold until their laborers see the player and post "unit is threatened" (triggers 0 and 4, from ticks 6 and 15, each on the original's ticks), which gives them Patrol & Evade.
- `Mik01`'s unit 3 matches on all 409 ticks that the movement check covers, and unit 27 on all 1,874.
- `oasis6` units 2 and 6 now match all 901 ticks. Remembering waypoint arrivals restores the change of active squads at tick 239.

No laborer squad on Search & Destroy is materialized in the original recordings: `Anub01`'s unit 7, `oasis6`'s unit 9 and `rag02`'s unit 38 move only by the abstract move, as in the port. Nor is one on Attack or Flee: no laborer squad carries Flee, the four that start on Attack in `Anub01` never materialize, and the triggers that would give Attack to the others do not fire in these recordings (`tools/mis_tool.py` for the orders).

`Mik01`'s unit 27 sees the player at tick 22 as in the original, and its trigger gives it Hunt. The hunt draws a point near the player, at tick 482 for one, and the steering aims at it on that tick, so its path depends on every draw made earlier in the tick; it matches throughout since the other classes in `Mik01` make theirs. On the tick the order changes, Hold's run reads Hunt's record and points the steering at nav 0, so the hunt's first steps head toward nav 0 before turning to the player. The second laborer falls from the first tick and dies at tick 55 in both versions. See [the world floor](#player-idle-motion-and-the-world-floor).

The other ground classes have most of these rules too, and [fights of their own](#the-other-ground-classes). `Jug01`'s unit 6, a pair of small berzerkers on Patrol & Defend, matches the original on all 900 ticks.

### The rules by class

`python3 tools/emulate_unit_load.py <outwars.exe> rules` constructs one actor of each type under emulation, runs its setup, and prints the rules that it has then registered; `--markdown` prints the two tables below. The first gives the run of each order rule (`+0x178`):

| Types | patrol and evade | patrol and defend | search and destroy | attack | defend | hold | freeze | fire | hunt | flee |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1000 | `0x47db20` | - | - | - | - | `0x41e18c` | `0x41e368` | - | - | `0x47e8dc` |
| 1020 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | - | `0x44523c` | - | `0x47eef0` | `0x47ece0` | `0x47e8dc` |
| 1030, 1090, 1110 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | - | `0x4250f4` | `0x42423c` | `0x47eef0` | `0x47ece0` | `0x47e8dc` |
| 1040 | `0x47fe64` | - | - | `0x4807ac` | - | - | - | - | - | - |
| 1060 | `0x47fe64` | `0x48014c` | `0x48048c` | `0x4807ac` | - | - | - | - | - | - |
| 1070, 1080, 1210 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | - | `0x41a680` | - | `0x47eef0` | `0x47ece0` | `0x47e8dc` |
| 1140 | `0x47cf74` | `0x47cbd0` | - | `0x47ead0` | - | `0x47bd3c` | - | - | - | `0x47e8dc` |
| 1150, 1160, 1230, 1250 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | - | `0x47e3d8` | - | `0x47eef0` | `0x47ece0` | `0x47e8dc` |
| 1190 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | - | `0x47e3d8` | - | - | `0x47ece0` | `0x47e8dc` |
| 1200 | `0x49d5b8` | - | - | `0x4807ac` | - | `0x480a24` | - | `0x480b8c` | - | - |
| 1260 | `0x47db20` | `0x47ddcc` | `0x47e140` | `0x47ead0` | `0x4789f4` | `0x47e3d8` | - | `0x47eef0` | `0x47ece0` | `0x47e8dc` |
| 1300 | `0x43aba0` | `0x43aed0` | - | `0x4807ac` | - | `0x480a24` | - | `0x480b8c` | - | - |
| 5012 | `0x428698` | - | - | `0x4807ac` | - | `0x480a24` | - | `0x480b8c` | - | - |
| 5028 | `0x47fe64` | `0x48014c` | `0x48048c` | `0x4807ac` | - | `0x480a24` | - | `0x480b8c` | - | - |

- Types that are not listed register no order rules: the marines (100 to 450), the turret (1100), the infighting hopper (1240) and the vehicles (5040, 5050, 5060) have none at all ([The turrets and the vehicles](#the-turrets-and-the-vehicles)), and the two queens (1170, 1270) only target ([The bosses](#the-bosses)).
- The conditions and ends are the same for all, except that three classes have their own condition for Patrol & Evade (1200 `0x49D55C`, 1300 `0x43A8E0`, 5012 `0x42863C`), one for Patrol & Defend (1300 `0x43AA40`), and that Defend is the royal guard's alone (`0x478698`, `0x4787A0`).
- No class registers a rule for commands 7, 8 and 9 (Exit Db, Hide Behind and Escort).

The second gives the rules that decide how a class fights, at `+0x180` for the flyers and `+0x184` for the ground classes. Order rules show their condition, run and end:

| Types | `+0x180` | `+0x184` |
| --- | --- | --- |
| 1000 | avoid the cliff edge: `0x47f1bc` | - |
| 1020 | avoid the cliff edge: `0x47f1bc` | hunt: `0x445cbc`, `0x445ee8`, `0x4466ec` |
| 1030, 1090, 1110 | avoid the cliff edge: `0x47f1bc` | fixed attack: `0x4243e0`, `0x424690`, `0x424ec8` |
| 1040 | hunt: `0x41d158`, `0x41d28c`, `0x41d5c4` | - |
| 1060 | choose attack plan: `0x432a14`; special attack: `0x480e1c`, `0x480ff0`, `0x4812e8` | - |
| 1070, 1080, 1210 | avoid the cliff edge: `0x47f1bc` | hunt: `0x41b2a4`, `0x41b59c`, `0x41c58c` |
| 1140 | avoid the cliff edge: `0x47f1bc` | hunt: `0x47bf44`, `0x47c1bc`, `0x47c8ac` |
| 1150, 1160 | avoid the cliff edge: `0x47f1bc` | select weapon: `0x4503a4`; choose attack plan: `0x4502c0`; chase: `0x4503e4`, `0x4505e8`, `0x45099c` |
| 1190 | avoid the cliff edge: `0x47f1bc` | chase: `0x48fa10`, `0x48fa9c`, `0x48fe30` |
| 1200, 1300, 5012, 5028 | hunt: `0x480e1c`, `0x480ff0`, `0x4812e8` | - |
| 1230 | avoid the cliff edge: `0x47f1bc` | fixed attack: `0x439da8`, `0x439f88`, `0x43a500` |
| 1250 | avoid the cliff edge: `0x47f1bc` | hunt: `0x48ebdc`, `0x48ee88`, `0x48f26c` |
| 1260 | avoid the cliff edge: `0x47f1bc` | hunt: `0x47f358`, `0x47f53c`, `0x47f76c` |

The port has all of them. `ow_ua_runs_rules` (`src/standalone/ow_unit_actors.c`) knows the classes, and `tests/phase4/test_rule_coverage.c` counts that nobody in the campaign is of another one ([the goal](roadmap.md#goal-the-whole-campaign-on-the-originals-rules)).

**The check.** `tools/emulate_laborer_rules.py --orders` builds each of thirteen ground classes with its own constructor and setup, finds its order rules by the names it registers them under, and runs each on 300 scenes of four steps. A third of the scenes put the actor, its nav point and its target in a line and turn the actor to either side of the rules' thresholds. `test_class_orders` in `tests/phase4/test_hy_rules.c` draws the same scenes and gives the same records for all thirteen. [Whole squads](#whole-squads), of the flyers too, go through all their rules together.

**Freeze** (`0x42423C`), which only the defenders register (the master has [its own](#the-bosses)), keeps an actor where it is: a stand for one to six rounds of the pose (state 11 and 33 frames for the mortar, state 1 and 28 frames for the other two), or one time in 64 the idle state 9 for one or two. The other rules keep whatever the last order left them. `--hold` prints it for 16 generator states per type.

### The walking assassin

Type 1070 registers Hold at `0x41A680`. At the current location it draws a turn rate of 15 to 19 degrees when turning. At a nav point with the actor and target both inside the deviation radius, the corresponding turn uses 5 to 7 degrees. The two stands differ as well. Current Hold has a separate idle draw and a rate of 18, while the on-point stand has rate 10. See `r_hold_run` in `src/standalone/ow_hy_rules.c`. It guards a point from a post as the laborer does.

The order list (`0x4174B8`) calls the running rule before checking its end. On the switch to Search & Destroy, Hold already sees the new route. Outside the deviation radius it points steering at the first nav. Hold end (`0x47D47C`) clears the behavior stack below priority 120 and leaves that steering intact. The fixture in `tools/emulate_laborer_rules.py EXE --assassin` starts a turn, changes the order, runs Hold and its end, advances steering (`0x4182D8`) on a clear ray, then checks the condition and run of Search & Destroy (`0x47D36C`, `0x47E140`). It also checks four point Hold cases. `test_assassin_route` compares all ten 101-field records. This isolates the order switch from the full actor tick, growl and sound. See the [recorded result](review-2026-12-19.md).

The assassin's hunt at `+0x184` starts when Search & Destroy has a target and the last look marked the actor threatened. The condition (`0x41B2A4`) clears behaviors below priority 120. Against a visible player in range and above one-third health, `rand() % 1024 <= 256` picks a direct chase. Otherwise it picks a flank, drawing a radius (`300 + 32 * (rand() % 100)`) and independent cosine offsets for X and Y. Both choices then roll a wait of `(100 + rand() % 100) / ticks` frames. The run (`0x41B59C`) uses the previous clear probe. A heading difference of 170 turns while driving, while 171 requires a stop-turn. The end (`0x41C58C`) lets the wait's last frame run. Losing the target, moving away from its last seen position or taking damage can end the flank earlier.

`tools/emulate_laborer_rules.py EXE --assassin-hunt` and `tests/phase4/test_hy_rules.c` compare 40 calls using 101-field records, including the six hunt kinds, turn thresholds and timeout. These are isolated movement decisions. A matching squad position does not expose each follower's position.

**The grab** (`0x41B74A` to `0x41BCEB`) is what the direct chase is for. On each of its ticks, after the aim check, the assassin seizes a player who is within `32 * (+0x154) + 0xA0` of it, unless someone already has the player (the player record's `+0x48`) or the jetpack's action (`0x2E`) is on:

1. `player_seize` (`0x46E46C`) sets `+0x48` and stops the player: `+0xB4` to `+0xC8`, both velocities, become 0. The assassin sets its own `+0x210`.
2. It draws a point `0x640 + 32 * (rand() % 50)` ahead of itself and `25 + rand() % 15` degrees up (`+0x220`), and how long it will hold on: `(50 + rand() % 50) / ticks` frames (`+0x21C`).
3. The player takes 3 damage, at least 3 whatever the armour, from no direction. If that kills, sound `0x0F` plays, otherwise one of two cries for the player's gender and sound `0x73`.
4. Its behaviors below priority 120 go, and it takes state 9 or state 1, by another draw, for twice that time.

From that tick on it eases the player's body (`+0x298`, `approach_i32` at rate 10) toward the point with both velocities held at 0. It lets go (`player_release`, `0x46E4AC`, at `0x41BB40`) once the body is within `0xA0` of the point, the time is up, the jetpack's action comes on, or the player is no longer its target. A held player keeps the chase from timing out, but the chase's end (`0x41C58C`) lets go too when the target is gone, when the assassin falls, or when its health is down to a third, and so does its death (`0x41A624`, vtable `+0x30`).

Meanwhile `player_sim_tick` (`0x47117C`) ticks the held body on input slot 1, which has no input. So no key reaches it: he does not look around, and his trigger, which the body reads as well, is dead. What his last keys had set going goes on, turns, steps and jets, and costs no fuel. The key for the wings and those that fire a certain weapon are read elsewhere and still work. The captor moves the body (`+0x298`), and the camera goes with it, but his figure and what everybody else goes by (`+0x24`) stay where his own last update has left them, and that is where shots meet him. "Stay with captured target" (`0x41C86C`) keeps the player the target ahead of the other targeting rules. The code has all of this for a captured unit too (squad `+0xDA` of 1, its index in `+0x214`), but the test at `0x41B7A0` only lets a player through, and only that branch writes the index.

**The check.** `tools/emulate_laborer_rules.py --grab` runs the hunt's run and end of all three types on 400 scenes of ten steps, with the player's record where the game has it, and `test_assassin_grab` gives the same 12,000 records. `test_assassin_grab_in_a_level` in `tests/phase4/test_ai_campaign_all_missions.c` follows it to the player on flat ground: the damage, the carry, the dead controls and the key that still fires, and the release by time, by the jets and by the assassin's death. No recording shows a grab. The port also frees the player when the assassin's squad leaves the level on an Exit order; whether the original does has not been checked.

After the member updates, `units_update_tick` reads the current command again (`0x412094`, `src/hook/mission.c` around line 18898). A member that posts a threat event can therefore change its own squad to Exit before the squad decides whether to fight. The `guard_exit` fixture in `tests/phase4/test_ai_campaign_all_missions.c` exercises that same-tick exit.

### The other ground classes

The berzerkers (1150 and 1160), the spawn (1190), the hopper (1230), the shredder (1250) and the royal guard (1260) have the laborer's tick, targeting, cliff rule and runs ([The rules by class](#the-rules-by-class)). They share a Hold of their own (`0x47E3D8`), and each family has its own fight at `+0x184`. The port has them in `src/standalone/ow_hy_ground_rules.c`.

| Types | Setup | Range | Close range | Steering width | Probe length |
| --- | --- | ---: | ---: | ---: | ---: |
| 1150, 1160 | `0x44F3B0`, `0x451E00` | `0x6400` | `0x1900` | `0xA0` | `0x780` |
| 1190 | `0x48F310` | `0xC80` | `0x640` | `0x60` | `0x3C0` |
| 1230 | `0x439540` | `0x6400` | `0x1900` | `0x80` | `0x3C0` |
| 1250 | `0x48E370` | `0x6400` | `0x1900` | `0x60` | `0x3C0` |
| 1260 | `0x477DD0` | `0x6400` | `0x1900` | `0xA0` | `0x3C0` |

All of them start with the damage roll's threshold (`+0x1A0`) at `0x19`. The berzerkers turn at `0x155`, over the rate that they draw.

**Hold** (`0x47E3D8`) has two branches:

- **At the current location** the targeting is on, and the steering, the cliff rule and the fight are off. With a target within the close range it checks its aim. When the target is straight ahead it stands (state 1), or takes state 9 for 129 of 1,024 draws, for 28 or 56 frames. Otherwise it turns to it on the spot (state 7, priority `0x64`, tag `0xA`).
- **At a nav point** the targeting, the steering and the cliff rule are on, and it checks its aim on every tick. It goes for a target in range that has come within the point's deviation radius. For one that has not, it goes to a place three quarters of the radius from the point, on the target's side and as high as the point (`+0x1AC`). Without a target it goes to the point. It turns to the steering's heading as the laborer does, and draws nothing.

**How their fights begin.** The conditions of four families (`0x4503E4`, `0x439DA8`, `0x48EBDC`, `0x47F358`) clear the behaviors below 120 and take turns. Kind 0 (`+0x1E8`) goes for the target. The next time, when the target is within `0xC80` and the actor does not fall, kind 1 goes for a point in front of the target (`+0x1AC`): the target's own angles (`+0x15C`), turned by up to so many degrees to either side, give the direction. So they charge, break off, and charge again.

| Types | How far in front | Degrees | Frames until the kind ends (`+0x1E4`) |
| --- | --- | ---: | --- |
| 1150, 1160 | `0x2580 + 32 * (rand() % 100)` | 90 | `(100 + rand() % 100) / ticks` |
| 1230 | `0x1900 + 32 * (rand() % 20)`, as high as the target | 50 | `40 + rand() % 20`, for kind 1 `100 + rand() % 20` |
| 1250 | `0xC80 + 32 * (rand() % 100)` | 100 | `30 + rand() % 20` |
| 1260 | `0x12C0 + 32 * (rand() % 20)` | 70, and 5 up or down | for kind 1 `20 + rand() % 20` |

In kind 0 the frames (`+0x1E0`) only count near the target, and damage ends it. The fights steer at the target or the point in mode 0. They turn on the spot when the steering's heading is more than `0xE3` off, the hopper and the guard at his post more than `0x155`, and else on the way.

**The berzerkers** choose their fight by their rage (`+0x200`, set at `0x44F957`): how many quarters of their hit points they have lost. Each time that it changes, "choose attack plan" (`0x4502C0`) replaces the order rule at `+0x184`:

- *Chase*, below 2 (`0x4505E8`). Within `32 * (+0x154) + 0xA0` of the target a berzerker bites: state 9 at priority `0x6E`. When the frame counter is a multiple of `10 / ticks + 1`, sound `0x1B` plays and whomever the squad's record names (`+0xDC`) takes 2 damage, at least 1. That need not be the berzerker's own target. There is a test for facing him (`0x45071B`), but it lets every angle through: it goes on at up to `0x71`, and turns back only what is above that and below `-0x71`. Kind 1 ends `0x1900` from the target.
- *Hunt*, at 2 (`0x44FEB4`, `0x44FFA0`, `0x450210`). It goes for the target while the weapon in use is ready, and wanders (steering mode 1) while that has rounds but cools down. The first ends within `0x3C0` or when the weapon is no longer ready, the second at `0x12C0`, both after the wait or after damage.
- *Hide*, above 2 (`0x450A54`, `0x450A98`, `0x450D1C`). Out of the target's sight it stands, and gets a hit point back when the frame counter is a multiple of `50 / ticks + 1`. In sight it flees (steering mode 3).

"Select weapon" (`0x4503A4`) takes the second weapon within half the close range, but their weapon slot goes back to the first as long as that has rounds ([the weapon slots](#actor-scans-and-primary-weapons)).

**The spawn** (`0x48FA10`, `0x48FA9C`, `0x48FE30`) goes for a target closer than `0x640` for `300 + rand() % 300` frames, and wanders for `100 + rand() % 100` when it is farther. Within `0x100` it takes state 9 for 16 or 32 frames. On frame 15 of motion 6, when the target is within `0x80` of a place `0x60` in front of it, the player takes 1 damage (`0x48FC1D`), even when the target is somebody else. So it stops to bite at `0x100` but reaches only `0xE0`: whoever stands still while it walks up to him is safe.

**The hopper** (`0x439F88`, `0x43A500`) stops within `0x500` of a target that it sees, and faces it. On its way it leaps, one time in four, when it looks within `0x71` of the steering's heading and the target or the point is `0x640` to `0xC80` away (`0x43A2CF`): the crouch, the leap and the landing go on the stack one after the other at priority `0x69`. `0x4102AC` gives the leap's speed upward, `((dz + 6 * n * n) >> 1) / n`, where `n` is the number of frames that the way takes at the leap's speed forward (from `+0x1C4`).

**The shredder** (`0x48EE88`, `0x48F26C`) dashes for 9 frames before a charge, unless it has dashed since it last broke off (`+0x1F4`). It charges on states 13, 16 and 17. On every frame within `0x280` of its target, whomever the squad's record names takes 2 damage, at least 2. A wound makes it jump as every ground Hydran does, and jolts it (state 21 at priority `0x78`, `0x48EB94`).

**The royal guard** (`0x47F53C`, `0x47F76C`) ends his charge within `32 * (+0x154) + 0x3C0` of the target. He alone has a rule for Defend:

- **The ward.** The condition (`0x478698`) puts a rule of his own before "target the closest player" (`0x478890`). The ward (`+0x1F4`, a pointer to a position) is the player when the order names him, else the first member of the order's unit, dead or not, while anybody of that unit lives. When that member has a target, the guard takes it over, with the squad record's `+0xDA` and `+0xDC`.
- **The run** (`0x4789F4`) turns the fight on while there is a ward and a target. Otherwise the guard steers for the ward (mode 2), or wanders without one.
- **The first guard** (`+0x16C`) stays with the ward, and the others charge as above. At the end of his tick (`0x478595`) a guard becomes the first when none of the first members is it, as many of them as live. That ends his Defend, which begins again with the other fight.
- **At his post** (`0x478C38`, `0x478CAC`, `0x4790A4`) the first guard goes halfway between the ward and the target, up to 64 to either side in x and y, and there faces a target that he sees. While the target is farther from the ward he circles the ward instead (mode 2): from `0xFA0` when the rule begins, then from `0x12C0` until it is back within `0xC80`.

One squad of the campaign defends: the two guards of `jug03`'s unit 6, whose ward is the queen (1270). They take over whomever [she](#the-bosses) is after.

**Their sounds.** After `hydran_actor_tick`, each class's tick plays what depends on the motion or on a timer. These timers draw `rand() & 0x3F`, and all but the guard's go on for the dead:

| Types | On a motion's first frame | By a timer |
| --- | --- | --- |
| 1150, 1160 | `0x11` and `0x0B` in turn for motion 6 | `0x10` and `0x0A` in turn after 20 frames and more, on Attack and Search & Destroy |
| 1190 | `0x01` for motion 6 | `0x00` after 70 frames and more, on Attack with a close listener |
| 1230 | `0x16` and `0x1C` in turn for motion 5, `0x17` and `0x1D` in turn, then `0x21`, for motion 7 | - |
| 1250 | `0x09` for motion 1, `0x08` when motion 0 follows motion 2 | - |
| 1260 | - | `0x10` and `0x11` in turn after 20 frames and more, on Attack, Defend and Search & Destroy with a close listener |

The bites also make a cloud (`particle_spawn`, `0x431EC8`). The port makes the draws for it but does not show it yet.

### Those who fly

Six classes fly: the flying berzerker (1040), the flying assassin (1060), the Hydran dropship (1200) and strikecraft (1300), and the marines' dropship (5012) and strikecraft (5028). They share a setup (`flyer_setup`, `0x432C3C`), a tick (`flyer_tick`, `0x433160`), a move (`flyer_move`, `0x433090`), the behaviors 13 to 20 and a steering of their own. The port has their rules in `src/standalone/ow_hy_flyer_rules.c`.

| Type | Setup | Height (`+0x154`) | Speed (`+0x1E4`) | Second speed (`+0x1E8`) | Turn rate in degrees (`+0x1EC`) | Steering width |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1040 | `0x41C940` | 10 | 150 to 199 | 200 to 249 | 25 to 34 | `0x140` |
| 1060 | `0x4323F0` | 10 | 150 to 199 | 200 to 249 | 25 to 34 | `0xE0` |
| 1200 | `0x49D240` | 40 | 150 to 199 | 200 to 249 | 15 to 24 | `0x1E0` |
| 1300 | `0x43A5A0` | 40 | 150 to 199 | 200 to 249 | 15 to 24 | `0x1E0` |
| 5012 | `0x428110` | 15 | 120 to 169 | 150 to 199 | 10 to 19 | `0x1E0` |
| 5028 | `0x49D8F0` | 20 | 200 to 249 | 200 to 249 | 10 to 29 | `0x1E0` |

All of them have the range `0xFA00` (`+0x164`), the close range `0x7D00` and a probe `0x1900` long. They keep most of what a ground Hydran has in other places:

| What | Ground | Flyers |
| --- | --- | --- |
| the lists of the fight, the brain, the steering | `+0x184`, `+0x188`, `+0x18C` | `+0x180`, `+0x184`, `+0x188` |
| the nav point it goes to, whether it faces its target | `+0x190`, `+0x19C` | `+0x18C`, `+0x198` |
| the hit points of the last damage roll, and its result | `+0x1A0`, `+0x1A4` | `+0x19C`, `+0x1A0` |
| the close range, the sight, the frames without a threat | `+0x1A8`, `+0x1D4`, `+0x1DC` | `+0x1A4`, `+0x1AC`, `+0x1B0` |
| the fight's frames, how long it lasts, its point and kind | `+0x1E0`, `+0x1E4`, `+0x1AC`, `+0x1E8` | `+0x1B4`, `+0x1B8`, `+0x1D4`, `+0x1E0` |

**The tick.** One who lives runs his orders, his targeting and his fight, then the steering, then the behaviors unless somebody has him (`+0x14`), and `actor_tick` with the move and the guns. The world's floor kills four of the classes where it kills at all. The two with wings stand on it (`0x453CCE`). `flyer_move` shows the actor where he is, and only then asks for the ground, from 64 below him, and lifts him by half of what he is short of `32 * (+0x154)` above it. The radar signature is measured on what is shown (`0x453D5B`), without that lift. Then come the [damage roll](#flying-assassin) and, in every fifth frame, the look.

**The look** (`0x433278`): a target within `0x7D00` that nothing hides is seen. When it is within `0x280`, or within range and `0x200` (45 degrees) of the heading, that posts "unit is threatened" and alarms the squad (`0x4333CF`): as many of its first members as live get `+0x16A`. After more than 300 looks in vain an actor forgets that again.

**How they fly.** The rules turn a flyer in yaw and in pitch at the same time, each with a behavior at priority `0x69`: on the spot when it is more than 341 (30 degrees) off, for the pitch from 341 on (states 16 and 19), and else on the way (17 and 20). State 13 at `0x64` drives ahead. While one of those turns is on top, no other begins. A turn in yaw also banks.

| Order | Run | What it does |
| --- | --- | --- |
| Patrol & Evade | `0x47FE64` (1040, 1060, 5028) | by the steering from nav point to nav point |
| | `0x428698` (5012) | the same, but straight |
| | `0x49D5B8` (1200), `0x43ABA0` (1300) | glides to the nav point in any direction, at the second speed, and turns to it (state 15) from 227 (20 degrees) on. How high it is does not count for arriving |
| Patrol & Defend | `0x48014C` (1060, 5028) | as Patrol & Evade, and checks its aim three times in four |
| | `0x43AED0` (1300) | glides, and turns to a target within range instead |
| Search & Destroy | `0x48048C` (1060, 5028) | on its route until it is threatened by a target, and then its fight |
| Attack | `0x4807AC` (all six) | its fight while there is a target. Else it wanders (steering mode 1) |
| Hold | `0x480A24` (the four crafts) | brakes, levels, and hovers: up and down in steps of 8, to the sides in steps of 2, each way for 20 to 39 frames and back (`0x410098`) |
| Fire On | `0x480B8C` (the four crafts) | hovers, and faces the nav point, which is its target. The angles that it goes by (`+0x15C`) stay those of the target before, and a fight that Attack has begun goes on |

The first patrol of a Hydran strikecraft begins with a start (`0x43A8E0`, `0x43AA40`; `+0x214`): slowly ahead, 10 to 19 frames of waiting, and level.

**Their fight** (`0x480E1C`, `0x480FF0`, `0x4812E8`; all but 1040) takes turns. Kind 0 goes for a place `0x140` above the target, until within `32 * (+0x154) + 0x3C0` of it or damaged. The next time, when the target is within `0xC80`, kind 1 goes for a point ahead of the target: `0x1F40 + 32 * (rand() % 50)` along the target's own angles, turned by up to 24 degrees up and 49 to a side. That lasts 120 to 169 frames, or until the target is `0x1900` away. `+0x1E0` starts at 1, so the first fight begins with an approach.

**The flying assassin after a glider.** While its squad is after the player, "choose attack plan" (`0x432A14`) picks another fight as soon as his glider is out (`0x481A80`, `0x481D80`, `0x4823E0`), and the usual one when it is in:

- Kind 0, from `0x7D00 + 0xC80` on: at him, until within `0x7D00 - 0xC80`.
- Kind 1, one time in two but never twice in a row: close behind him, until within `0x12C0`.
- Kind 2: to a point beside his way, `0x2580 + 32 * (rand() % 150)` ahead of him and 30 to 59 degrees to a side, or 50 to 99 after kind 1. The point moves along with him. Within `0x12C0` of it the assassin circles him (steering mode 2).
- Kind 3, with less than half its hit points: away from him (mode 3), until it has three quarters again. Out of his sight, or half its range away, it gets one back when the frame counter is a multiple of `50 / ticks + 1`. It leaves little bursts behind (`0x482120`).

The speeds are 120, 60, 80 (60 while it circles) and 50, times the ticks, and the drive takes the ticks once more.

**The flying berzerker** (`0x41D158`, `0x41D28C`, `0x41D5C4`) carries its target off. It goes for a place `0xA0` above it, and within `0x1E0` seizes it, unless somebody has it already or the berzerker has less than 25 hit points left. The player is seized as by an assassin (`0x46E46C`); anybody else's `+0x14` is set. Then the berzerker is off for 120 to 169 frames, wandering. After its move (`0x41CD70`) it puts whom it has 64 ahead of itself and 128 below, turned as it is; the player loses his speed as well. It lets go after half of the time, when it is hurt, or when the player's jetpack comes on. While it has the player, "stay with captured target" (`0x41D674`) keeps him its target, unless it has had somebody else before (`+0x20C`). A Hydran that is held does nothing of his own. A marine's tick never asks, so he goes on walking in the air.

**Their steering** (`0x419248`, an object of `0x9C` bytes at `+0x188`) works in three dimensions. It probes toward the target or a wander point, `0x1900` ahead or as far as that is, and leaves the angles of the last clear probe for the rules (`+0x12`). An obstacle turns the next probe aside by 170 more, and up by 113 (`+0x98`). After a full turn the step is halved, down to 11. No probe looks up by more than 682 (60 degrees). The wander points of the three modes:

| Mode | Where | How long, times `ticks / 5` |
| --- | --- | --- |
| 1, about | `32 * (150 to 299)` from the actor in x and y, `32 * (0 to 29)` in z | 150 to 199 |
| 2, about the target | `32 * (0 to 299)` from it in x and y, `32 * (0 to 19)` in z | 150 to 249 |
| 3, away from the target | `0x2580` to `0x2580 + 32 * 49` from the actor, up to 39 degrees to a side, 20 up or down | 150 to 249 divided by the ticks |

**The wings** of the two are [animations](#parts-that-move-by-themselves) in their models, `flyingberzerker.dpc` and `flyingassassin.dpc`, that run with every frame of the game, seen or not (`0x4DF338`): the beat has ten frames of more than 4 ticks each, one after the other, and the assassin's glide one of four at random for more than 9. All of a class share the model, so they beat their wings together. The draw slots (vtable `+0x1C`, `0x41CC04` and `0x432704`) have each of them glide when it looks down by 10 to 90 degrees, and beat its wings else. The berzerker's tenth frame and the assassin's second are heard (`0x6B`), and so is an assassin that goes over from the glide to the first half of a beat. The glide's frame draws from the generator, [with the picture](#parts-that-move-by-themselves).

**Their sounds.** The two with wings growl by turns (`0x06` and `0x07`, `0x12` and `0x13`) while they have a target and the listener is close, every 70 to 196 frames. The marines' crafts are heard when they begin to pull, up to a speed of 70 (`0x70` at `0x428405`, `0x86` at `0x49DC2D`).

`tools/emulate_hydrans.py` runs [whole squads](#whole-squads) of all six. `tests/phase4/test_squads.c` has them in a level: the player and a marine are carried off, a craft fires from where it is, and dropships go down.

### The turrets and the vehicles

Five classes have no rules at all: their own code says what they do. The turret (1100) and the infighting hopper (1240) are the actor itself (vtable `0x5261F8`), with nothing around `actor_tick`. The truck (5040), the launcher (5050) and the tank (5060) have a setup, a move, a weapon slot and a tick of their own (vtable `0x526230`). The port has all five in `src/standalone/ow_hy_vehicle_rules.c`.

**The turret.** Its squad's target is its own (`0x453714`): the actor that the record names (`+0xDC`) when the kind (`+0xDA`) is 1, and nobody when it is 0. It turns to it by 8 a tick at most, in yaw and in pitch, and never looks up or down by more than 900 (79 degrees; `0x453798`). In one update of four in which it has a target it shoots (`0x453B08`), straight ahead, even while it is still turning and whatever is in between. All it asks is that a slot is ready, by a draw when it has two, and that the square of the distance is below that of the range.

**The infighting hopper** runs the same code, but its move and its draw slot ask for type 1100 (`0x4537B1`, `0x453772`). So it never turns, and its visual gets no place and is never shown: nobody sees who is shooting, and no shot can hit it (`0x477B06`), though a blast can. Its shots (weapon 22) find their target by themselves. Dead02 has two of them, which come in when the player has got the inertial dampener. The port shows them where they stand, and there they can be hit.

**Where a vehicle goes.** Its tick (`0x4A4F1C`) first asks the squad's order (`0x4A52DC`) for a goal (`+0x188`) and whether the vehicle holds its fire (`+0x1F8`):

| Order | Goal | Holds its fire |
| --- | --- | --- |
| Patrol & Evade | the nav point of the squad's step | yes |
| Patrol & Defend | the same | yes, but while they have a target one vehicle at a time stops and shoots, and so does each that has got there and waits for the others (`+0x46`) |
| Search & Destroy | the same | no |
| Attack | the unit, if it is the player or anybody of it is left, or the nav point. That is the target as well, and within `0xF00` of it the vehicle stays where it is | no |
| Defend | 3,200 from the unit or the nav point, toward the target | no |
| Hold | the nav point, or where it is | no |
| Freeze, Exit | where it is | yes |
| Hide Behind | 3,200 from the unit or the nav point, away from the target | yes |
| Escort | the unit's squad | no |
| Fire On | where it is, with the nav point as the target | no |
| Hunt | the squad's target, as on Attack | no |
| Flee | 4,096 away from the squad's target, on its own level | yes |

With nobody to go after, it stays and holds its fire. Whose turn it is on Patrol & Defend is one number for all vehicles of the game (`0xF853C4`), which moves on after 45 to 74 updates of them (`0x52BBDC`). For a squad of one it becomes 2, so a vehicle that is alone, as all in the campaign are, never stops to shoot on this order.

**The way there** (`0x4A5E3C`). The vehicle drives straight at its goal (`+0x1A0`) when nothing is between the goal and a point `0x140` above the vehicle, and there is ground 960 along the way (`0x4A6144`). Otherwise it looks for a way round, a direction with each update: from one side to the other in steps of 113 (10 degrees), each time further round, and as far off as the goal is. When nothing is free up to half a turn to either side, it tries behind (the part of the distance, `+0x1B4`, turns from 1 to -1), and after that no more than a 1,921st part of the distance. A free point becomes its way (`+0x19C`) until it is within `0x140` of it. The marines look for their detours alike (`0x4A05E8`). At last, while the player is within `0xFA00`, others of the squad within `0x280` push it away (`0x4A623C`).

**How it drives** (`0x4A4E90`). It turns by 12 a tick at most (`0x4A635C`) to what it looks at (`+0x194`): its target, or its way while it holds its fire or has none. It goes ahead only while the way lies ahead of it rather than to a side, by 4 a tick at most, and each update takes three parts of the last speed and one of the new one, in whole numbers. At the game's 30 frames a second, with two ticks each, that makes 4 or 5 units a frame. At more than 35 frames there is only one tick to a frame, and a quarter of 3 is nothing: a vehicle hardly moves. The standalone steps 30 times a second, whatever it draws. The ground lifts a vehicle and tilts it by 10 a frame at most (`0x4A66FC`), but nothing brings it down again except its own way down a slope. The visual keeps the angles that it had before it turned.

**Its guns** (`0x4A4BE8`) work as the marines' (`0x49EB14`), with two slots. It has the squad's target only while nothing hides it (`0x4A4B2C`). In three updates of four it looks at its slots and takes the first one that is ready and in range and wins a draw. It fires within four fifths of the range (weapons 0, 3, 12 and 13 all of it) at what lies within 256 (23 degrees) of its heading, and up to 63 or 126 lower when that is close by. Then it waits for as long as the shot can fly and up to half as long again, but each update may draw not to. When neither slot wins its draw, readiness and range are the second one's, and yet the first one fires. The second slot is full again with every update. The launcher fires at nothing lower than 64 (5.6 degrees) above its horizon.

**The muzzles.** `actor_set_weapon` (`0x453608`) tells `player_set_field` who holds the weapon, and that sets where a shot begins, from the actor's place and turned as his visual is (slot `+0x24`): 96 above the Hydrans and the crafts, 1,024 ahead of the turret and 320 above it, 640 ahead and 320 above for the tank's first weapon, 64 to the left, 160 ahead and 480 above for its second, and 64 to the left, 160 ahead and 416 above for the launcher's.

`tools/emulate_hydrans.py` runs [whole squads](#whole-squads) of all five. `tests/phase4/test_squads.c` has them in a level: a turret turns until its shots find the player, a truck goes from nav point to nav point, a launcher waits for something in the air, and a tank fires on its way.

### The bosses

Four units of the campaign are the only ones of their class: the master of Jug01 (1000), the rail car of Dead04 (1140), and the queens of ANUB05 (1170) and jug03 (1270). The port has them in `src/standalone/ow_hy_boss_rules.c`.

**The master** (vtable `0x525E78`) is a ground Hydran with 20 hit points and no weapon. Most of its [rules](#the-rules-by-class) are the common ones. On Hold (`0x41E18C`) it wanders, with a target or without. On Freeze (`0x41E368`) it stands for 32 to 160 frames, or one time in eight turns by up to 89 degrees. When it is hurt (`0x41E08C`) it cries (`0x04`) three times in eight, and always the first time. All that its tick adds (`0x41DF94`) are cues for the music.

**The rail car** (vtable `0x5261C0`, 240 hit points) hovers, and drives in all directions without turning first.

- *On its way* (Patrol & Evade `0x47CF74`, Patrol & Defend `0x47CBD0`) it goes straight from nav point to nav point, up and down as well. On Patrol & Defend it faces a target within `0x1F400`. On Hold (`0x47BD3C`) it stops, and turns to a target that is 341 (30 degrees) or more off its heading.
- *The hunt*, for Attack (`0x47BF44`, `0x47C1BC`, `0x47C8AC`), keeps it 960 above its target, give or take 640:

| Kind (`+0x1E8`) | When | What it does | Until |
| --- | --- | --- | --- |
| 0 | the target is more than `0x1F400 + 0xC80` away | stands | it is within `0x1F400 - 0xC80` |
| 1 | it is more than `0x13880 + 0xC80` away | steers for it | it is within `0x13880 - 0xC80` and in sight |
| 2 | nearer than that | the same | it is within `0x1F40` and in sight |
| 3 | the same, after kind 2 | steers for a point far from the target | it is within `0x12C0` of the point, the target is `0x125C` from where it was, or `(300 + rand() % 200) / ticks` frames have passed |
| 4 | a quarter of its hit points are left, or fewer | flees from it (steering mode 3) and burns, and gets 2 hit points back when it is `0x7D00` or more away and the frame counter is a multiple of `50 / ticks + 1` | half of them are back |

- *Its guns* (`0x47B5F0`, `0x47B970`) are six at fixed places: weapon 23 in the middle, 37 and 39 beside it, 38 twice behind these, and 35. `0x47CA10` chooses. For a target within 227 (20 degrees) of the heading it is the first, seven times in eight, and the pair beside it, one time in two, when it sees the target. For a target to a side it is the pair behind, seven times in eight, whether it sees it or not. While it drives along its route only the last one may shoot, on the twelfth frame of the motion.
- It roars (`0x93` and `0x94` by turns) when it sees its target for the first time and then every 60 to 123 frames, and breaks up in six bursts around it (`0x4544AB`).

**The queens** (vtables `0x526D10` and `0x525A3C`) hang from a ceiling and from a wall, and never move. They have the ground Hydrans' rules for a target and no others. The code of the two is the same but for what this table says:

| | 1170 | 1270 |
| --- | --- | --- |
| Hit points, armour | 120, 4 | 180, 6 |
| Tick, damage, weapons, end | `0x475D8C`, `0x475B28`, `0x475C08`, `0x4767F4` | `0x446E90`, `0x446E38`, `0x446B50`, `0x4478FC` |
| Second weapon | 22, which it never uses | 34 |
| What all of the class share | `0x748520` to `0x74852C` | `0x657600` to `0x65760C` |

- *Her shell* has ten frames (`+0x17C`, `0x4169B8`). Unless it is all open, only a quarter of a hit gets through, at least 1, and her armour comes off that. It opens when she has just lost hit points and her gun has all of its rounds. The very first point does not count (`+0x1A0` starts one below her hit points). It shuts when it has been open for `(200 + rand() % 100) / ticks` updates, a number that each update draws anew, and the gun has turned back.
- *Her gun* is a part of the model that turns by up to 113 (10 degrees) an update, in yaw and in pitch (`0x4769A0`), first to the target and then to and fro by 5. From the moment that it has pointed at the target she fires weapon 36, with the common spread, from `0x6A0` below her place in her own angles. 1270 fires 34 as well.
- *Her end* (`0x476095`). Below 30 hit points she burns. Below 10 her shell is gone, and only a quarter of a hit counts from then on. Below 5 she bursts, and what is left of her sinks by `0xA0` an update. Her hit points are set to 3 each time until she is `0x1900` down. Then she loses one an update, and the last one makes her squad's end. The mission's script goes by that, some 44 updates after the burst.
- *What stays* is the model in its last state: the original clears `+0x10` of her visual and leaves `+0x0C` set (`0x476948`, `0x476985`), so she can be seen and no shot meets her.
- She cries (`0xA0`, `0xA2` and `0xA3` by turns) when she is hurt for the first time, every 20 to 35 updates while she is open, and when she dies.

Their models, `queen.dpc` and `queen_jug.dpc`, have a switch with the id type + 2 for what is left of her: whole, burning, without the shell, gone. The shell's frames are at type + 4 and, burning, at type + 5. Joints without a bone carry the gun (type + 3 and type + 8) and the head that sinks (type + 6), and type + 7 is what breaks up. When 1170 is gone her head is not in the model any more, so nobody sees it sink. Of all the Hydrans' models only these two have solid volumes (opcode 8) that depend on what they show: one for the body as long as there is a shell, and one that turns with the head when it is all out. Without a shell there is none, and a shot has to pass within half of her size (2,360 units), as with anybody else whose model it misses ([Projectiles](#projectiles)).

`tests/phase4/test_squads.c` has the four in a level. With the game's files it also looks at where a queen's head is drawn, and shoots at it.

### The steering

The Hydran ground actors carry a steering object at `+0x18C`, built on the body (`hy_steer_ctor`, `0x417FE8`; vtable `0x525778`). The rules that walk somewhere other than straight at a nav point give it a target (`0x418238`, a pointer to a point) and a mode (`0x4182AC`), switch it on (`0x4180BC`) and steer by its heading (vtable `+8`, `0x418240`); a reset (`0x4180C4`) switches it off. `hydran_actor_tick` ticks it (vtable `+0xC`, `0x4182D8`) after the four rule sub-objects. While it is on, each tick:

1. **Progress.** In modes other than 1, with a target, it counts frames (`+0x58`), and once the count passes 100 (every 102 ticks) it compares the distance to the target with the last one (`+0x64`). Blocked and no more than `0x280` nearer or farther, it evades: it aims `0xC80` to one side in the body's frame (the side `+0x10` gives) for `50 * n` frames. n (`+0x80`) counts the evasions in a row that start within `0x640` of the last one's place, up to 10.
2. **The aim.** Mode 0 aims at the target. Modes 1, 2 and 3 aim at a wander point (`+0x48`), drawn again when its frames run out or the actor comes within `0x280` of it (`0x140` in mode 2). Mode 1 draws it within `399 * 32` of the actor, mode 2 within `29 * 32` of the target, and mode 3 from `0x640` to `0x640 + 49 * 32` away from the actor on the side away from the target, turned by up to 79 degrees. While blocked, each mode instead picks a point straight back from the last obstacle (along its normal): `0xC80` to `0xC80 + 99 * 32` from the actor in mode 1, `0x640` to `0x640 + 49 * 32` in modes 2 and 3. A wander lasts `(rand() % 200 + 300) / ticks` frames in mode 1, `(rand() % 100 + 200) / ticks` in modes 2 and 3. The original never runs modes 2 and 3 without a target: their draws read through it.
3. **The probe.** It casts a ray (`world_probe_ray`, `0x4C8F64`, which stops at the first hit) from the actor toward the aim. The ray is as long as the probe (`+0`, `0x3C0`, shortened to the aim's distance), level in the body's frame, and turned aside by the side times the turn (`+8`, 4096 a full turn). A hit whose normal's z is above `-0xC00` (`-0x400` on a heightfield) is an obstacle. When nothing is hit and the actor is within `0xC80` of its saved position (`+0x138`), it tests the ground at the probe's end (`ballistic_ground_test`, `0x437F04`). A drop of `0x2580` or more, or ground whose normal's z is above `-0x60E` (`-0x400` on a heightfield), is an edge.
4. **The result.** An obstacle or an edge turns the probe further aside by the turn step (`+0xC`, `0xAA`). Past a full turn, the turn starts over at 0 with half the step, never below `0xB`; at an edge the probe then grows to at least `0x1E0`. It sets the body's mode (the actor's `+0x11C`) to 0 and the state (`+0x28`) to 2, and takes the side away from where the aim lies (from the obstacle's normal when the turn has just started over). A clear probe resets the turn, the step and the probe's length and sets the state to 0. It also keeps the probe's angles (`+0x12`) and end (`+0x1C`). These are the heading, which reads as -1s once the actor is within `0x80` of that end.

`rand_bit_half` (`0x410060`), which picks the wander's signs, returns 1 or -1 from one draw.

**The port** (`src/standalone/ow_hy_steer.c`) does all of this. `tools/emulate_steering.py` runs the original's object under emulation on a script of 1,195 ticks: walking at a target, held by walls until it evades three times, edges of each kind and their limits, floors and heightfields, a far target, the three wander modes, and switched off and reset. `tests/phase4/test_hy_steer.c` runs the same script on the port, and every tick matches the original's, draws included. The scripted rays isolate steering. In a level, `world_probe_ray` writes its width to `0xF8D390`, also the result block's `+0x30`. The segment test (`0x4C85DC`) expands each bounding sphere and the box test adds the width to each plane offset. See `src/hook/heightfield.c`, `ow_col_hierarchy_probe` in `src/standalone/ow_collide.c` and `test_hierarchy_probe_margin`. Ordinary sight rays use zero width. The walking assassin uses `0xA0`.

### The squads' tick

`units_update_tick` (`0x411E78`) runs every squad in order. For an active squad with anyone alive (byte `+0x3B`) it counts the abstract-combat cooldown `+0xE4` down, then:

1. **The scan.** The 16-bit timer `+0xE0` counts down in the frame's 70 Hz ticks; at 0 or below the squad looks for a target (`squad_acquire_target`, `0x413FE0`) and draws the next wait, `(rand() & 0x1F) + 0x69`. The timer starts on the load's draw, `rand() & 0x1F`. This comes before the members' tick.
2. A materialized squad ticks its members, takes the first live member's position and angles, and fights in the abstract on commands 1 to 5 (`squad_abstract_combat`, `0x4119C4`, when `+0xE4` has run out and the target is a unit); on Exit (7) it gives its visuals back and goes inactive. An unmaterialized squad runs its order (`squad_unmaterialized_order_tick`, `0x411B7C`):

| Command | Moves to | Fights in the abstract |
| --- | --- | --- |
| 0 Patrol & Evade | the nav of its step | no |
| 1 Patrol & Defend | the nav of its step | yes |
| 2 Search & Destroy | the nav of its step, while it has no target | yes |
| 3 Attack | its unit (target type 0: the player, or a squad with anyone alive) or point (type 2) | yes |
| 4 Defend, 5 Hold | — | yes |
| 7 Exit | goes inactive | — |
| 6, 8, 9, 10, 11 Hunt, 12 Flee | nothing | no |

3. The squad's position is then averaged into `+0x54`, over as many members as live, from the first one on. A squad of the player's (`+0xA5`) takes his position and angles and a copy of the order he has for it (`0xA026DC`), which its members follow from the next tick on.
4. **The waypoint tick** (`0x411808`) for an active squad with anyone alive, whatever its order: when the squad has reached the nav of its step (`+0x98`), it posts "unit reaches nav point" (event 1, the unit, 4, the nav), then moves to the next step and wraps at the count of the order it has after the event. A Hold at the current location writes no count or nav into its record, so on a record nothing used before (the squad array at `0x530014` is never cleared) it reads nav 0, and a squad on Hold within nav 0's radius posts the event every tick. The port reads the record that way.

**The abstract move** (`squad_abstract_move`, `0x4124DC`) steps the squad's position toward the target by `(ticks << 5) / 2` (`ticks << 7` for six flying types) along the distance `min / 2 + max + |dz| / 4`, in 32-bit arithmetic. The step is not clamped, so a squad closer than a step overshoots, and nothing keeps it on the ground: an unmaterialized squad moves in a straight line, height included.

**The order record** (`unit_orders_parse`, `0x4829C8`). A squad's order is 16 bytes: the trigger, the command (`+4`) and target type (`+5`), then by target type a count (`+6`) and bytes from `+7`. A unit or model target writes a count of 1 and the low byte of the first parameter, a point a count of 1 and the second parameter (a nav point), a list of points its count and nav points; an area or the current location write nothing. A unit without orders gets Hold at its current location with a count of 1. `unit_create` starts every squad on its first order (`+0xA7 = 0`), whatever that order's trigger, and a trigger moves a squad with two orders or more to the last order waiting on it, restarting the step only when the order changes (`orders_on_trigger`, `0x41427C`).

**Targets.** `squad_acquire_target` scans the actor list (`0x64B1DC`): every actor the factory made, appended as it was made (`0x435994`), with the players after the squads' members. For each live actor of another side the score is its signature (`+0x12`) less its distance divided by 32 (at least 1), plus 20 for the current target and 200 for a member of the squad an Attack order names, in 16-bit arithmetic. The highest positive score wins, the first one on a tie. Any actor found, the player's included, makes `+0xDA` 1, which is what stops an unmaterialized squad on Search & Destroy. In single-player levels the standalone runs this scan (`src/standalone/ow_ai.c`); elsewhere it still scores squads.

**The port** (`src/standalone/ow_ai.c`, `ow_units_core.c`, `ow_sim.c`) does all of this: the abstract move is the original's on cases run under emulation (`tests/phase4/test_hy_rules.c`), and the standalone's own checks of nav arrivals for squads are gone. In the round 2 recordings the eight unmaterialized squads that moved apart from the original on the first tick now match it: three for the whole recording, and the others until they materialize or take damage.

### Whole squads

`tools/emulate_hydrans.py` makes squads of one to five members with `unit_create` and runs them through `units_update_tick`, of all 28 classes that are not marines. The world around them is arithmetic: what is in the way of a look, what the steering's probes meet, and how high and how steep the ground is all follow from the coordinates. Orders change, the player, his marines and the others move and look their own ways, targets come and go, members are wounded and die, and now and then everybody else is put at one of the distances that the class's rules ask for. In one scene of three a script calls the squad back as soon as the last one has died. A ground class has 96 scenes of 120 updates. A class that flies has 96 of 192, on more levels than one, with nav points and a player who can be far away, a world that can end where they are, and a glider that comes out and in again. The turrets and the vehicles have 96 of 120, on more levels than one as well, and half of them with weapons that they never have in the game, but that their code asks about. The bosses have 96 of 320, many of which begin with few hit points left.

`tests/phase4/test_hydran_squads.c` plays the same scenes on the port. After each of the 440,832 updates the two agree on every member's place, rules, steering, stack, weapons and motion, on the frame that his model shows, on what was asked of the world and in what order, on the sounds, on what they tell [the music](#music), on who hangs where, and on the generator's state.

The comparison found these mistakes in what the port already had. All are corrected:

- The actor that a squad's record names for an ordered unit (`+0xDC`) is the last member whose rank (`+0x150`) is 0 (`0x47D897`). The dead keep the rank that they had, so it need not be somebody alive.
- A dead member who still has his visual goes on with what his class's tick adds after `hydran_actor_tick`: the defenders draw a number on every update, and several classes still growl.
- Whoever falls out of the world dies as from a shot, with the jump, the fragments and the sounds. A squad's end is told at that moment, before the rest of his update.
- A unit stays the target when the order that named it changes, and a target who dies stays the target, where he fell, until the squad's next scan.
- The player's number (`+0x38`) is his place in the list of actors, after all the squads' members (`0x435668`). So "target other stuff" can take him by it.
- A squad can be called back while its last member is still at his update: Mik01 does it with its defenders, who fall out of the world. He is whole again then and goes on (`0x453D05`), without a visual. The formation they come back in is turned as the squad was when that update began (`0x411EF3`); the port had kept the angles of the time when it last came into sight.
- The radar signature goes by how far the visual has moved (`0x453D5B`), which for a flyer is not how far he has moved himself.
- The world's floor does not let the two with wings pass, it only does not kill them.
- A dropship of the marines that goes down stays in its squad's count until the squad's next update (`0x453EED`), for whatever goes by that count.
- The growls were drawn but not heard: `0x1E` and `0x1F` for the laborer, `0x18` and `0x1A` or `0x20` for the defenders, the table at `0x5279D0` for the assassins.

It also met mistakes of the game's. The first ones could end it or leave somebody stuck:

- An assassin that dies while it holds the player, and whose squad is after somebody else by then, looks for its captive at place -1 of the list of actors and writes through what it finds there (`0x41A66C`). The player stays held, if the game survives it. The port lets him go, and the tool makes the original do the same.
- Whoever is called back in the middle of his update has no visual. The laborer and the shredder read its number for a sound all the same (`0x4450EC`, `0x48EA71`), and whoever fires in that update reads its matrix (`0x453A58`), so the game would crash. The tool has zeros there, and in the port the shot starts where he stands.
- A flying berzerker has no answer to its own death (vtable `+0x30` is the plain `actor_die`). When it is shot while it carries the player, he stays held (`+0x48`) and does nothing of his own any more, unless another one or an assassin seizes and drops him or he starts anew. A Hydran would hang in the air for good. A marine goes on, but is not seized again. The port lets the player and the Hydran go.
- It goes by its squad's target of that moment whom it lets go of. When that has become somebody else, it lets go of number -1, which writes in front of the list of actors (`0x41D3A9`, `0x41D658`), and the player stays held. The tool leaves that write out, and the port lets him go once nobody has him.
- A craft whose fight is still on when it gets Fire On, but whose target was lost just before, reads that target's angles at address 0 (`0x480E90`) and the game would crash. The tool has zeros there, as the port.
- Nobody sees an infighting hopper, and no shot can hit one ([above](#the-turrets-and-the-vehicles)). The port shows it, and so the tool gives its visual a place.
- A vehicle on Hide Behind an area or a list of points takes the frame's ticks for the address of a place (`0x4A5982`), and the game would crash. In the port it stays where it is. No mission has such an order.
- What the queens of a class share is never set back, not even with the next mission: that one has cried, that she has burst, and how far her model has sunk. After one has died, the next one in the same run of the game would not cry when she is first hurt, would not burst, and would be gone at once. The port starts afresh with each mission.
- 1270's second gun compares the square of the distance with the product of the ranges of both her guns (`0x446E03`). So it reaches as far as the two do on the mean. The port has kept that.
- The rail car's point beside its target takes the cosine of a random angle for x and of another one for y, and divides by 1,024 instead of 4,096. It is up to four times as far off as the numbers say, and more often in a corner than ahead. The port has kept that too.
- It takes a coordinate of exactly -1 for no point at all (`0x47C5CA`), so it can stand still because its way leads through x = -1. So does the port.

### How squads end and come back

**A hit** goes through the member's damage slot (vtable `+0x08`). `actor_damage` (`0x454900`) does nothing to an invulnerable one (`+0x44`). `actor_damage_hp` (`0x4548DC`) takes off what the armour leaves, but at least the weapon's minimum, and posts "unit receives damage" (event 1, the unit, 2; or 1 when he has lost nothing), for the deadly hit too (`0x4547A1`). `trigger_match` (`0x485B98`) lets an event of 1 to 3 fire every trigger that waits for less, so a deadly hit counts twice for whoever counts hits: once as a hit and once as the death. Anub02, Dead04, OASIS5, Rag03 and rag05 do. The impacts follow (`0x45498A`), and at last a ground Hydran jumps (`0x448128`), even an invulnerable or a dead one.

**A death** (`actor_die`, `0x453EA0`, the vtable's `+0x30`) sets the hit points to 0 and takes one off the squad's count (`+0x3B`). If the player could see him (the visual's `+0x0C`), it goes by the class (`0x45451D`):

| Types | Breaks | Rises first | Burst | Sounds |
| --- | --- | ---: | --- | --- |
| 1000, 1020, 1030, 1060 to 1090, 1110, 1150, 1160, 1190, 1210, 1230 to 1260 | yes | 160 | `0x180` | `4F 48 4F` |
| 1040 | yes | 160 | `0x280` | `4F 4E 48 4F` |
| 1100 | yes | - | `0x1E0` | `6D 4F 4E` |
| 1140 | yes | - | six all around it, `0x280` to `0x660` | `93 4E 4F 9A 54 69 48` |
| 1170 (`0x4767F4`), 1270 (`0x4478FC`) | yes | 160 | `0x1400`, 6,400 units below | `A3 54 48` |
| 1200, 5012 | no | - | `0x780` | `4E 4F` |
| 1300, 5028, 5040, 5050, 5060 | yes | - | `0x500` | `6D 4E` |
| 100 to 450 | no | 160 | `0x280` | `4F 4E`, and `33` (a woman's is `32`) but for the player's squad |

Whoever breaks takes one of the four slots for fragments in the whole game (`0x4E4B08`) and draws 12 times for it, or not at all when none is free. The last member's death posts "unit is destroyed" (3), and the squad stays active. A dropship of type 5012 is not taken off the count (`0x453EED`), so its squad counts as living until its next update in sight finds nobody. When two of them go down before that, neither is the last by the count, and nothing is posted. In the recording of Mik01 it is shot out of sight and stays at flags 3 with 0 hit points to the end.

**The script** kills a squad with `unit_kill` (`0x414364`, for "eliminate" as for "clear active"): everybody who lives dies as above. Two squads of Mik01 and five of Rag03 end like this. "Initialize" (`unit_activate`, `0x4143E0`) is more than switching one on. The squad becomes active on its first order, everybody is back with full hit points, and they stand around the `.MIS` position in formation at the load's distance, turned by the matrix that the squad's last update began with (`+0x68`). Nobody is seen at first: the visuals are given back, and the cooldown is 90 ticks. Sound `0x61` comes from each place. It posts nothing. Mik01 calls its three defenders back whenever they are dead, Dead04 two flying berzerkers every five minutes, and OASIS5 two squads of laborers once each. For a unit flagged as the striker, which no shipped mission has, the action only sets `0xA03805`, and nothing reads that.

**The check.** `tools/emulate_squad_ends.py` lets two members of a squad of each of the 36 classes die, the second one with no slot free for his fragments, hits members of two marine types and of the 13 other types that the port hits one by one, and has five squads killed and called back by the script. `tests/phase4/test_unit_actors.c` gets the same places, hit points, events, sounds, bursts and generator states. `tests/phase4/test_squads.c` plays the scripts in a level.

In the port `ow_ua_member_damage`, `ow_ua_member_die` and `ow_ua_revive` (`src/standalone/ow_unit_actors.c`) are these three, and `ow_sim.c` has the events and the actions. A squad that the port still moves as a whole also loses its hit points as one, and all of it bursts together when they are gone.

### Whole missions

The checks above each run one part of the program in a world made of arithmetic. `tools/emulate_game.py` runs all of it: `outwars.exe` from its first instruction, in Unicorn, with the game's own files. `tools/win32_emulator.py` stands in for Windows, DirectDraw, DirectInput and the sound library, as far as the program asks for them. The tool has it load a mission, presses keys and moves the mouse (for which it has to be given the defaults, because without a registry the program takes it that there is none), sets its clock, and writes down each update as [the recorder in the real game](traces.md) does: the player, the script, every squad, the generator's state. `compare` then plays the same keys in this repository's engine and says what is not the same.

**Is that the game?** `again` plays the eight recordings of the real one, with their keys and their clocks. All 6,882 updates come out the same in every field. In two updates of Anub01 another number of draws went before, for something that the real game's picture drew.

**What it has played.** All 27 single-player maps ([26 campaign missions and IA01](campaign.md#retail-order-and-transitions)), dozens of times for up to a minute each and once for up to four, with a player who stands, walks, fights, flies and presses everything at once, at an even pace and at one that varies from 11 to 60 frames a second; every weapon, and every suit; and, with missions that begin somewhere else or whose script does something at once, doors in each level that has any, both locks with and without their key, the lift, all of the script's effects, the squad that joins him in Rag01, his own turning on him, targets that he keeps with the key for it, and structures that he or the script destroys. On 23 December these were 1,119 recordings with 731,344 updates, 147 of them with a mouse and some of missions that had been given another one's music, and the port does the same in all of them, from the first update to the last. (In the long ones he is whole again before every update.) Since 29 December that counts the random numbers of whole frames too ([Current measurements](traces.md#current-measurements)).

**What it does not show.** The comparison has the player, the script, the squads, the generator's state after the update and after what moves by itself in the picture, the picture's view, and since 23 December [what is heard](#what-is-heard) with the music. How things look is not in it. The picture is compared [by itself](renderer.md#the-same-picture-without-a-graphics-card).

**What it found.** Until 23 December the port was wrong in this, and nothing had shown it:

- Doors, keys, locks, the lift, what the places do to him, what most of a script's effects do, napalm, pickups, falls, crashes and deaths went by rules of our own, and some of it did nothing at all.
- The dead stopped shots and lay in the way ([Marines](#marines)). Whoever dies by a shot is out of the player's way in that same update.
- The [grid of empty cells](#the-empty-cells) was not looked at, so that a player close to a wall touched it a little too early.
- Ramps went by the last place only, and not by what the query before had found ([The player's update](#the-players-update)).
- A squad out of sight goes on when its target is dead, and on Search & Destroy it stands for any target, not only for the player (`0x4119C4`, `0x411B7C`).
- The flyers see through the ground: only something solid hides their target (`0x4332C7`).
- The steering takes a slope at the end of its probe for an obstacle, because that look at the ground writes its answer over the probe's (`0x418E9E`).
- A Hydran that was after a squadmate goes on after him when he is dead, until it chooses again.
- Whoever gets a figure when his squad comes into sight is not to be seen before he has moved (`0x4534A0`).
- The suits come from files for the mission's climate (`0x48CFB0`), and two who wear the same share its joints ([Marine suit contact](#marine-suit-contact)).
- A player who is carried is seen, and hit, where his last update has left him, while the camera goes with his body.
- On the wings, with something under him, his nose follows what the shots have left, and that includes the terrain below them ([The player's update](#the-players-update)).
- The [parts that move by themselves](#parts-that-move-by-themselves) did not run, so doors that they open stayed shut, and the numbers that they draw were missing.
- A player who dies on his wings and does not tumble was gone for good. He is only until the next update, which shows every dead player whom no [place](#places) has taken away (`0x434010`), and then he flies on.
- When somebody seizes the player, the camera still follows the way that he aimed before ([The player's camera](#the-players-camera)). His next shots start from there.
- A marine who hovers beside his goal can make a small step more, by what the one before him has left on the stack: a motion that has just begun, or a Hydran that has looked for its target ([Marines](#marines), "Steps without a divisor").
- A cluster grenade's bomblets begin their way where they are, and not where it has burst, so that some of them come out of the wall that it has hit (`0x41E5A2`).
- Much of [what is heard](#what-is-heard) went by rules of our own. The shots' sounds stayed where they had been fired, as many of a sound played at once as were asked for, and all of them faded alike. Sounds from a level's own bank were taken from the common one, and the script's voices were played as growls. Some were missing, or came at another time or place: the lift, the force fields, what bounces, a mine on the ground, the click of an empty weapon, and all that a level has of its own.
- A shot with a blast that touches a squadmate is an insult to him like any other, and that comes before it goes off ([Marines](#marines)).
- In the air the camera leans half as far as the player, and as far as he does while a key rolls his wings. When something holds him his keys do not count (`0x47117C`), but the camera still went by them, and his shots began a unit too high.
- The bolt of jug03's queen went off like any other shot. It has to come back, with whomever it has met ([Projectiles](#projectiles), "The bolt that pulls").
- A shot that has not moved in an update can still lie in the ground (`0x4A8C9E`). So a decoy grenade at rest creeps along, a unit now and then.
- A player who falls to his death still has his keys. While he holds one that turns him, the walls that he brushes do not turn him along (`0x430AE1`).
- The wings opened an update too early and never folded, which the sound of a slow flight has told. And whoever folded them while he rolled had a camera that leaned too far from then on.
- Joint 1 of a suit, by which it is solid, was a unit or an angle beside its place at some times of a motion, and more than that for a player who walks sideways ([Marine suit contact](#marine-suit-contact)).
- The view of a mission's first update begins with the angle that the mission's file has, from 0 to 4,095 (`0x472CE6`), and is one 4096th beside its place in some of them.
- On his wings the keys for up and down were the wrong way round. Those that aim, turn him round, and take or fire a certain weapon were missing, and a count of the mouse turned him by a measure of our own ([The player's keys and mouse](#the-players-keys-and-mouse)).
- A ray of more than 46,340 units, which is 1,448 meters, meets nothing: the square of its length has 32 bits and is negative then, and the root of that is an error and 0 (`0x4C9154` to `0x4C9175`). So a marine takes the straight way to a goal that is far enough away, whatever stands in it.

**What cannot be the same.** A few things in the original depend on where something lies in memory. The tool and the port agree on an answer for them:

- An angle of a whole turn backwards reads the words beside the sine table ([Projectiles](#projectiles)). Only a seeker comes to such an angle. It is taken for no turn.
- An assassin that is after somebody else when it lets go frees nobody ([Whole squads](#whole-squads)), and the player stays held for good. The port lets him go.
- A register or a word on the stack that nobody has written: a marine's step without a divisor ([Marines](#marines)) and the player's front probe are kept, because what lies there is always one of a few things.

**For a change to the simulation** the test `phase4_recordings` plays all 169 small recordings of `traces/emulated/` in 17 seconds, if the game's files are there. When one fails, `emulate_game.py again --out` writes it out whole and `compare` says what is not the same ([traces.md](traces.md#5-recordings-made-under-emulation)).

## Names from the developers' logs

`units.ff` holds two debug logs that the developers left in the archive, `Brad.txt` and `Kirk.txt` (`tools/ff_tool.py list units.ff` shows them). The release exe prints none of these strings, so the logs are the only record we have of some original source names. Use them when naming the matching code, and record the source in the CSV's comment field.

| From | Names |
| --- | --- |
| `Brad.txt` | source file `winddraw.cpp`; `WinDDraw::initialize`, `WinDDraw::terminate`; `WinGame::OnActivateApp`; DirectDraw calls wrapped as `removeClipper` and `setCooperativeLevel`; "graphics update method" 0 and 4; "Sorted Display Modes" |
| `Kirk.txt` | game modes `GAME_MODE_REALTIME` and `GAME_MODE_SHELL`; keyboard mode `KEY_MODE_REALTIME`; `tweekInit`; `INPUTFIO` (input settings read from the registry); "MPC loading file" (what loads `.TPC` and `.DPC` files, and `sintab.dat` and `VGA8X8.FNT`, into RAM); `EnterMenuLoop`, `ExitMenuLoop`, `OnSysKeyDown` |

The developers' build sent this log to a monochrome monitor as well as to a file.

## Next

- `mission_load_world`: what `.GPC`/`.RPC` hold.
- ~~The renderer entry points~~ — mapped: `ddraw_init` (`0x4EE4AC`) → IDirectDraw2 → `d3d_query` (`0x4F05B8`) → IDirect3D2 → `d3d_create_device` (`0x4F08DC`), all on `g_displayDevice` (`0x1353B38`); see [renderer.md](renderer.md#where-to-cut-in). The Direct3D drawing path that reads the texture table starts at `0x4F15B4`.
