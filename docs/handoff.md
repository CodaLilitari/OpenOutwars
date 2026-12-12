# Handoff, December 2026

Red started this handoff. Muse Code recorded the Phase 2 replacements. See [AGENTS.md](../AGENTS.md) for contribution rules.

## Native Windows mission check

On 12 December 2026, Coda ran Mik01 to its own success condition
on native Windows with the local fixes on top of `7611ec5`. All
19 Watcom suites passed with the GOG sine table. The [symbol map](../symbols/outwars_gog_1.00.csv)
counts 449 direct replacements among 490 functions. The original
GOG hierarchy walk is still required.

**Final verification after the palette correction.** Both 439-entry
runs reached Charlie, completed the countdown, returned 4 and
exited with code 0. Each logged 100,000 cell checks with zero
mismatches. The [render buffer comparison](#render-buffer-comparison)
explains the change and why the displayed Direct3D image still
needs checking.

| Mode | Local run | Polls / draws | Ticks | Health / armor | Test DLL SHA-256 prefix |
| --- | --- | ---: | ---: | --- | --- |
| Software | `careSoftProof` | 1849 | 3698 | 47 / 21 | `579ae701919b4853` |
| Windowed Direct3D | `careD3DProof` | 1858 | 3716 | 42 / 19 | `674585496f20dfb4` |

`care-receipt.json` under the local build directory below records
the file hashes. The ordinary DLL in `careDelivery` passed the
build and its companion suites. The playtests used separate
diagnostic DLLs.

### Recorded run

The [one-minute video](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88)
and the two README screenshots come from a separate native Windows
run on 12 December 2026 with the fixes in `6371f90`. The diagnostic
DLL loaded Mik01 directly and supplied movement keys as described
below. It recorded the game's windowed software surface at display
object +0x14 before each call to `0x4E74C0`. All 1,849 reads returned
success at 640 × 480 in RGB565. The MP4 contains every frame in order
at the measured average rate over 60.03 seconds. Audio was not captured.
The two PNGs were exported directly from the frame data before video
encoding. Game footage is from Outwars (SingleTrac / Microsoft, 1998).

| Evidence | Frame | SHA-256 |
| --- | ---: | --- |
| [Route instructions](https://github.com/user-attachments/assets/4fb7d93f-daf0-45f0-b980-0b94ca33ef5d) | 325 | `e37deabc6a6468fabd75ee8c3d45b261635a5f55dd12c91dd9697ba3de79b094` |
| [Mission complete](https://github.com/user-attachments/assets/a8aa9139-27b4-4979-aa1a-ed444f2186b1) | 1495 | `170476d4cd1807a7aa5bf967305e3a0ca81508ac13627da5e27a32f0791537fb` |
| [Full recording](https://github.com/user-attachments/assets/98c3bc4a-b0f7-485b-bee1-347f16469c88) | 1–1849 | `07f17293178a086501fb363630d05997a7e95996eac167ef9ed327705e14cbac` |

In the local `careFilmed` run, `owhook.log` lists 439 installs and
100,000 cell comparisons with zero mismatches. At frame 1490 the game
queued the full 720-tick delay. These lines from `trace.txt` show the
event and the result after the countdown.

```text
SIM ms=51890 f=1490 ticks=2986 poll=1490 draw=1489 xy=42652,63599,4288 rot=0,0,1332 hp=47 armor=21 live=16384001 gate=0,0,0,0 q=1,720 win=1,1 key=1
END ms=63500 f=1849 ticks=3704 poll=1849 draw=1849 xy=42893,63453,4288 rot=0,0,1332 hp=47 armor=21 live=6553601 gate=0,0,0,0 q=0,0 win=1,1 key=0
RESULT ret=4 AL=4 setup=0
```

`end.json` records process exit 0 with no forced stop. The recording
DLL SHA-256 was `64fb570109c20705352cbacefeb8c46f6a9aa7a029f1762c0d4bfe60780cd491`.
The Direct3D results below come from different runs.

### Reproducing the route

These were instrumented runs in an isolated copy of GOG 1.0
(`outwars.exe` SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`).
The local test driver started Mik01 directly with `/g` and
`OW_CD_FINDER=gog`, kept the game active on a private desktop
and suppressed settings saves. It simulated Up, Left and Right
after polling. It did not set position, health, triggers or outcome.
The driver and game files are outside this repository.

From the start, wait 50 simulation ticks. Aim west of the dropship
at (36500, 48000) in game coordinates, turn toward (36400, 67200)
once Y exceeds 47300 and turn toward Charlie at (44224, 62720)
once Y exceeds 65700. Release the keys when the end event queues.
The direct approach stalled near the ship. Check trigger 0
(`ReachShip`) in `misn/Mik01.mis` with [mis_tool.py](../tools/mis_tool.py).
Unit 0 must reach navigation point 1 at (1382, 1960, 131), radius
50, in mission units. The success action in [mission.c](../src/hook/mission.c)
queues result 4 at `0x47AC6C` with a delay of `0x2D0` ticks.

### Before the palette correction

Each row used 640 × 480 at 16 bits and returned mission result 4
and process exit 0. Each poll count matched its draw count. The
six-entry controls retained settings load and save, display mode,
DirectDraw initialization, mission loading screen and mission loop.
The control therefore still includes the test driver.

| Renderer | Installed entries | Polls | Ticks | Final X, Y, Z | Health / armor | Local run |
| --- | ---: | ---: | ---: | --- | --- | --- |
| Software | 439 | 1849 | 3698 | 42897, 63456, 4288 | 47 / 21 | `careWest2` |
| Software control | 6 | 1857 | 3714 | 42866, 63478, 4288 | 37 / 17 | `careSoloControl` |
| Windowed Direct3D | 439 | 1858 | 3716 | 42871, 63476, 4288 | 47 / 21 | `careGameD3D` |
| Windowed Direct3D control | 6 | 1860 | 3720 | 42895, 63452, 4288 | 46 / 20 | `careGameD3DControl` |

The local evidence is under `OpenOutwars-work/build/native-7611ec5/<run>/`.
For each row, `trace.txt` records the first presentation, countdown,
final state and result, `owhook.log` lists installs and comparison
counts, and `end.json` identifies the binaries and exit status.
The software test DLL SHA-256 begins `8b01180528b91b50` and the
windowed Direct3D test DLL begins `0aa1c1b16be29925`.

### What changed and what remains open

- **Terrain.** In the idle comparison, restoring `0x4C8FD0` moved the
  frame 51 height from 2327 back to 3179 (`trial36` and `trial35`).
  The replacement skipped its queued root. It remains disabled.
  With the original walk, the old cell test at `0x4CB48C` disagreed
  5,454 times in 10,000 comparisons (`careOff`). The corrected
  endpoint and triangle tests matched the first 100,000 comparisons
  in the 439-entry runs. The separate contact walk at `0x4E82E4`
  now unwinds the zero-based matrix stack child first. See
  [the ledger](replacements.md) entries 38, 39 and 138 and
  [test_heightfield.c](../src/hook/test_heightfield.c).
- **Display.** Both Direct3D runs recorded the renderer flag and
  nonzero device, viewport and surface at first presentation.
  The test requested windowed mode **in the game** (display object
  +0x70 set to zero). Changing only the wrapper presentation failed
  (`careWindow`). Fullscreen `0x4EF420` returned a mode error from
  DirectDraw (`0x8876024E`, unsupported mode, `careD3D`). The original
  routine also reached message 5 before the first frame
  (`careD3DControl`). See `flip112_cases` in
  [test_render.c](../src/hook/test_render.c). No production setting
  forces windowed mode.
- **Limits.** This establishes that the mission can finish in both
  renderers. Timing, position and damage varied. Compare like-for-like
  frames, visible messages, hit indicators, audio, physical input
  and a menu launch with the normal DLL on native Windows. The
  [paired session test](multiplayer.md#offline-session-test)
  still needs a live two-install comparison.

### Render buffer comparison

To compare the two builds in each renderer, two additional short runs
per build checked the game's own offscreen surface (display object
+0x14). They sampled frames 1–4, 10, 20, 30, 40, 50, 60, 80 and
100. The local driver in `careSoftTile/src/hook/qapixels.c` and
`careTileA/src/hook/qapixels.c` took 32-bit FNV-1a checksums of
the active bytes in each of 48 tiles of 80 × 80 pixels, omitting
pitch padding. The three reads around `0x4E74C0` and after
`0x4E7CCC` agreed within every sampled frame. The short probes
ended at their deadlines. No screenshots were saved.

**Software.** In `careSoftFull1`, `careSoftFull2`, `careSoftControl1`
and `careSoftControl2`, all 48 tiles changed over time. Ticks,
position, rotation, health and armor agreed through frame 60.
Across those ten samples, 130 of 480 tile comparisons were
repeatable within each pair and differed between pairs. Restoring
just `convert_palette_alloc` (`0x4FEE24`, `careSoftNoPalette`)
matched the control on all 130. The two corrected assertions in
`test_render.c` failed before the fix (`carePaletteRed/build.log`).
Passing the last push at `0x4FEE44` as stack slot zero in
`render.c` matched all 130 with the replacement enabled
(`careSoftProof`). This comparison excludes unstable tiles and
does not establish full-frame identity.

**Direct3D.** The player state matched through frame 100 in
`careTileFull1`, `careTileFull2`, `careTileStock1` and `careTileStock2`.
The latter two used the six-entry control. Only tiles 0–2 and 42–45
changed within each run (row-major, zero-based). Even successive
control runs had different raw checksums in every tile. The
readback did not capture a moving center scene. Check the final
displayed output separately before drawing any conclusion about
Direct3D image parity.

## PR #2 review by Coda

The review started from [Muse Code's batches 122-142](https://github.com/CodaLilitari/OpenOutwars/pull/2) at `823994b`. Commits `6be0528`, `3600b9c` and `0660653` incorporate the reviewed parts of Muse Code's follow-up and the fixes below. Batch 142 restored the player damage handler at `0x471C5C`. The text broadcast is the adjacent function at `0x471C2C`.

- **Mission loading.** Muse Code's follow-up correctly passes the table and size to `0x4F31E8` and the archive name and flag to `0x4CD344`. The review also restores all six stack words for `0x4E1444` (`ret 0x18` at `0x4E1494`) and the file buffer and limit for `0x4CE038` at `0x48BBAC` through `0x48BBB8`. Without the buffer, the ramp read returned zero bytes. Keep temporary diagnostics out of the hook table. The empty string at `0x52334D` sits beside another terminator and the logo path at `0x52334F`. It has no room for a mission name.
- **Mission loop.** `mission_run` (`0x47916C`) loads the briefing and runs the simulation. Its C string loader takes the handle stored at `0x12B20F8`. Text measurement uses the same device context to select, measure and restore the font (`0x4918C6`, `0x491954`). List controls reserve 56 bytes for the font metrics (`0x44A8D3`). The loop passes the world pointer, current player and view buffers and computes elapsed ticks. See `test_mission.c` and `test_spt.c`.
- **Rendering and motion.** See `test_render.c` for palette depth, sprite clip scratch space and the shared normal cursor. See `test_motion.c` for PRN reopen registers and independent 57-value frames. The [ledger](replacements.md) records the call sites.
- **Menu launch.** `mission_start` calls `net_session_update` even offline. At `0x4DA91F` the game reserves 0x84 bytes and passes ESP in EAX to `0x50C660`. The old replacement passed zero. The write at `0x50C66D` faulted with either version of `mission_start`. Restoring just the original session update let the same test finish. The fix supplies a writable local buffer before the gate. `sess115_cases` exercises both branches.
- **Register preservation.** The two-argument bridges in `regs.asm` must preserve EBX and ECX for their caller while loading the inner call's arguments. All five original cases in `test_regs.c` failed the EBX check before the fix. A sixth case covers `ret 4` because the original angle blend consumes one stack word (`0x415090`, `0x41511C`).
- **View transforms.** `0x4C6084` uses matrix rows, like `0x4C5FF8`. The two 32-bit paths take signed integers up to the calculation. See the asymmetric and large-coordinate cases in `test_vec.c`. The aggregate vector comparison changed from ten mismatches at 100,000 calls to zero in the controlled run.
- **Shutdown.** The original mouse initialization at `0x50FD38` can release interfaces without clearing their slots (see `0x50FE81` onward). Both versions of the mission loop reached the same second release at `0x50FD14` after a failed setup. The loading hook now clears only the two stale slots when the count stored at `0x4CDA49` and both state fields at `0x1355EE0 + 0x278/+0x27C` are zero. The suite includes a valid zero-button case.

### Verification

1. Run `src/hook/build.ps1 -Test -Watcom <toolchain> -Out <external-directory> -SinTable <path-to-sintab.dat>`. All 19 suites passed without warnings or skips. Run `python tools/check_trampolines.py` with Capstone. All 56 shadow trampolines pass. At `823994b` the pixel conversion trampoline split the instruction at `0x4E8143`. Copying seven bytes fixed the fault seen during `0x4DF338`.
2. In a private GOG 1.0 copy, the uninstrumented DLL with `/g` and `OW_CD_FINDER=gog` installed 440 distinct hooks. This option leaves the original CD finder in place. Windows reported the hidden process responsive at 5 and 25 seconds. The test stopped it at the deadline.
3. In a separate diagnostic build, selecting the main screen at `0x4C4ECC` loaded `shelldb\main.spt` and dispatched events 9 and 15. The active flag matters. `0x4D9905` can wait on an inactive window inside `0x4CDD80`. Skipping that wait can allow drawing while the simulation is paused. Count simulation calls at `0x47A816` independently of draws at `0x47A82E`.

### Controlled single-player comparison

On a disposable copy, the diagnostic adapter marked the private game window active internally (`0x1356468`), left input polling in place and suppressed the settings write at `0x46D6B8`. None of those changes belong in the distributed DLL. The two control runs kept the other replacements active and selectively used the GOG functions listed below.

| Launch | Original routines restored in the control | Observation in both runs |
| --- | --- | --- |
| Private `oasis1` literal on the direct path | `mission_run`, `hud_broadcast_text`, `player_take_hit` | Frame counter reached 150. AL returned 5. The replacement counted 159 polls, simulation steps, updates and draws. |
| Set `0xA045C8 + 0x40` to `oasis1` before `0x48B5DC`, then call `mission_start` (`0x48B728`) at shell dispatch | Same three plus `mission_start` and `net_session_update` | Frame counter reached 150. The result byte at `setup+0x5D` was 5 (`0x48B9B9`). |

In all four runs, at frame 20, sending the same test string twice put one copy in the first active player's queue. Count and write index both went from 0 to 1 and stayed there on the repeat. Hit mode -4 produced 60 at +0x461A. A second call with EDX=100, EBX=2 and ECX=1 changed health from 50 to 49, armor from 28 to 27 and the timer at +0xAA to 600. At frame 120 the adapter queued result 5 with delay 80 through `0x47AC6C`. All four processes exited with code 0.

### Interactive single-player check

The test used the normal 32-bit DLL with all 440 configured hooks on a disposable GOG 1.0 installation. The control used the same installation without the proxy. Both used `/g`, the GOG display wrapper and software rendering (`Renderer=0`) in an 800×600 Xvfb display under Wine 9. The proxy ran with `OW_CD_FINDER=gog`. The tested DLL had SHA-256 `08588ea1fcd99e94779dcb1838b8fc5901f0a5eb03751c802b642dc947d41940`. The driver sent keyboard and mouse events to the game window. It neither selected a mission in memory nor forced a result.

1. From Graphics, press Escape twice. Select Single Mission with Down and Return. Press Return on `ia01` (Exercise 1), then Return again in the briefing. Click Continue in the briefing and click Launch on the next screen.
2. Hold Right for about half a second, then Up for about a second. The view turned and the player moved. Press Alt+X, then Down and Return to leave the mission.
3. Click OK in the debrief, Back in the briefing and Exit in the main menu. No game was saved.

On the first pass the control used Escape to return to the briefing after OK. On the repeat, both runs followed the steps above. Seven full 800×600 comparisons on the first pass had zero differing pixels against the original game. They covered Graphics, the main menu, mission selection, briefing, the launch screen, debrief and the return to briefing. Four samples of the center HUD panel (360×90 at x=218, y=509) also matched exactly, at rest, after turning, after moving and while paused. These samples exclude the radar and player figure. Movement was visible in both runs. Frame timing and the rest of the 3D image were not compared pixel for pixel.

The [replacement ledger](replacements.md) gives the call sites and tests for the failures this route exposed. The shell needed file-mode picture loading (`0x4906EC`), separate hit and focus polygons (`0x49405C`, `0x493DA9`) and the white scrollbar color key (`0x48AC40`). The launch fault at `0x452D15` traced back to the missing angles pointer at `0x41359F`. The HUD needed group 6010 (`0x4215A6`). The player pose needed the skeleton table entry's address (`0x4157B7`).

A separate diagnostic run retained the original motion advance at `0x41580C` so the game called the individual samplers through their comparison hooks (439 hooks total). After fixing the angle blend call, the aggregate motion check still found one difference in 100,000 calls. At loop wrap, interpolation between equal endpoints returned 127 instead of 128. Preserving equal components in `motion.c` brought the repeat to zero differences in 100,000 calls. See `test_motion.c` for the boundary case.

On the first pass the Linux launcher reported signal 9 after Exit with and without the proxy. Its cause remains unresolved. For the repeat, a small Windows launcher started the game with `CreateProcessA`, waited on the game process handle and read `GetExitCodeProcess`. Both copies returned 0. The only pixel differences across the same eleven comparisons on this repeat were 4,577 pixels inside the animated emblem on the main menu (x=104–186, y=48–129). The emblem also changed between visits in the original game alone. The full main menu matched on return.

**Limits of the Wine check.** With `Renderer=1` the original game faulted at `0x4F0CF8` under this display. This comparison covered software mode only. See the [subsequent native check](#native-windows-mission-check) for mission completion, windowed Direct3D and remaining tests.

## 10 December pickup by Coda

Coda resumed from Muse Code’s [commit `40ed8cc`](https://github.com/CodaLilitari/OpenOutwars/commit/40ed8cc14a313abea0d48ad62f1eac1f2377a511). Commits `351cb71` and `bcb65bd` contain the corrections below. At that checkpoint batch 121 was disabled after an access violation. [PR #1](https://github.com/CodaLilitari/OpenOutwars/pull/1)

- **Hit direction.** In the GOG executable, `0x471D0B` sets the high word of a zero-X direction to one. At `0x471D16`–`0x471D1F` the game passes the negated low word as Y and the negated high word as X to `atan2_fixed`. The C core had those arguments reversed. A rear hit at heading zero failed three indicator assertions before the correction. The mission suite now checks that case, the direction writeback, and the enabled, disabled and suppressed hit-particle paths. Its particle table includes a complete record for kind 12.
- **Animation export.** The BVH exporter carries each joint's Euler angles across turn boundaries using the signed delta in `src/hook/motion.c`. Across 59 shipped motions on the scout skeleton, all 265,725 rotation values retained their keyed orientations and all adjacent deltas matched the sampler. There were 584 wrap crossings. The CLI also reports an unsupported model when the bone-0 transform is absent.
- **Symbol imports.** Quoting the 449 annotations containing unquoted commas restores their full text in standard CSV readers. At that checkpoint the map had 882 rows, 479 functions and 420 functions marked as reimplemented.
- **Local verification.** All 18 Watcom suites passed in an external build directory, using `build.ps1 -Test -Watcom <toolchain> -Out <directory> -SinTable <path-to-sintab.dat>`. The 38 shipped mission files also rebuilt byte-for-byte with `mis_tool.py`. The live shell observations below are Muse Code's earlier runs. The [interactive HUD check](#interactive-single-player-check) came later.

The pre-merge launch check found duplicate registrations for the scrollbar setter at `0x48ADC0`. The table now installs `scrollbar_store_27c` once, using the tested setter. On the private GOG 1.0 copy, the corrected DLL logged 411 distinct hook installs and no install warnings. All 18 Watcom suites passed with the game's sine table. In hidden-window launches, stock GOG, the DLL from `40ed8cc` and the corrected DLL each exited with code 0 after about three seconds. These runs verify installation of the hooks. They leave sustained menu and mission behavior unverified on this build.

## 10 December addendum by Muse Code

Muse Code completed the Phase 1 mapping checkpoint and submitted Phase 2 batches 1–120 in PR #1. The outstanding Phase 1 items are interactive two-install TCP/IP play, retail CD hashes and exact historical compiler flags. The [replacement ledger](replacements.md) records the per-batch evidence. Muse Code reported running the 18 Watcom suites and checking that the GOG shell stayed up for 25 seconds during earlier batch tests.

- Layout: OS-free 64-bit-clean C cores in `src/hook/*.c`, Win32 adapters + hook table in `dinput_proxy.c`, `__watcall` assembly thunks in `thunks.asm` (tail-jmp for stack-argument originals). The COM seam is `ow_d3d_ops`; game callees stay by VA through the register bridges in `regs.asm` until replaced.
- Follow-up in batches 122-142 includes sound, display, networking, texture handling, rendering, motion and mission setup. The windowed present is `0x4F2BF4`, the HAL enumeration callback is `0x4F2DFC`, and the motion converter begins at `0x415E54`. At PR #2 the symbol map had 450 direct replacements among 490 functions. The [ledger](replacements.md) distinguishes the individual tests from hook installation.
- Process notes learned the hard way: dump from the exact function VA (linear-sweep span dumps desync and poison hook signatures — the live log catches them); new `owhook.h` declarations go at the end (ops typedefs are declared late); test exes need new `.obj` deps added in `build.ps1` (test_render→cd_find, test_mission/test_spt→vec); watch C: free space before deploy copies (an ENOSPC copy once deleted the deployed DLL mid-batch — hash-verify after copying).
- Toolchain (all outside the checkout under `OpenOutwars-work\` next to it): Open Watcom (`tools\watcom`, set `WATCOM`), Python venv with pefile/capstone (`venv\`), GOG copies in `outwars-gog\` / `outwars-gog2\` (never commit game files).

## 9 December handoff from Red

The models and their textures are now readable end to end. What changed since the last note:

- **`.TPC` textures are decoded.** Each record is a PlayStation TIM image with SingleTrac's extra flag bits, 8 bits per pixel with a 256-colour palette or a palette borrowed from another texture in the file. Colours keep red in the high bits, unlike the PlayStation. `tools/tpc_tool.py` lists them and writes them as PNG files; all 96 shipped files parse.
- **`.DPC` meshes and polygons are decoded:** vertices, the vertex normals that smooth-shaded polygons index, and each polygon's texture coordinates, texture index, blend mode and repeat flag. The game adds a file's first texture slot to each polygon's index when it loads.
- **`dpc_tool.py --obj` exports textured models.** It writes an OBJ with an MTL and the PNG textures used. Rendered, the alien laborer and the levels `rag01` and `anub01` come out coherent, including the repeating wall textures.
- **18 new symbols** for the texture loader, the model fix-up, the renderer and the fog colour ([reverse-engineering.md](reverse-engineering.md#models-and-textures)).
- **Zones and scale nodes are decoded.** Opcode 11 draws a detailed inside child when the camera is inside one of its volumes and a coarse stand-in otherwise; opcode 12 rescales coordinates by powers of 2 from the shift in the `.dpc` header. With both applied, 40,866 of 40,916 bounding spheres sit inside their parents, and the exports come out whole.
- **The marines' animations are decoded.** `.mc` files hold a root position and 18 rotations a frame; a transform node's u16 at `+0x34` names the channel that drives it, and the rotation order matches the BioVision source that one leftover `.prn` file preserves. `tools/mc_tool.py` reads them, and `dpc_tool.py --obj … --motion file.mc --frame N` poses a model with one frame.
- **Vertical sprites and opcode 15 are read.** A polygon of type 1 is a sprite that turns only about z, sized by two signed half-extents; opcode-15 nodes draw their children as they are.
- **Fog, clip range and detail level are traced** from the `.MIS` atmosphere block to the renderer ([renderer.md](renderer.md#fog-clip-range-and-detail-level)), with 17 more symbols. The software renderer fogs each colour channel at its own rate, while the Direct3D path averages them. Andrei decided that classic mode comes in two versions, one for each of the original's renderers ([renderer.md](renderer.md#classic-modes-parity)). The player's detail level scales the fog and clip ranges by 0.5, 0.75 or 1 and moves where levels of detail switch.
- **Levels of detail are decoded,** and the OBJ export now takes each one's nearest band. 767 of the 3,060 in the GOG levels list their farthest band first, so the export used to draw those coarsely; `mik01` now has 6,020 faces where it had 2,671.
- **Optional HD sound packs are on the [roadmap](roadmap.md#phase-3-modernise-subsystems),** to start from the methods of Andrei's Jedi Knight sound work.
- **The DirectPlay application GUID is found:** `{AC660000-8AF9-11D0-A8BC-00A0C9008A48}`, which both builds put in their sessions. Neither build reads a lobby's connection settings, so a `.reg` file for lobby launchers would not help ([multiplayer.md](multiplayer.md#sessions-and-lobbies)).

The details, with the evidence for each, are in [data-files.md](data-files.md#other-formats-preliminary). To check the work yourself, with your own copy of the game:

```
python tools/dpc_tool.py --obj out/rag01.obj path/to/structs/rag01.dpc
python tools/obj_preview.py out/rag01.obj out/rag01.png --zoom 1.6
python tools/tpc_tool.py --png out/textures path/to/structs/rag01.tpc
```

`obj_preview.py` draws the export with its textures (it needs numpy and Pillow). Or open the OBJ in Blender and set the textures to repeat. Unit models come out the same way once `tools/ff_tool.py` has extracted them from `units.ff`.

**Other agents.** Andrei can also run Kimi Code and Muse Code on jobs. Give each one its own branch and its own clone of the repo. These jobs split off cleanly:

- the ramp fields, by finding the code that reads `g_world + 0`;
- ~~the `.SPT` dispatch (open thread 2)~~ — done 9 December 2026 by Muse Code, see below;
- how the game samples and blends the marines' animation channels (`0x415134`), for an animation exporter;
- ~~sorting the 246 functions that differ between the trial and retail~~ — classified 9 December 2026 by Muse Code: 13 GOG patches, 5 string-provable trial gates, 5 layout-only, 223 ordinary changes between the March and April builds ([trial-vs-retail.md](trial-vs-retail.md#code)). The Watcom version question in the same area is also settled: 11.0, by byte-comparing the runtime against the library source Sybase open-sourced ([binary-notes.md](binary-notes.md#toolchain-watcom-cc32)).

Each needs the person's own copy of the game, and AGENTS.md applies to every agent.

## Red's earlier Phase 1 checkpoint

We are in phase 1 of the [roadmap](roadmap.md): mapping the binary. No game code has been reimplemented yet. So far the work is reverse engineering, documentation and Python tools.

Decoded and documented in [data-files.md](data-files.md):

| Format | State | Tool |
| --- | --- | --- |
| `.ff` archives | confirmed from the code | `tools/ff_tool.py` |
| `.SPT` shell scripts | tokenizer, the 87-keyword table, the whole dispatch and the `Screen`/control structures ([data-files.md](data-files.md#spt-shell-scripts)) | `tools/spt_tool.py`: summaries, `--json`, and `--check`, which all 21 shipped scripts pass with no warnings |
| `.MIS` missions | the whole layout. Every shipped mission decodes to the last byte, every field has the Mission Builder's own name, and the trigger and action kinds are mapped to the code that runs them | `tools/mis_tool.py`: `--script` prints a mission's logic, `--roundtrip` rebuilds every byte, and `--build` writes a mission from JSON |
| `.RPC` ramps and `.GPC` groups | layout and consistency checks; some field meanings are observations only | `tools/ramp_tool.py` |
| `outwars.mml` network mission list | the whole layout | `tools/mml_tool.py`: lists, checks (duplicates, missing missions, the 15-entry limit), rebuilds and writes lists |
| `.DPC` model databases | the header and node hierarchy, after the Mission Builder's loader; what the renderer reads from each node; meshes, vertex normals and polygons with their texture fields; the special ids, and the switch and volume nodes that missions name; zones, scale nodes, levels of detail, vertical sprites, the opcode-15 collision heightfields, and the last polygon fields (`+0x14` fog/sort bias, `+0x12` lighting selector) | `tools/dpc_tool.py`: summaries (with heightfield counts), `--ids` (with switch instances), `--check`, which tests a mission's structure and volume ids against its environment, and `--obj`, which exports a model or level as OBJ with its textures |
| `.TPC` textures | the whole layout: TIM records, shared palettes, the colour order, and the flags for see-through and unfiltered textures. Flags 0x20 and 0x40 are open | `tools/tpc_tool.py`: lists textures and writes PNG files |
| `.MC` motions | the whole layout, the bone numbers and the rotation order. Open: how the game samples and blends channels | `tools/mc_tool.py`, and `dpc_tool.py --obj … --motion` to pose a model |

Multiplayer in the GOG build is intact (DirectPlay 5). [multiplayer.md](multiplayer.md) covers how to play today and the plan for two transports.

The symbol map, `symbols/outwars_gog_1.00.csv`, has 619 rows. Each row carries a confidence: `confirmed`, `likely` or `guess`. `tools/owre.py` annotates its output with these names, and `tools/ghidra/ImportOutwarsSymbols.py` loads them into Ghidra.

## Setting up

- Use your own copy of the game, and never commit its files. The README shows how to unpack the GOG installer with `innoextract`. The trial, `OWTRIAL.EXE`, is a self-extracting zip ([trial-vs-retail.md](trial-vs-retail.md)). File hashes are in `data/known-files.json`, and the symbol map only loads for the GOG exe whose SHA-256 it names.
- `owre.py` and `func_diff.py` need `pip install pefile capstone`. The other tools use the standard library only.
- `owre.py` guesses where functions start and end, so a listing can run into the next function. For example, the `mission_load_world` listing includes `gpc_path` and `rpc_path`. Check the start address before relying on "the function containing X" or on a callers list.
- Watcom's register convention passes arguments in `EAX`, `EDX`, `EBX`, `ECX`, then on the stack. Callees save every register they use except `EAX`, which holds the return value.

## Language and build

The plan is C, the way OpenJKDF2 does it, and the finished port is 64-bit like OpenJKDF2's. Andrei has settled the goals, 64-bit and several platforms like OpenJKDF2; the toolchain details below are still a proposal.

- **One codebase, two widths.** The hook build has to be 32-bit, because Windows can't load a 64-bit DLL into the 32-bit original exe. The standalone build is 64-bit, for Windows, Linux and macOS. So the C has to be 64-bit-clean from the first line.
- **Phase 2, hook and replace.** A 32-bit DLL loaded into the original exe replaces functions one at a time. Small assembly thunks bridge Watcom's register convention. Build with CMake, using MinGW-w64 `i686` cross-compiled from Linux or WSL, or MSVC x86.
- **Phases 3 and 4, modernise and stand alone.** These are 64-bit and run on several platforms: Windows, Linux and macOS, on x64 and arm64. Everything OS-specific sits behind one platform layer, SDL2 by default: window, input, audio, files, time and networking. The renderer plan is in [renderer.md](renderer.md): OpenGL 3.3 first. The network plan is in [multiplayer.md](multiplayer.md): a modern transport that needs no port forwarding sits alongside the DirectPlay-compatible one. It is built on libdatachannel (WebRTC) so that browser and desktop players can meet.
- **Browser play, similar to jkweb,** is on the roadmap. It means a WebAssembly build of the same code, with WebGL 2, that reads the player's own game files.
- **A Zone-style lobby, similar to jediknight.zone,** is on the roadmap for later. It grows out of the modern transport's lobby and signalling service.
- **Tools.** Reverse-engineering scripts stay in Python. The modding tools are Rust: the mission editor with its CLI and MCP server, on one format crate that Python reaches through PyO3 ([roadmap](roadmap.md)).

Rules that keep the code 64-bit-clean and portable:

- Use fixed-width types (`int32_t`, `uint16_t`) for anything that mirrors the original's memory or a file format. Never use `long`, which is 32 bits on 64-bit Windows and 64 bits on 64-bit Linux.
- Read files field by field, and never copy file records over structs that hold pointers. The formats decoded so far (`.ff`, `.MIS`, ramps and groups) hold no pointers, so they port as they are.
- In the hook build, check the size of every struct shared with the original at compile time (`_Static_assert`), so that a layout drift breaks the build rather than the game.
- Serialize network messages explicitly, never as raw structs. Linux and macOS have no DirectPlay at all, so there the DirectPlay-compatible transport means speaking its protocol ourselves, and it still has to match 32-bit originals byte for byte.
- Game code never calls Windows directly; it goes through the platform layer. The file layer looks names up case-insensitively and translates `\` separators, because the data mixes case (`Rag01.MIS`, `ANUB03.MIS`) and the code builds paths with backslashes.
- Keep loops non-blocking: the browser build needs a main loop that returns to the browser every frame.
- Never bundle or host game files. The browser build reads the player's own copy, which stays on their machine.

## Open threads, roughly in order

1. **What's left in the models. Done (9 December 2026, Muse Code), including the animation exporter** (`mc_tool.py --bvh`; sampling/blending semantics in [data-files.md](data-files.md#other-formats-preliminary), verified against `fwait7.prn` and the game's own posing). Opcode 15's `+0x04` data is a collision heightfield (read by `hierarchy_collide`/`hierarchy_raycast`, never by the renderer); `dpc_tool.py` decodes it (`Dpc.heightfields`, a summary line). Polygon `+0x14` is a packed u16: bits 1-6 per-polygon fog index (63 = none), bits 6-12 signed depth-sort bias; `+0x12` bits 3-5 are the lighting selector (`light_accumulate` thresholds at 2); the remaining bits are unread on the PC. The 270 `rag02`/`rag2m` polygons need no normals: three colour words and lighting 0, so the stale table pointer is never dereferenced. Texture flag 0x20 = palette may be converted in place (software mode), 0x40 = never downscaled by `textures_fit_memory`. Switch instances are authored in the node at +0x04; only ids 4901-4912 register into the part table the switch action scans — which also settles what action kind 5 does (thread 3). The renderer can already be written against [data-files.md](data-files.md#other-formats-preliminary); its Direct3D path starts at `0x4F15B4`.
2. **`.SPT` dispatch. Done (9 December 2026, Muse Code).** The dispatch is one inlined compare tree in `spt_parse_file`; every keyword id now maps to its parser in [data-files.md](data-files.md#spt-shell-scripts), with the `Screen` (`g_screen`, `0xF84C18`) and base-control layouts. 44 symbols added. `tools/spt_tool.py` replays the parse (including the early-end rule, the BUTTON `SELECTED` no-op, `TEXTURE_FILE`'s unconsumed argument and the `FOCUS_AREA`→`RIGHT` fall-through); all 21 shipped scripts pass `--check` clean. Method, where the next agent wants to repeat it: Ghidra 12.2 headless (JDK 25) auto-analysis, the symbol CSV imported by a headless Java twin of `ImportOutwarsSymbols.py` (the repo script needs a GUI `askFile`), decompilation dumps of the parser family, `owre.py` disassembly for the compare tree and the allocation sizes.
3. **Smaller gaps. Done (9 December 2026, Muse Code).**
   - ~~the 19 effects of action kind 0 (switch at `0x484EA8`)~~ — mapped in [data-files.md](data-files.md#mis-missions) and named in `mis_tool.py` (`EFFECTS`): mostly `sound_event` modes and positional sounds, plus one-shot flags;
   - ~~what action kind 5 does exactly~~ — settled with the switch numbering above (part-table scan at `0x485736`);
   - ~~how the game uses the atmosphere fields at `0xA031CA`–`0xA031F6`~~ — fog and clip range are traced in [renderer.md](renderer.md); the loaded copies are write-only because `mission_start` copies them onward (background to the renderer, lantern/sensor values into the game-state struct behind `0x4843D4`, read at `0x42ED4B`/`0x472BF9`);
   - ~~the striker flag and byte `0xA03805`~~ — inert: that byte's only references are the Initialize store and the reset clear;
   - ~~the ramp fields~~ — the consumers are `world_group_at` (`0x4EC14C`) and `world_ground_at` (`0x4EBFEC`); every field is now named from them in [data-files.md](data-files.md#other-formats-preliminary) and `ramp_tool.py`.
4. **From the roadmap:**
   - a live TCP/IP test between two GOG installs;
   - ~~classifying the 246 functions that differ between the trial and retail~~ — done, see the classification in [trial-vs-retail.md](trial-vs-retail.md#code) (13 GOG patches, 5 string-provable gates, 5 layout-only, 223 four-weeks-later code);
   - hashes of the retail CD exe.
5. **Renderer entry point. Done (9 December 2026, Muse Code).** The whole chain hangs off `g_displayDevice` (`0x1353B38`): `ddraw_init` (`0x4EE4AC`) creates IDirectDraw, QueryInterfaces IDirectDraw2, enumerates modes; `d3d_query` (`0x4F05B8`) QueryInterfaces IDirect3D2; the enum callback (`0x4F2DFC`, via wrapper `0x4F2DE8`; `0x4F2BF4` is the windowed surface present, corrected in batch 128) FindDevices the HAL GUID per enumerated device; `d3d_create_device` (`0x4F08DC`) CreateDevices with the GUID at device +0x34. Addresses, GUIDs and vtable slots are in [renderer.md](renderer.md#where-to-cut-in); the renderer work starts there.
6. **Zone-style lobby, later.** Study the JK Zone client work for OpenJKDF2 as the template for the in-game side ([roadmap](roadmap.md)).
7. **Mission Builder and fan content.** Andrei keeps a local catalog of community files and notes, off GitHub on purpose; ask him for it. It includes SingleTrac's Mission Builder and two fan-made missions that rebuild byte for byte. None of it goes in the repo. `Builder.exe` has been read statically, never run ([reverse-engineering.md](reverse-engineering.md#the-mission-builder)), and its names for every `.MIS` field are now in `mis_tool.py`, data-files.md and the symbol map. The mission editor should use them.
8. **Modding tools, with agent hooks in everything (Andrei, 9 December).** Every tool gets a GUI for people and a headless CLI and MCP server for agents, over one schema-described operation registry with inspect, plan and apply, as in RED. First comes a desktop mission editor in Rust (egui for the GUI, rmcp for the MCP server), built on an `owformats` crate ported from `tools/`, whose Python tools stay as the byte-for-byte reference. Model tools follow, modelled on our Blender-Sith fork: a Blender extension, an MCP companion and audits that run without Blender, in a separate GPL repository, once `.dpc`, `.tpc` and `motion.ff` are decoded. The engine gets agent hooks too: headless runs, frame stepping, state queries, offscreen capture, and parity traces from the hook DLL ([roadmap](roadmap.md)).

## Gotchas

- **Unit orders.** `mission_load_entities` skips a unit's orders only when `unit_create` succeeds. A reimplementation must always consume the orders block.
- **Ramp and group copies.** `world_load_ramps` always copies the full 200 groups and 1000 ramps, whatever the counts say. With a small file it reads past the end, into the shared file buffer.
- **Leftover values.** Unused params in `.MIS` actions often hold leftover editor values such as 6940780. They mean nothing.
- **`.MIS` v1.8.** The loader has a branch for it, but no shipped file uses it, so it is untested.

## Housekeeping

- **Credits.** Credits live in `NOTICE` and `LICENSE-ADDENDUM.md`, and the addendum makes every derivative keep the AI credits. Per AGENTS.md, AI collaborators who contribute are named in `NOTICE`.
- **Open question for Andrei.** Which name goes on `NOTICE`'s copyright line.

Red
