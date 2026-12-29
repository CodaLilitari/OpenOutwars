# Data files (GOG 1.0 install)

The game's own files (GOG's `__redist`, `__support`, `app` and `commonappdata` folders left out):

| Path | Count | What it is |
| --- | --- | --- |
| `outwars.exe`, `owres.dll` | | game and English resource DLL |
| `QMIXER.DLL` | | QSound QMixer 3.03b |
| `units.ff`, `motion.ff` | | archives: unit definitions/models and animation (see `.ff` below) |
| `gry/*.gry` | 11 | sound banks. `oc` is always loaded, and each of the others belongs to a few levels ([which sounds, and which levels](reverse-engineering.md#sounds)). The u16 at `+4` is the bank's number, by which the program's table of sounds asks for it |
| `structs/*.{tpc,gpc,rpc,dpc}` | 37/34/34/37 | per-mission compiled data (see below) |
| `misn/` | 292 files | 27 `.MIS` missions plus their `.PCX` maps/briefing art and `.txt` briefing text |
| `netmisn/*.mis` | 11 | network missions |
| `shelldb/` | 361 files | front-end screens: `.SPT` scripts, `.ff` archives, `.txt`, images |
| `movies/*.AVI` | 71 | cutscenes |
| `voices/**.WAV` | 872 | speech (commander, Judd, teammates, taunts, network announcer, shell) |
| `voices/taunts/taunts.txt` | | maps the ten network taunt keys of each pilot (`JUDD_T1` to `JUDD_T0`, `JETT_T1` to `JETT_T0`) to clip numbers (`juddtN.wav`, `jettN.wav`). `;` starts a comment and `END` ends the file. The retail file allows clips 1 to 47 |
| `music/` | 67 | 30 `TrackNN.ogg` (GOG's rips of the CD-audio tracks) and 37 streamed `.wav` pieces ([which mission has which](reverse-engineering.md#music)) |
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
| 0x28 | `sound_use_special_id` | i32 | Sound: Use Special ID; 1 in the campaign, 0 in the network missions. It says what the next number is | low 16 bits to `g_missionSoundUseSpecialId` (`0xA031F4`) |
| 0x2C | `cd_track` | i32 | Sound: CD Track, 0 to 127. With 1 before it a row of the [table of music](reverse-engineering.md#music), with 0 the track of the disc that goes round and round | low 16 bits to `0xA031F6` |

The page's time-of-day buttons (AM, Noon, PM) are not saved; its data exchange (`builder:0x417310`) leaves them out. How the game applies the fog and clip range, and how the player's detail level scales them, is in [renderer.md](renderer.md#fog-clip-range-and-detail-level). Nothing reads the loaded copies at `0xA031E0`–`0xA031F0` directly (their reference lists are only the loaders, `mission_reset_state` and the defaults block at `0x486968`); `mission_start` copies the values onward instead — the background colour to the renderer at `0x4E1C1C` (`0x435880`), and the lantern and sensor values into the game-state struct behind `0x4843D4`, where game code reads them at `0x42ED4B`/`0x42B72A` (lantern, fields +0x3BCC/+0x3BD0) and `0x472BF9` (sensors, +0x3BC8). The lantern is a light that goes where the player goes ([renderer.md](renderer.md#fog-clip-range-and-detail-level)); what the sensors' value does is not followed yet.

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
| 1 | Unit | unit, event, nav point or volume id, instance | event 0: the unit becomes active, which nothing in the game posts; 1: it is threatened (`LAsNoticePlayer`); 2: damaged; 3: destroyed; 4: it reaches the nav point; 5: it touches the volume with that id and instance, a volume node in the environment's `.dpc` (`PlayerCrests`, volume 5711) | 376 |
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
| 0 | Multi-Media | id, 2 | Play Animation: effect *id*, one of 19, through the jump table at `0x484EA8`. Most are sound/music state changes through `sound_event` (`0x4AEC04`, mode in EDX) or a positional sound through `sound_play` (`0x4AE6B4`, sound id at `0xFA265C`); the rest set one-shot globals other systems read. By id (shipped names in quotes): 0 set the nuke flag `0xA03910` (`Nukem`); 1 destroy/switch every structure in two lists (`0x427FF8`; `BlowEverything`, `ThrashLevel`); 2 `sound_event(4)`; 3 `sound_event(6)`; 4 `sound_event(1)` (`Alarm Sound`); 5 blow the tower (`0x427B88`: explosion helpers, a network notify, sound 0x69; `BlowTower`); 6 set the bombs flag `0xA039AC` (`ABombs`/`BBombs`); 7 lightning on (`0xA039B0` = 1, `0xA039B4` = 0, four 0xEC-byte slots at `0xA03CE0` and `0xA04090` cleared; `StartLightning`); 8 force fields on (the same slots cleared, the two flags swapped; `StartForceFields`); 9 `sound_event(2)` — its mode is the action's own p1 in ESI (`StopFanSound`); 10 take the player's mines (zeroes the two mine counts at player +0x4FA/+0x532 after refreshing two inventory slots through `0x4750EC`); 11 comets on (interval `0xA0390C` = 3600; `StartComets`); 12 zero the player's jet fields at +0x9A/+0x9C (`TurnOffJets`); 13 `sound_event(7)`; 14 positional sound 0x9E at the vector at `0x5299E4` (`OpenVentSound`); 15 `sound_event(3)` (`musicSwitch`); 16 `sound_event(5)` (`TunnelOpenedSound`); 17 sound 0x68 then `0x4AE940` with ids 0x5C/0x14D (`IDUPickup`); 18 positional sound 0x8C at the vector at `0x5299F0` (`Garage door opens`). What comes of them in a mission: [The script's effects](reverse-engineering.md#the-scripts-effects) | 25 |
| 0 | Multi-Media | id, 3 | Display Text Message: below 10, mission text line *id*; otherwise string 29990 + *id* from `owres.dll` (`Wray1Msg` = 30047, Lieutenant Wray's opening line). `%N` in the text inserts counter *N*. The game shows text for any value but 1 and 2: also for the Builder's 0, Play Movie, which no mission uses, and for the −1 of one unfinished action in `OASIS5` | 184 |
| 1 | Model | model, 0 or 1 | Initialize (0) or Eliminate (1) the model. The game has no case for it | 0 |
| 2 | Unit | unit, command, flag or item, quantity | 0 Initialize: activates the unit (reinforcements), and brings a squad that has died back to where it began ([How squads end and come back](reverse-engineering.md#how-squads-end-and-come-back)), or for the striker unit sets byte `0xA03805`; 1 Eliminate: kills it; 2 Clear Flag and 3 Set Flag, where flag 1 is invulnerable and 2 unarmed, and clearing flag 0 (active) kills the unit; 5 Issue Supplies: gives the item (the game ignores the quantity); 6 Unit Joins Player: the squad becomes the player's as well (only La Diabla in `Rag01`; [Marines](reverse-engineering.md#marines)) | 113 |
| 3 | Flag | flag, 3 or 2 | sets (3) or clears (2) the flag, then tests the triggers | 6 |
| 4 | Accumulator | counter, 3 or 4, value | Set To Value (3) or Modify By Value (4), then tests the triggers | 169 |
| 5 | Switch | switch id, instance, value | scans the structure-part table (`0xA0387C`, at most 32 entries) for a switch whose special id and authored instance (node +0x04) match, and sets its state byte (+0x07) when the value is below its child count (`0x485736`); only switches with ids 4901-4912 are ever registered (below), so other ids do nothing | 34 |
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
| `ammunition_type` | i32 | Ammunition Type: 0, 1 or 2 in the shipped files; the last argument to `unit_create`, which gives types 1040, 1090, 1150 and 1260 weapon 26, 23 or 25 for it |
| `flags` | u8 | the check boxes below; the whole byte is stored at unit `+0x3A` |
| `reserved_8` | 8 bytes | two ints the Builder writes as zero |
| `orders` | i32 count, then 12 × i32 each | Commands; `unit_orders_parse` (`0x4829C8`) |

The flag bits, with the Builder's labels. Unit actions number the flags by bit, 0 to 5.

- **0x01 Active.** Clear for units that wait for an Initialize action (99 of the 780 GOG units), such as the reinforcements `TimedAttack1` in `Anub02`. When it is clear, the loader zeroes unit byte `+0x40`.
- **0x02 Invulnerable:** `unit_set_invulnerable` (`0x414620`).
- **0x04 Unarmed:** `unit_set_unarmed` (`0x4146F4`). `Anub02`'s strike craft starts unarmed, and its `ActivateStriker` action clears the flag.
- **0x08 Wounded:** `unit_set_wounded` (`0x414774`). For each of the unit's members it sets the two 16-bit values at `+0x20` and `+0x22` to a third of the first, perhaps hit points.
- **0x10 Striker:** the unit's index goes to `g_strikerUnitIndex` (`0xA03804`). No shipped unit sets it, and the mechanic is inert besides: an Initialize action on that unit sets byte `0xA03805` instead of activating it (`0x485471`), and nothing ever reads that byte — its only references are that store and the clear in `mission_reset_state`.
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
| `misn\NAMEa.txt` (fallback `misn\undefa.txt`) | `mission_run` (`0x47916C`) | yes |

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

The loader only copies; the meanings below now come from the two consumers, `world_group_at` (`0x4EC14C`) and `world_ground_at` (`0x4EBFEC`). A point's ground height is its group's base height plus the highest ramp surface under it in that group: the point is expressed in the group's frame, tested against each ramp of the group, and the ramp's corner heights are interpolated. `tools/ramp_tool.py` reads both files, and all 34 shipped pairs pass its checks:

- the groups tile the ramps exactly;
- every ramp holds two unit vectors;
- both files of a pair carry the same timestamp.

| Ramp field | Type | Meaning |
| --- | --- | --- |
| `+0x00` | u8 | shape: 0 rectangle (979 shipped), 1 triangle — the half of the rectangle under the diagonal (7026), 2 annular sector (none shipped in files; the code paths `0x4EC6B4`/`0x4EC868` exist for it) |
| `+0x01` | u8 | bilinear heights when set; otherwise the height varies along one axis only (`0x4EC614`) |
| `+0x02` | 2 × i16 | spans across and along the direction, in world units (sector: inner and outer radius) |
| `+0x06` | 2 × i16 | the ramp's 2D direction × 4096 (sector: start and end angle in 4096ths of a turn) |
| `+0x0A` | 3 × i16 | the slope's normal × 4096 (sector: the first three of four i16 corner heights, the fourth at `+0x10`) |
| `+0x10` | 4 × i32 | corner heights for the bilinear/single-axis interpolation in `0x4EC614` (sector: centre x/y at `+0x18`/`+0x1C` instead) |
| `+0x20` | 2 × i32 | origin x, y of the ramp's local frame |

| Group field | Type | Meaning |
| --- | --- | --- |
| `+0x00` | 2 × i32 | origin x, y (the test subtracts them; not a centre) |
| `+0x08` | i32 | base height: the group's floor z before any ramp adds to it; `world_ground_at` subtracts 32000 more unless the +0x1D byte is set |
| `+0x0C` | 2 × i32 | extents x, y |
| `+0x14` | 2 × i16 | rotation (sin, cos) × 4096 for the point-into-group-frame rotation (0 and 0x0FFF — unrotated — in all 749 shipped groups) |
| `+0x18` | 2 × u16 | first and last ramp index |
| `+0x1C` | u8 | rotated: apply the +0x14 rotation (0 in all shipped groups) |
| `+0x1D` | u8 | set: base height as stored; clear (all shipped groups): base height − 32000 |
| `+0x1E` | u8 | shape: 0 rectangle, 1 rectangle with diagonally cut ends, 2 triangle (0 in all shipped groups) |

**`.DPC` model databases.** The environments in `structs` and the unit models in `units.ff` are `.dpc` files. The Mission Builder opens them itself to read their special id (`builder:0x40A230`), and its errors call them DMD files. `tools/dpc_tool.py` follows the same layout, and all 37 environments and 59 unit models parse:

- `+0x00` the magic `DCPM`, `+0x04` the version 0x43, `+0x08` a Unix timestamp (February and March 1998).
- `+0x0C` a base address, `0x80019C40` in every shipped file, which looks like a PlayStation RAM address. Pointers in the file are addresses as if the file were loaded there, so a pointer's file offset is the pointer minus the base, rounded down to 4.
- `+0x10` the root's coordinate shift: 5 in every shipped file but `scout_test.dpc`, which has 0. The loaders for unit models (`0x422170`) and for the environment (`0x4209A0`) pass it to `render_set_shift` (`0x4DF84C`), which keeps it at `0x52D218`; scale nodes (opcode 12, below) are relative to it.
- `+0x14` a pointer to the root list: a u32 count, then pointers to nodes.
- `+0x1C`, in the environments, a pointer to a grid that says which cells of 64 units have [nothing solid in them](reverse-engineering.md#the-empty-cells): the lowest corner and the size (3 × i32 each), the length of a cell, then a bit for each cell, x first.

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

- A destructable trigger (kind 2) and a switch action (kind 5) name an opcode-9 switch node. A switch has child groups, two for the sealed tunnel in `Rag01` (4003), presumably one per state. Several switches can share an id, up to 9 for 4901 in `Anub02`. The game does not number them: the instance is authored in the node itself, a u16 at +0x04 (4901 in `Anub02` carries instances 1-9, exactly the `BlowBase1`…`BlowBase9` its mission sets; most switches carry 0). Only switches with special ids 4901-4912 can be set at all: while the environment loads, the generic hierarchy walker (`0x4DFCE4`) calls a per-id dispatch in `environment_dpc_setup`, and the 4901-4912 arm (`0x421640` → `0x421478`) registers the node in the structure-part table at `0xA0387C` (count byte at `0xA038FC`, capped at 32 by `0x4843DC`), which is all the switch action ever scans. All 34 shipped switch actions name ids in that range.
- A unit's "touches volume" trigger names an opcode-13 volume node, such as 5710 and 5711 in `dead03.dpc`.

Of the 60 triggers and actions in the GOG missions that name an id, `dpc_tool.py --check` finds 58 in the environment. The two it misses look like leftovers: `rag02`'s "BFG Taking Damage" names 4105, and an action in the network mission `anub1m` names 4901; neither environment has that id.

**What the nodes hold.** The game's renderer (`render_hierarchy`, `0x4DDB1C`) walks the same hierarchy, through a jump table at `0x4DDADC`. It skips opcodes 6, 7, 8, 10, 13 and 14. This is how it reads the others:

| Opcode | Holds |
| --- | --- |
| 0, mesh | vertices, vertex normals and polygons (below) |
| 1, group | a bounding sphere: the centre (3 × i32) at `+0x04` and the radius at `+0x10`. Flags at `+0x15`: 2 hides the group, and 4 skips its sphere test |
| 2, level of detail | a centre (3 × i32) at `+0x04`, a u32 count at `+0x10` and pointers at `+0x14` to records of a far distance, a near distance and a child. The first record whose band holds the camera's distance is drawn (below) |
| 3, animation | a count at `+0x0B`; the byte at `+0x0C` picks the frame shown. It goes on once more ticks than the u16 at `+0x06` have passed (`+0x0E`), from the frame at `+0x08` to the one at `+0x09`, by the type at `+0x0A`: 0 round and round, 1 to and fro, by the step at `+0x0D`, which is set to 1 when the file is loaded (`0x4DFFC9`), 2 at random but never the last, 3 at random with weights (`0x4DEF30` to `0x4DF0B4`). That number of ticks is drawn between two u16 (`node_delay`, `0x4DF154`): as it leaves frame 0, between those at `+0x14` and `+0x16`, for all that follow, and as it comes back to frame 0, between those at `+0x18` and `+0x1A`, for that one. With the byte at `+0x12` set it runs whether it is drawn or not (`0x4DF338`), as the wings of the two flyers do. `+0x10` and `+0x11` are the drawing's own marks, by which it goes on [only once in a picture](reverse-engineering.md#parts-that-move-by-themselves). As it comes to the frame at `+0x05` it can [command another node](reverse-engineering.md#parts-that-command-others): `+0x13` is the command, `+0x1C` the node |
| 4, translation | x, y, z (3 × i32) at `+0x04`. Flags at `+0x13`: 2 hides it |
| 5, transform | a 3 × 3 rotation at `+0x04`, nine i32 in 4.12 fixed point stored by columns, then a translation at `+0x28`, and at `+0x34` a u16 bone number for animation (see `.MC` below). Flags at `+0x37`: 2 hides it |
| 9, switch | the state byte at `+0x07` picks the child shown. As it comes to the one at `+0x09` the switch can command another node: `+0x08` is the command, `+0x0C` the node |
| 11, zone | an outside child at `+0x08` and an inside child at `+0x0C`. The inside child is drawn when the camera is inside any of the volumes listed at `+0x10` (count: the u8 at `+0x06`); otherwise the outside child. Flags at `+0x04`: 2 hides it |
| 15, heightfield | a u8 count at `+0x0A` and child pointers at `+0x0C`, drawn as they are (`0x4DE889`). The pointer at `+0x04` leads to a collision heightfield (below) that the renderer doesn't read; all 118 such nodes, in 18 environments, have one group child and special id 0 |
| 12, scale | a coordinate shift (u16 at `+0x04`), then a u16 count at `+0x06` and child pointers at `+0x08`. Below it, coordinates are in units of 2^(parent's shift − own shift) of the parent's, so a smaller shift means coarser units |

**Volumes (opcode 13)** are places that something happens in ([what each does](reverse-engineering.md#places)). One lies between planes: their number is at `+0x04`, three normals at `+0x10` with their distances at `+0x34`, and three more at `+0x40` and `+0x64`. The byte at `+0x05` is the volume's number, such as that of the door it opens. `+0x06` is a [command](reverse-engineering.md#parts-that-command-others) for the node at `+0x08`, and 3 stands for none. At `+0x70` is a place, where the door is heard. A volume without an id goes by that of the group around it.

**Heightfields (opcode 15).** The `+0x04` pointer leads to a top-down collision grid over the node's local x/y plane. Two walkers use it — `hierarchy_collide` (`0x4E82E4`), which tests moving colliders against the hierarchy, and `hierarchy_raycast` (`0x4C8FD0`), which walks a segment cell by cell — through `heightfield_point_test` (`0x50EE30`) and `heightfield_cell_ray_test` (`0x4CB48C`). The record:

| Offset | Type | Meaning |
| --- | --- | --- |
| `+0x00` | u32 | `0x20 + (cellsX+1) × (cellsY+1) × 20` in all 118 shipped records (a vertex-grid size, presumably the exporter's; none of the three readers in the exe reads it — the stored cells occupy `0x20 + cellsX × cellsY × (20 or 40)`, which is also the distance to the next grid where grids are packed together, 100 of 100 adjacent pairs) |
| `+0x04`, `+0x08` | i32 | x and y extents |
| `+0x0C`, `+0x10`, `+0x14` | i32 | origin x, y, z (the point test bounds only x/y against origin+extent) |
| `+0x18` | u8 | cell shift x: a cell is `2^(shift + the node's coordinate shift)` units across, and `cellsX = extentX >> (shiftX + node shift)` |
| `+0x19` | u8 | sub-shift x, for the diagonal test (0 in 101 records) |
| `+0x1A`, `+0x1B` | u8 | cell shift y, sub-shift y |
| `+0x1C` | u8 | flags: bit 0 = two layers (10 records); the other three header bytes are zero in all 118 |
| `+0x20` | cells | row-major, y-major: `cellsX × cellsY` cells of 20 bytes, or 40 with two layers (the second layer's cell follows the first) |

A cell is ten i16s: two triangles that split the cell on a diagonal, each a plane `A, B, C` in 4.12 fixed point with its `D` stored after both — `[A0 B0 C0 F0 A1 B1 C1 F1 D0 D1]`. `F`'s low byte: bit 0 = the triangle exists, bit 1 (triangle 0's only) = flip the diagonal. Which triangle holds a point is decided by comparing its sub-cell x and y fractions (the fractions shifted right by the sub-shifts, x taken complemented when flipped). The signed distance the colliders use is `(A·x + B·y + C·z) >> 12 + D` in node-local coordinates, so flat ground is `C = 4096` with `D = −height`. With two layers, both cells are tested and each layer yields its own plane, for ground under a deck. `dpc_fixup` relocates the `+0x04` pointer but never walks the record: it holds no pointers of its own.

A zone's volume is a convex region: a u8 plane count (3 to 6), then a 3 × 3 matrix whose rows are three plane normals (4.12 fixed point) at `+0x04` and their three distances at `+0x28`; with more than three planes, a second matrix at `+0x34` and its distances at `+0x58`. The camera is inside when n·p + d > 0 for every plane, where p is its position relative to the node; in all 418 zones, both children are groups. In the shipped files the outside child is a coarse stand-in and the inside child the detailed geometry: exported with every zone's outside child, `anub01` has 58 meshes; with every inside child, 507. Three meshes in each count are not world geometry: they are the HUD sprite tables under the groups with special ids 6000, 6010 and 6020.

A level of detail measures the camera's distance from its centre (`0x4DDE3F`). It shifts the camera's position relative to the centre right by the current coordinate shift and squares its length. That is divided by the detail level's divisor (`0x52D21C`) as a whole number (`0x4DDF42`) and only then multiplied by 4096 (`0x4DDF48`) to give d, and the first record with near ≤ d < far is drawn. So d moves in steps of 4096: at the highest detail setting a band that ends at 100² is left at a distance of about 111, not 100. Since a scale node rescales both the position and the shift, d is always in units of 2^(the header's shift) of the root's coordinates, 32 in the shipped levels. The divisor is 4095 at the highest detail setting and 2248 at the other two, where every band therefore ends at 0.74 of the distance it ends at on the highest ([renderer.md](renderer.md#fog-clip-range-and-detail-level)). Two globals override this: `0x12D6A40` shifts d (to 8 while `0x4DF338` draws one kind of object), and while `0x12D6A50` is set, the first record is drawn at any distance. The bands are squares of round numbers, such as 0 to 100², 100² to 200² and 200² to 400². Of the 3,060 levels of detail in the GOG `structs` files, 1,185 have one band, 1,106 list their bands from near to far and 767 from far to near; 127 have no band that starts at 0, so they are drawn only from a distance.

A child sits in its parent's frame: world = s·R·v + t, where each node's translation is rotated by the rotation above it and its own rotation is multiplied onto that, and s is the scale that opcode 12 nodes set. Composed this way, 40,866 of the 40,916 nested bounding spheres lie inside their parents'. Of the 50 that don't, 49 are in the outside children of zones, whose coarse stand-ins reach past the zone's sphere, and one is under a switch in `dead03.dpc`. +z is up.

**Meshes.** An opcode-0 node holds:

- `+0x04` a pointer to its vertices: x, y, z as i16, then 2 zero bytes each;
- `+0x08` a pointer to its vertex normals: x, y, z as i16 in 4.12 fixed point, then 2 bytes each. Of the 37,170 corners that use one, 36,068 get a normal of length 1 to within 1%; 330 get one shorter than 0.9. Only smooth-shaded polygons use them. Meshes without such polygons keep a stale pointer here that lies outside the file. The 270 smooth polygons in `rag02.dpc` and `rag2m.dpc` whose mesh (one per file) has such a pointer are safe for the same reason: all of them have three colour words and lighting selector 0, so `light_accumulate` lights them by the face normal and never touches the table — its three reads of the table pointer (the global at `0x1291D9C`) are all in the ≥2 per-corner branch, and nothing else in the exe reads that global;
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
| `+0x12` | u8 | bits 0-2: the type, which is also the corner count the renderer uses: 3 a triangle, 4 a quad, 0 a sprite, 1 a vertical sprite. Bits 3-5: the lighting selector the dynamic-light pass (`0x4D6884`) thresholds at 2 — below it the polygon is lit by its face normal, at or above it by its corner normals; shipped values are 0 and 1 for flat polygons, 3 and 4 for smooth ones, and the PC code distinguishes nothing finer. Bits 6-7 are never extracted (every read of the `+0x10` word in `render_mesh` masks at `0x3FFFFF` at most); in the shipped files bit 7 is set almost exactly when the polygon is textured and bit 6 when it is smooth or untextured, so they look like exporter leftovers |
| `+0x13` | u8 | where the per-corner data starts, in words after `+0x18`: bits 4-6 for the texture coordinates, bits 0-3 for the normal indices |
| `+0x14` | u16 | packed, in the low 15 bits (the rest is zero in all 215,815 shipped records, and only bits 1-12 are ever read): bits 1-6 are a per-polygon fog distance index — `render_mesh` computes the fog range as `index × *(float*)0x52D414 × *(float*)0x524880` and treats the index 63 (bits `0x7E`) as no fog (range 1e6), e.g. on semi-transparent polygons; bits 6-12, read as `((v << 19) >> 26)`, are a signed depth-sort bias (−64…63, mostly 0) added to the quantized sort depth in `0x4D5DD0`. Bit 0 is always 0 and bits 13-14 hold 0, 1 or 2 about equally often, uncorrelated with command, blend or fog — unread on the PC, presumably more exporter leftovers |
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
| 0x10 | palette index 255 is see-through | the software renderer passes over it, and for a card it is the only index without alpha (`0x508609`). It has colour 0x0000 in all 5,462 textures with the flag, and no other texture uses it. In 46 of them other dots have that colour too, and those are black. The game's other `.tpc` loader (`0x48D3A8`) sets the same table field by scanning the palette for the colour |
| 0x20 | the palette may be converted in place (software renderer) | in `tpc_load`'s third pass, an own-palette texture *without* the flag gets a backend-allocated palette copy (`0x4FEE24` through the pointer at `0x52D428`, counted at `0x128E900`, table fields +0x18/+0x14 track it, and shared-palette borrowers propagate the request to their palette's owner), while one *with* the flag keeps pointing into the file data and, on a 565 display, has its palette repacked 555→565 right there (the loop at `0x4D3E54`: `*p = *p & 0x1F \| (*p & 0x7FE0) * 2`, format set to 9). The loader counts flag-0x20 textures in `g_textureFlag20Count`. Neither copy nor conversion happens on the Direct3D path |
| 0x40 | do not downscale to fit texture memory | `textures_fit_memory` (`0x4D4024`, Direct3D only) shrinks per-texture scale factors while the total exceeds its budget and skips exactly the textures whose table entry has this flag (the gate reads entry +0x28 at `0x4D42A4`) |
| 0x80 | drawn without filtering | the Direct3D path sets the magnification and minification filters to nearest for it (render states 17 and 18, through `0x4F0D8C`) |

**`.MC` motions.** `motion.ff` holds the marines' animations: 60 `.mc` files, a male (`m…`) and a female (`f…`) version of each motion, and one `.prn`. The trial's `motion.ff` has only the 29 male files. `tools/mc_tool.py` reads them, and all 59 parse.

- **Layout:** a u32 frame count, then for each frame 19 vectors of three i16 and 2 padding bytes. The padding is always `F7 BF`, leftover memory from the Windows 95 tool that wrote the files. `fstand2.mc` carries one frame more than its count says; the game reads only the counted frames.
- **Vector 0** is the root's position. The loader (`motion_read_named`, `0x415CD8`) subtracts 578.56 from its y, truncating toward zero. In 39 of the 59 files the root also moves sideways.
- **Vectors 1–18** are rotations: x, y and z angles in 4096ths of a turn, one vector per bone.
- **The `.prn` is the source of `fwait7.mc`:** 60 lines of 57 tab-separated numbers, the motion part of a BioVision `.bvh` file. Each line holds the root's position, then 18 rotations in degrees, each given as Z, X, Y. Every `.mc` angle is (−X, −Y, −Z) of the `.prn`'s, to within 1/4096 of a turn, and the root's height is 21.3 times the `.prn`'s.

`motion_load` (`0x414F30`) reads 30 motion sets, using the names at `0x5278E0` (male) and `0x527958` (female); `mc_tool.py --sets` lists them. Sets 1 and 3 use the same files, as do male sets 21 and 29. For each motion the game keeps a 0x184-byte record: 18 channel records of 0x14 bytes, then the root's.

**Sampling** (`motion_channel_sample`, `0x415134`, driven by `motion_advance`, `0x41580C`). A channel record holds a frame count (+0x00), a pointer to the channel's first pool vector (+0x04), the vectors per frame (+0x08, set to 19 by the loader), and the ticks per frame twice: as a byte at +0x10 and, during sampling, scaled by the actor's speed divisor (at actor +0x13C, 8 unless changed) into the dword at +0x0C. The loader sets both to 2. At actor time t the frame is `t / ticks`, the fraction is `(t mod ticks) / ticks`, and each angle is `current + delta × fraction`, cut off towards 0 (`0x4CDF84`), with delta first wrapped to the shortest arc (−0x800…0x7FF of the 4096-step turn) and the result wrapped back into [−2048, 2048). The next frame wraps to 0 for a looping motion (the root record's byte at +0x17C, set on `.mc` loads; its period at +0x180 is `2 × frames − 1`) and clamps to the current frame otherwise, which also stops interpolation. `motion_start` (`0x4157C8`) starts the clock at −|blend|; while time is negative, channels instead blend 35% of the way to frame 0 per advance (`angles_blend_toward`, `0x414FE0`) and the root (`motion_root_sample`, `0x415578`) averages halfway to frame 0's position. At other times the root is sampled without angle wrapping, and its fraction goes by the unscaled ticks (`+0x16C`, 2), so that it is half way at every second tick at any speed. After the last frame it goes back to the first, whether the motion loops or not, in what is left of the period. `tools/emulate_player_body.py --rows motions` has all of this for every motion, and the port agrees (`ow_body_motion_joint`), but for a unit that the original's rounding loses now and then on that way back. With a scaled ticks-per-frame of 0 the sampler steps its stored frame through the motion instead of dividing. `mc_tool.py --bvh` exports a motion on a marine model's skeleton as BioVision, writing the loader's 2 ticks per frame as a 1/30 s frame time (the tick delta `motion_advance`'s callers pass in, from `0x4CC53C`, is not yet traced to a rate); exported joint positions reproduce the game's own posing to under half a model unit, and the angles reproduce the `fwait7.prn` source to the 1/4096-turn quantum.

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

#### Dispatch

The dispatch is one inlined compare tree on the keyword id inside `spt_parse_file` (Watcom lays the compares after the bodies, 0x49A6xx–0x49ABxx; a token that matches no keyword gets id `0xFF` and is ignored). The loop ends at the end of the file or at `ENDSCRIPT` (85). Every control body ends at `END` (86) or at the first attribute keyword its parsers reject — that token is then lost, because the outer loop reads the *next* one. Top-level keywords are only these:

| id | keyword | what happens |
| --- | --- | --- |
| 0 | `DB` | path token copied to `Screen+0x48`, prefixed with the directory at `0x523730` when that is not `.` |
| 1 | `TEXTURE_FILE` | nothing, and it consumes no argument (the dispatch falls back to the loop at `0x49AAC4`, so its argument is read as a keyword, matches nothing and is ignored too) |
| 2 | `IMAGE_FILE` | file token loaded by `spt_load_picture` (`0x490650`) into `g_sptImages[g_sptImageCount++]` |
| 3 | `BACKGROUND` | file token stored in the background object at `Screen+0x3B8` (name at its +0x08, reload flag at its +0xD4); the picture itself is loaded after the parse, when `Screen+0x48C` is set |
| 4 | `CONTROLS` | comma-separated names ORed into `Screen+0x3B4`: `keyboard` 1, `pad1` 2, `pad2` 4, `mouse` 8, `joystick` 0x10, `eyepoint` 0x20 (strings at `0x523734`…, compared in that order at `0x499184`) |
| 5–20 | controls | below; each appends to `Screen`'s control list (max 0x78) |
| 76–79 | actions | below; each appends to `Screen`'s action list (max 0x20) |
| 85 | `ENDSCRIPT` | sets the done flag that ends the parse |

Each control is `operator_new` (`0x4D91AC`) of a fixed size, constructed, given its id from the next token (`atoi`, `0x4F396B`, stored at `+0x00`), then fed attribute tokens. Attribute parsers all take `EAX`=control, `DL`=keyword id, `EBX`=`FILE*` and return 1 when they handled the keyword; a body tries its own parser, then the common one (`spt_parse_common_attrs`, `0x49398C`).

| id | keyword | size | constructor | attributes: own parser, then |
| --- | --- | --- | --- | --- |
| 5 | `LABEL` | 0x111C | `label_ctor` (`0x491618`) | inline: `STRING` → `label_set_text` (`0x491818`), `PICTURE` → `spt_parse_pictures` (`0x4936D8`); then common |
| 6 | `BUTTON` | 0x112C | `label_ctor`, vtable overwritten with `0x5270F8` | `spt_parse_button_attrs` (`0x49455C`), the LABEL inline pair, common |
| 7 | `TOGGLE` | 0x1158 | `label_ctor`, vtable `0x5270C4` | `spt_parse_toggle_attrs` (`0x494738`), the LABEL inline pair, common |
| 8 | `SLIDER` | 0x114 | `control_ctor` (`0x490B34`), defaults min 0 / max 100 / value 50 at +0xEC/+0xF0/+0xF4 | `spt_parse_slider_attrs` (`0x494948`), common |
| 9 | `TEXTBOX` | 0x384 | `textbox_ctor` (`0x4A3064`) | `spt_parse_textbox_attrs` (`0x494BDC`), common; `END` calls `0x4A45E8` |
| 10 | `TEXTDISPLAY` | 0x100 | `control_ctor`, vtable `0x52712C`, colour bytes 0xE6,0xE6,0xE6 at +0xDC | inline: `STRING` → text at +0xE0, `TEXT_COLOR` (47) → the three bytes at +0xDC, `CENTERED` (54) → byte +0xDF = 1; then common |
| 11 | `LISTBOX` | 0x142B4 | `listbox_ctor` (`0x449528`) | whole body in `spt_parse_listbox_body` (`0x496824`): `spt_parse_listbox_attrs` (`0x495E54`), common; `END` calls `0x44A880` |
| 12 | `LISTVIEW` | 0xC4480 | `listview_ctor` (`0x44C488`) | `spt_parse_listview_body` (`0x4972A4`): `spt_parse_listview_attrs` (`0x496A24`), common; `END` calls `0x44E090` |
| 13 | `SCROLLBAR` | 0x280 | `scrollbar_ctor` (`0x487AF0`) | `spt_parse_scrollbar_attrs` (`0x495498`), common; `END` calls `scrollbar_finish` (`0x48AB40`) |
| 14 | `HSCROLLBAR` | 0x280 | `hscrollbar_ctor` (`0x48B21C`): scrollbar + orientation 0 at +0x24C | **none**: no id token is read and there is no attribute loop, so the control keeps id −1 and the next token is read as a top-level keyword |
| 15 | `VSCROLLBAR` | 0x280 | `vscrollbar_ctor` (`0x48B27C`): orientation 1 | none, as `HSCROLLBAR` |
| 16 | `MOVIE` | 0x2DC | `control_ctor`, vtable `0x52705C` | inline: a second token (the file name) is copied to +0xDC right after the id; attributes are common only |
| 17 | `ANIMATION` | 0x3F0 | `animation_ctor` (`0x492958`) | whole body in `spt_parse_animation_body` (`0x498290`) |
| 18 | `OBJECT3D`/`SELECT3D` | 0x10C | `control_ctor`, vtable `0x527028` | inline second integer → u16 at +0xF4; `spt_parse_object3d_attrs` (`0x4983A0`), common |
| 19 | *(none)* | 0x13C | `control_ctor`, vtable `0x526FF4` | whole body in `spt_parse_object19_body` (`0x49858C`): id, u16 at +0xF4, u16 at +0x100, OBJECT3D attributes. Unreachable, since no keyword has id 19 |
| 20 | `CONTAINER` | 0x15C | `container_ctor` (`0x4202A0`) | whole body in `spt_parse_container_body` (`0x49792C`) |

In a `LISTBOX` or `LISTVIEW` body, a nested `SCROLLBAR` keyword does not create a control: it reads an id into the constructor-made scrollbar the list points to (at `+0x202A8` / `+0xC4464`) and parses scrollbar attributes into it. A `CONTAINER` body accepts only child controls — `LABEL`, `BUTTON`, `TOGGLE`, `TEXTBOX`, `LISTBOX`, `LISTVIEW`, `SCROLLBAR`, as inline copies of the top-level loops, each added with `container_add` (`0x420400`) — plus its own attributes. No shipped script uses `CONTAINER`, `SLIDER`, `TEXTDISPLAY`, `HSCROLLBAR`, `VSCROLLBAR` or `OBJECT3D` (21 shipped scripts, checked 9 December 2026).

Actions are small records (`+0x00` id, `+0x04` target control found by id in the control list, `+0x08` active = 1 unless `INACTIVE` (80) appears, `+0x0C` vtable):

| id | keyword | size | body |
| --- | --- | --- | --- |
| 76 | `TRANSROT` | 0x34 | `spt_parse_transrot_attrs` (`0x498674`): `DURATION` (81), `DELTAS` (84) |
| 77 | `MOVETO` | 0x48 | `spt_parse_moveto_attrs` (`0x4987B8`): `LOCATION` (21) with seven integers |
| 78 | `PLAYMOVIE` | 0x18 | inline; only `INACTIVE` is recognised |
| 79 | `RUNANIMATION` | 0x24 | `spt_parse_runanimation_body` (`0x498C80`): an int at +0x10 after the target, then `LOCATION`, `START` (57), `LOOP` (82) / `PLAYONCE` (83), `INACTIVE` |

#### Attribute keywords

The common parser (`*` = reads integer tokens with `atoi`):

| id | keyword | fields (offsets in the base control) |
| --- | --- | --- |
| 21 | `LOCATION` | x, y → +0x08, +0x0C |
| 22 | `DIMENSIONS` | w, h → +0x10, +0x14 |
| 37 | `FOCUS_RECTANGLE` | x, y, w, h → four focus points at +0x58, count 4 at +0x34, flag +0xD0 = 1 |
| 38 | `FOCUS_AREA` | comma-separated x,y points → +0x58, count at +0x34; **then falls into `RIGHT`**: the next token is read as an integer into +0x94 (no jump between `0x493DC3` and `0x493DC6`) |
| 63 | `HOTSPOT` | comma-separated x,y points → +0x38, count at +0x30, flag +0x88 = 1 |
| 64 | `HOTSPOTRECT` | x, y, w, h → four hotspot points, count 4; also copied to the focus points when +0xD0 is still 0 |
| 65/66/67/68/69/70 | `RIGHT`/`LEFT`/`ABOVE`/`BELOW`/`NEXT`/`PREV` | one control id each → +0x94/+0x98/+0x9C/+0xA0/+0x8C/+0x90 |
| 74 | `INVISIBLE` | +0xC4 = 0 (the constructor sets it to 1: visible) |
| 75 | `DISABLED` | byte +0x04 = 1 and +0xC8 = 1 |

Per-type additions (picture lists all go through `spt_parse_pictures`: up to four comma-separated items, each `#n` for `g_sptImages[n]` with owns = 0, or a file name loaded with owns = 1):

- **LABEL/BUTTON/TOGGLE**: `STRING` (28) → `label_set_text`; `PICTURE` (30) → picture slots at +0x10F4. BUTTON: `SELECTED` (31) is a **no-op** (`mov eax,1` at `0x49456B`) — its picture list is never read, so the first `#n` after it would be read as a keyword, match nothing (id `0xFF`), be rejected by every parser and end the body early; all 35 shipped uses are in `TOGGLE` bodies, where it works; `FOCUS_PICTURE` (32) → picture +0x111C, owns +0x1120, x/y +0x1124/+0x1128. TOGGLE: `SELECTED` → picture slots at +0x10F4 (same slots as `PICTURE`); `FOCUS_PICTURE` → +0x1128/+0x112C/+0x1130/+0x1134; `GROUP` (24) → int at +0x111C.
- **SLIDER**: `PICTURE` (30) and `SLIDE` (33) → picture lists (destinations differ per keyword); `ORIENTATION` (42) → the *string* `horizontal` = 1 / `vertical` = 0 (`0x52370E`, compared at `0x494A46`) at +0xF8; `MIN_MAX` (56) → +0xEC/+0xF0 and clamps the value at +0xF4; `SLIDER_MIN` (58) → +0xDC/+0xE0; `SLIDER_MAX` (59) → +0xE4/+0xE8.
- **TEXTBOX**: `TEXT_AREA` (25) four ints and `TEXT_MODE` (26) one int via `0x4A4710`/`0x4A473C`; `PICTURE`; `FOCUS_PICTURE` at +0x374 (owns +0x378, x/y +0x37C/+0x380); colours (43–50, 53) three ints each via the setters `0x4A4828`, `0x4A4850`, `0x4A4878`, `0x4A48A0`, `0x4A4760`, `0x4A4788`, `0x4A47B0`, `0x4A47D8`, `0x4A4800`; `TRANSPARENT` (55) via `0x4A4750`. `CENTERED`, `TEXT_BG_COLOR` and `SELECT_COLOR` are not handled.
- **SCROLLBAR** (a switch on the id): `BORDER_SIZE` (27) → `0x48AD1C`; `PICTURE`/`SLIDE`/`LU_PICTURE` (34)/`RD_PICTURE` (35) → four picture lists; `FOCUS_PICTURE` at +0x26C (owns +0x270, x/y +0x274/+0x278); `BEVEL_UP_COLOR` (39)/`BEVEL_DN_COLOR` (40) → `0x48AE68`/`0x48AE8C`; `BEVEL_SIZE` (41) → `0x48AF64`; `ORIENTATION` here is an *integer* → `0x48AD24`; colours 43–46 → `0x48ADD8`/`0x48ADFC`/`0x48AE20`/`0x48AE44`, 48–50 → `0x48AED4`/`0x48AEF8`/`0x48AF1C`, `SELECT_COLOR` (52) → `0x48AF40`, `CURSOR_COLOR` (53) → `0x48AEB0`; `MIN_MAX` two ints → `0x48AD2C`; `START` (57) → `0x48AD3C`; `ARROW_DIMENSIONS` (60) → `0x48AF6C`; `SLIDE_DIMENSIONS` (61) → `0x48B0E8`; `SLIDER_TYPE` (62) → `0x48B1F4`.
- **LISTBOX**: `TEXT_AREA`/`TEXT_MODE` → `0x44A9DC`/`0x44AB80`; `STRING` → the token is split on `~` and each piece added as an item (`0x44AB94`); `TEXT_FILE` (29) → `0x44B9FC`; `PICTURE`; `FOCUS_PICTURE` at +0x14298 (owns +0x1429C, x/y +0x142A0/+0x142A4); `BEVEL_UP_COLOR`/`BEVEL_DN_COLOR`/`BEVEL_SIZE` read their three/one ints and **discard** them; colours 43–50, 52, 53 → `0x44AAF0`, `0x44AB14`, `0x44AB38`, `0x44AB5C`, `0x44AA18`, `0x44AA3C`, `0x44AA60`, `0x44AA84`, `0x44AACC`, `0x44AAA8`; `TRANSPARENT` → `0x44AA08`.
- **LISTVIEW**: the LISTBOX set without `STRING`/`TEXT_FILE`, with its own setters (`0x44E1E4`, `0x44E3A8`, colours `0x44E318`…, `TRANSPARENT` → `0x44E210`); `FOCUS_PICTURE` at +0xC4468 (owns +0xC446C, x/y +0xC4470/+0xC4474).
- **OBJECT3D**: `LOCATION` means three ints, each `<<5`, at +0xDC/+0xE0/+0xE4 (the common two-int `LOCATION` is never reached, because this parser runs first and also handles it); `HEADING` (23) three degrees → i16 4096-steps-per-turn at +0xE8/+0xEA/+0xEC (stored in z, x, y token order); `DRAWORDER` (36) → +0xF0.
- **CONTAINER**: `PICTURE`; colours 43–46 and 48–50 packed byte-wise (`r | g<<8 | b<<16`) at +0x120/+0x124/+0x128/+0x12C/+0x130/+0x134/+0x138 (`TEXT_COLOR` and `TEXT_BG_COLOR` are not handled); `TRANSPARENT` → `0x420708`.
- **ANIMATION**: after the id, a name token → +0xDC and an int → +0x2DC, then the sequence is loaded (`0x492A6C`, or `0x492B38` when the name starts with `#`). Only common attributes follow.
- **Actions**: `TRANSROT`'s `DURATION` int is stored twice (+0x10, +0x14); `DELTAS` reads seven ints — xyz `<<5` at +0x18/+0x1C/+0x20, three angles as 4096-steps at +0x24/+0x28/+0x2C, the last raw at +0x30. `MOVETO`'s `LOCATION` is the same seven ints as targets at +0x2C…+0x44. `RUNANIMATION`: `LOCATION` is two ints (+0x1C/+0x20), `START` writes into the *target* control's +0x2E0, `LOOP`/`PLAYONCE` set byte +0x14 to 1/0.

Keywords no parser handles anywhere: `TEXTURE_FILE` (above), `SET` (71), `FIELD` (72), `BACKGROUND_COLOR` (73) — none appears in a shipped script. `ORIENTATION` is spelled two ways: the strings `horizontal`/`vertical` in a SLIDER body, an integer in a SCROLLBAR body; the shipped scripts only use the scrollbar form (`ORIENTATION 0` in `input.spt`'s `SCROLLBAR 71/72`).

#### The Screen and control structures

There is one `Screen`, the global `g_screen` at `0xF84C18`, passed to `shell_screen_load` by all 20 callers and refilled per screen. `shell_screen_load` initialises it before parsing, and `spt_parse_file` fills the rest:

| offset | field |
| --- | --- |
| +0x00, +0x04 | the `FUN_0047ADC0` result, stored twice (likely a time) |
| +0x08, +0x0C, +0x10 | 0; three u16 at +0x14/+0x16/+0x18 also 0 |
| +0x1C | 0 |
| +0x20 | 60 |
| +0x24 | −1 |
| +0x30, +0x34 | −1000, −1000 |
| +0x38, +0x3C | 0, 0 |
| +0x40, +0x44 | 640, 480 (screen size) |
| +0x48 | the `DB` path (80-byte token; the next known field is at +0x14C) |
| +0x14C | control count (max 0x78) |
| +0x150 | control pointers `[0x78]` |
| +0x330 | action count (max 0x20) |
| +0x334 | action pointers `[0x20]` |
| +0x3B4 | `CONTROLS` flags |
| +0x3B8 | the background picture object (name at its +0x08) |
| +0x3BC | background loaded flag, set after the parse |
| +0x48C | background reload requested, cleared after the parse |
| +0x490 | −1 at load; callers compare it against control ids after the screen runs (the chosen command, e.g. `0x12D` at `0x4B70B3`) |
| +0x494 | the event handler passed to `shell_screen_load` |
| +0x498 | byte, 0 at load |

`g_sptImageCount` (`0xF850B4`) and `g_sptImages` (`0xF850B8`) sit directly after it and are reset/filled while a screen loads, but they are used as globals of their own, so the `Screen` in use ends at +0x498.

The base control (`control_ctor`, `0x490B34`; every control type starts with it, so these offsets are the control's own):

| offset | field |
| --- | --- |
| +0x00 | id from the script (−1 until read) |
| +0x04 | byte: `DISABLED` sets it to 1 |
| +0x08, +0x0C | `LOCATION` x, y |
| +0x10, +0x14 | `DIMENSIONS` w, h |
| +0x18, +0x1C | constructor defaults 0xFFFF and 0x1414 (meaning not yet read) |
| +0x30 | hotspot point count; points (x, y pairs) at +0x38 |
| +0x34 | focus point count; points at +0x58 |
| +0x88 | hotspot-from-points flag (`HOTSPOT`/`HOTSPOTRECT`) |
| +0x8C…+0xA0 | nav links: `NEXT`, `PREV`, `RIGHT`, `LEFT`, `ABOVE`, `BELOW` control ids |
| +0xC4 | visible (1; `INVISIBLE` clears it) |
| +0xC8 | disabled (`DISABLED`) |
| +0xCC | 1 for BUTTON/TOGGLE (set when their vtable is) |
| +0xD0 | focus-points-set flag (`FOCUS_RECTANGLE`) |
| +0xD8 | vtable pointer (per type; the parse-end cleanup and the shell call through it) |
| +0xDC | per type: LABEL text (to +0x10DC), TEXTDISPLAY colour bytes, MOVIE/ANIMATION file name, OBJECT3D position |

LABEL-family extras (`label_ctor`): default colours at +0x10DC… (0xFFFFFF, 0xCE, 0xFFFF, 0x3F3F3F, 0xFF00), the four picture slots at +0x10F4 with owns flags at +0x1104, and two text-state words at +0x1114/+0x1118.
