# The programs that compared the picture

Red's working programs for `red/picture` (23 December 2026). They are rough, and this
branch is **not for merging**: a tidy tool and tests that need no game files are the next
step there ([handoff](../../docs/handoff.md)).

They compare the port with the original under emulation (`tools/emulate_game.py`, which
needs Unicorn and your own copy of the game). **What they write holds the game's memory
and its art. Never commit any of it.** `.gitignore` keeps it out of this folder.

The paths in them are those of the workspace they were made in: the repository at
`/home/claude/openoutwars`, a build of it at `/home/claude/oo-build/full`, the game at
`/home/claude/ow_game`, and this folder at `/tmp/w/pic`. Change them with `sed` in all
files before the first use. `env.sh`, which the scripts read first, is not here. It only
sets variables: `PYTHONPATH` with Unicorn, Capstone and this repository's `tools`,
`OW_TEST_GAME_DIR`, and `SDL_VIDEODRIVER=offscreen` with `SDL_AUDIODRIVER=dummy`.

| Step | Program | What it does |
| --- | --- | --- |
| 1 | `recs.sh` | records the 54 plays: 27 missions, `fight` with seed 5 and `wild` with seed 9 |
| 2 | `fxs.sh fight 5 241`, `fxs.sh wild 9 221` | write what flies, burns and glows in the original after each update (`fx.py`), numbers only |
| 3 | `snaps.sh`, `snaps2.sh` | keep the original's memory in some frames (`snap.py`): before anything is drawn (`0x47A833`), and when all polygons are in their lists (`0x47AAA8`) |
| 4 | `go.sh`, then `mkp.sh NAME` for each program in C | build the port's side. `fxours` also needs `fxours_in.c` and `fxours_ai.c` |
| 5 | `fxall.sh` | compares step 2 with the port, for all plays (`fxours`, `fxcmp.py`) |
| 6 | `pics.sh` | compares the port's polygons and its picture with those of step 3 (`piccmp`); with `-v -v` it says which polygons are not the same, and with `-p` it writes both pictures, which `look.py` puts side by side |
| 7 | `meshcmp FRAME.snap...` | gives the original's own list of meshes to `ow_mesh.c` and compares the polygons |
| 8 | `grab.py`, `tilecmp` | give the original's polygons to `ow_tiles.c` and compare the dots with its own picture |

And for single questions: `numdump.py` and `numsours` (the numbers of the polygons),
`order.py` (in which order the original loads its files), `piece.py` and `wreck.py` (what
breaks), `marks.py` (where a Hydran has burst), `looks.py` (what each weapon's shot is
drawn with), `ids` (the numbers in a level).
