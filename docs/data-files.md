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

`tools/mis_tool.py` decodes the whole format and rebuilds it: `--roundtrip` rebuilds every shipped mission byte for byte through JSON, and `--build` writes a mission from JSON. Each of the 41 shipped missions (27 campaign and 11 network in GOG, 3 in the trial) decodes with no bytes left over. All 41 are v1.9, so the v1.8 branch (no extra map files in the environment block) is untested. Two fan-made network missions from 2021 also decode fully and rebuild byte for byte.

**Names from the Mission Builder.** The files were made with SingleTrac's Mission Builder, which was later released to players. Its own code names every field, and the tables below use its names. `builder:` addresses are in `Builder.exe` ([reverse-engineering.md](reverse-engineering.md#the-mission-builder)), which was read without being run:

- its serializer (`builder:0x412DD0`) writes the fields in file order. It reads headers v1.4 to v1.9 and always writes v1.9;
- its text export (`builder:0x405BB0`, with per-record helpers from `builder:0x401D50` to `builder:0x402D00`) prints them under labels such as `Time Allotted`, `Mission Bounds` and `langern range`;
- its dialog pages tie each field to a labelled control, through the page loader (`builder:0x41AA40`), the page saver (`builder:0x41B7D0`) and each page's data exchange;
- name tables fill its combo boxes: commands (`builder:0x401900`), targets (`builder:0x4018B0`), formations (`builder:0x401680`), unit flags (`builder:0x401C70`), and suits, weapons and squadmates (`builder:0x42E3E8`–`0x42E458`).

Where its name for a table differs from ours, `mis_tool.py` keeps ours: our counters are its *accumulators*, our actions its *events* and our objects its *models*. Angles are heading, pitch and roll, the H, P and R of its dialogs.

**Header.**

| Field | Type | Builder name and values | Goes to |
| --- | --- | --- | --- |
| `version` | pstring | `"Mission Builder v1.8"` or `"v1.9"` | checked |
| `title` | pstring | Mission Description (`"no description"` until set) | `g_missionTitle` (`0xA01988`) |
| `multiplayer` | i32 | Multi-Player Mission: 0 or 1 | `g_missionMultiplayer` (`0xA01904`) |
| `default_codename` | pstring | Default Codename (`Hide and Seek`, `Razors Edge`) | `g_missionDefaultCodename` (`0xA01908`) |
| `max_players` | i32 | Maximum Players: 4 by default, 8 in the network missions | `g_missionMaxPlayers` (`0xA01A08`) |
| `game_type` | i32 | Default Game Type: 0 Free For All, 1 Assassin, 2 Smear The Cyborg, 3 Team War, 4 Capture The Flag, 5 Battlesuit Rugby | `g_missionGameType` (`0xA01A0C`) |
| `game_options` | u8 | Game Defaults: 0x01 Open Game, 0x02 Player Regeneration, 0x04 Pickup Regeneration, 0x08 Allow Radar, 0x10 Allow Target IDs | `g_missionGameOptions` (`0xA01A10`) |
| `tech_level` | i32 | Tech Level: 1 in the campaign, 4 in the network missions | `g_missionTechLevel` (`0xA01A14`) |
| `squadmates` | 3 × i32 | Assigned Marines, as the list index minus 1: −1 none, 0 Wallace J. (GSGT), 1 Wendigo M., 2 Williams N., 3 Elkington H., 4 Ramirez A., 5 Kalinsky R., 6 Deiter H., 7 Menunzo J., 8 Miller T. | an array the caller passes in |
| `suit` | i32 | Armor: 0 IA-4 Infantry, 1 PA-9 Scout, 2 PA-11 Combat, 3 PAX-15 Assault, 4 PAX-21 Dreadnaut | an int the caller passes in |
| `weapons` | 5 × i32 | Weapons Loadout: heavy weapons left and right (0 Rocket Pod, 1 Frag Grenade, 2 Guided Missile, 3 Napalm Grenade, 4 ECM Grenade, 5 Swarm Missile, 6 Anti-Jump Missile), mines left and right (0 Timed, 1 Proximity, 2 Remote), rifle attachment (0 AutoRifle, 1 Flame Thrower, 2 Flechette Cannon, 3 Plasma Cannon) | an array the caller passes in |
| `environment_file` | pstring | Environment Database, a `.dpc` file (`rag01.dpc`) | `g_missionStructsName` (`0x9FF620`), extension stripped |
| `environment_id` | u16 | the special id the Builder reads from that file, which must be 1 (`builder:0x416FB0`) | skipped |
| `climate` | i32 | Basic Climate (for assigning camo types): 0 jungle, 1 desert, 2 arctic | an int the caller passes in |
| `reserved_12` | 12 bytes | three ints the Builder sets to zero and never changes | skipped |
| `model_files` | i32 count, then count × (pstring, u16) | Model Files to include: name and special id | `g_missionObjectNames` (`0x9FF764`), 300-byte slots |
| `unit_files` | i32 count, then count × (pstring, u16) | Unit Files to include: name and special id (`Laborer.dpc` = 1020) | `g_missionUnitTypes` (`0xA000C4`), extension stripped |
| `time_limit` | i32 | Time Allotted | `g_missionTimeLimit` (`0xA03904`); nonzero turns on a timer |

The Builder and the game disagree about the time limit's unit. The General page has a minutes box and a seconds box, and the page saver keeps only the minutes (`builder:0x41B8B5`). The game multiplies the value by 1,000,000 (`0x482F7C`), just as it multiplies a countdown's minutes × 60 + seconds (`0x485791`), so it reads the value as seconds. Only `OASIS1` sets it: 311, which the game treats like a countdown of 5:11.

**Environment block.**

| Field | Type | Builder name and values | Goes to |
| --- | --- | --- | --- |
| `map_size` | 2 × i32 | Map Size (+/-) X and Y, 2000 by default | skipped |
| `mission_start` | i32 | Mission Start: 0 On Surface, 1 Mid-Drop, 2 Glider Wing | byte `0xA026D4` is set for Glider Wing |
| `bounds` | 6 × (i32 value, i32 type) | Boundaries north, south, east, west, top and bottom; type 0 Soft, 1 Hard, 2 Death. The defaults are ±32000 and soft | `g_missionBounds` (`0xA031AC`), type low bytes at `0xA031C4` |
| `atmosphere` | 48 bytes | the Atmosphere page, below | `0xA031CA`–`0xA031F6` |
| `map_files` | pstring, and 3 more in v1.9 | Map Files 1 to 4 (`rag01m1.pcx`) | `g_missionMapFiles` (`0xA031F8`), 300-byte slots |
| `map_z` | v1.9 only: 4 × (i32, i32) | minZ and maxZ of each map file | `g_missionMapZ` (`0xA036A8`) |
| `map_dimensions` | 2 × i32 | Dimensions X and Y | `g_missionMapDimensions` (`0xA036C8`) |
| `map_offset` | 2 × i32 | Offset X and Y | `0xA036D0` |
| `panorama_file` | pstring | Panorama File | `g_missionPanoramaFile` (`0xA036D8`); `mission_load` returns after this |

The atmosphere record is packed, so its fields are unaligned:

| Offset | Field | Type | Builder name | Goes to |
| --- | --- | --- | --- | --- |
| 0x00 | `fog_on` | u16 | Fog On | low byte to `g_missionFogOn` (`0xA031CA`) |
| 0x02 | `fog_range` | u32 | fog Range, 1000 by default | `g_missionFogRange` (`0xA031D0`) |
| 0x06 | `fog_rgb` | 3 × u8 | fog Red, Green and Blue values, 128 by default | `g_missionFogRgb` (`0xA031CB`) |
| 0x09 | `fog_power` | 3 × f32 | fog Red, Green and Blue power, 0 to 1 | `g_missionFogPower` (`0xA031D4`) |
| 0x15 | `background_rgb` | 3 × u8 | BG Color | `g_missionBackgroundRgb` (`0xA031E0`) |
| 0x18 | `clip_range` | u32 | Clip Range, 1000 by default | `g_missionClipRange` (`0xA031E4`) |
| 0x1C | `sensor_degradation` | u32 | Sensor Degridation (sic), 0 to 1000 | `g_missionSensorDegradation` (`0xA031E8`) |
| 0x20 | `lantern_range` | u32 | Lantern Range | `g_missionLanternRange` (`0xA031EC`) |
| 0x24 | `lantern_intensity` | u32 | Lantern Intensity | `0xA031F0` |
| 0x28 | `sound_use_special_id` | i32 | Sound: Use Special ID; 1 in the campaign, 0 in the network missions | low 16 bits to `g_missionSoundUseSpecialId` (`0xA031F4`) |
| 0x2C | `cd_track` | i32 | Sound: CD Track, 0 to 127 | low 16 bits to `0xA031F6` |

The page's time-of-day buttons (AM, Noon, PM) are not saved; its data exchange (`builder:0x417310`) leaves them out. How the game applies the fog and clip range, and how the player's detail level scales them, is in [renderer.md](renderer.md#fog-clip-range-and-detail-level).

**Body.** Every table except the text lines starts with an `i32` count. Labels are the designers' own names (`Mission Start`, `Player@rescuePoint`, `Column Nav1`). The game reads them into a stack buffer and drops them, except unit names, which it keeps.

| Table | Each entry | Builder name and notes |
| --- | --- | --- |
| text lines | 5 × pstring, no count, after 12 zero bytes | Text Messages 1 to 5: `g_missionTextLines` (`0xA015DC`), 0x81 bytes each, in-mission radio text |
| flags | label, i32 | Flags, with an initial value of 0 (False) or 1 (True): `g_missionFlags` (`0xA01A18`), bytes, max 32 (`ShieldDown`, `Tier1Flag`) |
| counters | label, i32 | Accumulators, with an initial value: `g_missionCounters` (`0xA01A3C`), max 32 (`NavsRemain` = 9, `bodycount` = 12) |
| triggers | label, 5 × i32 | Triggers: `g_triggers` (`0xA026F0`), 0x14 bytes each, max 50: kind (low byte), then 4 params |
| actions | label, 6 × i32 | Events: `g_actions` (`0xA02ADC`), 0x18 bytes each: trigger index, kind (low byte), then 4 params |
| nav points | label, 5 × i32, u8 | Nav Points: `g_navPoints` (`0xA01AC0`), max 100: x, y, z, Acceptance Radius (10 by default), Deviation Radius (20 by default), then flags. Bit 0 is Invisible (21 of 613 in the GOG files); the Builder writes the whole byte of a one-bit field, so the other bits hold leftover memory |
| objects | label, model pstring, i16 type, 3 × i32 position, 3 × i32 angles, 8 zero bytes | Models: names to `g_missionObjectNames`, positions to `g_missionObjectPos` (`0xA01864`). The type is the model file's special id from `model_files` |
| units | see below | created by `unit_create` (`0x412CC0`) |
| pickups | 6 × i32 | `pickup_create` (`0x46DDA8`), max 64: Special Id (the item), Visible Range (−4000 to 4000), Collision Range (0 to 50), then the position. The Builder asks for the item's number. The community's Mission Builder notes name them: 2500 grenade, 2510 mines, 2520 rifle, 2530 missile, 2600 health, 2610 armor, 2630 cloak. The shipped network missions also place 2640, which the notes leave out |

The action's first int is an index into the triggers. All 706 actions in the GOG files point at a trigger that exists, and the labels pair up: in `Rag01`, "Misson Fail" points at "Woman Killed" and "Have Diabla Join" at "Player@rescuePoint".

**Triggers and actions.** `triggers_update` (`0x4843FC`, called from `0x43409A`, probably once per frame) tests the triggers; a flag or counter change tests them at once. When trigger *i* fires, `action_run` (`0x484F30`) runs every action whose trigger index is *i*, and `0x41427C` is called with *i*. That call probably starts unit orders that wait on *i* (see the orders below). A time trigger is marked as fired in its fourth param and does not fire again.

Trigger kinds come from the Builder's trigger dialog and text export (`builder:0x401EA0`) and from the game's matcher `trigger_match` (`0x485B98`, jump table `0x485B7C`). All kinds share one list of event codes (`builder:0x401D50`): 0 becomes active, 1 is attacked (a unit "is threatened"), 2 receives damage, 3 is destroyed, 4 reaches a nav point, 5 touches a volume, 6 is set, 7 is cleared, 8 equals, 9 is less than, 10 is greater than.

| Kind | Builder type | Params | Fires when | Uses |
| --- | --- | --- | --- | --- |
| 0 | Model | model, event | events 0 to 3 | 0 |
| 1 | Unit | unit, event, nav point or volume id, instance | event 0: the unit becomes active; 1: it is threatened (`LAsNoticePlayer`); 2: damaged; 3: destroyed; 4: it reaches the nav point; 5: it touches the volume with that id and instance, a volume node in the environment's `.dpc` (`PlayerCrests`, volume 5711) | 376 |
| 2 | Destructable | special id, 0, event | event 1: the structure is attacked; 2: damaged; 3: destroyed. The id names a switch node in the environment's `.dpc` (below) | 24 |
| 3 | Flag | flag, event | the flag is set (6) or cleared (7) | 6 |
| 4 | Accumulator | counter, test, value | the counter is equal to (8), less than (9) or greater than (10) the value | 85 |
| 5 | Time | minutes (0 to 29), seconds, clock | that much time has passed. Clock 0 is mission time (`Mission Start` is 0:00); clock 1 is the countdown that action kind 7 starts (`CountdownExpired` at 0:00) | 64 |
| 6 | Random | percentage | a random chance | 0 |

The game's matcher has cases for kinds 0 and 6, which no shipped mission uses. For unit events 1 to 3, the match is "at least": an event of 2 or 3 also satisfies a trigger waiting for 1 (the matcher returns 2 rather than 1 then). So a unit killed outright still sets off its "threatened" and "damaged" triggers. Structure events 1 to 3 work the same way.

Action kinds come from the Builder's event dialog and text export (`builder:0x402060`) and from the game's `action_run` (jump table `0x484F10`):

| Kind | Builder type | Params | Does | Uses |
| --- | --- | --- | --- | --- |
| 0 | Multi-Media | id, 1 | Play Audio Clip: plays voice *id* (`voice_play`, `0x487A10`) | 125 |
| 0 | Multi-Media | id, 2 | Play Animation: effect *id*, one of 19 (`TunnelOpenedSound`, `StartLightning`, `musicSwitch`) | 25 |
| 0 | Multi-Media | id, 3 | Display Text Message: below 10, mission text line *id*; otherwise string 29990 + *id* from `owres.dll` (`Wray1Msg` = 30047, Lieutenant Wray's opening line). `%N` in the text inserts counter *N*. The game shows text for any value but 1 and 2: also for the Builder's 0, Play Movie, which no mission uses, and for the −1 of one unfinished action in `OASIS5` | 184 |
| 1 | Model | model, 0 or 1 | Initialize (0) or Eliminate (1) the model. The game has no case for it | 0 |
| 2 | Unit | unit, command, flag or item, quantity | 0 Initialize: activates the unit (reinforcements), or for the striker unit sets byte `0xA03805`; 1 Eliminate: kills it; 2 Clear Flag and 3 Set Flag, where flag 1 is invulnerable and 2 unarmed, and clearing flag 0 (active) kills the unit; 5 Issue Supplies: gives the item (the game ignores the quantity); 6 Unit Joins Player | 113 |
| 3 | Flag | flag, 3 or 2 | sets (3) or clears (2) the flag, then tests the triggers | 6 |
| 4 | Accumulator | counter, 3 or 4, value | Set To Value (3) or Modify By Value (4), then tests the triggers | 169 |
| 5 | Switch | switch id, instance, value | sets that switch instance to the value: lowers the state of matching structure parts (`BlowBase1`) | 34 |
| 6 | End Mission | status | 0 Mission Completed (`MISSION COMPLETE`), 1 Mission Failed; in network games, 0 means blue wins and 1 red. 2 Bonus Reached counts a bonus (`0xA0387A`), shows string 28307 and disables the action, without ending the mission | 43 |
| 7 | Start Countdown | minutes, seconds | starts the countdown (`g_missionTimeLimit`) that time triggers on clock 1 wait for | 6 |

Unused params often hold what look like leftover editor pointers. `mis_tool.py --script` prints a mission this way: each trigger with the actions it runs, then the units and their orders. For `Rag01` it reads like the mission:

- At 0:00, Wray's messages play.
- When the player reaches nav point 11, La Diabla joins and the player gets item 2510 (mines).
- If she is killed, the mission fails.
- When destructible 4003 (the sealed tunnel) is destroyed, the mission is completed.

**Objects.** Only the network missions have objects (the Builder's models), one of each in all 11:

- blue flag, type 2810 (`flag_blu.dpc`), made by `ctf_flag_create` (`0x422754`) with index 0;
- red flag, type 2811 (`flag_red.dpc`), made by the same function with index 1;
- cyball, type 2802 (`cyball1.dpc`), made by `cyball_create` (`0x422CFC`).

Type 2801 sets the player start (`g_playerStartPos`), but no shipped file uses it. Every other type goes to `object_create` (`0x42244C`).

**Unit record.** The fields of the Builder's unit dialog (`builder:0x40AAC0`):

| Field | Type | Builder name and notes |
| --- | --- | --- |
| `name` | pstring | Designation; copied into the unit, 31 characters max |
| `size` | i32 (low byte) | Size: units in the squad, 1 to 6 in the shipped files; `unit_create` EBX |
| `formation` | i32 (low byte) | Formation: 0 line abreast left, 1 line abreast right, 2 line astern, 3 wedge left, 4 wedge right, 5 vee (708 of the 780 GOG units), 6 star, 7 cross; a `unit_create` stack argument |
| `unit_file` | pstring | File Name, the `.dpc` file (`Laborer.dpc`); dropped |
| `type` | i16 | that file's special id from `unit_files` |
| `side` | i32 | Team: 0 friend, 1 enemy, 2 neutral (171, 496 and 113 units across the 38 GOG files); forced to 2 in some network modes |
| `pos`, `angles` | 3 × i32 each | Initial Position X, Y and Z; H, P and R |
| `ammunition_type` | i32 | Ammunition Type: 0, 1 or 2 in the shipped files; the last argument to `unit_create` |
| `flags` | u8 | the check boxes below; the whole byte is stored at unit `+0x3A` |
| `reserved_8` | 8 bytes | two ints the Builder writes as zero |
| `orders` | i32 count, then 12 × i32 each | Commands; `unit_orders_parse` (`0x4829C8`) |

The flag bits, with the Builder's labels. Unit actions number the flags by bit, 0 to 5.

- **0x01 Active.** Clear for units that wait for an Initialize action (99 of the 780 GOG units), such as the reinforcements `TimedAttack1` in `Anub02`. When it is clear, the loader zeroes unit byte `+0x40`.
- **0x02 Invulnerable:** `unit_set_invulnerable` (`0x414620`).
- **0x04 Unarmed:** `unit_set_unarmed` (`0x4146F4`). `Anub02`'s strike craft starts unarmed, and its `ActivateStriker` action clears the flag.
- **0x08 Wounded:** `unit_set_wounded` (`0x414774`). For each of the unit's members it sets the two 16-bit values at `+0x20` and `+0x22` to a third of the first, perhaps hit points.
- **0x10 Striker:** the unit's index goes to `g_strikerUnitIndex` (`0xA03804`). No shipped unit sets it.
- **0x20 Player:** the player's unit in a campaign mission, one each, named `Player`. The loader turns these units into spawn points: type-100 markers, up to 30, listed per side in `g_spawnListSide0`, `g_spawnListSide1` and `g_spawnListOther`. The 11 network missions hold 330 of them.
- **0x40, 0x80:** leftover memory. The Builder keeps the six flags in a bit field and writes the whole byte (the unit constructor `builder:0x4028C0` sets only bits 0 to 5); this loader does not read them.

An order is the trigger that starts it (−1 for the start), a command and a target type (low bytes), then 9 params. In `Rag01` the worker column patrols until trigger 4 ("Worker Collumn end patrol") and then switches to its next order. The commands: 0 Patrol & Evade, 1 Patrol & Defend, 2 Search & Destroy, 3 Attack, 4 Defend, 5 Hold, 6 Freeze, 7 Exit Db, 8 Hide Behind, 9 Escort, 10 Fire On, 11 Hunt, 12 Flee. What the loader takes from each target type (jump table `0x4829B0`):

- **0 Unit and 1 Model:** the unit or model in `params[0]`.
- **2 Point:** the nav point in `params[1]`; `params[0]` is 1.
- **3 Point List:** a route. `params[0]` is the count, followed by nav point indices, e.g. `8, 2, 3, 4, 5, 6, 5, 4, 3`.
- **4 Area and 5 Current Location:** nothing. A new order in the Builder is Hold at the current location (`builder:0x402730`), and the game gives a unit with no orders a current-location order too.
- **255:** the low byte of −1, a target that was never chosen (57 orders in the GOG files, such as Hunt and Flee); the switch ignores it.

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

**`.DPC` model databases.** The environments in `structs` and the unit models in `units.ff` are `.dpc` files. The Mission Builder opens them itself to read their special id (`builder:0x40A230`), and its errors call them DMD files. `tools/dpc_tool.py` follows the same layout, and all 37 environments and 59 unit models parse:

- `+0x00` the magic `DCPM`, `+0x04` the version 0x43, `+0x08` a Unix timestamp (February and March 1998).
- `+0x0C` a base address, `0x80019C40` in every shipped file, which looks like a PlayStation RAM address. Pointers in the file are addresses as if the file were loaded there, so a pointer's file offset is the pointer minus the base, rounded down to 4.
- `+0x10` the root's coordinate shift: 5 in every shipped file but `scout_test.dpc`, which has 0. The loaders for unit models (`0x422170`) and for the environment (`0x4209A0`) pass it to `render_set_shift` (`0x4DF84C`), which keeps it at `0x52D218`; scale nodes (opcode 12, below) are relative to it.
- `+0x14` a pointer to the root list: a u32 count, then pointers to nodes.

The nodes form a hierarchy. The Builder's walker (`builder:0x409E30`) visits it to fix up every pointer, and stops with "Bad hierarchy opcode" at an opcode it does not know. A node starts with an opcode byte, and most keep a u16 special id at `+2`. Where each opcode keeps its children:

| Opcode | Count | Children |
| --- | --- | --- |
| 1 (group) | u8 at `+0x14` | pointers at `+0x18` |
| 2 | u32 at `+0x10` | pointers at `+0x14` to records whose `+8` is the child |
| 3 | u8 at `+0x0B` | pointers at `+0x20` |
| 4 | u8 at `+0x12` | pointers at `+0x14` |
| 5 | u8 at `+0x36` | pointers at `+0x38` |
| 9 (switch) | u8 at `+0x06` | pointers at `+0x10` |
| 11 | | two, at `+0x08` and `+0x0C` |
| 12 | u16 at `+0x06` | pointers at `+0x08` |
| 15 | u8 at `+0x0A` | pointers at `+0x0C` |
| 0, 6, 7, 8, 13 (volume) | | none |

Opcodes 10 and 14 are invalid. Several opcodes also hold data pointers that the walker fixes up, such as `+0x0C` in opcode 9 and `+0x08` in opcode 13.

The first root node is a group whose special id is the file's: 1 for an environment (0 in `dead04.dpc`), 1020 for `laborer.dpc`, 2810 for `flag_blu.dpc`. Missions copy these ids into their include lists, and all 108 unit-file entries in the GOG missions match their `.dpc`.

Missions name parts of their environment by special id too:

- A destructable trigger (kind 2) and a switch action (kind 5) name an opcode-9 switch node. A switch has child groups, two for the sealed tunnel in `Rag01` (4003), presumably one per state. Several switches can share an id, up to 9 for 4901 in `Anub02`. The switch action's instance number picks one of them; the order in which the game numbers them is not checked yet.
- A unit's "touches volume" trigger names an opcode-13 volume node, such as 5710 and 5711 in `dead03.dpc`.

Of the 60 triggers and actions in the GOG missions that name an id, `dpc_tool.py --check` finds 58 in the environment. The two it misses look like leftovers: `rag02`'s "BFG Taking Damage" names 4105, and an action in the network mission `anub1m` names 4901; neither environment has that id.

**What the nodes hold.** The game's renderer (`render_hierarchy`, `0x4DDB1C`) walks the same hierarchy, through a jump table at `0x4DDADC`. It skips opcodes 6, 7, 8, 10, 13 and 14. This is how it reads the others:

| Opcode | Holds |
| --- | --- |
| 0, mesh | vertices, vertex normals and polygons (below) |
| 1, group | a bounding sphere: the centre (3 × i32) at `+0x04` and the radius at `+0x10`. Flags at `+0x15`: 2 hides the group, and 4 skips its sphere test |
| 2, level of detail | a centre (3 × i32) at `+0x04`, a u32 count at `+0x10` and pointers at `+0x14` to records of a far distance, a near distance and a child. The first record whose band holds the camera's distance is drawn (below) |
| 3, animation | a type at `+0x0A`; the byte at `+0x0C` picks the frame shown |
| 4, translation | x, y, z (3 × i32) at `+0x04`. Flags at `+0x13`: 2 hides it |
| 5, transform | a 3 × 3 rotation at `+0x04`, nine i32 in 4.12 fixed point stored by columns, then a translation at `+0x28`, and at `+0x34` a u16 bone number for animation (see `.MC` below). Flags at `+0x37`: 2 hides it |
| 9, switch | the state byte at `+0x07` picks the child shown |
| 11, zone | an outside child at `+0x08` and an inside child at `+0x0C`. The inside child is drawn when the camera is inside any of the volumes listed at `+0x10` (count: the u8 at `+0x06`); otherwise the outside child. Flags at `+0x04`: 2 hides it |
| 15 | a u8 count at `+0x0A` and child pointers at `+0x0C`, drawn as they are (`0x4DE889`). A pointer at `+0x04` leads to data the renderer doesn't read; all 118 such nodes, in 18 environments, have one group child |
| 12, scale | a coordinate shift (u16 at `+0x04`), then a u16 count at `+0x06` and child pointers at `+0x08`. Below it, coordinates are in units of 2^(parent's shift − own shift) of the parent's, so a smaller shift means coarser units |

A zone's volume is a convex region: a u8 plane count (3 to 6), then a 3 × 3 matrix whose rows are three plane normals (4.12 fixed point) at `+0x04` and their three distances at `+0x28`; with more than three planes, a second matrix at `+0x34` and its distances at `+0x58`. The camera is inside when n·p + d > 0 for every plane, where p is its position relative to the node; in all 418 zones, both children are groups. In the shipped files the outside child is a coarse stand-in and the inside child the detailed geometry: exported with every zone's outside child, `anub01` has 58 meshes; with every inside child, 507.

A level of detail measures the camera's distance from its centre (`0x4DDE3F`). It shifts the camera's position relative to the centre right by the current coordinate shift and squares its length. That, times 4096 and divided by the detail level's divisor (`0x52D21C`), is d, and the first record with near ≤ d < far is drawn. Since a scale node rescales both the position and the shift, d is always in units of 2^(the header's shift) of the root's coordinates, 32 in the shipped levels. The divisor is 4095 at the highest detail setting and 2248 at the other two, where every band therefore ends at 0.74 of the distance it ends at on the highest ([renderer.md](renderer.md#fog-clip-range-and-detail-level)). Two globals override this: `0x12D6A40` shifts d (to 8 while `0x4DF338` draws one kind of object), and while `0x12D6A50` is set, the first record is drawn at any distance. The bands are squares of round numbers, such as 0 to 100², 100² to 200² and 200² to 400². Of the 3,060 levels of detail in the GOG `structs` files, 1,185 have one band, 1,106 list their bands from near to far and 767 from far to near; 127 have no band that starts at 0, so they are drawn only from a distance.

A child sits in its parent's frame: world = s·R·v + t, where each node's translation is rotated by the rotation above it and its own rotation is multiplied onto that, and s is the scale that opcode 12 nodes set. Composed this way, 40,866 of the 40,916 nested bounding spheres lie inside their parents'. Of the 50 that don't, 49 are in the outside children of zones, whose coarse stand-ins reach past the zone's sphere, and one is under a switch in `dead03.dpc`. +z is up.

**Meshes.** An opcode-0 node holds:

- `+0x04` a pointer to its vertices: x, y, z as i16, then 2 zero bytes each;
- `+0x08` a pointer to its vertex normals: x, y, z as i16 in 4.12 fixed point, then 2 bytes each. Of the 37,170 corners that use one, 36,068 get a normal of length 1 to within 1%; 330 get one shorter than 0.9. Only smooth-shaded polygons use them. Meshes without such polygons keep a stale pointer here that lies outside the file, and so do the meshes behind 270 smooth polygons in `rag02.dpc` and `rag2m.dpc`; where those get their normals is open;
- `+0x0C` a pointer to its polygons, and `+0x10` their count;
- `+0x1C` a bounding sphere (4 × i32).

When the game loads a model, `dpc_fixup` (`0x4DD470`) fixes up these pointers and hands each mesh to `mesh_relocate_textures` (`0x4DD9C0`). That adds the file's first slot in the texture table to every textured polygon's texture index.

**Polygons.** The renderer's mesh function (`0x4D4EA4`) reads each polygon record this way:

| Offset | Type | Meaning |
| --- | --- | --- |
| `+0x00` | u8 | bits 0-6: how many texture coordinates follow, 0 when untextured; bit 7: the texture repeats |
| `+0x01` | u8 | how many colour words the record holds: 1, or 3 (one per corner) in 668 of the 273,748 records |
| `+0x02` | u8 | the record's length in 32-bit words |
| `+0x03` | u8 | the size in words of the PlayStation GPU packet the record was built from |
| `+0x04` | 4 × u16 | vertex indices, round the edge clockwise about the normal. A sprite's are its centre vertex, half-width and half-height. A vertical sprite's are its centre vertex, a signed half-width and a signed half-height along z; it turns only about z to face the camera (`0x4D52E5`), and its fourth slot is unused. Meshes with special ids 7308 and 7309 animate theirs |
| `+0x0C` | 3 × i16 | the normal, 4.12 fixed point |
| `+0x12` | u8 | bits 0-2: the type: 3 a triangle, 4 a quad, 0 a sprite, 1 a vertical sprite. The other bits are not understood |
| `+0x13` | u8 | where the per-corner data starts, in words after `+0x18`: bits 4-6 for the texture coordinates, bits 0-3 for the normal indices |
| `+0x14` | u32 | not understood |
| `+0x18` | u32 | the colour, `0x00RRGGBB`, under a GPU command byte from 0x20 to 0x3C; with three colour words, one per corner, each repeating the command byte. As in the PlayStation's commands, bit 4 of that byte means smooth shading, bit 3 four corners, bit 2 a texture and bit 1 semi-transparency |

A textured polygon then has one (u, v) pair of u16 per corner, in texels, followed by a texture word:

- bits 0-8 name a texture by its index in the paired `.tpc`. All 267,275 textured polygons name one that exists.
- bits 12-13 hold a semi-transparent polygon's blend mode, 0 or 1 in the shipped files. These are probably the PlayStation's half-and-half and additive modes.
- bit 14 is set in all of them.

When bit 7 of `+0x00` is set, a PlayStation texture-window word (`0xE2…`) follows. All 71,723 polygons whose coordinates run past their texture's edge have it, so it marks a repeating texture.

A smooth-shaded polygon with one colour word has one u16 per corner, each an index into the mesh's vertex normals; every such index lands inside the file. A polygon with three colour words keeps a single u16 there instead, counting 1, 2, 3 and on through a mesh in `anub03.dpc`; what it means is open.

The colour's byte order comes from the fog. The renderer blends polygon colours with the fog colour at `0x52D2AC`, and `fog_set_colour` (`0x4E7DF0`) puts the mission's fog red in bits 16-23 of that.

`dpc_tool.py --obj` exports a level as it starts, as an OBJ file: the nearest band of each level of detail, even where that band starts some way out, each switch's and animation's current child, each zone's inside child, every scale applied, and no hidden nodes. If the `.tpc` sits beside the `.dpc`, it also writes an `.mtl` file and one PNG per texture used. Texture coordinates point at each texel's centre, as the renderer's do: it adds 0x800, half a texel in its fixed point (`0x4D5295`). Repeating textures need wrapping turned on in the viewer. Vertical sprites face their stored normal.

**`.TPC` textures.** Each `.dpc` comes with a `.tpc` of the same name and timestamp. The loader `tpc_load` (`0x4D3BE8`) adds its textures to the game's table of 512 (`g_textures`, `0x12888F8`, 0x30 bytes each). `tools/tpc_tool.py` reads the files and writes their textures as PNG files. All 37 files in `structs` and the 59 in `units.ff` parse, 6,895 textures in all, and each file's records end exactly at its end.

The header holds `TCPM` at `+0x00`, the version 0x43 at `+0x04`, the paired `.dpc`'s timestamp at `+0x08` and the number of textures at `+0x0C`. Each record then starts with a u32 byte count of the rest; the next record follows, with the count rounded down to 4. The rest is a PlayStation TIM image whose flags SingleTrac extended:

| Part | Layout |
| --- | --- |
| header | u32 id 0x10, then u32 flags (below) |
| palette | with flag 8, a block: u32 length (counting itself), u16 x and y, u16 colours per row (256), u16 rows (1), then the colours. Without flag 8, a u32: the index of the texture in the same file whose palette this one shares |
| image | a block: u32 length, u16 x and y, u16 width in 16-bit units, u16 height, then one palette index per pixel, row by row |

Every shipped texture has 8 bits per pixel (flag bits 0-1 hold 1), so an image is twice its stored width. Sizes run from 8 × 8 to 512 × 512, and 64 × 64 is the commonest. The x and y are always 0.

Colours are 15-bit, with red in bits 10-14, green in 5-9 and blue in 0-4: the reverse of the PlayStation's order. `pixel16_to_rgb` (`0x4E813C`) turns a texel into `0x00RRGGBB` this way, the same layout as the fog colour above. Decoded with this order, `anub01`'s canyon is red and `rag01`'s waterfalls are blue; the other order turns them blue and brown.

| Flag | Meaning | Evidence |
| --- | --- | --- |
| 0x10 | colour 0x0000 is see-through | all 5,462 textures with the flag have that colour in their palette. The game's other `.tpc` loader (`0x48D3A8`) sets the same table field by scanning the palette for it |
| 0x20 | not understood | the loader counts these textures (`0x128E8FC`) and handles their palettes differently |
| 0x40 | a guess: kept at full size | `0x4D4024`, which seems to shrink textures to fit memory, skips them |
| 0x80 | drawn without filtering | the Direct3D path sets the magnification and minification filters to nearest for it (render states 17 and 18, through `0x4F0D8C`) |

**`.MC` motions.** `motion.ff` holds the marines' animations: 60 `.mc` files, a male (`m…`) and a female (`f…`) version of each motion, and one `.prn`. The trial's `motion.ff` has only the 29 male files. `tools/mc_tool.py` reads them, and all 59 parse.

- **Layout:** a u32 frame count, then for each frame 19 vectors of three i16 and 2 padding bytes. The padding is always `F7 BF`, leftover memory from the Windows 95 tool that wrote the files. `fstand2.mc` carries one frame more than its count says; the game reads only the counted frames.
- **Vector 0** is the root's position. The loader (`motion_read_named`, `0x415CD8`) subtracts 578.56 from its y, truncating toward zero. In 39 of the 59 files the root also moves sideways.
- **Vectors 1–18** are rotations: x, y and z angles in 4096ths of a turn, one vector per bone.
- **The `.prn` is the source of `fwait7.mc`:** 60 lines of 57 tab-separated numbers, the motion part of a BioVision `.bvh` file. Each line holds the root's position, then 18 rotations in degrees, each given as Z, X, Y. Every `.mc` angle is (−X, −Y, −Z) of the `.prn`'s, to within 1/4096 of a turn, and the root's height is 21.3 times the `.prn`'s.

`motion_load` (`0x414F30`) reads 30 motion sets, using the names at `0x5278E0` (male) and `0x527958` (female); `mc_tool.py --sets` lists them. Sets 1 and 3 use the same files, as do male sets 21 and 29. For each motion the game keeps a 0x184-byte record: 18 channel records of 0x14 bytes, then the root's.

**Bones.** A transform node's u16 at `+0x34` is its bone number: the motion channel that drives it, or 0 for none. The 28 marine models in `units.ff` each have 15 bones, numbered 1, 2, 5–7 and 9–18, so channels 3, 4 and 8 drive nothing. Their special ids pair a suit with a sex: 100 and 150 scout (with the infantry), 200 and 250 combat, 300 and 350 assault, 400 and 450 dread, male first. When a model loads, `skeleton_bind` (`0x414C20`) files each bone node in a table for its special id. Each frame, `motion_apply` (`0x4159AC`) then writes:

- each channel's angles into its node's matrix, through `angles_to_matrix` (`0x4C5DB0`). The matrix it stores, read by rows, is Ry(y)·Rx(x)·Rz(z). So the rotation the renderer applies, its transpose (see opcode 5), is Rz(−z)·Rx(−x)·Ry(−y): exactly the `.prn`'s Z, X, Y rotation;
- the root's position into bone 1's translation at `+0x28`.

The skeletons are Y-up, like the BioVision data. Each marine has one transform node with bone 0, the same in all 28, which turns Y-up into the game's Z-up.

`dpc_tool.py --obj out.obj scout_ma.dpc --motion mwalk1.mc --frame 8` poses a model the way `motion_apply` does. Posed and drawn with `obj_preview.py`, the marines stride, run and fall in coherent poses, which a wrong rotation order would scramble.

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
