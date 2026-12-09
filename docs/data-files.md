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

## Formats (preliminary)

These are first observations from file headers, not specs.

**`.ff` archives.** `u32` entry count, then a `u32` (`0x14D0` in `units.ff`, about the size of the table), then fixed 44-byte entries: a 40-byte zero-padded name and a `u32`, probably a size. `units.ff` holds 121 entries: pairs of `.dpc`/`.tpc` named after units (`assault_fa.dpc`, `assault_fa.tpc`, …).

**`.MIS` missions.** They start with a length-prefixed string `"Mission Builder v1.9"` followed by the mission title (also length-prefixed). They reference unit files (`.dpc`), map images (`.pcx`) and inline radio dialogue.

**`structs/` compiled data.** Each file starts with a 5-byte magic, 3 zero bytes and a `u32` Unix timestamp from early 1998, probably the compile time:

| Extension | Magic | Example timestamp |
| --- | --- | --- |
| `.dpc` | `DCPMC` | 1998-03-08 |
| `.tpc` | `TCPMC` | 1998-02-17 |
| `.gpc` | `CPMGC` | 1998-02-09 |
| `.rpc` | `CPMRC` | 1998-03-07 |

**`.SPT` shell scripts.** Plain text (CRLF, `;` comments) defining screens and widgets, for example `BUTTON 102` with `PICTURE`, `FOCUS_PICTURE` and `ABOVE`/`BELOW`/`NEXT`/`PREV` navigation in `MAIN.SPT`.
