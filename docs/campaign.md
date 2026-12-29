# Single-player campaign

## Retail order and transitions

The supplied GOG 1.0 `outwars.exe` has SHA-256
`484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`.
Its `outwars.cmp` has SHA-256
`1e8f63b2f3ee9b8d21a87b7b7ade41fa24ecc92385d6f338a8f77c4d5ae65dd1`.
All addresses below are virtual addresses in that executable. See the
[symbol map](../symbols/outwars_gog_1.00.csv).

* `0x41E6EC` reads the file and divides its length by `0x1A0`. The 10,816
  bytes give **26 campaign missions**, indexed from 0 through 25. The disc
  changes from 1 to 2 at Rag01. The order below follows these records.
* The shell checks the game mode at `0x4C12F0` and `0x4C1364`. For the
  campaign, result 4 at `0x4C138B` advances the index at `0xA04604` by one,
  copies the next name and disc, or resets the index and returns to the menu
  at the end. Loss leaves the index alone. There is no alternate victory
  branch here. A mission can have several internal routes to its goal.
* **IA01** is a separate exercise. See the heading in `misn/ia01.txt`,
  the `ia01` fallback at `0x52098C` and the absence of an IA01 record in
  `outwars.cmp`. Keep its results independent of story completion.
* The six little-endian integers at record offset `0xC4` include briefing
  (`0x4BFA56`), debriefing (`0x4C126D`) and equipment (`0x4BFD8F`) gates
  at indices 0, 1 and 2. Index 4 gives the technology tier (`0x4C2EA9`)
  and 5 the squad size setting (`0x4BFB7A`). Mik01 bypasses briefing,
  Dead04 bypasses debriefing, and Mik01, Rag02, Jug03 and Dead04 have
  fixed equipment. The meaning of index 3 remains open.

### Movie cues

`0x4B6DA8` reads three slots starting at record offset `0xDC` with stride
65. Each has a 64-byte name followed by a stage byte. The last byte of
the record at `0x19F` is outside the slots. The three comparisons use
`0x6435E8 + 416 * index + 65 * slot`. The following calls establish when
each named movie is due. Stages with empty slots have no movie in this CMP.

| Stage | Call | Point in the game | Missions with a cue |
| --- | --- | --- | --- |
| 1 | `0x4BEE23` | Before world title | None |
| 2 | `0x4BEF05` | Before mission title | Oasis1, Anub01, Dead01 |
| 3 | `0x4BF9FB` | Before briefing | None |
| 4 | `0x4BFDDD` | After briefing | None |
| 5 | `0x4C4D66` | Before deployment | Oasis4, Rag01, Jug01 |
| 6 | `0x4C4EBF` | On victory | Dead04 |
| 7 | `0x4C1326` | After victory debrief | Mik01, Oasis7, Anub05, Rag06, Jug03 |
| 8 | `0x4C4EBF` | On loss (results 1, 2 or 5) | Jug03, Dead01, Dead04 |
| 9 | `0x4C1317` | After loss debrief | None |

The briefing portraits in `movies/` use separate files. The parser tests
in [test_ai_campaign_all_missions.c](../tests/phase4/test_ai_campaign_all_missions.c)
check all 78 slots, the last slot boundary, unterminated names and a nonzero
pad byte.

### Verifying the decoder

Build with the renderer and an FFmpeg development installation with
Indeo 5, MS ADPCM and integer PCM decoding. CMake detects libavformat,
libavcodec, libswscale and libavutil via pkg-config. If your SDK has
headers under `include/` and libraries under `lib/`, you can pass
`-DOW_FFMPEG_ROOT=/path/to/sdk` instead. The corresponding runtime
libraries must be available when you run the executables. No codec
binaries, movies or extracted sounds are included in this project.

Run `ctest -R '^phase3_movies$' --output-on-failure` with
`OW_TEST_GAME_DIR` set. [test_movies](../tests/phase3/test_movies.c)
checks the 15 campaign movies, the 52 briefing and debriefing clips, two
stand-ins and two opening movies. With FFmpeg 7.1, the GOG set decoded
to 14,463 picture intervals across 71 files and 21,257,854 PCM sample
frames at 22,050 Hz. Each track had a nonzero peak and matched the video
duration within one ADPCM block. Eight movies contain Indeo 5 type 4
hold frames. Skipping those short packets would cut 32 intervals from
the running time. Oasis01 also checks that the first picture is held
when the decoder writes to a different destination buffer.

A missing install or decoder is a test skip, never evidence of playback.
This test measures decoding separately from menu sequencing and mixing.

## Mission verification

Set `OW_TEST_GAME_DIR` to the directory containing the supplied GOG files.
With the standalone tests enabled, build the `test_campaign_play` target
and run it from the build tree. Use `test_campaign_play dead04` to run
one mission or run it without arguments for all 27. The corresponding
CTest is `phase4_campaign_play`. It skips with code 77 without game data.

[The routes](../tests/phase4/campaign_routes.h) use feedback from a
read-only view of the game. [The driver](../tests/phase4/test_campaign_play.c)
applies keys and mouse deltas through `ow_game_set_input` and
`ow_game_step`. It then reloads the mission and plays back only those
inputs. Both passes require a living player, the original mission's
completion trigger, a victory result, the same number of steps and the
same final simulation hash. Several routes check additional objectives
to catch shortcuts or losses that the exit test would miss.

The reference run at `556b9da` used native Windows x64, seed 42, high
detail, the mission's starting suit and weapons, and a fixed 33 ms step
except for **Rag04 and Rag06**, both at 40 ms throughout. The jet pack
and gravity depend on timing (see `ow_body_core.c`). The 26 missions took
206,641 steps and the exercise took 5,759, repeated once from fresh loads.
The last column gives the first ten hex digits of each reported SHA-256
for comparison. Each row records a successful automated route, with
health measured at the result tick. This run uses neither menus nor a
renderer and gives no evidence of how a human would fare at other speeds.

| Mission | Steps | HP | Trigger | Route or completion condition | Hash |
| --- | ---: | ---: | ---: | --- | --- |
| Mik01 | 1267 | 50 | 0 | Reach the exit navigation point | `e937d9c4a1` |
| Oasis1 | 5852 | 50 | 21 | Touch the pillars and finish the course | `5aa9c1490e` |
| Oasis2 | 4664 | 50 | 8 | Hit the targets and mine both silos | `c0109e0cb1` |
| Oasis3 | 1414 | 11 | 6 | Clear the opposition | `055ffd00f6` |
| Oasis4 | 5025 | 41 | 5 | Reach Alpha and the dropship | `b1474f7612` |
| Oasis5 | 11026 | 49 | 32 | Hold until the evacuation ship reaches its waypoint | `70714454ad` |
| Oasis6 | 5338 | 2 | 15 | Set three charges and escape in time | `a788f18dce` |
| Oasis7 | 7906 | 23 | 5 | Take the keycard and reach the roof | `94df23a3cf` |
| Anub01 | 8891 | 32 | 5 | Reach all nine beacons | `66433a45a3` |
| Anub02 | 11011 | 14 | 0 | Destroy five silos and protect the science ship | `dbde78c279` |
| Anub03 | 15436 | 26 | 12 | Cover the strike that breaches the tunnel | `91ddd50fc4` |
| Anub04 | 13066 | 35 | 29 | Clear the mine, cache and tunnel and exit | `7a10d762cb` |
| Anub05 | 3658 | 8 | 1 | Enter the lair and kill the Queen | `534737a53b` |
| Rag01 | 10303 | 9 | 14 | Rescue La Diabla and demolish the tunnel | `fb51c9918e` |
| Rag02 | 13811 | 26 | 2 | Destroy the generator and gun | `aaf0cae7c0` |
| Rag03 | 9885 | 23 | 25 | Account for twelve squads | `f2d091c184` |
| Rag04 | 10289 | 21 | 7 | Extract Russell, collect the data and defeat the berserker | `46dec7075c` |
| Rag05 | 19853 | 44 | 20 | Evacuate both trucks, protect both SAMs and engage the last drop | `79aef3fe55` |
| Rag06 | 8742 | 11 | 14 | Start demolition and escape | `e5c67da3a2` |
| Jug01 | 4671 | 37 | 20 | Eliminate the guards while sparing the Mastermind | `6b7913b357` |
| Jug02 | 4804 | 17 | 14 | Cover the engineers until the first arrives | `8d86445579` |
| Jug03 | 1821 | 18 | 1 | Kill the Queen | `f242c1554a` |
| Dead01 | 3320 | 6 | 8 | Stop the four attacking groups before the engine fails | `3c9ffc3bbb` |
| Dead02 | 5010 | 12 | 7 | Retrieve the inertial dampener and return to the exit | `72fc47d75c` |
| Dead03 | 10435 | 11 | 7 | Destroy all five heat sinks, crest the vent and enter | `63759d718c` |
| Dead04 | 9143 | 41 | 2 | Disable six fields, arm the bomb and destroy the rail car | `aea6a2033f` |
| IA01 (separate) | 5759 | 12 | 7 | Collect timed mines, demolish two silos and destroy the SAM launcher | `6245104dc8` |

Read the trigger and action tables in the corresponding `misn/*.mis`
with [mis_tool.py](../tools/mis_tool.py) for the exact tests. In particular,
Rag03 starts counter 0 at 12 even though a later wave can add a thirteenth
group. Rag05 can count damage to the last airborne group. Jug02 checks
the first arrival, while this route also checks that all three engineers
survived. Jug03 ends on the Queen's death. Dead04 starts its timer at the
console and ends on the rail car's destruction. Neither mission has a
further player-controlled extraction after that victory trigger.

## Playing through the front end

For a native build, supply the path to the installed game. The shell
starts at the main menu. Omit an explicit mission to keep that entry point.

~~~text
openoutwars --offline --shell --game-dir "<GOG Outwars directory>" --visual-mode classic_sw
~~~

For the built-in interface, use *enhanced* in place of *classic_sw*.
See [the player controls](phase4.md#keys) for the in-game keys. The
[decoder setup](#verifying-the-decoder) is optional for the simulation
and required for the native AVI presentation.

Choose **Solo Campaign**, choose a slot, then **New Game**. Classic uses
the eight rows in the ship display. Click a row or use Left and Right.
Enhanced has a slot selector. Type a name or keep the default and press
Enter. Starting over in an occupied slot needs a second confirmation.
Use **Resume Game** to pick up at the start of the saved mission.

The profile records victories, score, kills, play time, technology and
the selected equipment for the current mission. Each slot has its own
`campaign-N.json` in the directory selected by
[`ow_campaign_default_save_path`](../src/standalone/ow_campaign.c)
(`%APPDATA%/OpenOutwars/saves` on Windows). These are OpenOutwars
profiles. They do not import the retail executable's saves. Progress is
saved on starting a campaign, accepting changed equipment and winning.
Restart keeps the current equipment. F2 retries directly from a debrief.
The completed slot can replay the finale without earning a second credit.

**Overview** and **Objectives** display the mission text and its
`a.txt` companion. Page Up, Page Down or the mouse wheel scroll long
orders. The debrief combines the `d.txt` and `da.txt` pages on a win
or `f.txt` and `fa.txt` on failure. The Classic **OK** button continues
after victory or returns to mission preparation on failure. Escape backs out to the menus.
The separate **Single Mission** menu starts on IA01.

### Reproducing the campaign run

Run the following from the build tree with the same `OW_TEST_GAME_DIR`
as above. The last argument is an existing writable scratch directory.
The [driver](../tests/phase4/campaign_story.h) creates a new private
subdirectory and points every test instance there. A successful run
removes it. A failed run leaves the save available for inspection.

```text
test_campaign_play --story .
test_campaign_play --enhanced .
```

The two runs exercise Classic Software with retail SPT controls and
Enhanced with the built-in controls. Each generates fresh input tapes
in a separate game, then opens the main menu with no mission loaded.
Only keyboard events select the campaign, enter a pilot name, accept
equipment and advance the story. The test restarts Mik01 from Pause,
checks the explicit Save action, exits after Oasis7, Rag06 and Dead03,
recreates the game each time, cancels a replacement and resumes from
disk. It loses a Jug01 objective while the pilot is alive and retries.
Every result must agree with the direct route hash. Every save must
match the pilot, exact mission mask, next index and technology. Dead04
returns to the main menu and IA01 must leave the completed save intact.

These two runs skip each full-screen presentation with Space or Escape.
They check the shell and simulation together with drawing and sound
disabled. [The GL3 test](../tests/phase4/test_render_shell.c) separately
captures pre-mission screens, selects the sixth slot with the mouse,
edits a name, cancels, and switches IA01 from Overview to Objectives.
For actual decoding, timed playback and mixer checks, see below.

### Choosing equipment

The retail shell fills its lists with consecutive strings from
`owres.dll`. The last ID depends on `outwars.cmp` parameter 4.
The [limits](../src/standalone/ow_campaign.h) below are counts of
selectable options in each list, independent of the number of mounts
on the selected suit.

| Campaign tier | Suits | Shoulder weapons | Mines | Rifle attachments |
| --- | ---: | ---: | ---: | ---: |
| 1 | 2 | 3 | 2 | 1 |
| 2 | 2 | 4 | 2 | 2 |
| 3 | 3 | 6 | 3 | 3 |
| 4 or IA01 | 4 | 7 | 3 | 4 |

* The list builders start at IDs 11, 100, 110 and 120 respectively.
  See `0x4C2EA7`, `0x4C3C1E`, `0x4C3CB3` and `0x4C3D54`. The mission's
  preset can differ from these choices. Use **R** in Classic or
  **Restore Defaults** in Enhanced to recover the preset.
* Select the suit, then a bay and an item in Classic. Enhanced has a
  selector per mount. [The combat code](../src/standalone/ow_combat.c)
  maps the five relative indices to weapon IDs and checks the suit
  before installation. The pulse rifle occupies a separate fixed slot.
* On the Classic Team page, pick a wing slot and then a name. `0x4C2704`
  adds resource 52 (empty slot) and `0x4C272F` through `0x4C275E` add
  IDs 200 through 208. `0x4C1F90` and `0x4C2011` gate the two slots on
  the mission allowance. `0x4C2857` moves the second marine up if needed.
  The UI here swaps the slots if the same marine is selected twice.

[The armory regression](../tests/phase4/test_render_shell.c) uses
Classic mouse hotspots and Enhanced keyboard input to equip the same
non-default IA01 kit. It checks the player, two wingmen, five indices and
six live weapon slots after launch. The campaign test changes the suit on
Oasis1, checks the technology limit, deploys and leaves through Pause,
recreates the game, resumes with the changed kit, then restores the
original suit before the verified victory. These extra deployments
are separate from the mission counts in the table.

### Titles, transitions and retries

The two calls to `0x48BA44` pass a four-second wait at `0x4BEEED` and
`0x4BEF98`. The shell shows the world card where present and then the
mission card. It plays each stage's movies before the corresponding card.
Use Space, Enter, Escape, the left mouse button or the gamepad's first two
buttons to skip the current card or film. Briefing and victory portraits
play inside the menu. Click the portrait or press R to replay it.

* The briefing builds a name ending in `b.avi` at `0x4BFAC2`. On a win,
  `0x4C11BE` through `0x4C1202` substitute the `d.avi` portrait. On a
  loss, `0x4C1229` clears the playback command at offset +8, so the
  victory clip stays off. The Classic locations come from both screens' SPT
  control 700. IA01 uses their stand-in clips.
* The comparison at `0x4C1444` uses the first index initialized to 0 at
  `0x41E747`. Accepting a loss on Mik01 goes to Solo. Later losses return
  to the briefing with the current kit. F2 (code `0x3C` at `0x4C025C`)
  sets the direct retry flag at `0x4C0272`. The branch at `0x4C12D3`
  returns to the deployment routine, which still runs stage 5.
* Dead04 has no debrief. The branch at `0x4C1274` skips that screen and
  its trailing movie stages. The loss film leads back to the briefing.
  The win film is the campaign ending. The menu reports completion and
  the save slot. OpenOutwars also shows completion when decoding is
  unavailable. Missing clips and builds without FFmpeg skip video,
  leaving the titles and mission text usable.

### Playback run

With both FFmpeg and native audio enabled, run either command in the
build tree. Set `OW_STORY_CAPTURES` to an existing empty output directory
outside the source tree for optional PNGs with SHA-256 receipts. This
requires a working offscreen GL3 context. Without the variable the run
does not need a graphics context.

```text
test_campaign_play --cinema .
test_campaign_play --cinema-enhanced .
```

The cinema driver follows the same controls as the skip tests. At each
expected presentation it checks the name, stage and frame against a
separate sequence in [campaign_story.h](../tests/phase4/campaign_story.h).
It advances in intervals of at most 50 ms, checks that the simulation stays
put, drains the offline stereo mixer, checks for finite and audible output,
and waits for the normal transition. The portrait must hold its final frame.
The mission must start at tick zero, including automatic launches.

The run includes these first attempts in addition to the victories.
No health, triggers, mission results, save files or RNG state are edited.

| Mission | Attempt | Step | Result | Next check |
| --- | --- | ---: | --- | --- |
| Mik01 | Stay in place | 1,582 | Player dead | Solo, resume |
| Jug01 | Stay in place twice | 945 | Objective lost, 49 HP | Briefing first, then F2 |
| Jug03 | Stay in place | 2,503 | Player dead | Loss movie, debrief, briefing |
| Dead01 | First 2,110 inputs then forward | 3,877 | Player dead | Loss movie, debrief, briefing |
| Dead04 | First 1,700 inputs then no controls | 2,416 | Player dead | Loss movie, briefing |

Each full playback run checks 41 title plays, 20 campaign movie plays
(all 15 distinct cues) and 58 portraits. Repeated plays come from losses,
resumes and the equipment test. The capture option produces 175 frames per
run, including all 27 deployments. The movie and portrait plays and the
cards together take 1,220,297 ms of simulated time. These results cover
the mixer and selected rendered frames. They do not measure speaker output,
real-time pacing or a human playthrough.
