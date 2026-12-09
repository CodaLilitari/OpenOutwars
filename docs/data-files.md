# Data files (GOG 1.0 install)

The game's own files (GOG's `__redist`, `__support`, `app` and `commonappdata` folders left out):

| Path | Count | What it is |
| --- | --- | --- |
| `outwars.exe`, `owres.dll` | | game and English resource DLL |
| `QMIXER.DLL` | | QSound QMixer 3.03b |
| `units.ff`, `motion.ff` | | archives: unit definitions/models and animation (see `.ff` below) |
| `gry/*.gry` | 11 | unknown; per-planet (`a2`, `d4`, `o5`, `oc`, `r1`, …) |
| `structs/*.{tpc,gpc,rpc,dpc}` | 37/34/34/37 | per-mission compiled data (see below) |
| `misn/` | 292 files | 27 `.MIS` missions plus their `.PCX` maps/briefing art and `.txt` briefing text |
| `netmisn/*.mis` | 11 | network missions |
| `shelldb/` | 361 files | front-end screens: `.SPT` scripts, `.ff` archives, `.txt`, images |
| `movies/*.AVI` | 71 | cutscenes |
| `voices/**.WAV` | 872 | speech (commander, Judd, teammates, taunts, network announcer, shell) |
| `voices/taunts/taunts.txt` | | maps the ten network taunt keys of each pilot (`JUDD_T1` to `JUDD_T0`, `JETT_T1` to `JETT_T0`) to clip numbers (`juddtN.wav`, `jettN.wav`). `;` starts a comment and `END` ends the file. The retail file allows clips 1 to 47 |
| `music/` | 67 | 30 `TrackNN.ogg` (GOG's rips of the CD-audio tracks) and 37 streamed `.wav` pieces |
| `outwars.mml` | | multiplayer mission list: 11 names at a 64-byte stride, plus 44 zero bytes. Community notes say the game takes at most 15 and crashes on an invalid entry. `tools/mml_tool.py` lists, checks, rebuilds and writes these lists |
| `outwars.cmp` | | campaign mission list (fixed-width records) |
| `sintab.dat` | | 4 KB lookup table, apparently sine values |
| `vga8x8.fnt` | | 2 KB 8×8 bitmap font (256 glyphs × 8 bytes) |
| `outwars.chm`, `manual.pdf`, `refcard.pdf`, `readme.txt` | | documentation (the `.chm` replaces the original WinHelp `.HLP`) |

## Formats

### `.ff` archives (confirmed from the code)

Read by `ff_open` (`0x4CD344`) and `ff_open_entry` (`0x4CD5E8`), and listed or extracted by `tools/ff_tool.py`:

```
u32 count                        table entries, including a final sentinel
count x { u32 offset;            absolute offset of the entry's data
          char name[40]; }       zero-padded, sorted case-insensitively (the game binary-searches it)
data ...
```

The last entry is a sentinel: an empty name and `offset == file size`. Each entry's size is therefore the next entry's offset minus its own. All 22 archives in the GOG install parse this way. For example, `units.ff` holds 120 files (`.dpc`/`.tpc` pairs named after units, such as `assault_fa.dpc`), and the shell archives hold `.pcx` images.

How the game uses them:
- `ff_open` first looks for an `RT_RCDATA` resource with the archive's name inside the exe. Otherwise it opens the file, trying each directory in the search-path list (`g_searchPaths`, `0xFA2B70`) if the plain path fails.
- It maps the whole file read-only (`CreateFileMappingA` + `MapViewOfFile`) and reads entries straight out of the view.
- Shell screens share one archive (`g_shellArchive`, `0xFA3484`). It is opened by `ff_open_shell_archive` just before a screen's script is loaded and closed by `ff_close_shell_archive` right after (see the main menu at `0x4B7068`).

### `.MIS` missions

Missions are binary files written by the designers' "Mission Builder". Two functions read them with a byte pointer:

- `mission_load` (`0x482C30`) reads the header and the environment block, then stops.
- `mission_load_entities` (`0x483258`) reads the same two parts, then the body, and creates the objects and units as it goes.

Both accept the headers `"Mission Builder v1.8"` and `"v1.9"` and show an error box for anything else. Conventions:

- Strings are Pascal-style: a length byte, then the bytes.
- Numbers are little-endian `i32` unless noted, even where the game keeps only the low byte.
- Positions are in file units, which the game multiplies by 32.
- Angles are in degrees. The game keeps the low 16 bits and converts them to 4096 steps per turn.

`tools/mis_tool.py` decodes the whole format and rebuilds it: `--roundtrip` rebuilds every shipped mission byte for byte through JSON, and `--build` writes a mission from JSON. The files were made with SingleTrac's Mission Builder, which was later released to players. Each of the 41 shipped missions (27 campaign and 11 network in GOG, 3 in the trial) decodes with no bytes left over. All 41 are v1.9, so the v1.8 branch (no extra strings and ints in the environment block) is untested. Two fan-made network missions from 2021, made with the same Builder, also decode fully and rebuild byte for byte.

**Header.**

| Field | Type | Goes to |
| --- | --- | --- |
| version | pstring | `"Mission Builder v1.8"` or `"v1.9"` |
| title | pstring | `g_missionTitle` (`0xA01988`) |
| unknown | i32 | `0xA01904` |
| unknown | pstring | `0xA01908` (empty in the samples checked) |
| unknown | i32, i32, u8, i32 | `0xA01A08`, `0xA01A0C`, `0xA01A10`, `0xA01A14` |
| caller data | 3 × i32, i32, 5 × i32 | arrays and an int passed in by the caller |
| structs name | pstring + u16 | `g_missionStructsName` (`0x9FF620`), extension stripped (`"rag01.dpc"` → `rag01`); the u16 is skipped |
| caller data | i32, then 12 skipped bytes | |
| object list | i32 count, then count × (pstring, u16) | `g_missionObjectNames` (`0x9FF764`), 300-byte slots. Same count as the body's object table in every shipped file |
| unit types | i32 count, then count × (pstring, u16) | `g_missionUnitTypes` (`0xA000C4`): the mission's `.dpc` unit types, extension stripped. The u16 is the type id that units use (`Laborer.dpc` = 1020) |
| time limit | i32 | `g_missionTimeLimit` (`0xA03904`); nonzero turns on a timer |

**Environment block.**

| Field | Type | Goes to |
| --- | --- | --- |
| skipped | 8 bytes | |
| mode | i32 | byte `0xA026D4` is set when the low byte is 2 |
| limits | 6 × (i32 value, i32 flag) | `g_missionLimits` (`0xA031AC`), flag low bytes at `0xA031C4`; ±32000 when unused |
| record | 48 bytes | `0xA031CA`–`0xA031F6`: a byte, a u32, an RGB triple, three floats, another RGB triple, four u32s and two u16s. Possibly lighting or fog; not confirmed |
| map image | pstring | `g_missionMapImage` (`0xA031F8`), e.g. `rag01m1.pcx` |
| v1.9 only | 3 × pstring, 8 × i32 | `0xA03324`, `0xA03450`, `0xA0357C`; `0xA036A8`–`0xA036C4` |
| ints | 4 × i32 | `0xA036C8`–`0xA036D4` |
| string | pstring | `0xA036D8`; `mission_load` returns after this |

**Body.** Every table except the text lines starts with an `i32` count. Labels are the designers' own names (`Mission Start`, `Player@rescuePoint`, `Column Nav1`). The game reads them into a stack buffer and drops them, except unit names, which it keeps.

| Table | Each entry | Goes to |
| --- | --- | --- |
| text lines | 5 × pstring, no count (after 12 skipped bytes) | `g_missionTextLines` (`0xA015DC`), 0x81 bytes each: in-mission radio text |
| flags | label, i32 | `g_missionFlags` (`0xA01A18`), bytes, max 32 (`ShieldDown`, `Tier1Flag`) |
| counters | label, i32 | `g_missionCounters` (`0xA01A3C`), max 32 (`NavsRemain` = 9, `bodycount` = 12) |
| triggers | label, 5 × i32 | `g_triggers` (`0xA026F0`), 0x14 bytes each, max 50: kind (low byte), then 4 params |
| actions | label, 6 × i32 | `g_actions` (`0xA02ADC`), 0x18 bytes each: trigger index, kind (low byte), then 4 params |
| nav points | label, 5 × i32, u8 | `g_navPoints` (`0xA01AC0`), max 100: x, y, z, two distances, a byte |
| objects | label, model pstring, i16 type, 3 × i32 position, 3 × i32 angles, 8 bytes | names to `g_missionObjectNames`, positions to `g_missionObjectPos` (`0xA01864`) |
| units | see below | created by `unit_create` (`0x412CC0`) |
| pickups | 6 × i32 | `pickup_create` (`0x46DDA8`): an item id, a distance, an int, then a position; max 64. The ids are the ones a "give item" action hands out. The community's Mission Builder notes name them: 2500 grenade, 2510 mines, 2520 rifle, 2530 missile, 2600 health, 2610 armor, 2630 cloak. The shipped network missions also place 2640, which the notes leave out |

The action's first int is an index into the triggers. All 706 actions in the GOG files point at a trigger that exists, and the labels pair up: in `Rag01`, "Misson Fail" points at "Woman Killed" and "Have Diabla Join" at "Player@rescuePoint".

**Triggers and actions.** `triggers_update` (`0x4843FC`, called from `0x43409A`, probably once per frame) tests the triggers; a flag or counter change tests them at once. When trigger *i* fires, `action_run` (`0x484F30`) runs every action whose trigger index is *i*, and `0x41427C` is called with *i*. That call probably starts unit orders that wait on *i* (see the orders below). A kind-5 trigger is marked as fired in its fourth param and does not fire again.

Trigger kinds, from the matcher `trigger_match` (`0x485B98`, jump table `0x485B7C`). The event names come from the designers' labels.

| Kind | Params | Fires when | Uses |
| --- | --- | --- | --- |
| 1 | unit, event, nav point | event 1: the unit is alerted (`LAsNoticePlayer`); 2: damaged; 3: killed; 4: reaches the nav point; 5: rare (`PlayerCrests`) | 376 |
| 2 | structure id, 0, event | event 2: the structure is damaged; 3: destroyed. The ids (4002, 4130) are world structures | 24 |
| 3 | flag, 6 or 7 | the flag is set (6) or cleared (7) | 6 |
| 4 | counter, test, value | the counter is equal to (8), less than (9) or greater than (10) the value | 85 |
| 5 | minutes, seconds, mode | that much mission time has passed (`Mission Start` is 0:00) | 64 |

Kinds 0 and 6 have matcher cases but no uses in the shipped files. For unit events 1 to 3, the match is "at least": an event of 2 or 3 also satisfies a trigger waiting for 1 (the matcher returns 2 rather than 1 then). So a unit killed outright still sets off its "alerted" and "damaged" triggers. Structure events 1 to 3 work the same way.

Action kinds, from `action_run` (jump table `0x484F10`):

| Kind | Params | Does | Uses |
| --- | --- | --- | --- |
| 0 | id, 1 | plays voice *id* (`voice_play`, `0x487A10`) | 125 |
| 0 | id, 2 | effect *id*, one of 19 (`TunnelOpenedSound`, `StartLightning`, `musicSwitch`) | 25 |
| 0 | id, other | shows text: below 10, mission text line *id*; otherwise string 29990 + *id* from `owres.dll` (`Wray1Msg` = 30047, Lieutenant Wray's opening line). `%N` in the text inserts counter *N* | 185 |
| 1 | | nothing | 0 |
| 2 | unit, command, arg | command 0: activate the unit (reinforcements); 1: kill it; 2 and 3: turn a property off and on, where arg 1 is invulnerability and arg 2 a property that load flag 0x04 also sets (perhaps dormancy); 5: give item *arg* to the unit; 6: the unit joins the player | 113 |
| 3 | flag, 3 or 2 | sets (3) or clears (2) the flag, then tests the triggers | 6 |
| 4 | counter, 3 or 4, value | sets the counter (3) or adds the value to it (4), then tests the triggers | 169 |
| 5 | structure id, part, state | lowers the state of matching structure parts (`BlowBase1`) | 34 |
| 6 | result | ends the mission: 0 success (`MISSION COMPLETE`), 1 failure. In network games, 0 means blue wins and 1 red | 43 |
| 7 | minutes, seconds | starts the countdown timer (`g_missionTimeLimit`) | 6 |

Unused params often hold what look like leftover editor pointers. `mis_tool.py --script` prints a mission this way: each trigger with the actions it runs, then the units and their orders. For `Rag01` it reads like the mission:

- At 0:00, Wray's messages play.
- When the player reaches nav point 11, La Diabla joins and the player gets item 2510 (mines).
- If she is killed, the mission fails.
- When structure 4003 (the sealed tunnel) is destroyed, the mission succeeds.

**Objects.** Only the network missions have objects, one of each in all 11:

- blue flag, type 2810 (`flag_blu.dpc`), made by `ctf_flag_create` (`0x422754`) with index 0;
- red flag, type 2811 (`flag_red.dpc`), made by the same function with index 1;
- cyball, type 2802 (`cyball1.dpc`), made by `cyball_create` (`0x422CFC`).

Type 2801 sets the player start (`g_playerStartPos`), but no shipped file uses it. Every other type goes to `object_create` (`0x42244C`).

**Unit record.**

| Field | Type | Notes |
| --- | --- | --- |
| name | pstring | copied into the unit, 31 characters max |
| byte a | i32 (low byte) | `unit_create` EBX |
| byte b | i32 (low byte) | `unit_create` stack argument |
| type name | pstring | dropped; the `.dpc` file, e.g. `Laborer.dpc` |
| type | i16 | the matching type id from the header's unit-type list |
| side | i32 | 0, 1 or 2 (171, 496 and 113 units across the 38 GOG files); forced to 2 in some network modes |
| position, angles | 3 × i32 each | |
| extra | i32 | last argument to `unit_create` |
| flags | u8 | bits below; the whole byte is stored at unit `+0x3A` |
| unknown | 8 bytes | zero in every shipped file |
| orders | i32 count, then 12 × i32 each | `unit_orders_parse` (`0x4829C8`) |

The flag bits:

- **0x01:** when this bit is clear, the loader zeroes unit byte `+0x40`.
- **0x02, 0x04, 0x08:** call `0x414620`, `0x4146F4` and `0x414774` for the unit.
- **0x10:** marks the player's unit (`g_playerUnitIndex`).
- **0x20:** turns the unit into a spawn point: a type-100 marker, up to 30, listed per side in `g_spawnListSide0`, `g_spawnListSide1` and `g_spawnListOther`. The 11 network missions hold 330 of them and the campaign 27.
- **0x40, 0x80:** set in shipped files, but this loader does not read them.

An order is a value, a byte, a kind (low byte) and 9 params. The value is -1 for an order that applies from the start, or a trigger index: in `Rag01` the worker column patrols until trigger 4 ("Worker Collumn end patrol") and then switches to its next order. What each kind takes:

- **Kinds 0 and 1:** a target from `params[0]`.
- **Kind 2:** a target from `params[1]`.
- **Kind 3:** a route. `params[0]` is the count, followed by nav point indices, e.g. `8, 2, 3, 4, 5, 6, 5, 4, 3`.
- **Kinds 4 and 5:** nothing. A unit with no orders gets kind 5, so 5 looks like the default behaviour.
- **Kind 255:** used in shipped files; the switch ignores it.

**A loader quirk to keep in mind.** `mission_load_entities` skips a unit's orders only when `unit_create` succeeds. If creation failed, it would read those orders as the next unit. No shipped file hits this; a reimplementation should always consume the orders block.

**What a mission loads.** For a mission named `NAME`, the code builds these paths. `NETMISN\` replaces `MISN\` in network games (`net_game_active`, `0x455578`).

| Path | Built by | Ships? |
| --- | --- | --- |
| `MISN\NAME.mis` | `mission_read_file` (`0x482810`) | yes |
| `STRUCTS\NAME.GPC`, `STRUCTS\NAME.RPC` | `sub_48B728` and `mission_loading_screen`; read by `world_load_ramps` (`0x4EC994`) | yes |
| `MISN\NAME.WF`, `NAME.BFG`, `NAMEd.BFG`, `NAMEf.BFG` | `mission_load_world` | **no**, so presumably optional or Mission Builder leftovers |
| unit `.dpc`/`.tpc` files | `units_load` (`0x48C6A8`), from `units.ff` or loose `STRUCTS\`, `UNITS\` and `MISN\` folders | yes, in `units.ff` and `structs/` |
| `misn\NAMEa.txt` (fallback `misn\undefa.txt`) | `mission_load_text` (`0x47916C`) | yes |

### Other formats (preliminary)

These are first observations from file headers, not specs.

**`structs/` compiled data.** Each file starts with a 5-byte magic, 3 zero bytes and a `u32` Unix timestamp from early 1998, probably the compile time:

| Extension | Magic | Example timestamp |
| --- | --- | --- |
| `.dpc` | `DCPMC` | 1998-03-08 |
| `.tpc` | `TCPMC` | 1998-02-17 |
| `.gpc` | `CPMGC` | 1998-02-09 |
| `.rpc` | `CPMRC` | 1998-03-07 |

**`.RPC` ramp files and `.GPC` group files.** The game's own error messages name them ("isn't a valid ramp file", "isn't a valid group file"). `world_load_ramps` (`0x4EC994`) checks the 4-byte magic `CPMR` or `CPMG` and treats the next four bytes, `C` and three zeros, as version 0x43. So the five-letter magic in the table above is really a magic plus a version. The rest of the 20-byte header is a u32 timestamp, a u32 that is 5 in every file, and the u32 record count.

The game copies the records as they are into the world struct that `g_world` (`0x656B48`) points to:

| Records | Size | Max | Goes to | Count at |
| --- | --- | --- | --- | --- |
| ramps (`.RPC`) | 40 bytes | 1000 | world `+0x0000` | `+0xB540` |
| groups (`.GPC`) | 32 bytes | 200 | world `+0x9C40` | `+0xB548` |

Because the loader only copies, the field meanings below come from the data. `tools/ramp_tool.py` reads both files, and all 34 shipped pairs pass its checks:

- the groups tile the ramps exactly;
- every ramp holds two unit vectors;
- both files of a pair carry the same timestamp.

| Ramp field | Type | Seen |
| --- | --- | --- |
| `+0x00` | 2 × u8 | each 0 or 1, probably flags (1, 0 is the commonest pair) |
| `+0x02` | 2 × i16 | a span; consecutive ramps often share an end (86 to 209, then 209 to 395) |
| `+0x06` | 2 × i16 | a 2D unit vector × 4096: the ramp's direction |
| `+0x0A` | 3 × i16 | a 3D unit vector × 4096: the slope's normal |
| `+0x10` | 4 × i32 | four heights, probably the corners |
| `+0x20` | 2 × i32 | x, y |

| Group field | Type | Seen |
| --- | --- | --- |
| `+0x00` | 3 × i32 | centre x, y, z |
| `+0x0C` | 2 × i32 | extents |
| `+0x14` | 2 × u16 | 0 and 0x0FFF in all 749 groups |
| `+0x18` | 2 × u16 | first and last ramp index |
| `+0x1C` | u32 | always 0 |

**Input settings in the registry.** The game keeps its controls under `HKLM\SOFTWARE\WOW6432Node\Microsoft\Games\Outwars\1.0.0`. The value names below are strings in `outwars.exe`. The sizes are those of known default values; the layouts are not decoded yet.

| Value | Type | Size | Notes |
| --- | --- | --- | --- |
| `InputDeviceStatus` | DWORD | | default 3 |
| `InputKeyboardMap` | binary | 256 bytes | pairs of DirectInput key codes, probably a primary and an alternate key per control: `c8 48` is Up and keypad 8, `2a 36` left and right Shift, `1c 9c` Enter and keypad Enter |
| `InputKeyboardStatus` | DWORD | | default 1 |
| `InputMouseMap` | binary | 128 bytes | |
| `InputMouseStatus` | DWORD | | default 1 |
| `InputJoystickMap` | binary | 128 bytes | |
| `InputJoystickCaps` | binary | 404 bytes | all zeros by default |
| `InputJoystickStatus` | DWORD | | default 1 |

### `.SPT` shell scripts

Plain text (CRLF, `;` comments) describing a front-end screen: its archive, background, widgets, their pictures and colours, and keyboard navigation. For example, `MAIN.SPT` defines `BUTTON 102` with `PICTURE`, `FOCUS_PICTURE` and `ABOVE`/`BELOW`/`NEXT`/`PREV` links.

The pipeline:
- `shell_screen_load` (`0x49BA44`, 20 callers) takes a screen, the script path and the screen's event handler, then calls `spt_parse_file` (`0x498EB4`).
- `spt_parse_file` opens the script with `fopen(path, "r")`, falling back to the search paths. It reads tokens with `spt_read_token` (`0x493508`) and maps each one to an id through the keyword table.
- The table is `g_sptKeywords` (`0x52A040`): 87 records of `{u8 id; char name[80];}`, compared case-sensitively with `strcmp`. The lookup is the function `spt_keyword_id` (`0x4936A0`), and the same loop is also inlined throughout the parser.

The complete keyword set, in table order as `id name`:

```
 0 DB                    1 TEXTURE_FILE          2 IMAGE_FILE            3 BACKGROUND
 4 CONTROLS              5 LABEL                 6 BUTTON                7 TOGGLE
 8 SLIDER                9 TEXTBOX              10 TEXTDISPLAY          11 LISTBOX
12 LISTVIEW             13 SCROLLBAR            14 HSCROLLBAR           15 VSCROLLBAR
16 MOVIE                17 ANIMATION            18 OBJECT3D             18 SELECT3D
20 CONTAINER            21 LOCATION             22 DIMENSIONS           23 HEADING
24 GROUP                25 TEXT_AREA            26 TEXT_MODE            27 BORDER_SIZE
28 STRING               29 TEXT_FILE            54 CENTERED             55 TRANSPARENT
30 PICTURE              31 SELECTED             32 FOCUS_PICTURE        33 SLIDE
34 LU_PICTURE           35 RD_PICTURE           36 DRAWORDER            37 FOCUS_RECTANGLE
38 FOCUS_AREA           39 BEVEL_UP_COLOR       40 BEVEL_DN_COLOR       41 BEVEL_SIZE
42 ORIENTATION          43 BG_COLOR_NORMAL      44 BG_COLOR_HILIGHT     45 BG_COLOR_FOCUS
46 BG_COLOR_DISABLED    47 TEXT_COLOR           48 HILIGHT_COLOR        49 FOCUS_COLOR
50 DISABLE_COLOR        51 TEXT_BG_COLOR        52 SELECT_COLOR         53 CURSOR_COLOR
56 MIN_MAX              57 START                58 SLIDER_MIN           59 SLIDER_MAX
60 ARROW_DIMENSIONS     61 SLIDE_DIMENSIONS     62 SLIDER_TYPE          63 HOTSPOT
64 HOTSPOTRECT          65 RIGHT                66 LEFT                 67 ABOVE
68 BELOW                69 NEXT                 70 PREV                 71 SET
72 FIELD                73 BACKGROUND_COLOR     74 INVISIBLE            75 DISABLED
76 TRANSROT             77 MOVETO               78 PLAYMOVIE            79 RUNANIMATION
80 INACTIVE             81 DURATION             82 LOOP                 83 PLAYONCE
84 DELTAS               85 ENDSCRIPT            86 END
```

Quirks: `SELECT3D` reuses `OBJECT3D`'s id 18 and no keyword has id 19 (the trial has the same table). No shipped script uses `SELECT3D`. `CENTERED` and `TRANSPARENT` (54, 55) sit out of order in the middle of the table.
