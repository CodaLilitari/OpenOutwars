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
| `music/` | 67 | 30 `TrackNN.ogg` (GOG's rips of the CD-audio tracks) and 37 streamed `.wav` pieces |
| `outwars.mml` | | multiplayer mission list: 11 names at a 64-byte stride, plus a 44-byte tail |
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

### Other formats (preliminary)

These are first observations from file headers, not specs.

**`.MIS` missions.** They start with a length-prefixed string `"Mission Builder v1.9"` followed by the mission title (also length-prefixed). They reference unit files (`.dpc`), map images (`.pcx`) and inline radio dialogue. `mission_load` (`0x482C30`) accepts both `"Mission Builder v1.8"` and `"v1.9"` headers and shows an error box for anything else.

**`.MIS` header (decoded so far).** `mission_load` walks the file with a byte pointer. Strings are Pascal-style (a length byte, then the bytes). `tools/mis_tool.py` dumps these fields, and all 41 shipped mission files (27 campaign and 11 network in GOG, plus 3 in the trial) parse cleanly through them; every one is v1.9.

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
| list A | i32 count, then count × (pstring, u16) | `g_missionListA` (`0x9FF764`), 300-byte slots; empty in the samples checked |
| unit types | i32 count, then count × (pstring, u16) | `g_missionUnitTypes` (`0xA000C4`): the mission's `.dpc` unit types, extension stripped; meaning of the u16 unknown |
| time limit | i32 | `g_missionTimeLimit` (`0xA03904`); nonzero turns on a timer |

The rest of the file (objectives, spawns, radio dialogue) is next.

**What a mission loads.** For a mission named `NAME`, the code builds these paths. `NETMISN\` replaces `MISN\` in network games (`net_game_active`, `0x455578`).

| Path | Built by | Ships? |
| --- | --- | --- |
| `MISN\NAME.mis` | `mission_build_path` (`0x482810`) | yes |
| `STRUCTS\NAME.GPC`, `STRUCTS\NAME.RPC` | `mission_load_world` (`0x48B378`) | yes |
| `MISN\NAME.WF`, `NAME.BFG`, `NAMEd.BFG`, `NAMEf.BFG` | `mission_load_world` | **no**, so presumably optional or Mission Builder leftovers |
| unit `.dpc`/`.tpc` files | `units_load` (`0x48C6A8`), from `units.ff` or loose `STRUCTS\`, `UNITS\` and `MISN\` folders | yes, in `units.ff` and `structs/` |
| `misn\NAMEa.txt` (fallback `misn\undefa.txt`) | `mission_load_text` (`0x47916C`) | yes |

**`structs/` compiled data.** Each file starts with a 5-byte magic, 3 zero bytes and a `u32` Unix timestamp from early 1998, probably the compile time:

| Extension | Magic | Example timestamp |
| --- | --- | --- |
| `.dpc` | `DCPMC` | 1998-03-08 |
| `.tpc` | `TCPMC` | 1998-02-17 |
| `.gpc` | `CPMGC` | 1998-02-09 |
| `.rpc` | `CPMRC` | 1998-03-07 |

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
