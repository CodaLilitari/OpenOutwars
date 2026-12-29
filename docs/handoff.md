# Handoff

This document is the newcomer entry point to OpenOutwars: what works today,
what does not work yet, what to pick up next, and how to get set up. Read
[AGENTS.md](../AGENTS.md) first for contribution rules, address conventions,
and the no-game-files policy.

**29 December 2026, evening** · Network games from the menus (by Red). Paused in the
middle, on the branch `red/network-rooms`.

- **What is new.** One can host and join from the menus, the command line and the browser,
  or play a network mission alone ([how](multiplayer.md#playing-it-in-openoutwars)). There
  is a waiting room with the original's choices. The engines tell one another the
  original's messages, and the host passes them on. Whoever leaves is gone on all machines,
  and if it was the host another one decides. There is talk, there are taunts, the names
  over the others, and the table of points. The rules of our own that the port had are gone,
  and so is the sixth game, which nobody can play in the original either.
- **The branches.** `red/network-games` (#57) has the engine's part and waits for Andrei's
  yes. `red/network-rooms` stands on it and is to be merged after it.
- **How it was checked.** All CTests and Python tests on Linux, the eight recordings of the
  real game, and 37 network games of the original with 122 machines, in which our engine does
  the same in every field that `emulate_game.py compare` knows. Two programs without a window
  play with one another, by address and through a real `ow-lobby`, and the guest gets a
  mission that he lacks. The pages and the HUD were looked at in Classic: Direct3D and in
  Enhanced.
- **What was not checked.**
  - *A game with a browser.* CI builds its program and runs `test_wasm_smoke.js` and
    `test_page_net.mjs`, and `test_wasm_net` tests the queue of its data channel.
    `tests/phase4/dogfood_e2e.mjs`, a whole game between a program and a page, has the new
    way in and has not run with it.
  - *Two real machines*, and somebody with a mouse in the new pages. Nobody has tried
    either yet.
  - *The sanitizers*, on the engine's part in its last form and on everything after it.
  - *Planted mistakes* in `ow_peers.c`. For `ow_peers_rules.c` they show what the tests miss:
    the points that a message gives by its reason, what is let go of, things that fall, the
    ring of victims, and some lines of text.
- **Next, in this order.**
  1. The end-to-end test in a browser, with CI's WebAssembly bundle or one's own.
  2. Tests for what the last commit has: the digits with Alt and the file of taunts
     (`ow_peers_taunts`, `ow_peers_read_taunts`), the table of points and the lines of talk
     (`hud_table_draw`, `hud_talk` in `ow_hud.c`), and a room for one (`ow_game_net_alone`).
     So far they were only looked at.
  3. The sanitizers, and the tests for the planted mistakes.
  4. A game between two real machines, WebRTC on Android, and then a transport that stock
     copies understand.

**29 December 2026** · Network games by the original's rules, in the engine (by Red).

- **What is new.** [How the original's network games work](network-games.md), and an engine
  that plays them: every message, the rules of the five games that can be played, what a
  machine makes of the other players, flags and the ball, points, assassins and their
  victims, who comes back and which pickups do. It is in `ow_peers.c` and `ow_peers_rules.c`.
- **How it was checked.** `tools/emulate_network.py` is new. It lets up to eight copies of
  the original play with one another and writes down what each does, hears and sends. The
  engine plays 22 such games again, on all eleven missions, with as many engines as there
  were machines. These get only what the others of them send, and do the same as the
  original in all 31,513 updates, down to the bytes and the random numbers
  (`test_network_games`). `test_peers` needs no game files, and tells the engine
  whatever comes along.
- **It has shown two things about missions for one as well.** Only the last of a level's
  groups of [places](reverse-engineering.md#places) counts, and the rays of the player's look
  for a target end at the first thing in their way.
- **Next** was what a player sees of it, which is the entry above.

**29 December 2026** · Classic: Direct3D draws what the original gives to its card
(by Red).

- **What is new.** This mode has the same scene as the other two now, by the rules of the
  original's Direct3D path: its order without a depth buffer, its fog, its filter, and its
  way with the holes in a texture ([how](renderer.md#the-same-scene-on-a-graphics-card)).
  The software cockpit lies over it.
- **How it was checked.** The original can play with a card in the emulator now, which it
  finds and sets up by itself. All 34,011 polygons of 182 pictures are the same, bit for
  bit, with their textures and the states of the card. A small card in
  `test_card_picture` draws them once more, and the renderer's picture is the same in all
  27 missions but for rounding.
- **The tools.** `emulate_direct3d.py` is new. `openoutwars --replay-trace` can end after
  `--frames` and draw that moment with `--capture-png`. Index 255 is the hole in a
  texture and not the colour black: `tpc_tool.py --png` and the general renderer had made
  holes in 46 textures that have none there. In the browser Enhanced had done so too.
- **Next.** Whoever has Windows and a real card can put this mode beside the original's.

**29 December 2026** · Classic: Software with less detail is the original's as well
(by Red).

- **What was compared.** The original has played the 54 missions of `fight.txt` and
  `wild.txt` at low and at medium detail. The port does the same in all 23,780
  updates, down to the random numbers of each frame, and has the same 364 pictures
  with and without the panel ([the check](renderer.md#fog-clip-range-and-detail-level)).
  Nothing in Coda's code had to be changed for it.
- **The tools.** `emulate_picture.py` passes over the scenes that nobody asks for, which
  makes it five times as fast, plays several missions at once with `--jobs`, and writes
  whole plays and their pictures down with `--out`. `emulate_game.py record` has
  `--detail`. A recording says in its header at which level it was made, and the engine
  goes by that.
- **Next** is what the entry above has.

**29 December 2026** · Coda's work of 26 and 27 December, checked on Linux and
brought together for `main` (`red/coda-1227`, by Red).

- **What is new** beside [the entry below](#handoff). The solo campaign goes from
  the menus to its end, with saved pilots, both armories, title cards, briefings that
  talk and, with FFmpeg, the original's movies ([campaign.md](campaign.md)). Keys and
  the mouse alone win all 27 missions. Enhanced draws the same scene as Classic:
  Software in its own way, and a pack can replace every sound
  ([enhanced.md](enhanced.md)).
- **How it was checked.** All 54 test programs pass with GCC, with and without FFmpeg
  6.1, but for the one of SDL's GPU interface, which that build does not have. The
  port still does the same as the original in every recording there is, and now that
  counts the random numbers of whole frames too ([Current
  measurements](traces.md#current-measurements)). `emulate_game.py compare` does this.
- **What has been corrected.** Who dies in a fire is on the radar in that frame.
  Android's list of sources had no `ow_cockpit.c`, so it could not have been linked.
  Dead03's comets, the one sound that had been left out of the comparison, are in it.
- **Next** is what the entry below calls "Resume here". Its first part is done, as the
  entry above says.

**26 December 2026** · Classic Software and replay checks on `codex/review-red-1226`, based on Red's `red/picture` at `7ab42fc` ([draft #53](https://github.com/CodaLilitari/OpenOutwars/pull/53)).

- **Play and capture.** Red's scene is now visible at 640 × 480 with the mission camera in Classic Software. The CPU path adds the instrument panel, sights, target health, radar and text. Use `--visual-mode classic_sw` after at least one update. [Engine controls](phase4.md#drive-the-simulation) include L for the lantern and detail selection in MCP and JSON. A screenshot includes text. The reference checks use the RGB565 surface before Windows text.
- **Replay.** All eight unchanged original recordings match at high detail for 6,882 updates, including 900 on Jug01. All eight load states and all 6,874 next-start RNG comparisons agree both with per-tick synchronization and with the first gameplay seed only. From the load state alone, three plays match. The original reseeds from the clock at spawn (`0x42EB0B`). See [measurements and commands](traces.md#current-measurements). The 900-frame [idle check](../tools/idle_sweep.py) covers all 38 installed maps.
- **Picture tests.** The 169 checked-in emulated plays cover 94,065 updates and 182 high-detail samples, each checked as a scene and again with the full cockpit. A separate repeat of [Red's polygon survey](renderer.md#checking-the-ordered-polygons) covers 54 plays, 12,263 updates and 43,873 ordered polygons in 183 frames. These are different input schedules. Red reported 1,119 recordings and 731,344 updates in her wider survey. This checkpoint does not repeat that whole corpus. Her `red/picture-programs` investigation stays separate.
- **Where to look.** `ow_picture_step` advances smoke, lighting, lightning and the panel once per update. Drawing from that scene again must preserve the random stream. See [the two queens](renderer.md#the-two-queens), [network pilots](renderer.md#network-pilots) and [cockpit coverage](renderer.md#drawing-the-cockpit). Host and client tests cover common pilot motions, remote death and respawn. Live latency, precise remote poses and stock DirectPlay interoperability are still open.

To repeat the picture checks, point `OW_TEST_GAME_DIR` at a GOG 1.0 installation and run these programs from the native build directory. Keep builds, references and captures outside the source tree.

```sh
OW_RECORDINGS_CONTINUOUS=1 ./test_recordings
./test_polygons
./test_classic
./test_picture_parts
./test_panel
```

**Resume here.** Finish the reduced-detail reference sweep before adding new golden checks. The measurement stopped with 186 of 364 scene and cockpit pairs saved. The next missing view is the low-detail cockpit for `oasis7_fight6`. Run `tools/emulate_picture.py GAME_DIR --pair --detail low` or use `medium`. Add `--only NAME` for a single input. Compare every intermediate update at that detail. The GOG medium-detail Jug01 play consumes 31 draws at tick 820 where high uses 32. Unit 4's position first differs at tick 839. Both plays match their own retail run for 900 updates when started with the same gameplay seed.

Classic Direct3D still uses the existing general renderer. For the hardware path start with the first Anub01 frame, the previous visibility flag at `0x42B670`, and the two polygons from the player's shadow. Then verify clipped UVs, fog alpha and the reverse bucket walk at `0x4D7950` and `0x4F1564`. The hardware packet experiment is local. Exact device output and Windows text remain unverified.

**23 December 2026** · The keys and the mouse are the original's, and so is how
long a frame lasts (#52, by Red).

- **What is new.** How far a count of the mouse turns him and how he leans with it,
  what it does with his wings out, where he aims and the keys for that, those that
  take or fire a certain weapon, and the one to turn round ([The player's keys and
  mouse](reverse-engineering.md#the-players-keys-and-mouse)). What is left of [the
  goal](roadmap.md#goal-the-original-under-emulation-plays-the-same) are the random
  numbers that the picture takes, and network games.
- **To be noticed in play.** Time passes as fast as it should: the desktop had been too
  slow by as long as it takes to draw, and Android too fast. Each frame lasts as long
  as in the original, and an update goes on by the time that has passed. The desktop's
  window keeps the pointer during a mission and gives it back in the menus, which can
  be clicked now. The view no longer springs back when he looks up or down. With his
  wings out, up on the keys puts his nose down.
- **What other keys do now** ([all of them](phase4.md#keys)): the right button is for
  the jets and not for the second weapon, which has 8. The next weapon is on the full
  stop, the wheel and the middle button, and no longer on E, which has him aim straight
  ahead again. The scores have N, because Tab is there to aim. W, A, S and D walk as
  before; a new page of the options can have them aim as in the original, and sets how
  fast the mouse is.
- **How it was checked.** The tool's mouse had never done anything: without a registry
  the game takes it that there is none. It does now, and a new way to play, `aim`, uses
  every key for that. The port does the same in 147 recordings with a mouse, in all 27
  missions, up to a minute long. Nine are in `traces/emulated/aim.txt`.
  `tests/phase4/test_controls.c` looks up each key in the original's own table, and
  with a window that nobody sees it points, clicks, turns the wheel, presses keys and
  plugs in a pad, in the menus and in a mission. The same was tried by hand in a window
  on a virtual screen, where 150 frames took the 4.84 seconds that they should.
- **For whoever adds an action:** `ow_sim_input.actions` has 64 bits, and a mouse moves
  by whole counts. A program that reads its own devices goes through
  `ow_game_move_mouse`, `ow_game_press_mouse` and `ow_game_read_gamepad`, and asks
  `ow_frame_timer.h` how long to wait. A client tells the host where he aims, so both
  need this version (3 of the protocol).
- **What else has been corrected.** A pad's left stick walked forward when it was moved
  to the left. A click or a key that is over within one frame counts. Fine wheels lose
  nothing. Who chooses another folder for the game keeps his other settings. The MCP's
  `send_input` names what it does not know, and `use`, `reload` and `crouch_toggle`,
  which never did anything, are gone.
  On Android a finger reaches the menus, where the touch controls had lain over them.
- **Not in it:** a stick as the original has it, keys that can be changed, and his
  upper body, which turns to where he aims.
- **Next** is [the picture](roadmap.md#goal-the-picture-is-the-originals), beginning
  with one way through a model.

**23 December 2026** · A sound from beside or behind him is what the original's
library makes of it (#51, by Red).

- **What is new.** The original leaves that to QSound's `QMIXER.DLL`. Each sound goes
  four ways, straight to each ear and to each through a filter, and a table says how
  much of it takes which. All of that is ported ([How loud, and from
  where](reverse-engineering.md#how-loud-and-from-where)): the filters in
  `src/audio/ow_side_filter.c`, the table in `ow_qmixer_math.c`, and who gets what in
  `ow_sdl3_audio.c`.
- **To be heard in play:** something straight behind him is thinner than in front of
  him, and from the side it is not in one ear alone. What goes on sounding turns with
  him and gets louder as he comes nearer, and nothing jumps when its side or its
  loudness changes.
- **How it was checked.** `tools/emulate_mixer.py --golden` has the library itself
  play: noise from sixty directions, and three sounds that move while the listener
  turns and walks about. `tests/phase3/test_audio_mixer.c` has our mixer do the same
  and compares single frames. Whole fights that the original plays with its own
  library under emulation have been compared by loudness and pitch.
- **What else has changed.** The mixer makes 44,100 frames a second now, no longer
  48,000, because the filters are made for the game's 22,050. It takes only multiples
  of that.
- **Not in it:** the lines that the menus speak, and the announcer of network games.
  The browser has no samples and no music.
- **Next** are the original's mouse and its keys to aim ([the
  goal](roadmap.md#goal-the-original-under-emulation-plays-the-same)).

**23 December 2026** · The music is the original's, and so is what is all around
him (#50, by Red).

- **What is new.** Every mission has music of its own, and what happens in it says
  which piece plays: who is near, how many of them see somebody, his wings, where he
  is, what the script wants. `src/standalone/ow_music.c` chooses in each frame as the
  original does ([Music](reverse-engineering.md#music)). One more file is heard for
  what is all around him ([Ambience](reverse-engineering.md#ambience)).
  The menus have their music as well ([The menus](reverse-engineering.md#the-menus)).
- **To be heard in play:** calm music that turns into a fight's and back, with three
  sounds that tell that it will; the wings' own; a countdown's; and a last fight's,
  once the queen has cried or the rail car has come. The jungle, the wind, hums that
  swell and fall, and the water when he dives.
- **What plays it.** `ow_audio_bridge.c` has the mixer play a part of a track
  (`music/TrackNN.ogg`) and, beside it, two files round and round that are decoded as
  they play (`src/audio/ow_wav_stream.c`). Without a disc the files play all the same,
  where the original has no music at all.
- **How it was checked.** Recordings now have the music (`m=`) and the picture's view
  (`v=`), and `--whole` makes longer ones, with a player whom nothing wears down.
  `traces/emulated/` has 160 of them, with 89,728 updates. `tools/emulate_music.py`
  has the program choose in 256,200 frames that are made up, and
  `tools/emulate_hydrans.py` says for each class how much it counts.
- **What else has been corrected.** The volume in the options does something. A
  folder that is chosen after the start is where the sounds come from as well; they
  had stayed silent until the next start. A mission that begins once more begins its
  music anew. The menus click before the first mission too.
- **For whoever adds a screen or an enemy:** a screen says in `ow_shell_music` which
  piece it wants, and `ua_music` in `ow_unit_actors.c` has the classes that count.
- **Not in it:** the lines that the menus speak, and the announcer of network games.
  What the library's filters do to a sound from beside or behind him. The browser has
  no music.
- **Next** are those filters, and then the original's mouse and its keys to aim
  ([the goal](roadmap.md#goal-the-original-under-emulation-plays-the-same)).

**23 December 2026** · What is heard is the original's, all but the music and the
ambience (#49, by Red).

- **What is new.** The game asks for its sounds in its updates and in the frames
  between them. The port asks for the same ones, in the same order, at the same
  place and as loud, and what flies or falls takes its sound along ([What is
  heard](reverse-engineering.md#what-is-heard), `src/standalone/ow_sounds.c`).
  `ow_audio_bridge.c` does with them what the original's mixer does: how many of a
  sound there may be at once, how far each carries, which bank a level has, and
  that one voice waits for the other.
- **To be heard in play:** shots that pass by, a click when a weapon is empty,
  what bounces, wings as they open and beat, the lift and the force fields, the
  commanders' voices where there had been growls, and all that a level has of its
  own: waterfalls, fires, pipes and generators, thunder, the engines of tanks and
  dropships that come by.
- **How it was found.** `tools/emulate_game.py` writes down what each update and
  each frame ask for, and the 138 small recordings have a hash of it for every 30
  updates ([traces.md](traces.md#5-recordings-made-under-emulation)). The port asks
  for the same 656,875 times, with 146 of the 164 sounds. Most of the others belong
  to the menus.
- **What else has been corrected.** New recordings begin beside each boss, take
  every item and keep targets with the key for it. The queen of jug03 now pulls
  whomever her bolt meets to where she shot it from. A rocket that touches a
  squadmate counts as an insult, like any other shot. A trigger pulled with nothing
  in his hand clicks. The camera does not lean while somebody holds the player.
- **Longer runs** of all 27 missions, up to four minutes each and with a player whom
  nothing wears down, found five more. A ray of more than 1,448 meters meets nothing, so a marine that far
  from his goal flies straight on. A suit was solid a little beside its place at some
  moments of its motions. The jets of whoever is held fall silent, the cry of one who
  falls goes on for as long as he falls, and a force field's crackle wanders about
  once the last field is gone.
- **Left and right were the wrong way round**, and voices 3 dB too loud. The game's
  own sound library now runs in the emulator as well and says how loud a sound is on
  each side (`tools/emulate_mixer.py`, [How loud, and from
  where](reverse-engineering.md#how-loud-and-from-where)).
- **For whoever adds a sound:** `ow_sound(sim, number, whose, how loud, where)`,
  with the original's number. `ow_sound_along` and `ow_sound_end` do the rest, and
  `ow_sound_near` is for those of whom only the nearest is heard. The queue of cues
  and the kinds of events are gone.
- **Not in it:** the ambience of each mission, and the music that changes with what
  happens, with the three sounds that go with a change. What the library's filters do
  to a sound from beside or behind him. The browser still makes tones of its own.
- **Next** is that, and then the original's mouse and its keys to aim
  ([the goal](roadmap.md#goal-the-original-under-emulation-plays-the-same)).

**23 December 2026** · What moves by itself in a level does so as in the
original, and every recording is the same to its end (#48, by Red).

- **What is new.** Levels and units have parts with several pictures that go on by
  themselves or at the command of another. In the original they do so while it
  draws, and only where the player looks. `src/standalone/ow_anim.c` does the
  same after every update, with the original's view and without drawing anything,
  so that the game is the same in any window or in none
  ([Parts that move by themselves](reverse-engineering.md#parts-that-move-by-themselves)).
- **To be seen in play:** Anub01's door opens once the script has set it off,
  dead03's shaft opens, dead04's shields go down, and anub02, rag01 and rag02
  have more of the kind. What is solid there goes with it.
- **Where the port stands.** No recording stops early any more. In 516 of them,
  493,300 updates of all 27 missions, player, script, squads and random numbers
  are the original's from the first update to the last. `traces/emulated/` has 105
  small ones, and `phase4_recordings` plays them in ten seconds. They now also say
  how many random numbers each picture takes for what moves in it, and the port's
  pictures take as many.
- **What else that has corrected:** when an assassin or a berzerker seizes the
  player, the camera and his next shots still go by the way he aimed before. Who
  dies on his wings and does not tumble flies on, where he had vanished for good.
  A marine who hovers at his goal takes his last small steps as there.
- **Not in it:** the units' own pictures still show the first frame of each of
  their animations, but for the wings. That belongs to
  [the picture](roadmap.md#goal-the-picture-is-the-originals).

**22 December 2026** · The original plays whole missions under emulation, and
the port does the same (#47, by Red).

- **What is new.** `tools/emulate_game.py` runs `outwars.exe` itself, with the
  game's own files and without Windows, plays a mission with whatever keys it is
  given, and writes down each update. `compare` plays the same keys in our engine
  and says what is not the same. It is the game: it plays the eight recordings of
  the real one with the same outcome in every field
  ([Whole missions](reverse-engineering.md#whole-missions)).
- **Where the port stands.** It does the same in all 27 missions of the campaign,
  for up to a minute of walking, fighting, flying and pressing everything at once,
  with every weapon in every suit, at the doors, the keys and the lift, and in the
  effects of the scripts. 99 such runs are in `traces/emulated/`, and the test
  `phase4_recordings` plays them in nine seconds, where the game's files are.
- **What that has corrected** is a long list
  ([What it found](reverse-engineering.md#whole-missions)). To be seen in play:
  doors open, locked ones want a key, and the lift of oasis7 goes up; lava,
  currents and updrafts do what they should; the scripts' nukes, bombs, lightning
  and falling towers are the original's; napalm burns for twenty seconds whoever
  stands in it; the dead no longer stop shots or lie in the way (#45 had said that
  they do); he dies in one of six ways, and half the time says something; and suits
  wear the camouflage of the mission's climate.
- **Not in it:** the animations inside levels and models, which came a day later
  (above).
- **Before a change to the simulation is merged** the small recordings should be
  played, and for something new a recording of its own made
  ([how](traces.md#5-recordings-made-under-emulation)).
- **To carry on:** the [first two goals](roadmap.md#goal-the-original-under-emulation-plays-the-same)
  of the roadmap, the same game and the same picture.
- **The key F** and the bit for it in the agents' interface are gone. They worked
  switches by a rule of our own, and the original has no such key.

**22 December 2026** · The player's camera is the original's, with all of its
views (#46, by Red).

- **What is new.** The camera hangs where the original has it, follows the player
  a little late, comes nearer when a wall is in between, leans with him in the
  air and draws back out of him when a life begins. The views of the reference
  card are there on its keys: F5 first person, F6 near, F7 far, F8 helicopter, F9
  drop camera, F3 the next and F4 the one before. In the tunnels of Anub04 and
  ANUB05 it is close behind him, and ANUB05 has its own fog there
  ([The player's camera](reverse-engineering.md#the-players-camera),
  `ow_body_camera`).
- **One camera.** The picture had a camera of the standalone's own until now, and
  only the squads and the guns went by the original's. Now the picture, the
  display and the ear have the same. The picture lies above the panel, as wide as
  in the original, and the crosshair is where he aims, so it runs ahead when he
  turns.
- **Keys that moved.** C opens the menu of commands, as in the original, and V
  does nothing any more. F10 goes to the next way to draw and F11 to the next
  level of detail ([Keys](phase4.md#keys)).
- **Against the original.** The camera is the same in 3,600 updates in the open
  and in 600 in the level of each of the 38 missions, and so are the views after
  6,000 updates of keys and places (`tools/emulate_camera.py`,
  `tests/phase4/test_camera.c`).
- **Found on the way, and corrected.** Every suit but the infantry had wings in
  every mission. In the original only the missions that begin on them have any,
  and there every suit does
  ([The player's wings](reverse-engineering.md#the-players-wings)). And polygons
  that look away from the camera are no longer drawn, as in the original.
- **For recordings:** the bit for the camera in a recorded frame is the key for
  the view before, and a replay takes it as that.
- **Not in it:** the keys that turn the camera about him, watching another player,
  and the missile's view.
- **To carry on:** how the suits look. The list is in the
  [roadmap](roadmap.md#goal-the-whole-campaign-on-the-originals-rules).

**22 December 2026** · Everybody's body is in the player's way, as in the
original (#45, by Red).

- **What is new.** The player no longer walks through Hydrans, turrets, vehicles
  and dropships. Each is as solid as its model says: he slides along a laborer or
  a truck as along a wall, and a queen is in the way until her shell is gone. (Who
  has fallen is not in the way, as this had it until #47.)
  ([What stops the player's body](reverse-engineering.md#what-stops-the-players-body),
  `ow_col_collide_crowd`).
- **Against the original.** Its code gives the same contacts in 20,000 scenes
  among 43 models and at 600 places in the level of each of the 38 missions
  (`tools/emulate_player_body.py`, `tests/phase4/test_player_body.c`).
- **Found on the way, and corrected.** The turrets of ANUB03 are pictures only:
  nobody bumps into them, and shots meet them only near their middle. And the port
  looked a little too far around the player, which gave him a contact too many at
  4 of the 22,800 places.
- **To carry on:** players in a network game. In the original they stop each
  other, and shots meet the shape of their suits. The port has the suits' models
  in single player only (`game_load_suits`).

**22 December 2026** · The player commands his squad, and has his target as in
the original (#44, by Red).

- **What is new.** V (C since #46) opens the menu of commands, with the original's own lines:
  attack my target, engage at will, rejoin, hold, withdraw, cease fire. He says
  it, the first of his squad who lives answers, and they do it
  ([The player's commands](reverse-engineering.md#the-players-commands)). His
  target comes by itself when somebody is ahead of him, or by Enter, and then it
  stays until he is lost or Backspace lets him go. The missiles and the squad go
  for him, and the reticle is red while the weapon reaches him
  ([The player's target](reverse-engineering.md#the-players-target),
  `src/standalone/ow_target_lock.c`).
- **Against the original.** The lock is the same in 20,000 updates under
  emulation (`tools/emulate_target_lock.py`), and the commands in 48 more scenes
  of the marines (`tools/emulate_marines.py`).
- **The keys** are [listed](phase4.md#keys) now. A key that a menu or the chat has
  taken does nothing in the game until it is let go. The browser sends keys and no
  longer actions, so what a key does is decided in one place
  (`ow_sim_resolve_actions`).
- **Found on the way, and fixed:** in a network game a client's keyboard never
  reached the host, only his mouse and gamepad did, so he could not walk; what was
  typed in the chat walked the player about; and with a keyboard the jets did not
  hum.
- **Agents** find the target and the squad in `read_state`, and need no menu: each
  command is an action of `send_input`.
- **Not in it:** buttons for the commands on a touch screen, and keys that can be
  changed.
- **To carry on:** [what is still open around the squads](roadmap.md#goal-the-whole-campaign-on-the-originals-rules).

**22 December 2026** · The four bosses are the original's, and with them the
whole campaign (#43, by Red).

- **What is new.** The master, the rail car and the two queens do what their own
  code in the original says ([The bosses](reverse-engineering.md#the-bosses),
  `src/standalone/ow_hy_boss_rules.c`). All 411 squads of the campaign now run
  all of their 611 orders as in the original. That was
  [the goal](roadmap.md#goal-the-whole-campaign-on-the-originals-rules).
- **To be seen in play.** Jug01's master stands about, cries when it is hurt, and
  walks off when its time has come. Dead04's rail car flies from point to point,
  roars and shoots with six guns, and flees, burning, to mend. The queens of
  ANUB05 and jug03 are shut, and most of a hit is lost on them, until somebody
  hurts them. Then a head comes out, looks for the player and shoots, and that is
  the time to hit them. In the end they burn, burst and sink, and the mission is
  won when they are down.
- **Against the original.** `tools/emulate_hydrans.py` and
  `tests/phase4/test_hydran_squads.c` have whole squads of these four as well:
  the same state on 440,832 updates in all. The golden values take about half an
  hour to make.
- **Mistakes of the original's** are
  [in the list](reverse-engineering.md#whole-squads). One the port does not
  repeat: after one queen has died, the next one of her class in the same run of
  the game would not burst and would be gone at once.
- **Also in it:** what has no texture and is black is drawn black. It was grey:
  the queens' mouths, and the power lines of ANUB04.
- **To carry on:** [what is still open around the squads](roadmap.md#goal-the-whole-campaign-on-the-originals-rules),
  the player's commands (`0x486394`; done since, #44) first. The standalone's own tactical
  movement in `src/standalone/ow_ai.c` has nothing left to move in the campaign
  and can go, in a change of its own.

**22 December 2026** · The turrets and the vehicles are the original's (#42, by
Red).

- **What is new.** The turret, the infighting hopper, the truck, the launcher
  and the tank do what their own code in the original says
  ([The turrets and the vehicles](reverse-engineering.md#the-turrets-and-the-vehicles),
  `src/standalone/ow_hy_vehicle_rules.c`). 407 of the campaign's 411 squads now
  run every order as in the original, 604 of its 611 orders.
- **To be seen in play.** A turret turns to its target by 16 a frame and shoots
  straight ahead all the while. rag05's trucks take their time from nav point to
  nav point, its launchers shoot at nothing on the ground, and Rag03's tank
  shoots while it drives.
- **Against the original.** `tools/emulate_hydrans.py` and
  `tests/phase4/test_hydran_squads.c` have whole squads of these five as well:
  the same state on 317,952 updates in all.
- **Found on the way.** The first weapon of a walking berzerker, a flying one and
  a royal guard goes by the mission's ammunition, as a missile defender's does.
  DEAD03's walking berzerkers now have the guided ones that it gives them.
- **A mistake of the original's that the port does not repeat:** nobody ever sees
  an infighting hopper (Dead02 has two), though it shoots. The port shows it.
- **To carry on:** four units are left: the master (1000, Jug01), the rail car
  (1140, Dead04), and the queens (1170, ANUB05, and 1270, jug03). The first two
  are ground Hydrans with [rules](reverse-engineering.md#the-rules-by-class),
  most of which are ported. The queens have ticks of their own (`0x475D8C`,
  `0x446E90`). After them nothing is left to the standalone's own tactical
  movement in the campaign.

**22 December 2026** · Everything that flies is the original's (#41, by Red).

- **What is new.** The flying berzerker, the flying assassin, and the dropships
  and strikecraft of both sides have their rules
  ([Those who fly](reverse-engineering.md#those-who-fly),
  `src/standalone/ow_hy_flyer_rules.c`). 386 of the campaign's 411 squads now
  run every order by the original's rules, 580 of its 611 orders.
- **To be seen in play.** A flying berzerker seizes the player or a marine and
  is off with him; it lets go after a while, when it is hurt, or when the
  player's jets come on. A flying assassin goes after a glider in its own way
  and flees when it is hurt. Crafts hover, turn to their targets and shoot from
  where they are. The two with wings beat them, heard, and glide on their way
  down.
- **Against the original.** `tools/emulate_hydrans.py` and
  `tests/phase4/test_hydran_squads.c` have whole squads of these six as well:
  the same state on 260,352 updates in all
  ([what it compares](reverse-engineering.md#whole-squads)). The golden values
  take some twenty minutes to make.
- **Mistakes of the original's that the port does not repeat:** a flying
  berzerker that is shot while it has the player leaves him unable to move for
  the rest of the mission
  ([the list](reverse-engineering.md#whole-squads)).

**22 December 2026** · The Hydran ground troops are the original's (#40, by
Red).

- **What is new.** The berzerkers, the spawn, the hopper, the shredder and the
  royal guard have their rules
  ([The other ground classes](reverse-engineering.md#the-other-ground-classes),
  `src/standalone/ow_hy_ground_rules.c`). 355 of the campaign's 411 squads now
  run every order by the original's rules, 540 of its 611 orders.
- **Whole squads against the original.** `tools/emulate_hydrans.py` runs squads
  of all thirteen ground classes through the original's own squad tick, and
  `tests/phase4/test_hydran_squads.c` gets the same state on all their 149,760
  updates ([what it compares](reverse-engineering.md#whole-squads)).
- **What it corrected** in the classes that were done before: whom a squad
  after an ordered unit really aims at, targets that change or die, what the
  dead still do, falls out of the world, squads that a script calls back while
  their last member falls (Mik01 does), and growls that nobody heard.
- **In motion.** The ground Hydrans go through the frames of their models
  (`ow_hy_motion_step`, `rs_pose` in `ow_render_scene.c`), and their sounds go
  with them.
- **Open about these classes:** the clouds of their bites, the queens' rules
  (one of them is the royal guards' ward), and Hydrans that stop the player's
  body (done since, #45).

**22 December 2026** · The marines are the original's (#39, by Red).

- **What they do.** `src/standalone/ow_marine.c` is the whole marine
  ([Marines](reverse-engineering.md#marines)): all 13 orders, the way around
  obstacles, jets and gliders, four weapon slots, wounds and remarks. The
  original's code under emulation gives the same 47,160 records
  (`tools/emulate_marines.py`). With them 319 of the campaign's 411 squads ran
  every order by the original's rules, and the player's squad does so on top.
- **Friendly fire.** The player's shots hit his squadmates. They warn him, and
  the third warning is the last: they turn on him.
- **What is there to see and hear.** The renderer draws every member of a
  squad, turned as he is. Before, one figure stood for a squad and faced
  backwards, and the flying Hydrans were invisible. Squadmates have names over
  their heads, their gauges show their hit points, their lines are heard (from
  the player's own files) and can be read, and the radar follows the
  original's rule. Whoever dies bursts, by his class, with its sounds.
- **What the scripts do to squads**
  ([How squads end and come back](reverse-engineering.md#how-squads-end-and-come-back)).
  - "Initialize" brings a whole squad back in its place. In Mik01 the defenders
    come back whenever they are dead, and they used to come back as a number
    without bodies.
  - In Rag01 La Diabla now joins the player's squad and follows him. In the
    port she stood still to the end of the mission.
  - A deadly hit is posted as a hit and as a death. Five missions count hits.
- **Found on the way, and fixed:** squads out of sight were hurt by explosions
  near them; members of the berzerkers', spawn's, hopper's and dropship's squads
  were hit as one; and the port posted hits on invulnerable squads, which the
  original does not.
- **A crash when the network module is unloaded, also fixed.** libdatachannel
  ends on a thread that still runs for a moment after `rtc::Cleanup()` has
  reported that it is done. If `ow_phase3` was unloaded in that moment, the
  process crashed: once in `phase3_e2e` by chance, and in three runs of three
  with that thread held up. `src/net/ow_net_webrtc.cpp` now keeps its module
  loaded, and `phase3_e2e` checks that.
- **Open about squads:** the player's commands to his squad (`0x486394`; done
  since, #44), Hydrans that stop the player's body (done since, #45), and the
  looks of bursts
  ([the goal](roadmap.md#goal-the-whole-campaign-on-the-originals-rules) has the
  list).

**21 December 2026** · Red checked the 19 December review below on separate
builds and brought it to `main` (#34).

- **The result holds.** A second comparator, which reads the recordings and
  the standalone's dumps itself, finds every player field, trigger and squad
  the same on all 6,882 ticks (149,248 squad rows). With every recorded
  outcome replaced by zeros (player, triggers, squads and footer) the dumps
  are the same bytes, so only the inputs, the timing, the mission clock and
  the random states reach the simulation. The nine emulation runs listed in
  the review reproduce, and the four rule fixtures print the values that the
  tests hold.
- **Beyond the recordings.** All 38 missions ran for up to 6,000 ticks under
  the address and undefined-behaviour sanitizers, once idle and twice with a
  random player that moves, jumps and fires: 114 runs without a report.
- **Fixed for the merge.**
  - The engine did not link with `OW_ENABLE_INPUT=OFF`, which the Windows and
    macOS CI jobs use: `ow_mcp_server.c` needs the key names, and those were
    in a file that needs SDL. They are now in `src/platform/ow_dik_names.c`.
  - `ow_fly_steer.c` was missing from Android's source list.
  - `tools/replay_traces.py` conflicted with `main`. The stricter validator
    stays, with `main`'s rule that only dumps carry an end state (`e=`).
  - Three emulation tools did not find `ANUB03.MIS` and `rag02.MIS` on
    file systems that distinguish case.
- **New measurement.** [Free runs](traces.md#current-measurements) replay
  without the recorded random states. Three recordings still match
  throughout; the others first differ between ticks 1 and 54.
- **CI passed** on pull request #34 (`8b40893`), all 12 jobs. The Linux jobs
  run 28 CTest entries, Windows x64 and both macOS jobs 20, WebAssembly a
  smoke test; Windows ARM64 and Android only build. CI has no game data, so
  the recordings are only checked locally.
- **Releases (#35).** A `v0.2.0` client would have called itself 0.1.0 and
  offered its players v0.2.0. The version now comes from the tag, an audit
  reads it back from every bundle, and each push to `main` rehearses the whole
  release without publishing ([Each release](releasing.md#each-release)).
- **For Andrei:** make the `v0.2.0` release by those steps, then mark `v0.1.0`
  as a pre-release with the warning at the top of its notes.
- **The next goal** is
  [the whole campaign on the original's rules](roadmap.md#goal-the-whole-campaign-on-the-originals-rules):
  306 of its 411 squads were there that day, up from 181. The eight recordings
  still match on every tick.
  - #36 completed the laborers and the three defenders: Hold's guard posts, the
    defenders' Freeze and attacks on another squad.
  - #37 completed the three assassins, with their
    [grab at the player](reverse-engineering.md#the-walking-assassin) and their
    second weapon.
- **Found on the way to the grab, and fixed:**
  - The dropship (type 5012) carried the mortar in the hook and in the port. In
    the original it has a
    [pulse rifle](reverse-engineering.md#actor-scans-and-primary-weapons).
  - Laborers and defenders did not shoot at a destructible that hides the
    player.
  - Only four player weapons hit the members of a squad one by one, and only
    in four classes. All of them do now, in eight classes.
- **Every shot is made, flies and goes off as in the original**
  ([Projectiles](reverse-engineering.md#projectiles)). From the launch to the
  blast, all 40 weapons give the same numbers as the original's code under
  emulation (`tools/emulate_projectiles.py`, `tests/phase4/test_projectiles.c`),
  and so do 400 steps of a shot on each of the 38 levels. The enemy's guided
  weapons now steer at their target, the small defender fires four seekers
  where it had one straight shot, and missiles leave at half their speed and
  gain the rest on the way.
- **Found on the way to that, and fixed:**
  - Two columns of the weapon table were mixed up. The radius of a blast was
    how near a shot must pass to touch somebody, and the real radius pushed
    players sideways. The original pushes nobody.
  - A shot that hits the ground was lifted onto it before it went off. The
    original leaves it where its last step took it, so the ground shields
    whoever stands above.
  - The chase camera, whose angles turn the muzzles of the player's guns, rose
    behind the body by the aim's pitch and not by its own.
- **Open about shots:**
  - The bolt of weapon 34 (type 1270) does not drag its victim back
    (`0x43883C`). (It does since #49.)
  - A guided shot of the player's takes whoever is nearest to the middle of the
    view: the target lock (`0x436554`) is not ported. (It is since #44.)
  - A squad whose class has no members of its own yet still shoots and is hit
    as one. A player on the wings, or in another suit than the mission's, is
    hit by his size and not by his model.

**19 December 2026** · [Current unit parity review and next steps](review-2026-12-19.md).
**All eight original recordings match across 6,882 ticks**, including
Jug01's full 900 ticks and Mik01 through victory. The exact comparison
covers 149,248 squad observations. All eight mission loads end on the
original random state. See the [table and commands](review-2026-12-19.md#original-recordings)
and [roadmap milestone](roadmap.md#goal-unit-parity-in-the-eight-traces).

Replay restores the recorded clock and random state on every tick.
Separate synchronized GOG runs reproduced the original rows and agreed
with the port on all 1,874 Mik01 and 901 rag02 simulation end seeds.
**Continuous RNG remains open.** No simulated end seed equals the next
recorded start across 6,874 pairs. Trace the draws between simulation
and the next update, including presentation, before testing free runs.
The [RNG checks](review-2026-12-19.md#three-ways-to-check-random-state)
distinguish these measurements.

In rag02 the [marine contact tests](reverse-engineering.md#marine-suit-contact)
cover the initial pushes. [Escort weapons and target lifetime](reverse-engineering.md#escort-weapons-and-target-lifetime)
explain the first rifle hit, the six player hits, the lethal salvo at
tick 839 and the late Mik01 target scan. In Mik01 the
[world floor](reverse-engineering.md#player-idle-motion-and-the-world-floor)
and [mortar arcs](reverse-engineering.md#sound-range-and-defender-mortars)
account for the early laborer loss and the dropship at tick 854.
The [15 December handoff](#handoff-of-15-december-2026-evening)
below records the state before these changes.

The [engine agent protocol](phase4.md#drive-the-simulation) has seven tools.
`compare_trace` accepts a game directory and OWTR path without a prior load.
The MCP reports match the CLI on all eight recordings. Read `rng_coverage`
alongside `report` to distinguish synchronized gameplay from draw agreement.

**14 December 2026 review and active worklist:**
Red reviewed `main` at `7bac922` in [review-2026-12-14.md](review-2026-12-14.md),
opened issues [#8](https://github.com/CodaLilitari/OpenOutwars/issues/8) and
[#9](https://github.com/CodaLilitari/OpenOutwars/issues/9), and wrote the
ordered 12-item worklist in [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md).

**Detailed batch history:**
Per-batch Phase 2 test and comparison logs (batches 120–181, Milestone 3E-3
bridge runs, PR #2 review, and the Wine interactive check) moved to
[phase2-batch-log.md](phase2-batch-log.md), beside the per-function
[replacement ledger](replacements.md).

## Where to look

| Topic | Document |
| --- | --- |
| Current review & prioritized worklist | [review-2026-12-14.md](review-2026-12-14.md), [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md) |
| Phase 2 hook ledger & per-batch logs | [replacements.md](replacements.md), [phase2-batch-log.md](phase2-batch-log.md) |
| Phase 3 opt-in SDL3/GL3/D3D12/audio/net bridge | [phase3.md](phase3.md), [renderer.md](renderer.md), [multiplayer.md](multiplayer.md) |
| Phase 4 standalone engine (early preview) | [phase4.md](phase4.md), [assets-and-platforms.md](assets-and-platforms.md) |
| Reverse engineering, formats & binary notes | [reverse-engineering.md](reverse-engineering.md), [data-files.md](data-files.md), [binary-notes.md](binary-notes.md), [trial-vs-retail.md](trial-vs-retail.md) |
| Modding tools & Dropzone lobby | [modding-tools.md](modding-tools.md), [lobby.md](lobby.md) |
| Long-term plan | [roadmap.md](roadmap.md) |

## What works today

- **Phase 2 hook DLL (`src/hook/`, `dinput.dll`):** Runs C replacements inside
  the original 32-bit GOG 1.0 `outwars.exe`. The
  [symbol map](../symbols/outwars_gog_1.00.csv) marks 993 functions as
  reimplemented through batch 181, and 1,603 have a name by now. That is a
  count of names, not a share of the whole binary. [coverage-audit.md](coverage-audit.md) measures it in
  bytes: 381,737 of the 1,046,722 bytes of game code (36%) are replaced, out of
  3,171 functions recovered from the exe (`tools/code_coverage_audit.py`). With the settings
  the Windows checks use (`OW_SHADOW=0`, `OW_CD_FINDER=gog`, Phase 3 off; by
  default shadow checks are on and the original CD search is restored),
  `dinput.dll` installs 964
  hooks, passes all 21 Open Watcom 2.0 unit suites (#22 added `test_trace`) and 56 shadow-trampoline
  checks (`tools/check_trampolines.py`), and wins `Mik01` in software and
  dgVoodoo2 Direct3D (`result=4`, exit `0`) on walks where a test driver moves
  the player. Under Wine 9, an earlier 440-hook build also ran Single Mission
  through the menus in software mode
  ([Wine interactive check](phase2-batch-log.md#interactive-single-player-check)).
- **Opt-in Phase 3 runtime bridge (`src/phase3/`, `ow_phase3.dll` / `libow_phase3.so`):**
  Strictly opt-in via `OW_*` environment variables (`OW_RENDERER`,
  `OW_VISUAL_MODE`, `OW_AUDIO`, `OW_INPUT`, `OW_NET`, `OW_VFS`) and never
  loaded when `OW_*` is unset. Provides SDL3 window/input, OpenGL 3.3 Core /
  ES 3.0 and SDL3 GPU (Vulkan / D3D12) renderers, SDL3 3D QMixer audio,
  case-insensitive VFS, and WebRTC transport ([phase3.md](phase3.md),
  [Milestone 3E-3 runs](phase2-batch-log.md#phase-2--phase-3-unified-runtime-bridge-milestone-3e-3)).
- **Standalone engine (`src/standalone/`, `openoutwars`, `openoutwars-mcp`, `web/`, `android/`) — early preview:**
  Builds on Linux, Windows, macOS, WebAssembly + WebGL 2, and Android. Reads
  retail assets directly from an install folder, CD `.iso`/`.bin`, `.zip`, or
  GOG installer (`innoextract`), draws levels, and exposes a headless
  deterministic mode and MCP stdio server ([phase4.md](phase4.md),
  [assets-and-platforms.md](assets-and-platforms.md)). Its collision, player
  body and projectile code are ported from the hook (`ow_collide.c`,
  `ow_body_core.c`, `ow_proj_core.c`), and it is measured against the original:
  `python3 tools/replay_traces.py` replays eight traces recorded from the
  unmodified game and prints the first tick at which each differs
  ([traces.md](traces.md)). All eight match on every tick, with the random
  state set to the recorded one at each tick: the player, the squads, the
  triggers and the result. `Anub01_combat_jet` needed the destructible structures
  (`ow_dpc_walk.c`, `ow_structures.c`: the level walk's registrations,
  projectile and splash damage, destruction and blasts). No
  mission drops the player out of the level in the 900-frame idle sweep
  (`tools/idle_sweep.py --check`). In the classic modes it draws the game's own
  HUD art and `.SPT` menus and reads mission text from the player's `owres.dll`
  (#18); the project's own HUD remains for the enhanced mode. It chooses
  level-of-detail bands and zones per frame, with the original's distance
  arithmetic and the fog and clip ranges of its three detail levels (#21,
  `tests/phase4/test_lod_zones_detail.c`). It can check GitHub Releases for a
  newer client and link its page (#16); it installs updates only once
  releases are signed ([releasing.md](releasing.md)).
- **Inspection and modding tools (`tools/`, `crates/*`):** Python reference
  tools read `.ff`, `.mis`, `.dpc`, `.tpc`, `.mc`, `.rpc`/`.gpc`, `.mml`, and
  `.spt` (tested in `tools/tests`); `tools/ff_tool.py` also packs `.ff`
  archives. The Apache-2.0 Rust workspace provides `owformats`, `owformats-py`,
  `owedit-core`, desktop GUI `owedit`, CLI `owedit-agent`, and MCP server
  `owedit-mcp` ([modding-tools.md](modding-tools.md)). Blender 4.2+
  `.DPC`/`.TPC`/`.MC` tools live in the separate GPL-3.0 `blender-outwars`
  repository.
- **Lobby (`lobby/`, `ow-lobby`):** Self-hostable Rust staging lobby, room
  chat, custom `.MIS` hosting, and WebRTC signalling ([lobby.md](lobby.md)).
  Direct signalling is off by default and, when enabled, refuses loopback,
  private and link-local addresses and returns only parsed answer fields
  ([#8](https://github.com/CodaLilitari/OpenOutwars/issues/8), fixed by #12).

## What does not work yet and open issues

- **The standalone engine still differs from the original.** Its simulation does
  the same as the original under emulation in all 27 missions of the campaign
  ([Whole missions](reverse-engineering.md#whole-missions)), and matches the eight
  recordings of the real game on every tick, but for this:
  - What the original draws between two updates, for its picture, takes random
    numbers that the port does not take. A recording says where they stand at the
    beginning of each update; without that the two go apart after a while
    ([free runs](traces.md#current-measurements)).
  - Copies of the original cannot take part in our [network
    games](multiplayer.md#playing-it-in-openoutwars), and nobody has played them over a
    real network yet.
  - The menus do not speak.
  - The picture is far from the original's in many ways ([the
    goal](roadmap.md#goal-the-picture-is-the-originals)).
- **The `v0.1.0` release predates these fixes.** Its bundles contain the lobby
  build affected by #8 and lack `LICENSE-ADDENDUM.md`. The release workflow now
  stages and audits the addendum (#13); a new release needs Andrei's approval.
- **CI has no game data,** so real-mission tests only run locally. Run
  `python3 tools/run_local_tests.py --game-dir <GOG install>` and paste its
  summary into any pull request that touches the engine.
- **Unchecked hook and platform areas:** Interactive physical-input menu play
  on native Windows, audible audio playback, full-frame Direct3D comparison,
  live two-install DirectPlay TCP/IP and WebRTC sessions, retail CD executable
  hashes, and the exact Watcom 11.0 patch level and build flags.
- **Release signing is off until Andrei wants it.** No release key is built
  into the client, so the updater (#16) reports new releases and links their
  page but installs nothing, and the release workflow publishes releases
  unsigned. Release APKs get a throwaway key until the two Android secrets
  exist, so Android players uninstall to update. Each switches on by itself
  once its key is added ([releasing.md](releasing.md#where-things-stand)). The
  startup check is on by default (`--no-update-check`, `--offline`,
  `OW_NO_UPDATE_CHECK=1` or the Options screen turn it off).
- **Decided by Andrei on 15 December** (the questions are in
  [handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md#for-andrei-to-decide)):
  1. `v0.1.0` becomes a pre-release with a warning at the top of its notes.
     He edits the release page himself.
  2. The numeric tables reimplemented from the exe stay. `NOTICE` and the
     README say what the repository holds: none of the game's files and no
     text such as briefings or dialogue, some numeric tables reimplemented
     from the exe, and the game's names for missions, game modes, suits and
     weapons where code and documentation need them. Weapon names are read
     from `owres.dll` by string ID (`name_res_id`). No `owres.dll` string of
     20 or more characters appears anywhere in the repository.
  3. The README video and screenshots stay as GitHub attachments; `AGENTS.md`
     allows short recordings attached to the README or a pull request.
  4. Releases carry the hook DLL (`OpenOutwars-<tag>-hook-gog-1.00.zip`),
     built with Open Watcom 2.0 and unit-tested in CI.
  5. No public lobby until a live two-player session works, and a switch to
     turn uploads off comes before one.

  He also approved the front-page wording (#10) and the client updater (#16).

## Next steps

The worklist, its rules and its "done when" checks are in
[handoff-vespera-2026-12-14.md](handoff-vespera-2026-12-14.md). Status on
15 December:

| Item | Status |
| --- | --- |
| 1. Close the lobby hole (#8) | merged (#12) |
| 2. Make the documents say what was measured | merged (#10) |
| 3. Stop the player falling out of levels (#9) | merged (#17) |
| 4. Record the original and replay it | merged (#22): eight traces; more are needed |
| 5. Reuse the hook's cores | merged (#23): collision, player body and projectiles ported; units and mission tick partial |
| 6. Draw what the original draws | merged (#21) |
| 7. Use the game's own text and screens | merged (#18) |
| 8. Build and test hygiene | merged (#14) |
| 9. Bring Phase 2 evidence into the repo | merged (#20) |
| 10. Count what is left | merged (#15) |
| 11. Slim the documents | merged (#11) |
| 12. Small release fixes | merged (#13) |
| Security hardening of downloads, MCP file access and OWP2 | merged (#19) |
| Client auto-updater (not on the worklist) | merged (#16); reports new releases; installs once releases are signed |

The [unit parity goal](roadmap.md#goal-unit-parity-in-the-eight-traces), set
on 15 December, was reached on 19 December: all five milestones are done for
what the eight recordings show. Keep `tools/replay_traces.py` output in each
pull request that touches the engine.

Every order the laborer registers is ported (Patrol & Evade, Patrol & Defend, Search & Destroy,
Attack, Hold, Fire On, Hunt and Flee), with the look that posts "unit is
threatened", the hunt rule, the cliff rule, the steering object (`+0x18C`)
and the squads' own tick (unmaterialized orders, waypoints, order records).
The steering matches the original on a scripted run under emulation
(`tools/emulate_steering.py`), and the laborer's rules on 221 steps
(`tools/emulate_laborer_rules.py`). The berzerkers (types 1150 and 1160)
run the laborer's rules on Patrol & Evade, Patrol & Defend and Fire On.
The [19 December review](review-2026-12-19.md#what-to-check-next) lists the next checks. What came
after it is at the top of this page, and what is next in the
[roadmap](roadmap.md#goal-the-original-under-emulation-plays-the-same).

## Handoff of 15 December 2026 (evening)

Red's historical snapshot of PR #32 and the separate walking assassin branch.
See the [19 December review](review-2026-12-19.md) for the follow-up.

### Where things are

- Pull request #32 (`red/step2-hydran`) is open and not merged; its last
  code commit is `360eae7`, and Andrei merges each pull request himself.
  `main` is at `10b4090`.
- The branch `red/wip-walking-assassin` (no pull request) holds work in
  progress on the walking assassin, described below: one code commit,
  `38aad72`, ahead of #32.
- The replays are unchanged by today's commits: `Jug01_idle` first differs
  at tick 15 (unit 4), the other seven recordings at tick 0
  (`tools/replay_traces.py`).

### Done on #32 today

- Search & Destroy (`0x47E140`, commit `7201914`), Attack (`0x47EAD0`) and
  Flee (`0x47E8DC`, commit `360eae7`) are ported. With Hunt, the hunt rule,
  Hold, Fire On and the cliff rule they match the original on 211 steps run
  under emulation; the goldens are in `tests/phase4/test_hy_rules.c`.
  Changing the new code's turn edges, speeds, steering mode or steering
  target makes that test fail.
- The replay runs the laborers' rules on Patrol & Evade, Patrol & Defend,
  Search & Destroy, Hold, Fire On and Hunt, but not yet on Attack and Flee.
  Regression #7 in `tests/phase4/test_ai_campaign_all_missions.c` expects the
  standalone's own Attack, which walks a nav route, while the original's
  laborer wanders when it has no target.
- **Decision needed:** rewrite regression #7 to the original's Attack, then
  add commands 3 and 12 for type 1020 to `ow_ua_runs_rules`
  (`src/standalone/ow_unit_actors.c`) and to `rules_ported`
  (`tests/phase4/test_unit_actors.c`). No recorded laborer squad is
  materialized on either order, so the replays will not change.

### What still makes the laborers differ

None of the laborer divergences traced so far comes from the laborer's own
rules. The replay's dump (`--trace-dump`), compared with each recording unit
by unit, shows three causes:

- **Materialization.** Squads of the classes not ported move or die
  differently, which changes the nine nearest squads that get materialized.
  - In `oasis6_idle` the mortar squad (unit 1) dies at tick 201 in the port
    and lives in the original, so units 6, 8 and 9 are materialized on other
    ticks.
  - In `Mik01_route`, units 3, 6, 8, 13, 18, 20 and 23 are materialized or
    dematerialized on other ticks than in the original.
- **Draws.** Each replayed tick starts on the recorded generator state, but
  the draws made before a laborer's in the same tick are not the original's
  yet. In `oasis6_idle` the original makes about 60 a tick and the port about
  19, counting the generator's steps between the recorded states (`r=` on
  each tick line) against the dump's `e=`.
  - `oasis6`'s unit 2 is 2 units off at tick 315: Patrol & Defend's drawn tag
    repeats the previous tick's, so the drive is not renewed.
  - `Mik01`'s Hunt squad (unit 27) differs from tick 483, where its hunt point
    is drawn.
- **Combat.** `Mik01`'s unit 27 dies on the world's floor in the original
  (`actor_tick`, `0x453C1C`, not ported), and `Mik01`'s unit 3 is damaged
  from tick 72; both belong to milestone 4.

### Work in progress: the walking assassin

`Jug01`'s unit 4 (type 1070, two assassins on Hold at their location, then on
Search & Destroy from tick 15) is the only unit of `Jug01_idle` that differs:
the player, the triggers and every other unit match on all 900 ticks. The
branch `red/wip-walking-assassin`:

- **Adds the class.** Its behaviors (state 9 is its idle, animation 5), its
  values (range `0x7D00`, close range `0x5780`, turn rate `0x238`, steering
  `0xA0` wide with a `0x780` probe), its own targeting rule (`0x41C86C`), its
  Hold at the current location (`0x41A680`) and the growl timer of its tick
  (`0x41A2A4`).
- **Runs it in the replay** on Hold, Patrol & Evade, Patrol & Defend,
  Search & Destroy, Fire On and Flee. Unit 4 then matches until tick 24
  instead of 15, and once it walks it moves as the original does, 17 ticks
  late. None of this is checked under emulation yet.
- **Open question.** On Hold the port turns it toward the player (state 7).
  On its first tick of Search & Destroy the steering's heading is still 0,
  because Hold resets the steering every tick, so it turns back toward 0
  before turning to its nav. The original goes straight to the nav. Run the
  assassin's Hold and the first tick of Search & Destroy after it under
  emulation, with the brain's stack as the order switch leaves it.
- **Not ported:**
  - its `+0x184` rule (`0x41B2A4`, `0x41B59C`, `0x41C58C`; about 4 KB),
    which Attack turns on whenever it has a target, and Search & Destroy
    when the target has it threatened;
  - states 10 (`0x410EF4`) and 11 (`0x4103A0`);
  - Hold at a point (`0x41A8DD` on);
  - the animation clip that its growl reads (`+0x174`, then `+0x14C`).
    `hydran_brain_tick` (`0x417FA8`) requests the top state's clip through
    `0x416B54`. The track's update (`0x416BBC`), which applies a requested
    clip, is reached only through the vtable at `0x5256B0`, and its caller
    has not been found. Until it is, the replay leaves the clip at -1 and
    never takes that branch.

### Next, in order

1. Settle the assassin's open question and check its Hold and tick under
   emulation, then bring the branch into #32 or a new pull request.
   `Jug01_idle` would then be the first recording with every unit matching,
   as long as the assassin's `+0x184` rule stays off there.
2. Decide regression #7, then run Attack and Flee in the replay.
3. Port the laborer's remaining pieces: Hold within a point's radius
   (`0x445627`) and the target scan over the actor list (`0x413FE0`).
4. Port the classes, in order of how much they hold back the first
   divergence. Each mission's unit 0 is left out of the class counts: it is
   the player's squad, listed on its own as the squadmates.
   - The flyers (type 1060): 6 of 13 recorded squads differ from tick 0.
   - The player's squadmates: unit 0 differs from tick 0 in `oasis6_idle`,
     `Anub01_combat_jet`, `rag02_idle` and both `ANUB03` recordings.
   - The mortars (type 1030): 4 of 39 differ from tick 0.
   - Types 1190 (`ANUB05_idle`'s units 1 and 5) and 1230 (`oasis6`'s unit
     5).
5. Port the rest of each tick's draws, in the original's order.

### How to check

- **Engine tests with game data:** in a build directory, run
  `OW_TEST_GAME_DIR=<GOG install> ctest`. `test_unit_actors` prints the
  standing and walking counts: on #32, 42 of 44 standing Hydran squads match
  on every tick, and 9 squads walk on ported orders from tick 0, 5 of them
  alike throughout.
- **First divergence of each recording:**
  `python3 tools/replay_traces.py --exe <openoutwars> --game-dir <GOG install>`.
- **Emulation tools** (`tools/emulate_laborer_rules.py`,
  `tools/emulate_projectiles.py`, `tools/emulate_steering.py`,
  `tools/emulate_unit_load.py`): they need the
  `unicorn` Python package and the GOG 1.00 `outwars.exe`, and print the
  goldens that the tests paste in.

## Key Phase 2 baseline receipts

Full per-batch logs live in [phase2-batch-log.md](phase2-batch-log.md) beside
[replacements.md](replacements.md). The three reference sections below stay
here as the canonical anchors cited by the review, handoff, and README.

### Measured dependencies after batch 181

Measured across two driver-steered `Mik01` walks (`close181-soft` and
`close181-flip`, where the test driver only moves the player; full batch 181
log and rerun commands are in
[phase2-batch-log.md](phase2-batch-log.md#phase-2-closing-batch-mission-and-player-ticks-cheat-dispatch-and-unit-stats)
and [Rechecking batch 181](phase2-batch-log.md#rechecking-batch-181)).

The instrumented C adapters reached 659 distinct targets across the selected
runs (1,017 in the static source inventory). These included 502 installed
replacements (up from 459 in batch 180; 44 newly adapter-observed installed
targets exposed by the newly replaced top-level orchestrators, minus `0x4143E0`
`unit_activate` which did not trigger on these walks), four imports, the
retained GOG CD stub, ten mapped originals and 142 unresolved targets (0
outside the selected source inventory).

**During mission play on these `Mik01` walks, unresolved targets dropped to
strictly 0** (`Checked 1017 targets, 142 unresolved observed, 0 during play`).
Across the 431 distinct targets hit during mission play in the union of
`close181-soft` and `close181-flip`:

- **423** are installed C replacements.
- **4** are QMixer audio backend routines (`0x4D0BAC` `mixer_start_packet`,
  `0x4D1448` `mixer_update_packet`, `0x4D1870` `mixer_stop_packet` and
  `0x4D1AA8` `mixer_flush_channels`); all of their callers already run in C,
  leaving this four-function seam as the clean Phase 3 SDL3 audio boundary.
- **3** are Watcom CRT helpers (`0x4EE38A` `sprintf`, `0x4F4AC0` `malloc` and
  `0x4F4BAF` `free`).
- **1** is the retained GOG CD stub (`0x4CE89C` `cd_find_drive_by_label` under
  `OW_CD_FINDER=gog`).
- **0** are unresolved.

All 142 observed unresolved targets occur strictly outside mission play (`130`
pre-mission only, `7` post-mission only and `5` pre- and post-mission only,
alongside 3 pre-mission CRT helpers `0x4CDFEC` `fgetc`, `0x4CE02C` `ungetc` and
`0x4D91AC` `operator_new`, plus 4 Win32 import thunks); the remaining 209
static unresolved entries were unobserved on `Mik01` (multiplayer, rare/cheat
and error paths).

### Recorded run

The [one-minute video](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88)
and the two README screenshots come from a separate native Windows run on 12
December 2026 with the fixes in `6371f90`. The diagnostic DLL loaded Mik01
directly and supplied movement keys as described below. It recorded the game's
windowed software surface at display object +0x14 before each call to
`0x4E74C0`. All 1,849 reads returned success at 640 × 480 in RGB565. The MP4
contains every frame in order at the measured average rate over 60.03 seconds.
Audio was not captured. The two PNGs were exported directly from the frame data
before video encoding. Game footage is from Outwars (SingleTrac / Microsoft,
1998).

| Evidence | Frame | SHA-256 |
| --- | ---: | --- |
| [Route instructions](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d) | 325 | `e37deabc6a6468fabd75ee8c3d45b261635a5f55dd12c91dd9697ba3de79b094` |
| [Mission complete](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1) | 1495 | `170476d4cd1807a7aa5bf967305e3a0ca81508ac13627da5e27a32f0791537fb` |
| [Full recording](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88) | 1–1849 | `07f17293178a086501fb363630d05997a7e95996eac167ef9ed327705e14cbac` |

In the local `careFilmed` run, `owhook.log` lists 439 installs and 100,000 cell
comparisons with zero mismatches. At frame 1490 the game queued the full
720-tick delay. These lines from `trace.txt` show the event and the result
after the countdown.

```text
SIM ms=51890 f=1490 ticks=2986 poll=1490 draw=1489 xy=42652,63599,4288 rot=0,0,1332 hp=47 armor=21 live=16384001 gate=0,0,0,0 q=1,720 win=1,1 key=1
END ms=63500 f=1849 ticks=3704 poll=1849 draw=1849 xy=42893,63453,4288 rot=0,0,1332 hp=47 armor=21 live=6553601 gate=0,0,0,0 q=0,0 win=1,1 key=0
RESULT ret=4 AL=4 setup=0
```

`end.json` records process exit 0 with no forced stop. The recording DLL SHA-256
was `64fb570109c20705352cbacefeb8c46f6a9aa7a029f1762c0d4bfe60780cd491`. The
Direct3D results in [phase2-batch-log.md](phase2-batch-log.md#before-the-palette-correction)
come from different runs.

### Reproducing the route

These were instrumented runs in an isolated copy of GOG 1.0 (`outwars.exe`
SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`). The
local test driver started Mik01 directly with `/g` and `OW_CD_FINDER=gog`, kept
the game active on a private desktop and suppressed settings saves. It
simulated Up, Left and Right after polling. It did not set position, health,
triggers or outcome. The driver and game files are outside this repository.

From the start, wait 50 simulation ticks. Aim west of the dropship at (36500,
48000) in game coordinates, turn toward (36400, 67200) once Y exceeds 47300 and
turn toward Charlie at (44224, 62720) once Y exceeds 65700. Release the keys
when the end event queues. The direct approach stalled near the ship. Check
trigger 0 (`ReachShip`) in `misn/Mik01.mis` with
[mis_tool.py](../tools/mis_tool.py). Unit 0 must reach navigation point 1 at
(1382, 1960, 131), radius 50, in mission units. The success action in
[mission.c](../src/hook/mission.c) queues result 4 at `0x47AC6C` with a delay
of `0x2D0` ticks.

## Setting up and gotchas

### Environment and conventions

- **Game copy:** Use your own copy of Outwars and never commit game files.
  Unpack the GOG offline installer with
  `innoextract -e -d outwars-gog setup_outwars_1.0_(39823).exe`. File
  fingerprints live in `data/known-files.json`; the
  [symbol map](../symbols/outwars_gog_1.00.csv) targets the GOG 1.0 exe
  (`484c7dc1…f6a4c3`).
- **Python tools:** `owre.py` and `func_diff.py` need
  `pip install pefile capstone`; all other scripts in `tools/` use the standard
  library only. `owre.py` guesses function bounds, so check start VAs before
  trusting a callers list.
- **Calling convention:** GOG 1.0 was built with Watcom C/C++ 11.0
  (`__watcall`: integer arguments in `EAX`, `EDX`, `EBX`, `ECX`, then stack;
  callees preserve everything except `EAX`). Changes in `src/hook/` require
  rerunning the live comparisons.
- **64-bit cleanliness:** The hook DLL is 32-bit (loaded into `outwars.exe`)
  while the standalone engine is 64-bit. Use fixed-width integer types
  (`int32_t`, `uint16_t`, never `long`), serialize files and network packets
  field by field, `_Static_assert` shared hook struct sizes, resolve paths
  case-insensitively with `\`/`/` translation, and keep main loops non-blocking
  for WebAssembly.
- **Build and test commands:** Phase 2 (`src/hook/build.ps1`), Phase 3
  ([phase3.md](phase3.md#4-build--test-commands)), Phase 4
  ([phase4.md](phase4.md#2-build--test-commands)), Rust modding tools
  ([modding-tools.md](modding-tools.md)), and lobby ([lobby.md](lobby.md)).
  Keep all build outputs out-of-tree.

### Known format gotchas

- **Unit orders:** `mission_load_entities` skips a unit's orders only when
  `unit_create` succeeds. A reimplementation must always consume the orders
  block.
- **Ramp and group copies:** `world_load_ramps` always copies the full 200
  groups and 1,000 ramps regardless of the counts, reading past the end into
  the shared file buffer on small files.
- **Leftover `.MIS` values:** Unused parameters in `.MIS` actions often hold
  leftover editor values such as `6940780`; they mean nothing.
- **`.MIS` v1.8:** The loader has a branch for v1.8, but no shipped mission uses
  it, so it is untested.

### Housekeeping

- **Credits:** Add contributors to `README.md` and AI collaborators to
  [NOTICE](../NOTICE), which [LICENSE-ADDENDUM.md](../LICENSE-ADDENDUM.md)
  protects.
- **Open question for Andrei:** Which name goes on `NOTICE`'s copyright line.
