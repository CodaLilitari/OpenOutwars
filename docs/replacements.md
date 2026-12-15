# Replaced functions

Phase 2 of the [roadmap](roadmap.md) replaces original functions one at a
time, inside the running 32-bit game, through the hook DLL in `src/hook/`.
This file is the ledger the roadmap asks for: every replacement, with its
address and how it was tested. Entries record the offline cases and live
checks performed for each batch. Full per-batch verification logs live beside
this ledger in [phase2-batch-log.md](phase2-batch-log.md), and the
[dependency inventory](phase2-batch-log.md#phase-2-dependencies)
distinguishes entries, folded helpers and remaining original calls.

## The hook build

- **Load slot:** a proxy `dinput.dll` beside the exe. The GOG exe imports
  exactly one function from DINPUT.dll (`DirectInputCreateA`), and GOG's own
  wrappers already occupy `ddraw.dll` and `_inmm.dll`, so the proxy forwards
  that one import to the system DLL and installs hooks on process attach.
- **Compiler:** Open Watcom 2.0 (chosen 9 December 2026 over MSVC/MinGW for
  this build: it speaks the game's `__watcall` convention natively, so a
  thunk only preserves the registers Watcom treats as caller-saved). The
  original was built with Watcom 11.0 ([binary-notes.md](binary-notes.md)).
- **Build.** Run `src\hook\build.ps1` with `WATCOM` set or pass `-Watcom`.
  Use `-Out` for a build directory outside the checkout. The default is
  `build\hook\`. The proxy exports only `DirectInputCreateA` (the Watcom object symbol
  `_DirectInputCreateA@16`, exported under the undecorated name through the
  linker directive the build script generates).
- **Hook installation.** In [dinput_proxy.c](../src/hook/dinput_proxy.c),
  `is_gog_exe` checks the host PE signature and timestamp (`0x35081BC4`).
  If the host check fails, the proxy only forwards DirectInput calls.
  Otherwise `install_hooks` checks individual sites. A byte mismatch skips
  that hook and leaves the other hooks eligible to install. Setting
  `OW_CD_FINDER=gog` also leaves the original CD finder in place.
- **Original comparisons.** The default build can compare 56 installed
  replacements with copies of original code. For a run with those
  comparisons disabled, set `OW_SHADOW=0` in the child environment.
  Only the single character `0` disables them. The adapter still checks
  each site before installation. This option leaves always-original
  calls, such as display presentation, in place. See the
  [mission tests](phase2-batch-log.md#running-without-original-comparisons).
  Run `python -B tools/phase2_inventory.py --hook-log PATH` with one
  launch in the log to verify the installed names and comparison flags.
  A missing, duplicate or unexpected entry fails that check. Offline Watcom
  unit suites run via `src/hook/build.ps1 -Test`. The batch 181 live
  comparison drivers and receipts are in `tools/phase2/` and
  `docs/evidence/phase2/`; those for batches 168–180 are not in the
  repository ([handoff Item 9](handoff-vespera-2026-12-14.md#9-bring-the-phase-2-evidence-into-the-repo)).
- **Logging.** `owhook.log` beside the executable records installation
  results and selected runtime events. For example, the motion comparison
  reports cumulative calls and mismatches at 100, 10,000 and 100,000 calls.
  An installation line alone does not show that the function ran.
- **Shape of a replacement:** a 64-bit-clean core in plain C with OS queries
  injected as callbacks (so it can be parity-tested off Windows and reused
  by the standalone build), a Win32 adapter in the proxy, and a 5-byte
  `jmp` patch over the original prologue into a short assembly thunk
  (`src/hook/thunks.asm`) that preserves ECX/EDX around the `__watcall`
  body — the original saved them, `__watcall` does not.

## Reproducing the Phase 2 live comparisons

The earlier Dec 13 external lab directories (`phase2-display/`, `wrappers-1212/`,
`close_live_181.py`, `movie_close181.py`) were cleared during disk cleanup and
are superseded by the portable, standard-library drivers in
[`tools/phase2/`](../tools/phase2/) and the fresh batch-181 rerun saved in
[`docs/evidence/phase2/`](evidence/phase2/).

### Committed drivers and evidence

- **Drivers (`tools/phase2/`, Python 3 stdlib only):**
  - [`tools/phase2/launch.py`](../tools/phase2/launch.py) — parameterized private-desktop
    and Win32 Job-object runner (`outwars.exe /g`, serialized per game copy, hard timeout).
  - [`tools/phase2/care_route.txt`](../tools/phase2/care_route.txt) — scripted 3-waypoint
    Mik01 steering controller (Up/Left/Right keyboard bits only).
  - [`tools/phase2/qa_instrument.py`](../tools/phase2/qa_instrument.py) — out-of-tree QA
    builder (`production`, `mission_qa`, `tile_ref`, `movie_qa`) that never modifies
    repository `src/hook/` and stages disposable copies of a read-only GOG 1.0 install.
  - [`tools/phase2/run_live_comparisons.py`](../tools/phase2/run_live_comparisons.py) —
    builds unmodified production `dinput.dll` + 20 Open Watcom test suites, builds
    out-of-tree QA drivers, runs `mik01-soft`, `mik01-tile-ref`, `mik01-soft-shadow`,
    and `mik01-d3d`, runs the repository checkers, and exports clean text/CSV/JSON/Markdown
    evidence.
  - [`tools/phase2/run_movie_comparison.py`](../tools/phase2/run_movie_comparison.py) —
    builds the out-of-tree ClipQA driver, runs `movies/MIK01B.AVI` natural completion and
    early-quit checks, and invokes [`tools/check_movie.py`](../tools/check_movie.py).
  - [`tools/phase2/verify_evidence.py`](../tools/phase2/verify_evidence.py) — cross-platform
    offline verifier (Linux/macOS/Windows, zero game files or DLLs needed) that checks
    all committed logs, tile hashes, packet counts, movie traces, and target tables using
    the repository checkers and enforces zero binary files or host user paths.
- **Committed batch-181 evidence (`docs/evidence/phase2/`, text/CSV/JSON/Markdown only):**
  - [`batch181_summary.md`](evidence/phase2/batch181_summary.md) — overview table, hashes,
    checker verdicts, and scope limits.
  - [`batch181_close.json`](evidence/phase2/batch181_close.json) — machine-readable build,
    Mik01 run, packet kind, shadow trampoline, and target coverage report.
  - [`batch181_targets.csv`](evidence/phase2/batch181_targets.csv) — 12-column static vs.
    measured call table across all `1,017` distinct targets (`tools/check_phase2_targets.py`
    schema).
  - [`batch181_movie.json`](evidence/phase2/batch181_movie.json) — `MIK01B.AVI` completion
    and early-quit report (`tools/check_movie.py` schema).
  - `docs/evidence/phase2/runs/{mik01-soft,mik01-tile-ref,mik01-soft-shadow,mik01-d3d,movie-end,movie-quit}/{end.json,owhook.log,trace.txt}` —
    sanitized plain-text run logs.

### Step-by-step rerun instructions (Windows)

Prerequisites: Windows (32-bit/64-bit), Open Watcom 2.0 (`C:\watcom` or equivalent),
Python 3 (optional `capstone` + `pefile` for `tools/check_trampolines.py`), and your own
read-only GOG 1.0 Outwars install (`outwars.exe` SHA-256
`484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`, `sintab.dat`, and
`movies\MIK01B.AVI` SHA-256 `05324303b621ed0458b26c0960ecc89f0c49f55be48ab7a184e7e768e95e96dc`).

1. **Build unmodified `src/hook/dinput.dll` and run all 20 Open Watcom test suites:**

   ```powershell
   powershell -NoProfile -InputFormat None -File src\hook\build.ps1 `
     -Watcom C:\watcom -Out C:\temp\ow-hook-build -Test `
     -SinTable C:\path\to\outwars-gog\sintab.dat
   ```

2. **Check static inventory and shadow trampoline signatures:**

   ```powershell
   python -B tools\phase2_inventory.py
   python -B tools\check_trampolines.py
   ```

3. **Run all 4 Mik01 live comparisons (`mik01-soft`, `mik01-tile-ref`, `mik01-soft-shadow`, `mik01-d3d`):**

   Use a temporary `--out-dir` outside both the repository and your GOG directory. Never
   run two `outwars.exe` processes concurrently.

   ```powershell
   python -B tools\phase2\run_live_comparisons.py `
     --game-dir C:\path\to\outwars-gog `
     --watcom C:\watcom `
     --out-dir C:\temp\ow-phase2-live `
     --results-dir C:\temp\ow-phase2-results
   ```

   To run Direct3D in flip-chain mode with 16 offscreen render-target surface readbacks
   (`SAMPLE` records checked by `tools/check_mik01.py`), supply a directory containing
   dgVoodoo2 `DDraw.dll` and `D3DImm.dll` via `--dgvoodoo-dir C:\path\to\dgvoodoo2\MS\x86`.
   Without `--dgvoodoo-dir`, Direct3D runs in windowed mode against GOG's bundled
   `ddraw.dll` (`walk-win-repeat`), which executes the Direct3D packet path (`0x4F15B4`)
   and buffered repeating keyboard events (`ow_input_sequence`) cleanly but cannot sample
   surfaces because GOG's `ddraw.dll` returns `0x80070057` on
   `IDirect3DDevice2::GetRenderTarget` (see [renderer.md](renderer.md#direct3d-readback-limit)).

4. **Run the `MIK01B.AVI` natural-completion and early-quit checks:**

   ```powershell
   python -B tools\phase2\run_movie_comparison.py `
     --game-dir C:\path\to\outwars-gog `
     --watcom C:\watcom `
     --out-dir C:\temp\ow-phase2-movie `
     --results-dir C:\temp\ow-phase2-results
   ```

5. **Verify the committed evidence offline (Linux, macOS, or Windows — no game files needed):**

   ```bash
   python3 tools/phase2/verify_evidence.py docs/evidence/phase2
   python3 tools/phase2_inventory.py --hook-log docs/evidence/phase2/runs/mik01-soft/owhook.log
   python3 -m unittest discover -s tools/tests -v
   ```

   If `symbols/outwars_gog_1.00.csv` later adds names for previously unresolved targets,
   `python3 tools/phase2/verify_evidence.py docs/evidence/phase2 --regenerate-table`
   recomputes `batch181_targets.csv` directly from the saved run traces without requiring
   Windows.

### What the committed batch-181 rerun measured (and what it does not)

- **Measured in [`docs/evidence/phase2/`](evidence/phase2/):**
  - Unmodified `src/hook/dinput.dll` SHA-256 `404aedf3df437f19d256bd422bfd3fbd420655d283fae87a9e6c0b41926ee2ff`, `20` Open Watcom test suites passing with `0` warnings; `tools/check_trampolines.py` reports `56 shadow trampolines checked, 0 errors`.
  - `mik01-soft` (`964` hooks installed, `1,877` polls, `795,535` software packets) and `mik01-tile-ref` (`958` hooks installed, original exe tile setup) both finish Mik01 (`ret=4 AL=4 setup=0`, `win=1,1`, `exit=0`, opening frame 51 at `23090,22241,3179`) and match all `5/5` software tile hashes in `tools/check_mik01.py`.
  - `mik01-soft-shadow` (`964` hooks installed, `OW_SHADOW` unset) exercises all `56` live shadow trampolines across `1,869` polls with `0` mismatches.
  - `mik01-d3d` (`964` hooks installed, GOG windowed D3D `walk-win-repeat`, `1,876` polls, `794,325` Direct3D packets, `1,550` buffered press events / `45` releases) finishes Mik01 cleanly (`ret=4`, `win=1,1`, `exit=0`) with `0` surface readbacks because dgVoodoo2 was not installed on disk (`GetRenderTarget` `0x80070057`).
  - Batch-181 live original-vs-installed check on `0x452244` (`unit_stats_init_by_type`) matched `40/40` cases (`0` diffs; `77` live mission calls on both software and Direct3D).
  - `movie-end` and `movie-quit` pass `tools/check_movie.py` (`964` installs, `11` MCI commands on natural completion, `10` on early quit, both `exit=0`).
  - Across all `1,017` static targets in [`batch181_targets.csv`](evidence/phase2/batch181_targets.csv), **`0` unresolved targets ran during Mik01 mission play** (`137` unresolved targets ran outside mission play during startup/shutdown; `214` were unobserved on this route). The Dec 13 dgVoodoo2 run recorded `142` outside-play / `209` unobserved targets — five additional startup/wrapper calls under dgVoodoo2 flip-chain mode versus GOG windowed mode.
- **Limits:** These runs exercise only the scripted 3-waypoint Mik01 route and muted `MIK01B.AVI` playback. They do not establish coverage of other campaign missions, shell menus, multiplayer, save/load, physical hardware input, or visual/audio equivalence (and do not include dgVoodoo2 flip-chain `SAMPLE` readbacks unless rerun with `--dgvoodoo-dir`).

## 1. `cd_find_drive_by_label` — `0x4CE89C`

**Original:** `EAX` = wanted volume label; returns the drive letter in
`EAX` (or −1) and stores it in `g_cdDriveLetter` (`0xFA3478`); saves
EBX/ECX/EDX/ESI/EDI. GOG gutted the body to always report drive A:; the
intact original is at `trial:0x4CDBAC`. It is the smallest self-contained
function in the game with a byte-exact reference implementation to test
against, which is why it went first: it proves the proxy, the thunk shape,
the patching and the parity-testing loop end to end.

**Replacement:** `src/hook/cd_find.c` (core, OS-free) +
`ow_cd_find_win32` in `dinput_proxy.c` (GetDriveTypeA /
GetVolumeInformationA / CompareStringA adapters with the trial's argument
shapes: `"<letter>:\\"` for the type query, `"<letter>:"` and a 300-byte
buffer for the volume query, locale 0x800 with NORM_IGNORECASE). The walk,
the `== 5` CD-ROM test, the −1 result past 'Z' and the cache store follow
the trial instructions one for one.

**Deliberate divergence, opt-in:** with the environment variable
`OW_CD_FINDER=gog` the hook is not installed and GOG's stub behaviour is
kept. Restoring the original walk is the parity-correct behaviour, but on
a disc-less GOG install it changes what the spawn logic sees, so the
escape hatch stays documented here rather than hidden.

**Tested:**
- Offline: `build.ps1 -Test` builds `test_cd_find.exe`, which drives the
  core with fake drive tables — no CD drives, match on D:, first match
  wins case-insensitively, non-CD drives skipped without a volume query,
  unreadable volumes skipped, Z: found, wrong label anywhere — 7/7 pass,
  including the cache store on every path.
- Live, restore mode (copied GOG install, 9 December 2026): the game
  reaches its shell window and the log shows the hook installed and the
  restored walk answering for both discs:

  ```
  owhook: GOG 1.0 exe recognised, installing hooks
  owhook: cd_find_drive_by_label hooked (original CD walk restored)
  owhook: cd_find_drive_by_label("OUTWARS_CD1") -> -1
  owhook: cd_find_drive_by_label("OUTWARS_CD2") -> -1
  ```

  (−1 is correct on that machine: no drive carries either label.)
- Live, control modes: with `OW_CD_FINDER=gog` the log shows the stub left
  in place and no hook calls; dropped into the trial install the proxy
  forwards only ("host process is not GOG 1.0 outwars.exe"), so the
  version gate works in both directions.

## 2. `angles_to_matrix` — `0x4C5DB0` (with `sin_cos` — `0x4C5440`)

**Original:** `EAX` = three i16 angles (x, y, z; 4096 per turn), `EDX` =
out 3×3 i32 matrix (4.12 fixed point, by rows Ry·Rx·Rz); returns the out
pointer in `EAX`; saves EBX/ECX/ESI/EDI/EBP. It is the marine animation
and hierarchy workhorse (126 callers), so it went early while the parity
machinery is still small.

**Replacement:** `src/hook/angles.c`. `ow_sin_cos` copies the original's
quadrant folds over the loaded quarter-wave table (`0x1329B18`) index for
index — including its T[0x3FF−a] cosine indexing — and guards the one
input where the original indexes outside the table (an exact negative
full turn, unreachable from its i16 inputs). `ow_angles_to_matrix`
repeats every product and `>> 12` shift in the original's order,
including the one addend it leaves unshifted; rounding would otherwise
drift by an LSB here and there. The hook is installed with a trampoline
(the five stolen one-byte pushes plus a jump back) because this
replacement is **shadow-checked**: for now, every call also runs the
original into a scratch matrix and counts any 36-byte mismatch, logging
the first call, the first three mismatches, and a summary at 1,000 and
100,000 calls. The replacement's result is what the game receives.

**Tested:**
- Offline (`build.ps1 -Test`, `test_angles.exe` against the install's own
  `sintab.dat`): sin/cos across 15 angles in every quadrant and full
  matrices for 9 triples against the double-precision Ry·Rx·Rz, within
  the 4.12 quantum (sin) and one table step (cos, the off-by-one index).
- Live (copied GOG install): the hook installs cleanly (log line) and the
  game stays healthy at the shell — but the shell makes no
  `angles_to_matrix` calls to count (no first-call line in 25 s; skeletal
  posing only happens in 3D screens), so the shadow counter is still
  waiting for a human-driven session to accumulate its verdict. That is
  the known-open part of this entry: play into a mission with the hook
  build and check `owhook.log`'s shadow summary before trusting this one
  in anger.

## 3. The mat3 batch — `0x4C6610`…`0x4C68B8`

**Originals:** six small fixed-point helpers, all `__watcall`, all with
whole-instruction prologues past the 5-byte patch (the trampolines steal
6–8 bytes accordingly): `mat3_mul_vec` (`0x4C6610`, and its byte-identical
clone at `0x4C66F8`), `mat3_mul_vec_t` (`0x4C6684`, transposed),
`mat3_mul_vec_i16` (`0x4C676C`, transposed over a packed i16 vector),
`vec3_normalize` (`0x4C67F4`, bit-method integer sqrt, scale 0xFFF) and
`vec3_distance` (`0x4C68B8`, the max + mid/2 + min/4 approximation, 293
callers).

**Replacement:** `src/hook/mat3.c`, transcribing the original accumulation
order product for product (one arithmetic >> 12 per component, 32-bit
wrap on the multiplies), the sqrt loop bit for bit (signed compares,
logical shifts), and the distance branch tree as disassembled. All six
are shadow-checked like entry 2, on one shared counter.

**Tested:**
- Offline (`test_mat3.exe`): identity and 45°-z rotations both ways
  (transposed differs), the i16 variant, normalize of (3,4,0) and of the
  zero vector (stays zero), and distance cases with exact expected
  values — all pass.
- `test_mat3.c` checks in-place normalization and signed overflow of
  the squared length. The comparison at `0x4C681C` must precede the
  subtraction. The shadow check saves the original input when the
  output aliases it. The [native Mik01 runs](phase2-batch-log.md#native-windows-mission-check)
  reached 10,000 comparisons with zero mismatches across the shared
  counter. That counter does not give a separate total for each entry.

## 5. Motion sampling — `0x415134`, `0x415578`, `0x414FE0`

**Originals:** `motion_channel_sample` (EAX channel slot with angles at
+0x04 and frame at +0x0C, EDX channel record, EBX time, ECX loop flag),
`motion_root_sample` (EAX motion record, EDX root out, EBX time, ECX
loop period), and their shared `angles_blend_toward` (EAX current, EDX
target, EBX out, float factor on the stack, `ret 4`) for the blend-in at
negative time. Semantics are the ones Phase 1 documented; the only trap
was rounding: the game's `float_round` helper sets the x87 RC field to
chop, so every interpolation truncates — visible in the blend, where a
1000-step at factor 0.35f moves 349, not 350.

**Replacement:** `src/hook/motion.c`, structured as one sampling core
(channel and root differ in documented spots: the root lerps plainly,
always wraps, averages at negative time, and divides by the remaining
loop tail across the wrap). The channel's rare ticks-per-frame-0
stepping branch is transcribed from the disassembly, including that its
"next" register is read uninitialised when time exactly equals the
scaled ticks — the replacement reads its own stored frame there, the one
known divergence, in a regime (speed divisor above 16) the shipped game
may never enter.

**Tests** in `test_motion.c` cover frame selection, midpoints,
shortest-arc blending, root averages and the wrap fraction.
At time and period 271 the root fraction is 1/269. The old
weighted sum could change a constant 128 to 127. The sampler
now returns an unchanged axis directly for equal endpoints.
The fixture checks both signs under Watcom's chop mode.

The hook thunk moves the blend factor into ECX for the C
adapter. For the comparison call, the GOG routine still needs
that word on the stack (`0x415090`, `ret 4` at `0x41511C`).
A direct four-register call unbalanced the stack. The adapter
now passes the bits in `stack[0]` through `ow_regs9_neutral`.
See `test_regs.c` and the [interactive check](phase2-batch-log.md#interactive-single-player-check)
for the separate comparison using the original motion driver.

## 4. The vec batch — `0x4C52BC`…`0x4C63DC`

**Originals:** ten more helpers from the same math cluster:
`atan2_fixed` (`0x4C52BC`, octant switch over the i16 table at
`0x52D7A4`), `mat3_mul_global` (`0x4C5AA0`, premultiply by the global
matrix at `0xF8D2E0`), the float vertex transforms `vec3_xform_f16`
(`0x4C5FF8`), `vec3_xform_f_off` (`0x4C6084`) and `vec3_xform_f`
(`0x4C6110`) over the view globals at `0xF8D310`, `vec3_project`
(`0x4C623C`, perspective divide into +0x14/+0x18/+0x30 of its vertex
struct), and the four angle wraps (`0x4C6290`/`0x4C6324`/`0x4C63A4`/
`0x4C63DC`). They subtract 0xFFF while the angle exceeds 2046,
then add 0xFFF while it is below −2047. So 2047 returns to 2047.

**Replacement:** `src/hook/vec.c`, transcribed from the disassembly
(atan2's cases and exact full-turn behaviour at the origin, the float
transforms' product order, the projection's zero-z guard). The original
`atan2` indexes outside its table for exact negative full turns, which
its i16 inputs cannot produce; the replacement returns the quarter turn
there instead, as its comment says. Both i16 entries (`0x4C6324`
and `0x4C63DC`) need 19 bytes for the entire positive loop, including
the branch back to +1. See `tools/tests/test_trampolines.py` for
the instruction boundaries. Float results are compared bitwise.

**Tested:** offline (`test_vec.exe`): atan2 over 17 cases against libm
within the table quantum, global premultiply on a diagonal global,
identity transforms, projection including the z==0 guard, and the wrap
boundaries including the signed i16 extremes. The shared vector
counter reached 100,000 calls with zero mismatches in the
[native mission check](phase2-batch-log.md#native-windows-mission-check).

## 6. The .ff archive batch — `0x4CD2D0`…`0x4CD7C0`

**Originals:** the pure half of the archive layer the whole game loads
through: `ff_compare_names` (`0x4CD2D0`, a 4-byte-skip tail into the
Watcom `stricmp` at `0x5000FB`), `ff_init` (`0x4CD2DC`), `ff_close`
(`0x4CD534`), `ff_open_entry` (`0x4CD5E8`, over the Watcom `bsearch`
clone at `0x5057E5`), `ff_read` (`0x4CD760`) and `ff_seek` (`0x4CD7C0`,
handle in EDX, not EAX). The OS half (`ff_open` at `0x4CD344`) is still
original. Layouts are as documented in
[data-files](data-files.md): 44-byte entries `{u32 offset; char
name[40]}` with a sentinel last, 16-byte handle slots, archive fields
at +0x12C…+0x14C. Mapping this batch also settled what +0x12C is: a
view pin count the direct-pointer accessors at `0x4CD6E8`/`0x4CD720`
increment and decrement — `ff_close` is a no-op while it is nonzero.

**Replacement:** `src/hook/ff.c`, transcribing the disassembly detail
for detail: stricmp's unsigned folded-byte difference, bsearch's
hi-on-last-candidate loop (which decides where duplicates land), the
dummy key entry `ff_open_entry` builds on its stack (the comparator
skips 4 bytes on both sides), first-free-slot allocation with no
de-duplication, `ff_read`'s all-or-nothing copy, `ff_seek`'s strict
bounds (whence 0 and 1 cannot land on the end offset; whence 2 with
offset 0 can), and `ff_close`'s exact field clearing with its OS calls
injected — the proxy passes the same kernel32 imports the original
calls (UnmapViewOfFile, CloseHandle, LocalFree, resolved from the
exe's IAT), so the slot array the still-original `ff_open` allocated
with LocalAlloc returns to the right heap.

**Deliberate divergence:** `ff_open_entry` copies the requested name
into its 44-byte stack entry two bytes at a time with no length check
(the `0x2C` in ECX is the bsearch element size, not a bound); a name
over 39 characters smashes the original's frame. The replacement
truncates the key copy to the 40-byte name field instead. No shipped
caller passes such names (table names themselves are at most 40
bytes), so the search results are the same for every name the game
can actually contain.

**Shadow strategy:** `ff_init`, `ff_open_entry` and `ff_seek` audit
against copies like the pure batches. `ff_read` writes the caller's
buffer, so its audit is rollback-style: save the slot, run ours, hash
the buffer (FNV-1a), restore the slot, run the original into the same
buffer, compare return value, slot and hash — then restore and run
ours once more so the replacement's result is what stands.
`ff_close` is destructive and runs replacement-only, logging its
first call instead of a shadow verdict.

**Tested:** offline (`test_ff.exe`) — struct layouts against the
game's offsets, stricmp and bsearch edge cases (including duplicate
landing and the num-0 no-compare path), open/read/seek over a
synthetic 3-entry-plus-sentinel archive, close op order and pin gate
through fake ops — all pass, alongside the five earlier suites. Live
(copied GOG install, 9 December 2026): unlike the 3D batches this one
gets shell traffic immediately, because every shell screen loads its
archive through these functions:

```
owhook: ff shadow checking live (first: ff_init)
owhook: ff_close live (replacement only; destructive, not shadowed)
owhook: ff shadow check: 100 calls, 0 mismatches
```

The game stayed healthy at the shell for the 25 s run. The 10,000-call
summary awaits longer sessions, but this is the first batch with a
three-digit live verdict against the originals it replaces.

## 7. The ff neighbours — `0x4CD6CC`, `0x4CD6E8`, `0x4CD720`, `0x4CD852`

**Originals:** the rest of the archive layer's pure surface:
`ff_close_entry` (edx handle; frees the slot, returns 1/0), the
direct-pointer pair `ff_get_ptr` / `ff_release_ptr` (return
`view + cursor + offset` and pin/unpin the view through +0x12C; their
bound is `offset + size` against the next entry's absolute offset,
looser than `ff_read`'s by the entry base — transcribed as-is), and
`ff_tell` (entry-relative cursor or −1). A reference scan of the GOG
exe (direct calls and address constants) finds no callers for the
pointer pair or `ff_tell`: the game only ever uses the copying API,
which is also why +0x12C stays zero in practice. `ff_close_entry` has
five call sites.

**Replacement:** `src/hook/ff.c` alongside entry 6. Three of the four
prologues end their patch window with a conditional jump, which a
verbatim trampoline cannot copy (the rel8 would aim relative to the
trampoline), so the proxy gained `make_trampoline_jcc8`: it widens
the trailing `Jcc rel8` to its `0F 8x rel32` form aimed at the
original target. `ff_get_ptr`/`ff_release_ptr` shadow-check by
rolling `pin_count` back between the two runs, like `ff_read` rolls
back its slot.

**Tested:** offline in `test_ff.exe` (slot free/reuse, tell, pin
counting, the loose bound pinned as a case) — all pass. Live: all
nine ff hooks install, the shared counter again reaches `100 calls,
0 mismatches` with the game healthy; of this batch only
`ff_close_entry` can feature in that count, the other three being
uncalled in the shipped game — their evidence is the offline suite
against the disassembly, stated plainly rather than padded.

## 8. `ff_open` and `path_join` — `0x4CD344`, `0x4CEC10`

**Originals:** `ff_open` is the archive layer's OS half: it zeroes
the pin count (so its opening `ff_close` really closes), copies the
path into the archive's first 0x12C bytes, `LocalAlloc`s the handle
slots, then tries an RCDATA resource of the path's name first — a
resource that exists but locks to NULL fails outright, with no file
fallback — and otherwise `CreateFileA` directly and through each
`g_searchPaths` directory joined by `path_join`, maps the file
read-only, and caches the entry count, `table = view + 4`, and the
sentinel offset (total data size) at +0x14C. `path_join` is the
bounded `dir + "\" + name` used by seven call sites; on overflow it
returns 1 without touching the destination, a return `ff_open`
pointedly ignores before opening whatever the buffer holds.

**Replacement:** `src/hook/ff.c` (`ow_path_join`, `ow_ff_open` with
the Win32 calls injected as ops and the search-directory globals read
through a struct view so the per-attempt re-read is preserved). The
proxy supplies the same kernel32 calls with the same arguments
(`GENERIC_READ`/`FILE_SHARE_READ`/`FILE_FLAG_RANDOM_ACCESS`,
`PAGE_READONLY`, `FILE_MAP_READ`, `LMEM_ZEROINIT`). One documented
safety divergence: the path copy into the archive is fitted to its
0x12C field (the original `lstrcpyA` is unbounded; the lookups use
the caller's pointer either way), matching entry 6's truncation.

**Tested:** offline in `test_ff.exe` — join fit/overflow boundaries
and every `ff_open` branch over fake ops (alloc failure, resource
hit and lock-NULL, direct and second-search-directory hits with the
attempt sequence, all-miss, mapping and view failures with their
close sequences, reopen-closes-first). Live: `ff_open` runs
replacement-only (it cannot be shadow-run without opening everything
twice) and logs each call —

```
owhook: ff_open("motion.ff", slots 1) -> 1
owhook: ff shadow check: 100 calls, 0 mismatches
```

— after which the shell kept loading through the archive our
`ff_open` mapped, with entries shadow-verified by entry 6's checks.
`path_join` shadow-checks against a buffer copy and shares the ff
counter. With this entry the whole `.ff` layer runs on replacement
code; the only original code left in its call graph is kernel32.

## 9. The shell archive wrappers — `0x4CE044`, `0x4CE058`, `0x4CE080`

**Originals:** three small functions over the globals `g_ffCurrent`
(`0xFA347C`), an unnamed flag at `0xFA3480`, and `g_shellArchive`
(`0xFA3484`): `ff_set_current` stores its argument and sets the
flag to 1; `ff_open_shell_archive` (23 callers, one per shell
screen) opens into the shell archive and makes it current
**whether the open succeeded or not**; `ff_close_shell_archive`
closes it, clears current, and still sets the flag to 1. The flag
is evidently "current was explicitly set", not a validity bit —
transcribed, not reinterpreted.

**Replacement:** `src/hook/ff.c`, globals passed in so the cores
stay OS-free. `ff_set_current` shadow-checks by rolling the two
globals back and replaying the original; the other two are
destructive and log like `ff_open`.

**Tested:** offline over fake globals (including current set on a
failed open, and the flag after close). Live: all three install and
the game stays healthy with the shared ff counter at 100 calls, 0
mismatches; in the 25 s shell window no screen transition called
the open/close wrappers, so their live evidence is so far install
plus health — the `ff_open("motion.ff")` line in the same run came
through a direct `ff_open` caller.

## 10. `spt_keyword_id` — `0x4936A0`

**Original:** linear `strcmp` scan of the keyword table at
`0x52A040` (87 entries × 81 bytes: id byte, then name), returning
the id in AL or 0xFF. A reference scan finds **no callers** of the
out-of-line copy — Phase 1 established the parsers inline the same
loop — so this entry is the standalone API the later tokenizer work
builds on, not live traffic. One transcription note: on the miss
path the original writes only AL, leaving its last `strcmp` result
in the upper bytes; the replacement returns the clean byte value,
and the shadow compare checks AL only.

**Replacement:** `src/hook/spt.c` (new file), table pointer passed
in from the game so both sides read the same entries.

**Tested:** offline over a synthetic copy of the table built from
the real entries read out of the exe (first, duplicate-id `SELECT3D`
— the table really repeats id 18 — last `END`, prefix/superstring/
case misses). Live: hooks cleanly; no calls in the 25 s shell
window, consistent with zero call sites. The reachable prize is its
sibling `spt_read_token` (399 call sites), next.

## 11. `spt_read_token` — `0x493508`

**Original:** the shell scripts' tokenizer (399 call sites), driving
the Watcom `fgetc`/`ungetc` at `0x4CDFEC`/`0x4CE02C` and classifying
bytes through the ctype table at `0x5273FC`, indexed `(c+1)&0xFF`
like Watcom's own macros. Whitespace is bit 2; `;` comments to the
newline and recurses (the return value is then forced to 1,
whatever the recursion found); quotes copy verbatim; words start
alpha/`_` and continue alnum/`_`/`.`; numbers start digit/`-`/`+`/
`#` and continue digits only — so `3.14` lexes as `3`, an empty
token for the dot, then `14`, which the parsers are built around.
The terminator is pushed back; any other leading character is
consumed and yields an empty token. It reads only `fgetc`'s low
byte, so EOF and a `0xFF` byte are indistinguishable to it, and an
unterminated comment or quote at EOF never returns.

**Replacement:** `src/hook/spt.c`, stream operations and the ctype
table injected. The proxy binds the game's own `fgetc`/`ungetc` by
address — text-mode CR and ^Z handling in their slow path included
— and the game's table, so classification cannot drift from the
original's. (`ungetc` here takes a *pointer* to the byte in EAX;
the adapter honours that.)

**Tested:** it cannot be shadow-run (that would need stream
rewind), so parity rests on three legs: offline fake-stream cases
derived branch-by-branch from the disassembly (the float split,
comma-as-empty-token, comment recursion, quoted strings, EOF
forms); a corpus cross-check in which the C core and the
independent Python tokenizer in `tools/spt_tool.py` produced
identical token streams for all 42 shipped `.SPT` scripts (16,286
tokens, no differences); and a live run — `spt_read_token live
(first token "JUDD_T1")`, shell healthy, every screen script the
session loaded parsed through the replacement.

## 12. `atoi` — `0x4F396B`

**Original:** the Watcom `atoi` the parsers call for every script
integer (397 call sites): skip ctype-bit-2 whitespace, one optional
sign, accumulate bit-0x20 digits, negate on `-`. Overflow wraps
silently in 32 bits; no digits is 0.

**Replacement:** `src/hook/spt.c` beside the tokenizer, same ctype
table injected (verified byte-for-byte against the game's table
when the test fake was built, so classification is the original's
in both). Shadow-checked on the full return value.

**Tested:** offline signs, whitespace forms, early stop, and the
wrap boundaries (`2147483648` → INT_MIN, `9999999999` →
1410065407). Live: `atoi shadow check: 100 calls, 0 mismatches`
inside the shell window — the second function, after the ff batch,
to reach a three-digit live verdict without leaving the shell.

## 13. The CRT string trio — `0x4CEF20`, `0x4CEEFB`, `0x5000D6`

**Originals:** Watcom's `strcmp`, `strrchr` and `strncpy` as linked
into the exe (150, 20 and 40 call sites; the keyword scans in every
parser run through `strcmp`). `strcmp` scans a dword at a time but
its result is exact: −1, 0 or 1 by the first differing unsigned
byte (`sbb`/`or al,1`), with a same-pointer shortcut. `strrchr`
also matches the terminating NUL. `strncpy` copies then zero-pads
to the unsigned count and returns the destination.

**Replacement:** `src/hook/crt.c` (new file for library clones),
byte loops with the originals' exact results. `strncpy`'s prologue
ends in a `JMP rel8`, so the rel8 trampoline builder from entry 7
grew the unconditional case (widened to `E9 rel32`). `strncpy`
shadow-checks into a scratch buffer (counts above 1 KiB run
unaudited).

**Tested:** offline exact-result cases (sign of every comparison
shape, NUL search, truncation without terminator, n=0). Live:
`crt shadow check: 100 calls, 0 mismatches` — mostly the keyword
scans re-verifying entry 10's table reads through the replacement
`strcmp`.

## 14. `tpc_load` — `0x4D3BE8`

**Original:** adds a `.tpc` file's textures to `g_textures` (512 ×
0x30-byte entries at `0x12888F8`, counters at `0x128E8F8`…`904`).
With EDX 0 it first frees the tracked palette allocations
(`0x4FEE5C`), zeroes the used entries and counters — before the
magic/version checks, so a bad file still empties the table — and
returns the file timestamp; otherwise it appends and returns the
first slot. Records are walked with no TIM-id or table-bounds
check. Palette sharing is resolved in three passes documented in
the source: the `+0x18` conversion flag (starts `!flag0x20`) moves
from sharers to owners, then own-palette entries convert —
through the tracked allocator at `0x4FEE24`, or in place on a 565
display as `((c & 0x7FE0) << 1) | (c & 0x1F)` with pixel mode 9 —
unless Direct3D is enabled, which skips conversion entirely; a
last pass fills sharers' palette pointers from their owners.

**Replacement:** `src/hook/tpc.c`, table and counters passed in
(the proxy binds the game's globals; the struct layout is asserted
in tests), renderer queries and the palette allocator/free bound
by address as ops. Replacement-only at runtime, logging each call:
it rewrites the table and palettes, so there is nothing to shadow
against without a second table.

**Tested:** offline in `test_tpc.exe` over synthetic files in every
Direct3D/565 combination (alloc vs in-place conversion, sharing
transfers, append vs clear returns, bad magic after a clear), and
by corpus: in Direct3D mode (palettes stay file pointers) the
filled tables match `tools/tpc_tool.py`'s independent parse field
for field over all 37 loose `.tpc` files and all 118 `.tpc` entries
inside the shipped `.ff` archives — 7,167 textures, no
differences. Live: installs cleanly and the shell stays healthy,
but the shell loads no textures, so the first live call awaits a
session that reaches a mission — stated plainly, like the other
gameplay-gated batches.

## 15. `world_load_ramps` and `file_read_into` — `0x4EC994`, `0x4CE6C8`

**Originals:** `file_read_into` is the game's whole-file reader
(25 call sites): it forwards three flag words to the unified open
at `0x4CE158` (archive-first lookup with search directories and
insert-disc prompts; still original), then reads and closes
through the current `.ff` archive when one is set, else the OS —
re-checking `g_ffCurrent` and its flag at both points, since the
open itself rewrites the flag. `world_load_ramps` reads the
`.GPC` then `.RPC` file through it into the shared file buffer
(`0xFA3470`), checks magic/version/limits (200 groups, 1000
ramps, signed compares — a negative count slips through), stores
each count *before* its limit check, zeroes the unnamed field at
world+0xB544 on the ramp half, and block-copies the full
fixed-size data areas (0x1900 group bytes at +0x9C40, 0x9C40 ramp
bytes at +0) through `*g_world`, while the counts go through the
EAX world argument. Any failure prints "Error: … isn't a valid
group/ramp file" (the group-count message says "ramp" too) and
exits the process with -1; there is no error return.

**Replacement:** `src/hook/world.c`. The open stays an injected op
bound to the original; the OS read/close are ops; the archive
branch runs on the already-replaced `ow_ff_read`/`ow_ff_close_entry`
cores. The fatal op reproduces the game's print-then-exit with the
original's own message strings by address (no game text copied
into the source), and the core returns after it only so tests can
observe. `file_read_into`'s fifth argument rides the stack: the
adapter is a genuine 5-argument `__watcall` (verified against the
compiler that its epilogue is `ret 4`), so its thunk is a plain
call.

**Tested:** offline over synthetic pairs and fake file ops — OS
vs archive branch selection including the flag-clear case, signed
limit edges (200/1000 pass, 201/1001 fatal after the store,
negative counts pass), all six fatal choices, copy regions. By
corpus, the loader's filled counts (and copy regions, where a file
padded to full size makes them comparable) match
`tools/ramp_tool.py` over all 34 shipped pairs (8,005 ramps, 749
groups). Live: `file_read_into live (first "outwars.mlt" -> 0
bytes)` — that file ships nowhere in the install, loose or
archived, so 0 is the original's answer too — with the game
healthy and all shadow batches at their usual 100/0;
`world_load_ramps` itself loads per-mission, so its first live
call is gameplay-gated like entry 14's.

## 16. `heightfield_point_test` — `0x50EE30`

**Original:** the opcode-15 collision grid's point query. Bounds
are inclusive (a point exactly on origin+extent lands in the
would-be next cell); the caller's coordinate shift (BL) adds to
the grid's cell shifts at +0x18/+0x1A, the diagonal test runs at
the sub-shifts +0x19/+0x1B with the x side optionally bit-inverted
(flag byte bit 1), and each 20-byte triangle pair yields a 4×i16
plane per layer (presence in bit 0 of the bytes at +6/+0xE;
constant terms at +0x10/+0x12). Grid flag +0x1C bit 0 stacks a
second layer into the 0x28-byte cell record. Shift counts ride in
CL, so they are taken modulo 32 — the transcription masks them
the same way. A missing triangle zeroes the result but leaves
that layer's output untouched, and the second layer is still
tested.

**Replacement:** `src/hook/heightfield.c`, read-only over the
node, so it shadow-checks properly: both runs start from
sentinel-filled output planes, which makes write-vs-untouched
part of the comparison. Its fifth argument rides the stack like
entry 15's.

**Tested:** offline over synthetic grids — both diagonal
orientations with and without the flip bit, cell addressing with
and without the caller shift, inclusive edges and just-outside
points, missing triangles on each layer, two-layer stride. Live:
installs cleanly; collision queries are gameplay-only, so no
calls in the shell window — the shadow verdict joins the queue
for a mission session.

## 17. The ground-query cluster — `0x4EBFEC`, `0x4EC14C`, `0x4EC378`, `0x4EC614`, `0x4EC6B4`, `0x4EC868`

**Originals:** `world_group_at` finds the ramp group containing a
point (rotation by the group's sin/cos words when byte +0x1C is
set; shapes rectangle / end-cut trapezoid / triangle by byte
+0x1E; first containing group whose base height is within 0xA0
below the point wins outright, otherwise the last containing
group — or count−1, −1 when empty). `world_ground_at` starts from
the group base (32000 lower unless byte +0x1D is set) and tests
its ramps: rectangles/triangles (`0x4EC378` with the bilinear
height at `0x4EC614`) and annular sectors (`0x4EC6B4` with
`0x4EC868`, angle measured through the already-replaced
`atan2_fixed` with axes swapped, radius by the integer
square-root loop). Each test static-checks the point, then
sweeps to the next point (current + current − previous), with a
gateway through the previous frame's ramp (query word +0x20)
when both heights are too high; accepted hits raise the ground
and write the negated ramp normal and indices into the query.

**Replacement:** `src/hook/world.c`. Only the two public entry
points are hooked; the four helpers are cores the replacements
call directly (the originals remain for other callers).
`world_group_at` shadow-checks purely; `world_ground_at` audits
against a copy of the 0x30-byte query record, under which the
original's inner calls run its own code, so the comparison also
covers the helpers.

**Tested:** offline over a synthetic world — group preference and
fallbacks including the empty world, rectangle accept, the
below-ramp rejection, the swept accept via previous height
(query byte +0x25 set), annular accept — and by corpus: 326
group queries sampled across all 34 shipped worlds match an
oracle built on `tools/ramp_tool.py`'s parse. Live both hooks
install and the game stays healthy; the shadow verdicts await
gameplay like the other collision code.

## 18. `file_open` and `path_split_dir_name` — `0x4CE158`, `0x4CE0A4`

**Original:** the unified open beneath `file_read_into`. It tries
the current archive under the path's basename first (setting the
current flag, or clearing it on the miss), then `CreateFileA`
directly and through the search directories (the parallel type
array at `0xFA2BD4`: type-5 directories are skipped unless the
ECX word allows them), joining with a backslash. On total failure
with the prompt word set it retries the whole OS sequence: string
0x13 shown twice, then 0x14 or 0x15 (by the stack word) until the
answer is 2. Giving up with the stack word clear is a silent -1
with size 0; with it set, the insert-disc routine at `0x4D9980`
runs and the size still comes from `GetFileSize` on the failed
handle. `path_split_dir_name` splits at the last backslash (a
`CharPrevA` walk; the replacement's plain scan differs only on
DBCS trail bytes, which shipped paths do not contain).

**Replacement:** `src/hook/world.c`. Prompting, the disc dialog,
`CreateFileA` (with the original's exact parameters) and
`GetFileSize` are injected ops; the archive attempt runs on the
replaced `ow_ff_open_entry`. Entry 15's read path now routes
through this core, so the whole file layer below the kernel is
replacement code. `file_open` itself is hooked for its remaining
direct callers and runs replacement-only (it consumes handles and
archive slots), logging its first call.

**Tested:** offline over a scripted file system — direct hits,
search order with type-5 skipping on and off, the prompt
sequence (0x13, 0x13, 0x14/0x15 answered 2), silent vs disc-dialog
failure incl. the size values left behind, archive hits and the
flag clearing on a miss, path splits. Live: startup file loads
run through the replacement (`file_read_into live (first
"outwars.mlt" -> 0 bytes)`, the correct answer for a file that
ships nowhere), game healthy, shadow batches at their usual
100/0.

## 19. `hierarchy_walk_named` — `0x4DFCE4`

**Original:** the generic hierarchy walker over the explicit
stack globals (`0x12D6C74` frames of 0x18 bytes, depth at
`0x12D6C78`, 0x30-byte matrix entries at `0x12D6C7C`). It
dispatches on opcode through the table at `0x4DFCAC`: mesh fixup
(opcode 0, through `0x4E59C8`), group / LOD records / animation /
translate / rotate / switch / pair / rescale child pushes,
leaf arms for 6/7/10 and everything above 13 — opcode 15
included, so heightfield children are not walked. The depth
bookkeeping is exact and odd: dispatch stores the frame index
back (the pop), push loops store the next write index at their
head before the count check and stop advancing at 0x44C while
still overwriting that slot, so children process last-first and
the processed frame's slot is reused by its first child. Rotate
(opcode 5) children get the push-time depth as their matrix
state, also transcribed. Nodes with a nonzero special id reach
the EBX callback (id, node, world position, last group) after
their children are pushed.

**Replacement:** `src/hook/walk.c`, the global state passed as an
`ow_walk_state` (proxy binds the game's own buffers and helper
functions; the matrix work runs on the already-replaced
`ow_mat3_mul_vec`/`ow_mat3_mul_global`). Replacement-only: it
rewrites the global stacks and, through the mesh fixup, mesh
words.

**Tested:** offline over synthetic trees — callback order across
nested groups (root, inner group, its last child first, then
back), group context propagation, mesh fixup order, translate and
rescale position math (including the doubling direction of the
rescale), an identity rotate with its global-matrix side effect,
and the null-stack early return. Live: installs; unit/environment
setup walks are gameplay-gated like the rest of the collision
code.

## 20. `dpc_fixup` and `mesh_relocate_textures` — `0x4DD470`, `0x4DD9C0`

**Originals:** the post-load pointer fixup for a `.dpc`
hierarchy. It works an explicit queue (the array at `0x12B2840`)
depth-first — children are written over the slot being processed
and counted up from it — relocating each pointer field as
`load_base + ((p - file_base) >> 2 << 2)` with the load base in
the global at `0x12B3970`, dispatching per opcode through the
table at `0x4DD430`, and stamping byte +1 with 0xFE so re-runs
skip fixed nodes. Opcodes 6/10/14 do nothing at all, including
no visited mark; opcode 15 fixes its grid pointer and children
even though the walker of entry 19 does not descend into them.
Meshes additionally pass through `mesh_relocate_textures`,
which adds the file's first texture slot into the low 9 bits of
every textured polygon's texture word (wrapping), whenever the
slot word the caller passed is nonzero.

**Replacement:** `src/hook/dpc.c`, working in the game's 32-bit
address values exactly as the original does (on the 32-bit hook
build the conversions are identities; a 64-bit standalone will
want the base-relative form, noted in the source). Both
functions are hooked and run replacement-only — a shadow run
would double-relocate. The model/environment setup wrappers
that call the fixup stay original for now.

**Tested:** offline over synthetic hierarchies (relocation of
every pointer class, visited-mark skipping and second-run
stability, texture-slot bumping incl. the 9-bit wrap, slot 0
skipping the bump). By corpus, the C fixup and an independent
Python implementation built on `tools/dpc_tool.py`'s layout
table produce byte-identical buffers for all 37 loose
`structs/*.dpc` files and all 59 `.dpc` entries in `units.ff`
(roots in order, texture slot 7). One genuine bug surfaced and
died during testing — in the test harness, which ran the
relocator over an unfixed mesh. Live: installs cleanly; model
setup is gameplay-gated.

## 21. `model_dpc_setup` and `render_set_shift` — `0x422170`, `0x4DF84C`

**Originals:** `render_set_shift` stores the shift to
`0x52D218` and notifies `0x4EB5DC`, `0x505608`, `0x50EDBC` in
order. `model_dpc_setup` checks the DCPM magic and version — a
bad file only raises the `0x4D9980` dialog and the setup ploughs
on regardless — publishes the header shift, then per root:
relocates the root-list entry in place, and for roots whose
special id is 0 or above 9 first allocates, links, registers
and binds a structure part (the pool helpers at
`0x4CC988`/`0x4CC83C`/`0x435970`/`0x4CC9D0`); every root then
gets entry 20's fixup and entry 19's walk with the shared
environment callback at `0x420B00`. The environment counterpart
(`0x4209A0`, with its per-id dispatch in that callback) is the
next batch; the two already share every building block below
them.

**Replacement:** `src/hook/model.c`, part helpers / notifiers /
dialog injected as ops and bound to the originals, fixup and
walk routed to the replacements. Both entries run
replacement-only (they allocate parts and rewrite the file),
logging first calls.

**Tested:** offline op-sequence records (low-id vs part roots,
id 0, bad magic and bad version continuing, zero roots,
notify order a→b→c with the store first), and by corpus: the
recorded decision log matches an oracle built on
`tools/dpc_tool.py`'s parse for all 96 shipped model files
(37 loose + 59 in `units.ff`), including which roots took the
part path. Live: installs; unit setup is gameplay-gated.

## 22. `environment_dpc_setup` — `0x4209A0`

**Original:** the environment counterpart of entry 21. Four
subsystem resets (`0x431DEC`/`0x431C58`/`0x416E70`/`0x41D6E0`),
the loaded environment from `0x4DD428` into the globals at
`0x64752C`/`0x647530`, the header shift published, then — only
when the EAX argument passes a signed comparison against
`0x33847421` and header field +0x1C is nonzero — that field
relocated and handed to `0x4DFA10`. Roots then follow entry
21's pattern with three differences: the texture slot is
always 0, parts also get field +0xF4 = `0xFFF06000`, and the
walk keeps the shared `0x420B00` callback (the per-id dispatch,
still original).

**Replacement:** `src/hook/model.c`; the resets, loader and
extra setup are ops bound to the originals, everything else
reuses entries 19–21.

**Tested:** offline op-sequence records for both argument
classes (extra pointer null vs relocated, zero-field), the
stored globals and the part field. The per-root decisions are
the same code path the entry-21 corpus covered over all 96
shipped model files. Live: installs; environment load is
gameplay-gated.

## 23. The environment walk callback — `0x420B00`

**Original:** the per-id dispatch entries 19, 21 and 22 walk
with. After the `0x490388` gate (nonzero skips the node) it is a
binary-search over the special id into 139 arms above ~45 game
callees: structure-part chains, single-immediate trampolines
into the sound/trigger/spawn families (`0x437D1C`, `0x431C78`,
`0x448BC0`, `0x433AC0`, `0x431DA0`/`0x431DD8`, `0x431D58`),
sound-lookup-fed spawns (`0x4B6A28` into `0x42671C`/`0x42693C`),
and a few stateful arms (the `0x647528` one-shot at id 1, the
byte set after `0x455578` at id 0xAF0, the slot loops at ids
0x6C/0x6E). Most ids reach only compares and a return.

**Replacement:** `src/hook/envcb.c`. The dispatch is a range
table extracted by simulating the original's compares over all
65536 ids (the generator scripts are scratch, the table is
source), and every arm transcribes its call sites in register
terms through one injected call op; the proxy trampolines each
callee by address with its true `__watcall` arity. The
simulation mis-attributed one fallthrough arm (id 0xFA1's
word-conditional spawn at `0x421805`) in its first pass — an
offline test caught it against the disassembly and the
extractor was fixed for shared-compare double branches;
fallthrough arms were then spot-checked by hand.

**Tested:** offline over a recording call op — the gate, the
id-1 one-shot, part chains with their field writes, trampoline
families, the `0x431DA0` byte write, plain and sound-fed spawns
including the sign-extended lookup result, the `0xFA1`
word-conditional spawn and no-op ids. `test_envcb.c` checks
the node pointer and distinct ids 6000, 6010 and 6020. At
`0x4215A6` the 6010 branch enters `0x421454` directly, so
`0x4726D8` receives 6010 in EAX. Entering at `0x42144F`
instead overwrote it with 6000. Only 6010 reaches `0x44272E`
to fill the 42 icon descriptors at HUD +0x194C.

## 24. The structure-part pool — `0x4CC988`, `0x4CC850`, `0x4CC83C`, `0x4CC9D0`, `0x4CCA30`, `0x435970`, `0x4843DC`

**Originals:** the pool entries 21–23 allocate through. 196
records of 372 bytes at `0xF90024` counted at `0xFA1CF4`
(`part_alloc` returns NULL at capacity), each initialized by
`part_init` with two copies of the 12-dword template at
`0x52CED0`, a long zero list that overwrites parts of both
copies (including the first copy's tail at +0xE0), ones at
+0x10/+0xC, the list global from `0xF90018` at +0x14, and the
`0x4EE354(0)` render-state slot at +8. Then `part_link_head`
pushes onto the list at `0xF90014` through +0x164,
`part_set_node` stores the node at +0x160, the `0x4CCA30`
setter stores a zero-extended byte at +0xC, `part_register`
appends to the unit list at `0x64AC38` counted in the high word
of the dword at `0x64AC32` (and clears +0xC through that
setter), and `part_table_add` appends node pointers to
g_structureParts (`0xA0387C`, byte count at `0xA038FC` read
sign-extended, cap 32).

**Replacement:** `src/hook/parts.c`, all globals arriving
through `ow_part_state`. Entry 21/22's part ops and entry 23's
internal part calls now route to these cores; each helper is
also hooked for its other callers. All replacement-only (they
mutate shared pools and lists).

**Tested:** offline over a fake pool — stride and the 196 cap,
the init field map including which template words the zero
list overwrites (two early test expectations died against the
disassembly here, in the harness), head linking order, the
byte-only field-C setter, high-word unit counting, and the
32-entry table cap. Live: all seven hooks install and the
game stays healthy; allocations themselves are unit-setup
traffic and remain gameplay-gated.

## 25. The mission file plumbing — `0x482810`, `0x48288C`, `0x48289C`, `0x48B378`, `0x48B3D8`…

**Originals:** `mission_alloc_buffer`/`mission_free_buffer`
(malloc/free of the 0x5DC0-byte .mis buffer through
`g_missionFile`; the free leaves the slot dangling),
`mission_read_file` (builds `MISN\`/`NETMISN\` + name + ".mis"
in a stack buffer, reads it whole with entry 15's reader at
flags 1/1/1, stores the size at `0x9FF61C`, returns the size
with its low byte replaced by `size >= 1` — a `setge al`
artifact transcribed exactly), the six path builders after
`mission_load_world` (fixed output buffers, `MISN\` vs
`NETMISN\` by `net_game_active`), and `mission_load_world`
itself, which despite the name only manages the MPGDI world
handle at `0xF8472C`: create on arg 0, teardown-and-rebuild on
arg 1, just the context fetch otherwise.

**Replacement:** `src/hook/mission.c`; malloc/free, the net
query and the four MPGDI imports are ops, paths are built by
concatenation (byte-identical output, no sprintf). All ten
entry points are hooked and replacement-only.

**Tested:** offline op-sequence records (path formation solo
and net, the return-value low byte at sizes 0/256/4321, world
create/rebuild/other-arg call order incl. the mid-teardown
handle clear). Live: installs; the startup `outwars.mlt` probe
of entry 15 now runs through this batch's reader chain into
entry 18's open core, still correctly answering 0. Mission
loads proper are gameplay-gated; `mission_load` /
`mission_load_entities` (the .mis parsers) remain.

## 26. `mission_load` — `0x482C30`

**Original:** the header + environment half of the .mis parser
(the body half is `mission_load_entities`). After
`mission_reset_state` it reads the version string —
"Mission Builder v1.8" or v1.9, anything else loads string
0x6E8C, shows it with MessageBoxExA and returns 0 — then the
Builder's Multi-Player, Unit Stats and General pages and the
Atmosphere/Map pages into their globals (`0xA01988`…), with the
file-name fields' extensions stripped at the last dot. The time
limit is scaled by 1,000,000 when nonzero (and a flag byte set),
the mission-start global becomes `(value byte == 2)`, and the
v1.9-only extra map files and map-Z table follow. The four
caller outputs ride the registers: squadmates to EAX, suit to
EDX, weapons to EBX, climate to ECX.

**Replacement:** `src/hook/mission.c`, reading from the loaded
bytes with every global destination in an explicit struct
(the atmosphere block is taken as the A031C4-based field area
it lands in). Two documented non-reproductions: the 5 garbage
bytes the original copies after game_options (a spilled-byte
struct read — only the byte is stored here), and the file is
read with the same none-of-it-bounds-checked trust as the
original. The string load and message box are ops.

**Tested:** offline over synthetic v1.8/v1.9 and bad-version
files, and by corpus: every header/environment field the dump
prints matches `tools/mis_tool.py`'s independent decode on all
76 shipped `.mis` files. Live: installs; the load itself is
gameplay/menu-gated. `mission_load_entities` (triggers,
actions, nav points, objects, units, pickups) is the remaining
parser half.

## 27. `mission_load_entities` — `0x483258`, `unit_orders_parse` — `0x4829C8`

**Original:** the body half of the .mis parser. It re-reads the
header and environment `mission_load` already consumed (the
climate lands in its own global at `0x9FF758` instead of the ECX
output), then: five text lines at `0xA015DC` (0x81 apart); flag
and counter values (labels dropped); triggers as 0x14 records
(kind byte + 4 ints) and actions as 0x18 records (trigger index,
kind byte, 4 ints) with a running kind-6 tally; nav points scaled
by 32; objects — name stripped at the last dot into `0x9FF764`,
positions scaled by 32 at `0xA01864`, then per type: `0xAF1`
player_start is only recorded (position to `0xA03808`, flag byte
`0xA03875` = 1), `0xAFA`/`0xAFB` go to `ctf_flag_create` (index
0/1), `0xAF2` to `cyball_create`, everything else to
`object_create` — all with a zero angle-word triple (the game
converts the file angles to 12-bit words on the stack and then
does not use them here); units, created through `unit_create`
(squad-size byte in EBX solo, net byte in multiplayer; side and
formation as sign-extended low bytes on the stack; angle words in
the stack order {a1, a2, a0}; ammunition type last) with
`unit_orders_parse` packing each order to 0x10 bytes at unit
+0xA8 (target-kind switch: unit/model copy one param byte, point
lists copy a counted route; no orders installs a default hold);
a flags-0x20 unit is a player spawn (type forced to 100, spawn
record + side lists + `player_spawn_finalize`), the other flag
bits zero unit +0x40, record the unit index at `0xA03804`, and
call the invulnerable/unarmed/third side-ops with the `.mis`
index; pickups through `pickup_create` (ranges in EBX/ECX, its
sign bit becoming the hidden flag); and an unconditional tail
zeroing the objective dwords at `0xA0319C` and writing
`{9, 0, 1, unit-count}` at `0xA026DC`. Create failure on the solo
path skips the unit's orders without consuming them in the
original (desyncing its cursor); per docs/handoff.md the
replacement always consumes the orders block instead, landing
them in the scratch block — a deliberate divergence.

**Replacement:** `src/hook/mission.c` (`ow_mission_load_entities`,
`ow_unit_orders_parse`), globals in `ow_entities_globals`, the six
game calls (`unit_get`, `unit_create`, side-ops, the three object
spawns, `pickup_create`, finalize) as ops; orders also hooked
standalone at `0x4829C8`. The name copy into the unit is capped
at 31 chars through an explicit `name[31] = 0`. The player path
also consumes orders into scratch on a failed create, keeping
the stream aligned and avoiding a lookup of unit -1.

**Tested:** offline synthetic bodies covering solo and player-
spawn units, a player_start object, order kinds 0 and 3, and the
pickup ranges; and by corpus: the dump's counts, creates,
pickups, kind-6 tally and first records of every table match
`tools/mis_tool.py`'s independent decode on all shipped `.mis`
files (876 units, 1252 orders). The failure fixtures cover both
creation paths and check that pickups remain aligned. See the
[interactive check](phase2-batch-log.md#interactive-single-player-check)
for a normal launch of `ia01`.

## 28. `mission_start` — `0x48B728`

**Original:** the launch sequence, a pure orchestrator of about
fifty calls (ends `0x48BA40`, no direct in-binary callers). Seven
reset calls and a startup-callback store (`0x4CCAF8` ←
`0x44425C`); the file chain `mission_alloc_buffer`,
`mission_read_file(setup+0x40, net ? 1 : 0)`,
`mission_load_entities`, `mission_free_buffer`; fog from the
world struct at `0x9FF620` (`world_get`): the three floats at
+0x3BB4/B8/BC clamped to 1.0 by signed bit compare, enabled and
colour bytes at +0x3BAA.., range from the int at +0x3BB0, and
factors by an x87 chain amounting to `((2*fb)/fa)/fc, fb, fa`;
the detail-level switch on `setup+0x60`; `ddraw_init` and the
display +0x6C store, `settings_load`, `mission_load_assets`
(empty-string EDX), `units_load` (EAX 0), `g_world = 0x64B5FC`,
ramp-count clear, `STRUCTS\<env>.RPC` / `.GPC` sprintfs into
`0xA04120`/`0xA040A0` and `world_load_ramps`; the environment
name remapped oasis05→oasis04 / oasis04→oasis07 for the sound
calls (state at `[0xA045A4]`, words from world+0x3BD4/6, the byte
at world+0x30B4 copied to `0xF8C2D0`), `mission_run`'s
return byte to `setup+0x5D`; then a second display pass
(`ddraw_init` with ECX 0x10, `display_set_mode` 640×480×16) and
the network field written 3, then 1, each time followed by
`net_session_update` on `g_net`.

**Replacement:** `src/hook/mission.c` (`ow_mission_start`), ops
in two tiers: named ops for the file chain, fog, assets, units,
ramps and load-text, and `call0`/`call_regs` by VA for the reset,
detail, display, sound and network calls, forwarding the exact
register values the original carries across call sites (including
the leftover RPC-buffer EBX into the first `0x4B3544` and the
sound word EBX into the second `ddraw_init`). The two sprintfs
are strcpy/strcat, as elsewhere. `world_get` is folded into the
globals struct (it returns a constant).

**Tested:** offline with logging fakes: the full 46-step call
sequence with arguments, the float clamp write-back, both ramp
paths, the oasis05→oasis04 remap reaching the sound load, and
the setup/world byte stores. Live: installs; the function runs
only on an actual mission launch, which is gameplay-gated.

## 29. `trigger_match` — `0x485B98`, `trigger_fire` — `0x485B20`, `action_run` — `0x484F30`

**Original:** the mission script engine's consuming half.
`trigger_match` compares a stored trigger against an event
packet of the same layout: kinds must match (kind > 6 always
matches), then per kind — ranged event tests on the b/c fields
(event codes 1–3 return 2 for strict-less, 1 for equal; other
codes compare equal), the counter test selected by the trigger's
own b (8 ==, 9 event < trigger, 10 event > trigger), time
triggers (d == 1 means spent, c == 1 is the countdown equality,
otherwise `b + 60a` reached in the same minute), and the
percentage kind (`event a <= trigger a`). `trigger_fire` runs
every action pointing at the trigger, starts its queued orders
(`orders_on_trigger`), and marks time triggers spent.
`action_run` dispatches on the stored kind byte: multi-media
(voice clips, the 19-entry effects table — nuke/bombs latches,
sound events, lightning and force-field state writes, take-mines
and jet field clears on player 0's record, positional sounds
through the `0xFA265C` id slot — or text, from the mission text
lines or resource strings 29990+p0, with `%<byte>` substitution
from the dword table at `0xA0197C`); model actions are ignored;
unit commands go to the activate/kill/flag/item/join helpers by
`.mis` index (activate compares against the striker byte at
`0xA03804` first); flag and counter changes apply, build an
event packet (codes 6 = set, 7 = clear; counters code 8 with the
new value), rescan all triggers and fire matches inline, so
scripts cascade synchronously; switch actions walk the
structure-part table by id/instance; end-mission latches at
`0xA03AB8` with network win/lose voice and banner branches and
queues the outcome (4/5) through `0x47AC6C`, the failed and
bonus forms rewriting their own kind byte to 8; countdowns write
`(minutes*60 + seconds) * 1000000` to the time-limit globals the
loader set up.

**Replacement:** `src/hook/mission.c` (`ow_trigger_match`,
`ow_trigger_fire`, `ow_action_run`, all three hooked), one
`0xA03800`-based state block in the globals for the effect,
switch-table and end-mission fields, the cascade as direct
recursion, `player_record` folded into a base pointer (it is
`0x72365C + index*0x48E4`), and the `%s%ld%s` text format built
by hand. Documented divergences: for a flag action whose op is
neither set nor clear the original broadcasts a packet whose
code field is uninitialised stack; the replacement sends 0.
`hud_broadcast_text`'s EDX is forwarded as observed at each call site
(0x25 on the text paths, where the original passes the strrchr
argument through; 0 where the original passes CRT-clobbered
register state).

**Tested:** offline: the match matrix across kinds (ranged
2/1/0, counter tests, spent/reached time, percentage), a
flag→counter cascade and a counter→voice cascade through
`trigger_fire`, countdown arithmetic, the nuke-flag and
sound-event effects, `%` substitution, the switch write, bonus
self-disable, and the solo completed-mission sequence. Live:
installs; firing is gameplay-gated. `triggers_update`
(`0x4843FC`), the per-frame evaluator that feeds this engine, is
next.

## 30. `triggers_update` — `0x4843FC`

**Original:** the per-frame mission update. While the objective
block's running byte (`0xA031A4`, set by the loader tail) is
nonzero it only refreshes the last-timestamp and returns.
Otherwise it advances the objective clock (`0x4CC318` deltas
clamped at zero into `0xA0319C`, elapsed seconds in `+0xC`), then
runs the timed effects that `action_run`'s effects arm: the nuke
(`0xA03910` — creates its handle through `0x4E7020`, tracks the
player through `0x4E71DC`/`0x4E723C` with a piecewise level,
damages via the player vtable slot +8 past 0x78 and queues
mission-failed between 0x78 and 0xF0, spark particles and sounds
from the CRT rand stream), bombs (`0xA039AC`, up to three
rand-scattered explosions, disarming past 0xB4), lightning and
force fields over four shared slots (timers at `0xA03BC0`, bolt
geometry at `0xA03BD0` stride 0x44, live flags at `0xA03CE0`
stride 0xEC, slot cycle at `0xA04090`; respawns pick point pairs
from the const tables at `0x5299FC` / `0x529A74` — force fields
gated on the first `0x529A9C` height within 100 above the
player's z/32 whose counter is below 2, with the 0x99 positional
sound while any slot is live), and comets (`0x486F60` at 1-in-16
per frame). It finishes with the mission countdown (display
through `0x437420`, expiry clearing the flag and broadcasting
the `{5,0,0,1,0}` packet) and, on each elapsed-second change, a
`{5, minutes, seconds}` broadcast — both through the same
scan/match/fire loop the flag and counter actions inline.

**Replacement:** `src/hook/mission.c` (`ow_triggers_update`)
over the batch-29 globals (extended with the objective block,
current-player index, the three const tables and the sound
position source), `time_now` / `frame_dt` / `rand15` /
`player_vcall8` ops around the shared `call0`/`call_regs` tier
(the adapter's regs call carries five stack slots for the bolt
spawn and nuke create). `player_record` is again folded into a
base pointer. One documented divergence: if no force-field
height is picked, the original still uses its stale saved-EBP
value as the sound/respawn height; the replacement uses 0 (the
respawn itself only happens on a successful pick in both).

**Tested:** offline with scripted clock/rand fakes: the gated
path, clock advance and the per-second broadcast firing a time
trigger (which it then marks spent), countdown display and
expiry firing a countdown trigger, the nuke handle creation and
timer advance, a lightning respawn (point-table picks, slot
timer and cycle), and the comet gate. Live: installs; the update
only runs in-mission, which is gameplay-gated. With this, the
whole mission load-and-script chain from `mission_start`
through the trigger engine is replaced.

## 31. Unit order/flag helpers — `0x4117F0`, `0x41427C`, `0x414620`, `0x4146A0`, `0x4146F4`, `0x414774`

**Original:** the helpers the action engine drives.
`unit_get` is `0x530014 + index*0xE8` over the live unit array
(count at `0x530010`; `.mis` index byte at +0x20, squad size as
the byte at +0x39 and first member as the word at +0x3C, orders
at +0xA8 in the loader's packed form). `orders_on_trigger`
scans each unit's orders from the last for the fired trigger;
the first match — unless it is already the current order
(byte +0xA7) — zeroes the order timers (+0x98/+0xA0), becomes
current, and wakes the squad through the bounds-checked table
at `0x71B878` (`0x453450`: byte +0x46 clear, +0x169 set). The
flag setters find the last live unit with the given `.mis` index
and write through that table to its whole squad: invulnerable
byte +0x44, unarmed +0x45 (value in DL); the wounded variant
thirds the words at +0x20/+0x22. `unit_join_player` sets
`0xA04650` = 4 and byte +0xA5 on every match.

**Replacement:** `src/hook/mission.c` (`ow_unit_get`,
`ow_live_unit_at` folding `0x453450`, `ow_orders_on_trigger`,
`ow_unit_set_invulnerable`, `ow_unit_set_unarmed`,
`ow_unit_set_wounded`, `ow_unit_join_player`; all hooked), pure
table walks over the batch-31 globals with no ops. Loose ends
in this cluster — `unit_activate`, `unit_kill`,
`unit_give_item` — are deferred to the next batch.

**Tested:** offline over a fake live array: stride and bounds,
last-match-wins order start with squad wake bytes, the
already-current no-op, last-index-match squad scoping for the
flag bytes, the wounded thirding on both words, and the join
flag. Live: installs; unit actions are gameplay-gated.

## 32. `unit_activate` — `0x4143E0`, `unit_kill` — `0x414364`, `unit_give_item` — `0x474830`, `unit_release_link` — `0x453490`, `unit_spawn_pos` — `0x413E50`

**Original:** the heavier unit commands behind action kind 2.
Activate marks the unit live (+0x40), and when the +0x3F byte is
set first releases its parent unit (index byte +0x30): each of
the parent's squad goes through `unit_release_link` (clear the
link target's +0xC, then the member's +4/+8/+0x10) and its
slot-owner bytes at `0x533AD4` are freed to 0xFF, the parent's
+0x3F clears and its word +0x42 becomes 0x5A. It then resets the
unit's current order and timers, wakes the squad, refreshes the
stored position, and spawns every member: `0x452244` model
setup, the vtable +0x34 call, a formation position from
`unit_spawn_pos` (distance by parent model id — 0x3C0, or 0x640
for models 0x410/0x424, 0x1900 for 0x4B0/0x514/0x1394/0x13A4 —
through `0x4335E4` on the facing byte, plus the parent's
position), the two link words when linked, a kind-0x15 particle
and the 0x61 positional sound. Kill calls the vtable +0x30 slot
on each squad member whose word +0x20 is still positive. Give
item ignores its unit argument entirely and grants the item
(16-bit) through `0x473B9C` to every active player record.

**Replacement:** `src/hook/mission.c` (`ow_unit_activate`,
`ow_unit_kill`, `ow_unit_give_item`, `ow_unit_release_link`,
`ow_unit_spawn_pos`; all hooked), the two vtable calls and the
model/formation/particle/sound calls as ops, the link setters
folded in. The formation out-vector starts zeroed here; the
original passes uninitialised stack into `0x4335E4` (which the
callee's writes are observed to cover in the paths used).

**Tested:** offline: parent release (link clear, slot-owner
freeing, parent flag/word), order/position reset, both spawn
iterations with the formation fake (distances, offsets, sound
id), kill skipping dead members, and give-item hitting only
active players. Live: installs; unit commands are
gameplay-gated.

## 33. `player_give_item` — `0x473B9C`

**Original:** the inventory grant behind `unit_give_item`
(which, as noted in entry 32, ignores its unit argument and
grants to every active player). Item ids compare as unsigned
16-bit: `0xA28` health — refused at full, otherwise current
plus half the maximum clamped (words at record +0x20/+0x22);
`0xA32` the same shape for armor (+0x4604/+0x4606, negative
current first zeroed); `0xA46`/`0xA50` write the timed fields
+0x4620 = 0x1C20 / +0x4624 = 0x2A30; weapons `0x9C4`, `0x9CE`,
`0x9D8`, `0x9E2`, `0x9EC`, `0x9F6` gate on `0x4739F8`; everything
else refuses. Grants announce through `0x4740E4` with one of
the eight buffers at `0x74807C`.. and, for the local player
(record dword +0 == 0), play positional sounds at record
+0x298 (health plays 0x65-or-0x5E by the byte at +0x46, then
0x63; both restore the +0x44 byte into the `0xFA2660` slot).
Health and armor also refresh the HUD through `0x441754`
(fields at record +0x56C).

**Replacement:** `src/hook/mission.c` (`ow_player_give_item`,
hooked; `ow_unit_give_item` now calls it directly), the weapon
gate, announce and HUD calls by VA through the unit ops. The
announce ECX carries the local flag in the byte the original
overwrites (CH for health, CL for armor; the record pointer on
the paths where the original leaves the player-walk register
standing).

**Tested:** offline: full-health refusal, heal and clamp, the
remote (silent) armor path, weapon gate closed/open, unknown
ids, and the 0xA50 field. Live: installs; pickups are
gameplay-gated.

## 34. `units_load` — `0x48C6A8`

**Original:** the asset load `mission_start` runs after the
entity parse. The environment model's `.tpc` (name from the
world struct, or the EDX argument when AL is set, extension
swapped in place; `STRUCTS\` prefix unless AL) is read at the
`0xB8472C` cursor and fed to `tpc_load` (append 0), its `.dpc`
read at `0xA0472C`. The result of `0x47ADC0` goes to `0x4F31E8`
in EAX with EDX = 4096. At `0x48C864` the setup for `0x4E1444`
passes six stack words (callee returns with `ret 0x18`). Next come `0x4E13A0` and
`environment_dpc_setup` on the texture result. Every model
file (world +0x13C/+0x144) then every unit file (+0x140/+0xAA4,
after `0x4CD344` opens `units.ff` with EDX = filename and EBX = 1 on a stack archive that becomes current)
repeats the pattern: probe (`0x4CE674`), read `.tpc`,
`tpc_load` with a rising append counter, read `.dpc`,
`model_dpc_setup`; both cursors advance by the read sizes and
the current-data pointer at `0x12B3970` tracks the `.dpc` end.
Finally the current archive clears, the scratch archive closes,
and the four name fields at world +0x3BD8 (stride 0x12C) are
registered as `MISN\<name>` through `0x450E78`/`0x450DB8`
(fields from world +0x4088..) or cleared through `0x450E28`
when empty, `textures_fit_memory` runs, and the scratch
archive closes for good.

**Replacement:** `src/hook/mission.c` (`ow_units_load`),
probe/read/tpc as ops bound to the already-replaced
`file_read_into` and `tpc_load` adapters, the rest by VA through
the stack-capable regs call; the current-data setter
(`0x4DD420`) folds into the globals. Name buffers are larger
than the original's stack slots (divergence only for names the
shipped files never approach).

**Tested:** offline over a fake world (one model, one unit,
one set campaign field): the full call sequence with paths,
append counters, cursor arithmetic, and the tail registration
(field values from +0x4088..) with the other three slots
cleared. Live: installs; the load runs on mission launch,
which is gameplay-gated.

## 35. Fog setters — `0x4E7DB4`, `0x4E7DF0`, `0x4E7E84`, `0x4E7EA0`, `0x4E7EA8`, `0x4E7F2C`

**Original:** the fog state `mission_start` drives. Colour
bytes land at `0x52D2A8` with the packed dword at `0x52D2AC`
(the two getters read them back); the range float is remembered
at `0x1353048`; the factors call stores `(x+y+z) * 1/6` (float
constant at `0x524AA6`) as the mean at `0x52D2B4` that the range
paths divide by when it is positive. Each setter stores state,
then booleanises the render-mode query (`0x4F0A24`): zero runs
only the software sink (`0x4F9974`, `0x4F9A60`, `0x4F9984` with
the `0x4CDF84` round-to-nearest of the float, `0x4F9A90`);
nonzero runs the software sink and the Direct3D update on the
display device (`0x4F0CE8`, `0x4F0D0C`, `0x4F0CB4`) — with the
mode queried two or three times per call, as written.

**Replacement:** `src/hook/world.c` (`ow_fog_set_enabled`,
`ow_fog_set_colour`, `ow_fog_get_colour`,
`ow_fog_get_colour_dword`, `ow_fog_set_range`,
`ow_fog_set_factors`; all hooked), mode and sink calls as ops,
the mean computed in double (the original's x87 chain rounds
once at the float store; results can differ by an ulp on
pathological factor triples).

**Tested:** offline in both modes: stored state and packed
colour, the software-only sequence, the Direct3D sequence with
the mean division, and round-half-to-even at 2.5/3.5. Live:
installs; fog applies on mission load, which is
gameplay-gated.

## 36. Settings — `0x46D580`, `0x46D6B8`, `0x46D7A8`, `0x46D844`, `0x46D8D8`

**Original:** `settings_load` opens the registry key (returning
1 when it will not open), reads Delta Side, Detail Level,
Resolution Index (default mode-count−1) and Fog Enabled
(default 1) into `0x7207E4`.., clamps the resolution against a
fresh mode count, selects it (`0x4EED0C`), runs `0x4E11B0` with
the delta side, dispatches the stored detail value (2 →
level 0, 1 → level 1, 0 → level 2), and gates fog on the world
fog byte AND Fog Enabled. `settings_save` first refreshes Delta
Side from the mode table (`0x4E1194`, index 0), then writes the
12-byte Menu Options blob over the three settings dwords and
each value by name (Resolution Index from the display struct's
first dword). Each detail level stores its own value back,
pushes three render flags, the LOD divisor (2248, or 4095 at
full), two more flags and the far value (5000/7500/10000), then
sets fog range and clip range from the world fields scaled by
0.5 / 0.75 / 1.

**Replacement:** `src/hook/world.c` (`ow_settings_load`,
`ow_settings_save`, `ow_detail_level_0/1/2`; all hooked), the
registry helpers and render calls as ops, the detail levels as
one parameterised body, fog through the batch-35 cores. Value
names are passed as literals (the helpers only read them).

**Tested:** offline with a fake registry: defaults on failed
reads, the resolution clamp against the fake mode count, the
full load sequence for detail 1 (flags, LOD, far bits, 0.75
fog/clip scaling), the save sequence including the mode-table
refresh of Delta Side, and the open-failure return. Live:
installs; settings run on the shell/options path (the startup
probe is the file layer only).

## 37. `pickup_create` — `0x46DDA8`, `countdown_display` — `0x437420`, `mission_reset_state` — `0x482B54`

**Original:** three small state writers. Pickups append
148-byte records at `0x721158` under the word count at
`0x7210D0` (capped at 64): the scaled position, |visible| << 5
with the range's sign kept as the hidden byte at +0x91,
|collision| << 5, the item id, a category pointer
(`0x7210D6 + category*8`, categories 0–5 for items
0x9C4/0x9CE/0x9D8/0x9E2/0xA28/0xA32 and 6 for everything else),
a live byte and the pre-increment sequence byte.
`countdown_display` stores minutes, seconds and a visible flag
at `0x657164`. `mission_reset_state` clears the player and
side counts, the byte run at `0xA026A1`/`0xA026BA..`, the
kind-6 tally, the effect latches and timers (releasing the
nuke handle through `0x4E71CC`), marks the striker byte 0xFF
and the unit count word 0xFFFF, and zeroes the four param
dwords of all 50 trigger records (kinds stay).

**Replacement:** `src/hook/mission.c` (`ow_pickup_create`,
`ow_countdown_display`, `ow_mission_reset_state`; all hooked),
pure record/state writes with the nuke release as the only op
call; the reset takes the entities globals plus the two base
blocks explicitly.

**Tested:** offline: record layout (hidden sign, category
pointer, sequence, the 64 cap), the countdown triple, and the
reset sweep including the release call and trigger param
zeroing. Live: installs; all three are gameplay-gated.

## 38. `heightfield_cell_ray_test` — `0x4CB48C`

The scratch block at `0xF8FF94` holds two segment endpoints at
+0x2C and +0x38. For each present triangle, the game evaluates its
plane at **both** endpoints. Each value is the dot product with
the three signed normal words plus 4096 times the signed height
at cell +0x10 or +0x12. The first value A is saved at +0. A < 0
or B ≥ 0 misses. Otherwise t = A/(A−B). Only the interpolation
of u and v uses the deltas at +0x44 and +0x48.

`ow_heightfield_cell_ray_test` in `src/hook/heightfield.c` rounds
the interpolated coordinates to nearest even, checks bounds and
tests the shifted diagonal (grid +0x19/+0x1B, triangle flag bit 1
reverses u). On each layer, try the second triangle if the first
is absent or misses. Grid +0x1C bit 0 enables the second layer
at cell +0x14. Its hit wins on equal or smaller t. The game stores
t and the triangle pointer at ray +0x18 and +0x1C.

`test_heightfield.c` checks a sloped plane, B = 0, both diagonal
sides, the second layer and the recorded t and pointer. With
the original traversal, the old C code disagreed on 5,454 of the
first 10,000 comparisons. The corrected code matched on the
first 100,000 in each [native run with the full set of
replacements](phase2-batch-log.md#native-windows-mission-check).
`dinput_proxy.c` compares the return value and all three outputs.

## 39. `hierarchy_raycast` at `0x4C8FD0`

The segment starts at EBX and ends at ECX. The copy at `0x4C90C0`,
subtraction at `0x4C910F` and final addition at `0x4C9432` fix the
direction. EAX filters sibling instances. The three stack arguments
control sibling search and stopping on contact, then supply the node.
The game returns the result block at `0xF8D360`.

Unless the current node at `0xF90018` matches, both points are
transformed by the matrix at +0xB4 after subtracting the origin at
+0xEC. The squared length wraps at 32 bits. The call to `0x4CDF84`
at `0x4C9175` truncates the square root for the 4.12 direction.
The length goes to `0xF8F948`.

The initial push at `0x4C9276` calls `ray_queue_push` (`0x4C6990`)
and supplies scale in the final stack
slot (+0x28 in the entry). The stack of 0x30-byte entries starts
at `0xF8D394`. The pop helper (`0x4C6A1C`) decrements depth
before selecting an entry and stops at -1. Both queue operations are
folded into the C walk. The pop at `0x4C927B` branches directly to dispatch
at `0x4CADDB`. The old port popped twice, skipped the root and
lost the starting platform. The repaired walk in
[heightfield.c](../src/hook/heightfield.c) follows the jump table
at `0x4C8F90` and supports these paths.

- Types 1 to 5, 9, 11 and 12 test or select children, translate,
  transform or rescale their segment and carry ID and part fields.
  The type 5 matrix stack starts at `0xF8F954` (`0x4CA0AE`).
- Type 8 (`0x4C9466`) tests a box. The pointer stored at
  `0x4C955A` is the popped queue entry. The last entering plane
  determines the face. The normal unwinds through the matrix stack.
  The contact distance uses FISTP at `0x4C9AE0`.
- Type 15 (`0x4CA511`) reads the grid pointer at record +4.
  The traversal visits cells and their perpendicular neighbors
  using clipped integer coordinates. The cell test at `0x4CB48C`
  uses the original segment in the scratch block at `0xF8FF94`.
  A hit negates the transformed normal and truncates the new distance
  (`0x4CAD32`). The child list belongs to the node (+0xC).
- The optional sibling walk (`0x4C92AA`) uses `0xF90014`. The
  sphere test (`0x4C85DC`) and clip helper (`0x4CBAFC`) now use
  the batch 143 replacements. The C code avoids dereferencing an exhausted sibling
  cursor, indexing a cell outside the grid or using more than six box
  planes. These guards do not establish parity for malformed inputs.

[Tests](../src/hook/test_heightfield.c) exercise root and child
order, translation, scaling, matrix slots, plane splitters, siblings,
box hits and a rectangular two-layer grid. Twenty new assertions failed
against the old walk (`careRayRed`). See the [native comparison](phase2-batch-log.md#hierarchy-walk-verification)
for original-result checks and the independent replacement runs.

## 40. Object spawning — `0x42244C`, `0x422754`, `0x422CFC`

**Original:** `object_create` appends to the 12-byte record
table at `0x647578` under the count at `0x6476F8` (full at
0x20 returns -1): `part_alloc`, `part_link_head`, the type
dword, node +0xC zeroed, the scaled position at node +0xEC,
angle words at +0xE4 through `angles_to_matrix`, the record's
third dword cleared, and the old count returned. The three
phases re-read the node pointer from the record each time.
`ctf_flag_create` stashes position and angles per team
(`0x6476FC`, `0x647714`), spawns 0xAFA/0xAFB the same way
(blue writes its index — zero — to node +0xC through ECX, red
writes immediate 0), and records the slot at
`0x647724 + index*4`, including -1 when full; out-of-range
indices return the incoming EAX untouched. `cyball_create`
stashes at `0x64772C`, spawns 0xAF2, then always writes the
result to `0x647748` and 0xA to the three words at `0x647740`.

**Replacement:** `src/hook/model.c` (`ow_object_create`,
`ow_ctf_flag_create`, `ow_cyball_create` over a shared spawn
body; all hooked), the parts calls bound to the batch-18
adapters, `angles_to_matrix` by VA. These were the last
`mission_load_entities` callees still on original code.

**Tested:** offline with a fake allocator: record layout,
position/angle stores, flag stash and slot, cyball tail
writes, and the full-table -1. Live: installs; spawning is
gameplay-gated.

## 41. `blow_tower` — `0x427B88`, `destroy_all_structures` — `0x427FF8`

**Original:** the two remaining action-effect entries.
`blow_tower` seeds the burst state at `0x647904` (0, 0, 0x60)
and the word at `0x6482B0`, bursts at the tower position
`0x648390` through `0x431E0C` and a kind 2/3 particle chosen
by a rand bit, network-sends when a game is active, writes
-30 to the `0x46E4C0` object's +0x394 field, and plays sound
0x69. `destroy_all_structures` runs `0x4260E4` over the
`[0x64791C]` records at `0x647920` (stride 0x2C), then sets
byte +7 on each of the `[0x64839C]` pointers at `0x6483A0`
(the count is stored back unchanged).

**Replacement:** `src/hook/mission.c` (`ow_blow_tower`,
`ow_destroy_all_structures`; hooked), burst/sound/destroy
calls by VA with the rand and net queries as ops.

**Tested:** offline with logging fakes: the seeded state and
word, the full blow sequence with an odd rand bit (kind 2),
the field drop and sound, the per-record destroy calls and
flag bytes. Live: installs; effects are gameplay-gated.

## 42. `unit_create` — `0x412CC0`

**Original:** fills the next live unit record (0x530014,
stride 0xE8; -1 at 0x40 live units): type dword, mission index
and slot bytes, the class byte at +0x38 from a 36-entry
type-id table in the entry compare chain, squad size clamped
to 1..5, side/formation bytes, a rand word at +0xE0, the
position duplicated at +0x24/+0x48 and angle words at +0x60
through `angles_to_matrix`. Types ≤ 0 skip to the epilogue and
fail there. Player members index the jump table at `0x412C98`
with `(entry[1]&1) + 2*(i8)entry[2]` using entries at
`0xA04634 + (member+1)*0x1C`. The unsigned check at
`0x413533` maps out-of-range indices to type 0x64. Formation
offsets start at 1 for player members and 0 for others.

At `0x41356A` through `0x41359F`, `0x452CAC` gets the type
in EAX, signed side in EDX, parent index in EBX, position
pointer in ECX and a pointer to three copied 16-bit angles
on the stack. Its first return value supplies the word at
unit +0x3C. Passing parent zero on the stack instead caused
a null read at `0x452D15` on the first unit in `ia01`.
The live object's vtable call at `0x4135CD` takes the parent
in EDX and member in EBX. Player setup calls `0x412B84` and
jumps to the next member at `0x4135E7`. Other members use
the per-type setup with `0x453608` pairs from
the table extracted below, the `0x49F2E0` rand-choice
sequences for the eight marine types, and four ammo-indexed
variants (ebx 0x17/0x19/0x1A). The epilogue fails (clearing
+0x40, returning -1) when the type was nonpositive or the
first-member word is negative; otherwise it bumps the live
count, wakes the squad range, and returns the parent byte.

**Replacement:** `src/hook/mission.c` (`ow_unit_create`),
class and weapon tables extracted by emulating both compare
chains over all type ids (the extraction scripts and dumps
live with the session scratch). Documented divergences: the
weapon dispatch's ESI/ECX distinction collapses (both hold the
member's live record at that point), and the formation helper
is the already-replaced `ow_unit_spawn_pos`, now shared under
the create ops. The replacement rejects invalid member
indices before indexing the live table or calling through
a null pointer (see the -1 return at `0x452CCD`). If player
creation fails, the entity parser consumes orders into
scratch space without looking up unit -1. This guard does
not undo earlier members if a later member fails.

**Tests** in `test_mission.c` check two-member formations,
register and stack arguments, class, callback indices, the
player-only path and fallback, wake bytes, capacity and
failed creation. The [interactive check](phase2-batch-log.md#interactive-single-player-check)
starts with Single Mission in the original game.

## 43. `motion_load_system` at `0x415E59` (superseded)

Batch 134 replaced this early approximation with `motion_read_bvh` at the
actual entry, `0x415E54`. The following describes the earlier implementation.

**Original:** the BVH motion-system loader behind the file
readers scoped earlier. It initializes the token state
(`0x4CEE94`, source path at `0x5271F4`) and bails through the
`0x4CDE64` cleanup when the state flags' low bits are set;
walks the filename's dot extensions (`0x4CEEFB`) and takes
the fast path when the tail contains ".bvh"; otherwise scans
config lines (`0x4CF030` into a 0x1000 buffer): "Frames:"
reads the count and allocates the two tables (`0x4CF124`,
`0x4CF180`, stride-8 pointer table seeded from the running
word total), "Time:" reads a value and arms the word preload,
"CHANNELS" accumulates the channel total that bounds it. It
then opens the output (`0x4CF513`) and either registers each
frame by name (`0x4CF1B8` line reads, per-word `0x4CEFC4`
tokens, `0x4CF240` records, `0x4CDEEC` registration) when the
name matches one of the four `motion\bvh30hz\*stand*.prn`
paths, or writes interpolated records
(`0x4CF2C8`/`0x4CF2FC`) with per-frame channel values.

**Replacement:** `src/hook/motion.c` (`ow_motion_load_system`,
hooked), every parser/file helper by VA through one ops call,
keyword checks and the word arithmetic in the core. The
word-preload sub-loop's table writes are approximated (the
offsets it computes feed only the by-VA writers in this
build), and the cleanup token argument mirrors the state
struct.

**Tested:** offline with scripted helper fakes: the
Frames/CHANNELS/Time scan allocates both tables (first entry
points at the 8-stride buffer) and the write path runs for
both frames. Live: installs; motion loading is
gameplay/menu-gated from the shell.

## 44. `motion_read_named` — `0x415CD8`, skeleton binders — `0x414C20`, `0x414D1E`, `0x414D68`

**Original:** the named-motion reader opens the entry
(`ff_open_entry`), reads the count dword and, if
`19*count + cursor` (cursor at `0x64325C`) stays under
0x21340, reads 76*count bytes at `0x53985C + cursor*8`,
closes the slot, biases each record's key word by the double
1.013 at `0x520690` through the rounding helper, then stamps
shape-template records over the data at stride 8 (—which
overwrites every biased key, record stride being 8-aligned)
and writes the output tail (+0x168 count, +0x180 2*count-1,
+0x16C/+0x178 two, +0x17C one), returning 1. The binders map
the eight marine types (0x64\ldots0x1C2) to skeleton tables at
`0x5395FC` (stride 0x4C): `skeleton_table_for` (new at
`0x414D1E`) defaults to the first, `skeleton_bind` dispatches
on the word at record +2 into `0x415540`, and
`skeleton_bind_b` takes the type in EDX into `0x4157A4` and
clears record +0x130.

**Replacement:** `src/hook/motion.c` (`ow_motion_read_named`,
`ow_skeleton_table_for`, `ow_skeleton_bind`,
`ow_skeleton_bind_b`; all hooked), ff entry/read/close and
the two bind callees by VA.

**Tested:** offline with a scripted ff fake: the two-record
read with tail fields, the missing-entry refusal, bind
dispatch hit/miss, the table offsets, and bind_b's clear.
Live: installs; motion loads are gameplay-gated.

45. **`skeleton_add_node` (0x415540), `skeleton_clear`
    (0x41555C) and `actor_set_skeleton` (0x4157A4)** —
    replaced by OS-free cores in `motion.c`, confirmed by
    full disassembly. add_node stores the node at
    `table[word(node+0x34) - 1]` when its opcode byte is 5
    and always raises the table's +0x48 flag; the adjacent
    unnamed zeroing routine was mapped as `skeleton_clear`;
    `actor_set_skeleton` stores the addresses of all 18
    table entries in the actor's 0x10-stride slots and
    clears each +0xC. At 0x4157B7 it stores EDX itself.
    At 0x415A5D and 0x415A63 the game follows the slot
    to the entry and then to the current transform node.
    Copying the initial contents lost later bindings.
    `test_motion.c` now binds an empty table, adds the
    root later and checks both matrix and root writes.

46. **`motion_load` (0x414F30), `motion_set_start`
    (0x414E88), `motion_start` (0x4157C8) and
    `motion_advance` (0x41580C)** - replaced by OS-free
    cores in `motion.c`, from full disassembly. motion_load
    opens "motion.ff" in a stack archive
    (`ff_init`/`ff_open`, one slot) and reads the 30 motion
    slots at `0x533B0C` (stride 0x308): male record at +0
    from `g_motionNamesMale` (0x5278E0), female at +0x184
    from `g_motionNamesFemale` (0x527958), clearing both
    records' +0x17C loop bytes for slots 3, 10, 12 and
    15-29, then `ff_close`/`ff_close_wrap`. motion_start
    sets the actor's record (+0x134), divisor 8 (+0x13C)
    and time -abs(delay) (+0x138) and zeroes the 18 slot
    frames (+0xC stride 0x10); motion_set_start adds the
    `0x4CDC84(0x66, 0)` rising-edge counter at
    `0x533B04`/`0x533B08` (wrapped at 30) and, unless its
    first index byte is 30, starts
    `slots + (i8)first*0x308 + (i8)second*0x184` with the
    signed delay byte at `0x5277D0 + first`.
    motion_advance scales the period word and every
    channel's ticks by 8/divisor into the record, wraps
    (loop byte set) or clamps time at the scaled period,
    samples the root to actor+0x120 and the 18 channels
    through the replaced samplers, restores the record
    (each channel's +0xC back to its unscaled tick byte,
    as the original leaves it), and finally adds dt.

    **Errata (44):** scoping this batch re-read
    `motion_read_named` against its entry and found the
    #44 replacement diverged from the original in five
    ways its fake-ops test could not see: the game takes
    the archive in EAX, name in EDX and out record in EBX
    (the #44 thunk labelled EAX "name" and dropped EBX,
    so live callers would have read entries from a name
    pointer); it reads `count*152` bytes, not 76; it
    stamps `out+0x170 = 0x13` and `out+0x174 = pool` and
    advances the `0x64325C` cursor by `19*count` (the #44
    core never advanced it, so every named read would have
    overwritten the first pool block); the bias truncates
    toward zero (`float_round` is frndint with chop), not
    round-to-nearest-even; and the stamp pass writes the
    18 channel records into the OUT record (stride 0x14,
    pool pointers `dst + 8*(i+1)`), not over the pool
    data (so no biased key is overwritten, contra #44).
    The core, adapter and tests are corrected here - the
    tests now assert the register arguments, both read
    sizes, the close-entry slot, the cursor advance, the
    trunc bias on both signs, the channel stamps in the
    output, and the no-close bounds failure. #44's live
    note stands (installs; the read path is
    gameplay-gated), which is also why the broken
    registers never fired in the shell.

    **Tested:** the playback cases in `test_motion.c`
    cover start (both delay signs, slot clearing),
    set_start (record/delay addressing, arm/edge/held/
    wrap, the index-30 no-start), load (ff call sequence
    around 60 named reads, cursor 2280, loop-byte clears
    per slot) and advance (loop wrap to time 5 from 12+3
    at period 10, non-loop clamp, period/tick restoration
    including the +0xC quirk, root and channel outputs at
    frame 1). Live: all four hooks plus the corrected
    read hook install and the game stays at the shell for
    25s; motion loading itself is gameplay-gated, so no
    ff_open("motion.ff") fired during the run.

47. **`motion_apply` (0x4159AC), `motion_ended`
    (0x415ACC), `motion_ended_or_looping` (0x415B0C),
    `motion_pool_reset` (0x415B68) and `motion_read_file`
    (0x415B74)** - replaced by OS-free cores in `motion.c`,
    from full disassembly; the whole 0x4159AC-0x415CD8
    range is now mapped. apply adds the aim words at
    actor+0x128/0x12A/0x12C into channel slot 1's angles
    and actor+0x130 into slot 0's first angle, decays the
    three aim words toward 0 through `0x4C650C` (newly
    mapped as `approach_i32`: step
    `(20*diff*rate/[0x52CEC4])/100`, at-least-one nudge,
    no overshoot; 387 callers - still called by VA here),
    writes every live channel's matrix via the replaced
    `angles_to_matrix` at `[node]+4` plus the root words
    (actor+0x120..) as sign-extended dwords at
    `[node]+0x28/0x2C/0x30`, then takes the +0x130 word
    back out of slot 0. The ended pair compares time
    against `(period<<3)/divisor` over the FULL period
    dword (advance scales the low word - both
    transcribed as found); the looping variant also
    reports done while a looping motion runs, so it is 0
    only for a running non-looping motion. pool_reset
    zeroes the `0x64325C` cursor. read_file is a
    loose-file twin of read_named (`file_open` 0x4CE158,
    read 0x4CE4D8, close 0x4CE640) sharing the factored
    stamp/bias tail; no in-binary callers were found
    (rel32 and absolute scans), so it is likely an
    editor/dev leftover, hooked anyway. The 3-byte stub
    at 0x415B64 (`xor eax,eax; ret`) is symbol-mapped
    only - an 8-byte entry patch cannot fit it.

    **Errata (44/46, bias constant):** both readers add
    the double at their fld site, and reading the PE
    directly shows 0x520688 and 0x520690 both hold
    **-578.56** (two identical copies between the motion
    name strings and ".bvh"), not 1.013 - that value
    exists nowhere in the binary and came from the #44
    session's notes unchallenged into #46's rewrite.
    Core, header, symbols and test expectations now use
    -578.56 (word 100 -> -478, word -50 -> -628 under
    chop). What the offset means for the biased channel
    (frame word +2 of every 152-byte frame) is not yet
    interpreted; it is far too large to be a rounding
    nudge, so #44's "biases each record's key word"
    phrasing should be read as an axis/origin shift we
    have not identified.

    **Tested:** `test_motion.c` apply cases cover the
    ended pair across running/looping/done/no-record,
    pool reset, the read_file twin end-to-end (plus the
    -1 open failure), and apply's aim adds, three decay
    calls at rate 0x12, slot-0 undo, root dword writes,
    and the slot-0 matrix byte-compared against a direct
    `ow_angles_to_matrix` call at the temporarily raised
    angles (the matrix core itself is covered by the
    angles suites). `test_motion` now also links
    `angles.obj`. Live: all five hooks install and the
    game stays at the shell for 25s; apply/ended are
    gameplay-gated from the shell.

48. **`approach_i32` (0x4C650C), `approach_diff_i32`
    (0x4C6570), `rand` (0x4C65D9) and `srand` (0x4C65FD)**
    - the rate-approach pair replaced in `angles.c`, the
    Watcom LCG pair in `crt.c`, from full disassembly.
    approach moves cur toward target by
    `(20*diff*rate/scale)/100`, all truncating, scale
    re-read per call from `0x52CEC4` (the game through
    the getter at 0x4CC544); a zero step short of the
    target nudges by one in the diff's sign (diff <= 0
    nudges down, which matters for the diff variant
    where a caller-supplied wrapped diff can be 0 away
    from target), and overshoot clamps to the target -
    but only past it: a diff that disagrees with the
    cur/target order moves away unchecked, as found.
    The diff variant (EAX diff, EDX cur, EBX target,
    ECX rate) has no E8 callers in the binary; hooked
    anyway. Both approaches are shadow-checked against
    trampolines (stolen windows 7 and 6 bytes, chosen at
    instruction boundaries with no relative operands).
    rand is the stock Watcom sequence
    `seed = seed*0x41C64E6D + 0x3039`,
    `(seed>>16)&0x7FFF`, over the per-thread seed the
    adapter still resolves through the game's 0x4C65CF
    (NULL yields 0; srand is then a no-op). rand/srand
    are replacement-only, no shadow: every patch window
    contains the seed getter's rel32 call, which the
    verbatim trampoline cannot replay, and auditing
    would need seed rollback around a second draw.
    (motion_apply's decay now reaches approach_i32
    through its VA call into this replacement.)

    **Tested:** `test_angles.c` approach cases (basic
    36 from 0->1000 at rate 18/scale 100, negative,
    both nudge signs, both clamps, at-target, exact-step
    truncation, diff-variant parity, the move-away case
    and the zero-diff downward nudge); `test_crt.c`
    pins the LCG sequence from seed 1
    (16838, 5758, 10113, 17515, 31051 and the ending
    seed state), reseed, NULL seed, and output range.
    Live: all four hooks install (approaches report
    shadow-checking) and the game stays at the shell
    for 25s with no mismatch lines; no approach call
    was observed during that idle shell run, so the
    shadow verdicts are still pending real traffic.

49. **View transforms in `vec.c`.** The x87 routines at `0x4C5FF8`
    (signed 16-bit coordinates) and `0x4C6084` (signed 32-bit coordinates)
    both add the offsets at `0xF8D334` and multiply by rows of the view
    matrix. The X coefficients are at `0xF8D310`, `0xF8D31C` and
    `0xF8D328`. The Y and Z coefficients are four and eight bytes
    farther along each row. `0x4C6110` takes signed 32-bit coordinates
    without offsets. Keep each integer exact through the initial
    arithmetic. Rounding `16777217` to a float before subtracting
    `16777216` loses a unit. All three adapters compare against a
    separate result from the original before overwriting the output.

    **Tested.** Batch 49 corrected the 16-bit path. The PR #2 review
    found that the 32-bit offset path still used the transpose.
    `test_vec.c` now applies the asymmetric fixture to both paths.
    Rows (1,2,3), (4,5,6), (7,8,10) with offset (10,20,30) and input
    (-2048,1024,511) give (1673,314,-504). The first component of
    the transposed result was 5925. In a controlled `oasis1` run,
    the combined vector check went from ten mismatches in 100,000
    calls to zero at the same checkpoint. See the [batch log](phase2-batch-log.md).

50. **Stack-argument thunk audit (errata for #18/#35/#39/
    #42-era hooks), `depth_quantize` (0x4D5DD0) and
    `colour_lerp` (0x4D9084).** Wiring colour_lerp (a
    5-stack-arg `ret 0x14` original) forced the question
    of how `__watcall` adapters see stack parameters
    behind our thunks. Answer, proven with a standalone
    Watcom probe (kept in scratch): a stack parameter is
    read at `[esp+4]` at adapter entry and the adapter
    ends in `ret N`. A thunk that `call`s the adapter -
    with or without register saves in between - shifts
    every stack argument by its own pushes plus the
    return address, so the adapter reads the game
    caller's return address (or saved registers) as its
    first stack argument, and the two stacked `ret`s
    then pop an argument value into EIP (the probe
    faults at EIP = the 5th argument). Seven shipped
    hooks had exactly this shape: `file_open`,
    `file_read_into`, `heightfield_point_test`,
    `hierarchy_raycast`, `unit_create` (all with
    >= 5 parameters) and the fog pair
    `fog_set_range`/`fog_set_factors` (float parameters
    are stack-passed in `__watcall` even in first
    position). None of them can ever have run correctly
    through the game->thunk->adapter path; they survive
    in shell runs only because those paths are gated
    past the shell or reached through direct C calls
    inside the DLL. All seven thunks are now tail-jmps
    (`jmp ow_X_win32`): the adapter sees the game's own
    frame, its `ret N` returns straight to the game
    caller, and register preservation falls to the
    Watcom callee-saved set, which covers each
    original's prologue saves (checked per function).
    `angles_blend_toward`'s thunk already hand-moved its
    stack float into ECX, and the probe's jmp form
    returns the exact value with the stack intact over
    repeated calls.

    New cores in `render.c`: depth_quantize maps depth
    by the mode dword at 0x1291DA4 - set: clamp to
    [1, 0xFFE]; clear: bias small positives by
    [0x1291DAC] (suppressed by flag byte 0x13FAE25 &
    0x20, non-positives pass through untouched, floored
    at 1), then piecewise compression
    ([0x400,0x1000) >>2, [0x1000,0x4000) >>3,
    >=0x4000 >>5, re-based at 0x400/0x700/0xD00) and a
    final 0xFFE cap. colour_lerp computes
    `t = (a-b)/(c-b)` once and lerps each 0xRRGGBB
    channel with `fistp` semantics - round to nearest,
    ties to even, since float_round restores the
    control word after its chop (verified at
    0x4CDF84) - packed & 0xFF, extrapolation included.
    Its thunk is the stack-copying form: save
    EBX/ECX/EDX (the original preserves them), copy
    the five args over the saves with the constant
    [esp+20h] stride, call the __stdcall body (its
    `ret 0x14` pops the copies), restore, `ret 0x14`.
    Both are shadow-checked through trampolines
    (instruction-aligned stolen windows of 7 and 6
    bytes).

    **Tested:** new `test_render.c` (`test_render` in
    build.ps1; render.c joined the DLL sources) covers
    both depth modes at every range boundary, the bias
    floor/cap/flag suppression and negative pass-
    through, and lerp endpoints, ties-to-even
    (50.5 -> 50, 51.5 -> 52), a quarter offset and
    extrapolation. The thunk fix itself is covered by
    the scratch probe (direct 12345; via call-thunk
    faults at EIP = arg5; via jmp-thunk exact over
    repeats) and by the full build staying green.
    Live: game stays at the shell for 25s with the new
    hooks installed and no mismatch lines; the fixed
    paths (mission/file/renderer traffic) remain
    gated past the shell, so first real-fire evidence
    for the seven repaired hooks is still pending -
    but they are now structurally incapable of the
    old guaranteed corruption.

51. **`textures_clear` (0x4D3F64), `player_set_field`
    (0x4750EC), `mission_end_queue` (0x47AC6C) and
    `mission_end_queue_clear` (0x47AC94)** - replaced
    from full disassembly (`render.c` / `mission.c`).
    textures_clear frees tracked allocs (0x4FEE5C via
    ops) only when the D3D path is off (0x4E729C),
    then zeroes the 0x6000-byte slot table at
    0x12888F8 and the +0x6000/+0x600C dwords (the
    game's memset-clone call is a plain memset here).
    player_set_field stores its EDX value at record+0;
    negative values only zero words +0xC/+0xE, while
    non-negative values index the 40-byte entry table
    at 0x529364 and fill the record (words, byte,
    <<5-shifted fields, `(entry20*60/entry24)+1` at
    +0x1A, sign-extended shifted word at +0x20), then
    stamp one of 19 constant triples selected by the
    unsigned EBX field id through the jump table at
    0x4750A0 (all 19 extracted; out-of-range ids take
    the all-zero case 8, matching the original's
    default jump). The end queue's push increments
    the count BEFORE storing, so slots 1-4 are used
    and slot 0 is never written; full pushes only
    store the count back. Its clear (newly mapped)
    writes -1/0 into the slot after the current count
    four times - the loop index never enters the
    address, as found - then zeroes flag 0x954A24 and
    the count, leaving entries in place.

    **Tested:** `test_render.c` textures cases (free
    gated by the D3D flag both ways, table + tail
    dwords zeroed); `test_mission.c` psf cases (full
    entry transcription against a hand-built entry,
    quotient 6000/7+1 = 858, cases 3 and 14, field
    ids 19 and -1 taking the zero triple, the negative
    store-and-zero path) and queue cases (first push
    landing in entry 1 with the kind byte truncated
    from AL, cap at 4 with no overwrite, clear's
    after-count -1 mark with entries surviving). Live:
    all four hooks install and the game stays at the
    shell for 25s; the paths are mission/renderer
    gated from there.

52. **`texture_bind` (0x4D3F98, name assigned)** -
    replaced in `render.c` from full disassembly:
    returns 0 when the slot dword at
    `0x12888F8 + index*48` is zero, otherwise scans
    the 512 24-byte loaded entries at 0x128E908 for a
    key dword equal to the index and, on the first
    hit, calls the upload helper at 0x507C34 with
    EAX = 0x12858F8 + index*24, EDX = index,
    EBX = entry+0xC, ECX = entry+0x10, returning its
    result (0 with no hit; the scan's 0x200 bound is
    transcribed into the loop limit). Like
    motion_read_file it has no direct callers in the
    binary, so it is probably an editor/dev path; the
    count-to-512 return-0 stub right behind it at
    0x4D4014 is symbol-mapped only. The helper at
    0x507C34 (big frame, re-reads the slot table by
    the EDX index) stays a by-VA call.

    **Tested:** `test_render.c` bind cases cover the
    empty-slot refusal with no helper call, the
    no-key scan, the first-hit selection (with a
    duplicate later key), and all four helper
    registers. Live: hook installs and the game
    stays at the shell for 25s.

53. **`control_ctor` (0x490B34) and `label_ctor`
    (0x491618)** - replaced in `spt.c` from full
    disassembly: pure field initializers over the SPT
    control record. control sets the -1 / 0xFFFF /
    0x1414 heads, the zero groups, +0xC4 = 1,
    +0xA8 = -1 and the class pointer at +0xD8 (the
    adapter supplies the relocated 0x526FB0 / 0x526F7C
    values, keeping cores free of absolute addresses),
    then copies +0x90 -> +0x8C, +0xA0 -> +0x94/+0x98/
    +0x9C and +0xC -> +8/+0x10/+0x14 exactly as written
    (the sources were just zeroed, but the copies are
    transcribed, not folded). label runs control,
    zeroes +0x10F4..+0x1118, installs its own class
    pointer, clears byte +0xDC and stamps the colour
    dwords 0xFFFFFF / 0xCE / 0xFFFF / 0x3F3F3F / 0xFF00
    at +0x10DC..+0x10EC with +0x10F0 = 0 and
    +0x1114 = +0x1118. control_ctor is shadow-checked
    on a snapshot copy (0xDC-byte compare); label_ctor
    is replacement-only because its patch window holds
    the rel32 call into control_ctor, which the
    verbatim trampoline cannot replay.

    **Tested:** `test_spt.c` ctor cases over
    0x5A-filled records: every written field plus
    untouched sentinels between them, for both
    constructors. Live: SPT shell screens construct
    controls at boot, so the shadow actually fired -
    "ctor shadow checking live" with no mismatch over
    the calls seen in 25s at the shell (fewer than the
    100-call summary threshold).

54. **Derived SPT constructors: `scrollbar_ctor`
    (0x487AF0), `hscrollbar_ctor` (0x48B21C),
    `vscrollbar_ctor` (0x48B27C), `animation_ctor`
    (0x492958) and `textbox_ctor` (0x4A3064)** -
    replaced in `spt.c` from full disassembly, on top
    of the #53 control_ctor core (the 8-dword zeroing
    helper at 0x490A58 is inlined as found).
    scrollbar zeroes its four sub-records, stamps
    class 0x526E14, the +0x23C geometry group and its
    copies into +0xDC..+0xE8, calls the still-by-VA
    helpers at 0x48AF7C and 0x48B0F8 between the
    0x14-field pairs, and packs its colours - the
    register dance in the original computes exactly
    0x808080 / 0xFFFFFF / 0xFF0000 / 0x3F0000 and a
    final 0x8000, with +0xFC written 5 early and
    zeroed again at the end; all transcribed in
    order. The h/v variants only restamp the class
    pointer (0x526DE0 / 0x526DAC) and +0x24C (0 / 1).
    animation adds class 0x526F48 and the zeroed
    dword run +0x2F0..+0x3EC. textbox stamps class
    0x527184 and its colour/limit fields, then calls
    the function pointer stored at 0x14106DC with
    (record+0xFC, 0x52396C) as two stack arguments -
    callee-cleanup by the missing `add esp` - through
    ops->call_indirect, and zeroes +0x374 after it.

    **Tested:** `test_spt.c` covers scrollbar field
    groups, derived sums, all packed colours, helper
    call order (0x48AF7C before 0x48B0F8), h/v
    orientation stamps, the animation zero-run
    boundaries, and the textbox field set plus the
    indirect call's exact stack arguments. Live: all
    five hooks install and the game stays at the
    shell for 25s with the control shadow live and
    no mismatches; these constructors fire as shell
    screens build.

55. **`listbox_ctor` (0x449528) and `listview_ctor`
    (0x44C488)** - the big-record SPT constructors,
    replaced in `spt.c` from full disassembly. Both
    run control_ctor, zero their far sub-record
    (+0x14278 / +0xC4444), stamp class (0x525AD4 /
    0x525B1C) and the colour/field groups, allocate
    the nested scrollbar through operator_new
    (0x4D91AC by VA, 0x280 bytes, construction
    skipped on NULL exactly as written), build it
    with the #54 scrollbar core, and attach it via
    0x48ADC8 / 0x48ADD0 (EAX scrollbar, EDX owner)
    plus 0x48B1E4 (EDX 0), still by VA. listbox then
    walks 150 items at stride 0x220: per item it
    restamps +0xB8 = 1, calls the 0x14106DC indirect
    with (record+0x108+i*0x220, 0x5211F0), writes
    +0xE8 = 0, +0xEC/+0xF0 = -1, +0x104 = i and zeroes
    the dword array at +0x13FC8. listview zeroes the
    paired runs (+0x104..+0x128 and +0x12C..+0x150 in
    the original's interleaved order), then per item
    calls 0x44BC40 (EAX record, EDX i, ECX
    record+4+4i) and zeroes +0xC4194+4i. Both end by
    re-zeroing +0xE0.. with +0xDC = -1 and +0xCC = 1.

    **Tested:** `test_spt.c` over sentinel records
    (0x15000 / 0xC5000 bytes): nested scrollbar
    allocated at size 0x280, actually constructed
    (its class pointer lands in the fake), stored and
    attached with the right registers; first/last
    item indices and fields, indirect-call count and
    final arguments; listview's paired zero runs,
    per-item helper count with last EDX/ECX, and the
    NULL-allocation path storing a null scrollbar.
    Live: both hooks install and the game stays at
    the shell for 25s; the control shadow summary
    line did not print this run (call count varies
    by which screens the shell builds).

56. **Scrollbar/listview helpers: `scrollbar_set_224`
    (0x48ADC8), `scrollbar_set_228` (0x48ADD0),
    `scrollbar_set_15c` (0x48B1E4),
    `scrollbar_layout_a` (0x48AF7C),
    `scrollbar_layout_b` (0x48B0F8) and
    `listview_item_init` (0x44BC40)** - the by-VA
    callees left over from #54/#55, replaced in
    `spt.c` from full disassembly. The three setters
    are single stores ([EAX+0x224/0x228/0x15C] = EDX,
    7-byte bodies). The layouts compute the
    +0x110..+0x12C and +0x130..+0x13C geometry groups
    as mirror-symmetric sums over the +0x23C/+0x240
    bases, the +0x170 step and the +0x104/+0x108 /
    +0x140/+0x144 sizes, with the orientation dword
    +0x24C == 1 picking which terms move; layout B
    also reads +0x150, which no constructor here
    writes (transcribed as read). listview_item_init
    stamps owner +0xB8 = 1 and walks the item at
    record + index*5352: ten calls through the
    0x14106DC indirect over item+0x1A4 at stride
    0x200 (table 0x5211F4), -1 into +0x15AC+4k each,
    then +0x15A8/+0x15D4 = -1, +0x15A4 = 0 and
    +0x1688 = index; the ECX its caller passes is
    never read. scrollbar_ctor, listbox and listview
    now call these cores directly instead of by VA.
    One documented divergence: on a failed nested
    scrollbar allocation the attach stores are
    skipped, where the original calls the setters
    with EAX = 0 and would dereference NULL+0x224.

    **Tested:** `test_spt.c` scrollbar cases now assert
    the layout geometry over the constructor's own
    fields ([0x110] = 2, [0x118] = 0x16, [0x124] =
    0x52, [0x12C] = 0x66, [0x13C] = sentinel+0x14
    since +0x150 is never written), the list ctors
    assert the owner back-pointer lands in the fake
    scrollbar at +0x224/+0x228 with +0x15C zeroed,
    and listview asserts item 149's stamp at
    +149*5352+0x1688 with 1500 indirect calls. Live:
    all six hooks install and the game stays at the
    shell for 25s.

57. **`container_ctor` (0x4202A0), `container_finish`
    (0x4203C8) and `container_add` (0x420400)** -
    replaced in `spt.c` from full disassembly. The
    ctor runs control_ctor, zeroes the sub-record at
    +0x13C, stamps class 0x5257E0, clears the count
    at +0xDC and the +0xE8..+0x10C item run, and
    writes the +0x120..+0x138 colour group. finish
    derives bounds +0x110/+0x114 from the heads at
    +8/+0xC and +0x118/+0x11C by adding the sizes at
    +0x10/+0x14. add appends its EDX item at
    +0xE8 + count*4 (no bounds check in the original,
    none added), increments the count and returns it.

    **Tested:** `test_spt.c` container cases: ctor
    fields and zero runs over a sentinel record,
    finish arithmetic (100/200 heads, 30/45 sizes ->
    130/245), add's slot placement, count and return
    values over two appends. Live: all three hooks
    install and the game stays at the shell for 25s.

58. **Scrollbar finish family: `scrollbar_finish`
    (0x48AB40), `scrollbar_set_rect` (0x48AC50),
    `scrollbar_thumb` (0x48AD4C), `scrollbar_set_27c`
    (0x48ADC0) and `textbox_finish` (0x4A45E8)** -
    replaced in `spt.c` from full disassembly,
    closing out the by-VA callees of #54-#56 (the
    #55/#56 cores now call the setters, layouts and
    thumb directly). finish and set_rect share one
    tail in the original (heads or args into
    +0x23C.., copies to +0xDC..+0xE8, layout A, the
    orientation pick for +0x148/+0x14C, thumb,
    layout B, +0x22C = 1) and share it here too;
    finish additionally seeds from the record heads,
    sets +0x268 = [244]+2 and calls 0x4F466C
    (EAX = the field value, EBX=ECX=EDX = 0xFF - the
    leftover ebp constant) for each nonzero dword at
    +0x204..+0x210 before exiting through the shared
    epilogue at 0x48A9E8. thumb is the unsigned
    fixed-point step computation over +0xEC/+0xF0/
    +0x148/+0x14C. set_rect's fifth argument sits on
    the stack, so per the #50 audit its thunk is a
    tail-jmp, not a call. textbox_finish latches its
    inset rect once (+0x31C), always copies the
    heads/sums into +0x2FC.., and ends in a flag
    cascade over +0x344 whose `or dl,bit` + test-edx
    guards can never be zero - the colour copies
    behind them are dead as compiled and are
    transcribed literally behind the same
    never-true predicates. One divergence carried
    over from #56: on a failed nested scrollbar
    allocation the attach stores are skipped where
    the original would dereference NULL.

    **Tested:** `test_spt.c` covers the thumb
    arithmetic (step 128, ratio 2, positions),
    finish's seeding, layout results, +0x268 and the
    single 0x4F466C call with EAX = the nonzero
    field and all three color bytes set to 0xFF.
    The call at 0x48AC46 passes DL, BL and CL. The
    old adapter omitted BL, read at 0x4F4671. Other
    cases check set_rect's rect store and reused tail
    without the +0x268 write, set_27c, and
    textbox_finish's latch (second call leaves the
    inset alone while +0x2FC follows the head) with
    the dead colour copies proven dead (sentinel
    intact). The earlier GOG run was reported to stay at the shell for
    25s. Its log confirms that `scrollbar_store_27c` installed at
    `0x48ADC0`. A second registration for that address was skipped.
    The table now registers the setter once.

59. **Dirty/sync pairs: `control_dirty` (0x490C24),
    `control_sync` (0x490C7C), `scrollbar_dirty`
    (0x48A9F0) and `scrollbar_sync` (0x48AA4C)** -
    replaced in `spt.c` from full disassembly. The
    control record keeps live fields and shadows:
    dirty reports 1 when byte +4 differs from dword
    +0xA8 (read as the sign-extended top byte of the
    unaligned dword at +1), or +0xBC/+0xC4/+0xC8
    differ from +0xAC/+0xB0/+0xB4, or +0xB8 is
    nonzero; sync copies live into shadow and clears
    +0xB8. The scrollbar pair extends both over
    +0xFC<->+0x100, +0x250<->+0x25C, +0x254<->+0x260
    and +0x258<->+0x264, and the #54-#58 cores were
    already writing exactly those pairs. Both dirty
    checks are shadow-verified against trampolines
    (pure reads, 5-byte stolen windows).

    **Tested:** `test_spt.c` dirty/sync cases:
    fresh record dirty, scrollbar sync cleaning both
    levels with every shadow value landed, single-
    field flips re-dirtying only the right level, and
    the +0xB8 flag clearing through sync. Live: all
    four hooks install (dirty pair shadow-checking)
    and the game stays at the shell for 25s.

60. **Small renderer/misc setters: `ff_close_wrap`
    (0x4CD338), `render_set_clip_range` (0x4D4DEC),
    `render_set_lod_divisor` (0x4DF874),
    `nuke_set_position` (0x4E71DC), `nuke_set_level`
    (0x4E723C), `d3d_is_enabled` (0x4E729C) and
    `display_is_565` (0x4E7C28)** - replaced from
    full disassembly (`ff.c` / `render.c`). The wrap
    is ff_close returning its archive pointer; clip
    range is an int stored as float at 0x52D1D8, lod
    divisor a plain store at 0x52D21C, the nuke pair
    copies a vec3 to +0x14 and derives
    [48] = level>>1 (arithmetic, so -101 gives -51 -
    a test caught the expectation, not the core) with
    the scaled float at +0x70. d3d_is_enabled and
    display_is_565 return AL-style results (the
    adapters return clean 0/1 resp. the byte; callers
    read AL, as textures_clear already relied on).
    display_is_565 is shadow-checked (its 6-byte body
    replays whole in the trampoline);
    d3d_is_enabled is replacement-only since its
    patch window is a rel32 call. A duplicate
    render_set_shift was caught at compile time -
    that function was already replaced with the
    model batch and is not part of this entry.

    **Tested:** `test_ff.c` close_wrap (returns the
    archive, really closes); `test_render.c` clip
    float conversion incl. negative, lod store, nuke
    position copy, level halving at both signs with
    the scaled float, d3d on/off through the fake
    query, and the 565 byte. Live: all seven hooks
    install (display_is_565 shadow-checking) and the
    game stays at the shell for 25s.
61. **`render_mode_query` (0x4F0A24),
    `free_tracked_allocs` (0x4FEE5C),
    `convert_palette_alloc` (0x4FEE24) and
    `pixel16_to_rgb` (0x4E813C)** - replaced in
    `render.c` from full disassembly. The query is
    the 6-byte `mov eax,[0x1355BB4]; ret` behind
    d3d_is_enabled. free_tracked_allocs walks the
    pointer list at 0x1356AB0 - count at 0x52D3F0
    re-read on every iteration, as written - freeing
    each non-null entry at p-0x2000 through the
    Watcom free (still by VA) and nulling it, then
    zeroes the count; textures_clear now reaches it
    through the hook. convert_palette_alloc is a
    pure forwarder into 0x4FEDB8 (EDX 0x20, EBX
    0x100, ECX from 0x52D2AC). The converter
    receives stack words from 0x52D428, 0x52D41C,
    0x52D420 and 0x52D424 in that order. The load
    into EDX at 0x4FEE33 precedes the push at
    0x4FEE39, but the game pushes EDX last at
    0x4FEE44. Reversing those first two arguments
    changed the software image. See the [native
    comparison](phase2-batch-log.md#render-buffer-comparison).
    pixel16_to_rgb expands a 555 texel (565 when the
    0x1353045 byte is set) with zero-filled low bits;
    the register packing was verified against the
    dump. The query and pixel16 are shadow-checked. The pixel trampoline must copy seven bytes. Byte eight begins the shift at `0x4E8143`. See the [mission test](phase2-batch-log.md).

    **Tested:** `test_render.c` covers the query,
    tracked frees (both non-null entries freed at
    p-0x2000 and nulled, NULL skipped, count zeroed),
    the palette forwarder's full register/stack
    frame in order, and pixels at both formats
    (555 R31/B16 -> 0xF80080, 565 R31/G63 ->
    0xF8FC00). Live: all four hooks install (query
    and pixel16 shadow-checking) and the game stays
    at the shell for 25s.

62. **`spt_parse_common_attrs` (0x49398C)** - the
    shared SPT keyword dispatch (492 instructions,
    30 callers), replaced in `spt.c` from full
    disassembly. A binary-search tree over the DL
    keyword id lands on 14 handled ids (keyword names
    cross-checked against the table decoded in the
    Phase-1 `spt_tool.py`): LOCATION (0x15) and
    DIMENSIONS (0x16) read two ints to +8/+0xC and
    +0x10/+0x14; RIGHT/LEFT/ABOVE/BELOW/NEXT/PREV
    (0x41-0x46) read one int each to
    +0x94/+0x98/+0x9C/+0xA0/+0x8C/+0x90; INVISIBLE
    (0x4A) clears +0xC4 and DISABLED (0x4B) sets byte
    +4 and +0xC8, neither reading a token.
    HOTSPOT (0x3F) and HOTSPOTRECT (0x40) put the hit
    polygon at +0x38 with count +0x30 and +0x88 = 1
    (0x493B6C and 0x49405C). Hit testing reads that
    count and those points at 0x490E73 and 0x490E8F.
    FOCUS_AREA (0x26) and FOCUS_RECTANGLE (0x25) use
    +0x58 and count +0x34 (0x493DA9 and 0x493CA7).
    Rectangles store (x,y), (x,y+h), (x+w,y+h),
    (x+w,y). FOCUS_RECTANGLE sets +0xD0. HOTSPOTRECT
    also supplies focus if +0xD0 is clear (0x494083).
    The two polygon forms read comma-separated pairs,
    with a trailing integer to +0x94 for FOCUS_AREA.
    The replacement consumes excess pairs but keeps
    only four to avoid overwriting adjacent fields.
    Unknown keywords return 0 without reading input.

    **Tests** in `test_spt.c` include distinct mouse
    and keyboard polygons, default focus, explicit
    focus followed by a different hotspot, bounded
    pair counts and a trailing integer. On the first
    mission briefing, clicking Continue returned
    control 101 (Back) with the hit corners missing.
    Restoring those corners opened the hangar.

63. **`spt_load_picture` (0x490650) and
    `spt_parse_pictures` (0x4936D8)** - replaced in
    `spt.c` from full disassembly. load builds
    "dir\name" in its frame (the unbounded game
    sprintf through [0x14106FC] is a bounded build
    here, the ff_open_entry-style documented safety
    divergence), returns 0 for an empty name, and by
    extension allocates the picture object through
    operator_new (0x4D91AC by VA; .pcx 0xB8 bytes
    class 0x526778, .tim 0x54 class 0x527160), runs
    the ctor at 0x4F3EA0, stamps the class at +0x34,
    stores the object and calls vtable[1](obj, path, 0).
    Both entries (0x52677C and 0x527164) point to
    0x4F3EE0. The caller clears EBX at 0x4906EC, and
    the callee saves BL at 0x4F3EEB. Zero selects the
    file read at 0x4F3F49. A nonzero byte selects the
    in-memory path, which left the shell artwork missing
    when the adapter omitted that argument. Unknown
    extensions return 1 without storing.
    On a failed allocation the store still
    happens and the vcall is skipped, where the
    original dereferences NULL+0x34 (documented
    divergence, as in #56). parse_pictures reads up
    to four comma-separated pictures with the same
    fgetc-peek gate as the common-attrs pair loop:
    "#n" tokens take dword [0xF850B8+4n] with loaded
    flag 0, file names load with the per-slot dir
    string at 0x523702+2i (a table of "." entries in
    the binary) and flag 1, slots at picset+0.. and
    flags at +0x10...

    **Tests** in `test_spt.c` verify file mode and
    paths for both extensions, the class stamps, a
    table reference beside a TIM, unknown extensions
    and an empty name. The [interactive check](phase2-batch-log.md#interactive-single-player-check)
    compares the rendered menus with the GOG game.

64. **`spt_parse_button_attrs` (0x49455C) and
    `spt_parse_toggle_attrs` (0x494738)** - replaced
    in `spt.c` from full disassembly, sharing a
    one-picture helper with #63's loader. Button:
    SELECTED (0x1F) returns handled without reading,
    FOCUS_PICTURE (0x20) reads one picture (#n table
    reference flag 0, else a load through the
    0x52370A dir string with flag 1) into +0x111C /
    +0x1120 then two ints to +0x1124/+0x1128; other
    ids return 0. Toggle: SELECTED runs
    parse_pictures into control+0x1138, FOCUS_PICTURE
    is the same one-picture form at +0x1128/+0x112C
    (dir string 0x52370C) plus ints to
    +0x1130/+0x1134, and GROUP (0x18) reads one int
    to +0x111C.

    **Errata (#63):** reading toggle's SELECTED call
    site showed parse_pictures takes the stream in
    EDX and the name buffer in EBX - the #63 adapter
    had them swapped, so the live path would have
    read tokens from the buffer address as a FILE*.
    The adapter parameters are swapped to match; the
    core was always correct. The shell does parse
    PICTURE-bearing screens, so this one could have
    fired on a longer session.

    **Tested:** `test_spt.c` over the fake stream:
    SELECTED consuming nothing (stream position
    asserted), hashtag and loaded focus pictures
    with flags and trailing ints, GROUP, and
    unhandled ids for both parsers, plus toggle's
    SELECTED delegating to parse_pictures at the
    +0x1138 sub-record. Live: both hooks install and
    the game stays at the shell for 25s.

65. **`spt_parse_slider_attrs` (0x494948)** -
    replaced in `spt.c` from full disassembly.
    PICTURE (0x1E) and SLIDE (0x21) delegate to the
    #63 pictures parser at control+0xFC / +0x11C.
    MIN_MAX (0x38) stores its pair at +0xEC/+0xF0 and
    clamps the live dword at +0xF4 into them (both
    directions, in the original's order); SLIDER_MIN
    (0x3A) / SLIDER_MAX (0x3B) store pairs at
    +0xDC/+0xE0 and +0xE4/+0xE8. ORIENTATION (0x2A)
    reads a token, runs the per-char helper at
    0x501187 over it - discarding every result and
    recomputing strlen per character exactly as
    written, so the following compare stays
    case-sensitive - then matches "horizontal"
    ([0xF8] = 1) and "vertical" ([0xF8] = 0), other
    words unhandled. This batch also moves the #63
    parse_pictures adapter fix from that batch's
    errata into place alongside its first in-tree
    caller here.

    **Tested:** `test_spt.c` slider cases: MIN_MAX
    clamping both ways (50 into [10,40] then into
    [60,90]), SLIDER_MIN/MAX stores, horizontal /
    vertical with the uppercase token proven
    unhandled (the discarded helper results), the
    PICTURE delegation landing a table reference at
    +0xFC, and an unhandled id in the 0x2B..0x39 gap.
    Live: hook installs and the game stays at the
    shell for 25s.

66. **Body parsers: `spt_parse_button_body`
    (0x494610) and `spt_parse_toggle_body`
    (0x494820)** - newly mapped and replaced in
    `spt.c`. Both are the same loop over the token
    stream (EDX control, EBX caller name buffer, ECX
    stream): an initial int is stored at control+0,
    then keywords dispatch to the control's own attrs
    parser, to TEXT (0x1C: next token into
    label_set_text 0x491818, still by VA) and
    PICTURE (0x1E: parse_pictures at control+0x10F4),
    then to common attrs; ENDOBJECT (0x56) and EOF
    both return 1, an unhandled keyword returns the
    failed common-attrs 0. One shared core with a
    which-attrs selector covers both; their
    identicality was verified instruction by
    instruction apart from the attrs call. This also
    verifies the #64 register assignment from the
    caller side: the bodies call parse_pictures with
    EDX = stream by construction.

    **Tested:** `test_spt.c` drives the button body
    over the fake stream with a synthetic keyword
    table (LOCATION through common attrs, SELECTED,
    FOCUS_PICTURE hashtag load, END via the table's
    id-0x56 entry), TEXT reaching the fake
    label_set_text with the literal token, an unknown
    keyword returning 0, and bare EOF after the head
    int returning 1. Two test-harness slips were
    caught and fixed in the fakes (the set_text
    counter first landed in the wrong ops table);
    the cores were not at fault. Live: both hooks
    install and the game stays at the shell for 25s.

67. **`spt_parse_textbox_attrs` (0x494BDC) and
    `spt_parse_textbox_body` (0x49534C, newly
    mapped)** - replaced in `spt.c` from full
    disassembly. The attrs dispatch is a colour-
    triple fan-out: BG_PICTURE (0x19) reads four ints
    into helper 0x4A4710 (record, v0, v1, v2 and v3
    on the stack), TEXTURE_FILE (0x1A) one int into
    0x4A473C, PICTURE (0x1E) delegates to
    parse_pictures at +0x354, FOCUS_PICTURE (0x20) is
    the one-picture form at +0x374/+0x378 (dir string
    0x523722) plus ints at +0x37C/+0x380, ids
    0x2B-0x35 each read three ints and forward them
    to their own helper (0x4A4828/4850/4878/48A0/
    4760/4788/47B0/47D8/4800, all still by VA), and
    0x37 calls 0x4A4750(record, 1) reading nothing;
    the 0x33/0x34 gap and everything else return 0.
    The body loop differs from button/toggle: no
    TEXT/PICTURE arms, and ENDOBJECT first runs
    textbox_finish (#58) before returning 1 - which
    is why the finish latch at +0x31C exists.

    **Tested:** `test_spt.c` covers a colour triple
    with its helper VA and registers, the BG_PICTURE
    quad's stack argument, the focus load, the
    read-less 0x37 call, an unhandled gap id, and a
    full body parse ("9 TEXT_COLOR 10 11 12 END")
    proving the triple fires and finish latches the
    inset. Live: both hooks install and the game
    stays at the shell for 25s.

68. **`spt_parse_scrollbar_attrs` (0x495498) and
    `spt_parse_scrollbar_body` (0x495D1C, newly
    mapped)** - replaced in `spt.c` from full
    disassembly. Unlike the cmp-tree parsers this
    one dispatches through a 36-entry jump table
    (ids 0x1B..0x3E at 0x495408, extracted dword by
    dword): four picture sets into the embedded
    sub-records at +0x1A4/+0x204/+0x1C4/+0x1E4, a
    focus picture at +0x26C/+0x270 (dir string
    0x523724) plus two ints, four single-int helpers
    (0x48AD1C/48AF64/48AD24/48B1F4), four int-pair
    helpers and twelve colour triples - all helpers
    still by VA with the register frames transcribed
    (EAX record, EDX/EBX/ECX values). The body loop
    has no TEXT/PICTURE arms (scrollbar attrs, then
    common) and its ENDOBJECT runs scrollbar_finish
    first. A caution from scoping: this function
    sits one digit from spt_parse_slider_attrs
    (0x494948, the cmp-tree of #65) - the two dumps
    were verified against their own jump table /
    dispatch before transcribing.

    **Tested:** `test_spt.c` covers one helper of
    each arity with VA and register checks, the
    picture delegation, gap ids, and a full body
    parse ("3 MIN_MAX 10 40 END") proving the pair
    helper fires (the MIN_MAX clamp itself lives in
    that by-VA helper, so the presets assert
    unchanged) and finish runs on END. Two test-fake
    slips were caught on the way (capture VA range,
    the clamp expectation); cores untouched. Live:
    both hooks install and the game stays at the
    shell for 25s.

69. **`spt_parse_listbox_attrs` (0x495E54)** -
    replaced in `spt.c` from full disassembly. A
    36-entry jump table (ids 0x19..0x3E at 0x495DD8,
    extracted dword by dword) fans out to: the
    TEXT_AREA four-int helper call (0x44A9DC, fourth
    int on the stack), TEXT_MODE's single-int call,
    the STRING case (token through listbox_refresh
    0x44A880 in place, then split at '~' - two-char
    scan, strlen-difference truncation - with each
    segment to 0x44AB94), TEXT_FILE's token to
    0x44B9FC, four picture sets into the embedded
    sub-records at +0x1A4/+0x204/+0x1C4/+0x1E4, a
    focus picture at +0x26C/+0x270 (dir string
    0x523724) plus two ints, three cases that read
    their ints into the frame and return without
    calling anything (0x27/0x28/0x29 - transcribed
    as read-and-discard), twelve colour triples to
    the 0x44AAxx/0x44ABxx helpers, the shared
    scrollbar pairs/singles from #68, and the
    no-read 0x37 call. Gap ids take the table's
    return-0 stub. Care was needed not to confuse it
    with spt_parse_slider_attrs one digit away
    (0x494948 cmp-tree vs 0x495498 scrollbar jump
    table vs this 0x495E54) - each dump was verified
    against its own dispatch before transcribing.
    Its body parser (0x496824, with the inline
    nested-scrollbar phase) is not yet replaced.

    **Tested:** `test_spt.c` covers a colour triple
    and the TEXT_AREA quad (VA, registers, stack
    arg), the picture set landing at +0x1A4, the
    focus load, gap/low ids, and the STRING case
    over a QUOTED "one~two~three" token proving all
    three segments reach the sink (an unquoted
    token stops at the tilde in read_token itself,
    matching the game). Three test-fake slips were
    caught and fixed in the fakes (capture VA range,
    a segment counter shadowed by the triple range,
    the unquoted token); cores untouched. Live:
    hook installs and the game stays at the shell
    for 25s.

70. **`spt_parse_listbox_body` (0x496824, newly
    mapped)** - replaced in `spt.c` from full
    disassembly. Same outer shape as the button body
    (head int, keyword loop) but with the nested
    SCROLLBAR (0x0D) section: the scrollbar pointer
    at control+0x142A8 gets its own head int and
    sub-loop (scrollbar attrs, then common attrs)
    whose ENDOBJECT runs scrollbar_finish (#58) and
    then resumes the outer loop; an unhandled nested
    keyword or nested EOF also falls back to the
    outer loop instead of failing the parse. The
    outer ENDOBJECT calls listbox_refresh
    (0x44A880, EAX only as written) before returning
    1. There are no TEXT/PICTURE arms here.

    **Tested:** `test_spt.c` drives a full parse
    ("4 SCROLLBAR 9 MIN_MAX 10 40 END LOCATION 1 2
    END") over a fake nested scrollbar: both head
    ints land, the scrollbar pair helper fires,
    finish runs at the nested END (its +0x22C
    marker), the outer LOCATION is still parsed via
    common attrs afterwards, and listbox_refresh
    fires once at the outer END. Live: hook installs
    and the game stays at the shell for 25s.

71. **`spt_parse_listview_attrs` (0x496A24) and
    `spt_parse_listview_body` (0x4972A4)** - replaced
    in `spt.c`, the listbox shapes at listview
    offsets. Attrs dispatch through its own 31-entry
    jump table (ids 0x19..0x37 at 0x4969A8, extracted
    dword by dword): TEXT_AREA quad into 0x44E1E4,
    TEXT_MODE single into 0x44E3A8, the PICTURE set
    at +0xC4444, FOCUS_PICTURE at +0xC4468/+0xC446C
    (dir string 0x523728) plus ints at +0xC4470/
    +0xC4474, read-and-discard cases, twelve colour
    triples into the 0x44E240..0x44E384 helper
    cluster, and the no-read 0x37 call to
    0x44E210(rec, 1) - all helpers still by VA. The
    body mirrors listbox's (#70) with listview attrs
    and listview_finish (0x44E090, EAX-only as
    written) on ENDOBJECT, the nested scrollbar
    pointer coming from control+0xC4464.

    **Tested:** `test_spt.c` covers a colour triple
    and the TEXT_AREA quad (VA + stack arg), the
    read-and-discard case, the picture set at
    +0xC4444, a gap id, and the full body parse with
    nested SCROLLBAR proving finish fires
    (0x44E090 last) after the nested scrollbar
    finish marker lands. Live: both hooks install
    and the game stays at the shell for 25s.

72. **`spt_parse_container_attrs` (0x497428)** -
    replaced in `spt.c` from full disassembly. A
    cmp-tree over the keyword id: PICTURE (0x1E)
    delegates to parse_pictures at control+0x13C;
    seven colour keywords read three ints and pack
    `(v0&FF) | (v1&FF)<<8 | (v2&FF)<<16` into the
    field for that id (+0x120/+0x124 for 0x2B/0x2C
    in the low subtree, +0x128 for 0x2D falling out
    of it, then +0x12C/+0x130/+0x134/+0x138 for
    0x2E/0x30/0x31/0x32) - the packing register walk
    was verified on two differently-scheduled cases
    before sharing one helper; TRANSPARENT (0x37)
    calls 0x420708(control, 1) reading nothing. The
    container body (0x49792C, a full child-control
    factory dispatcher: operator_new per child
    keyword with nested bodies) is mapped but not
    yet replaced.

    **Tested:** `test_spt.c` covers a colour pack
    (300/17/34 masking to 44/17/34), the PICTURE
    delegation landing at +0x13C, the TRANSPARENT
    call with EDX = 1, and a gap id. Live: hook
    installs and the game stays at the shell for
    25s.

73. **`spt_parse_container_body` (0x49792C, newly
    mapped) plus the factory-inlined `button_ctor`
    and `toggle_ctor`** - replaced in `spt.c` from
    full disassembly. The container body is the
    child-control factory: head int to [control],
    then per keyword - SCROLLBAR (0x0D) runs the
    nested section on the existing scrollbar at
    control+0x142A8 (own head int, scrollbar attrs
    then common, scrollbar_finish on ENDOBJECT,
    every exit falling into container_add); LABEL
    (0x05), BUTTON (0x06), TOGGLE (0x07), TEXTBOX
    (0x09), LISTBOX (0x0B) and LISTVIEW (0x0C)
    allocate through operator_new (0x4D91AC by VA,
    sizes 0x111C/0x112C/0x1158/0x384/0x142B4/
    0xC4480), construct (button and toggle ctors
    exist only inlined here: label_ctor plus their
    class-pointer and field stamps, factored out as
    cores; textbox/listbox/listview ctors still by
    VA), run the child's body parser (the label and
    button bodies are also inlined in the original -
    same loop with TEXT/PICTURE arms but every exit,
    including unhandled keywords, falls into the
    container_add instead of failing), and
    container_add the child on every path - on a
    failed allocation the original runs the body
    against NULL and adds NULL, transcribed (the
    NULL-tolerant paths are the cores' own guards).
    Other keywords go to container attrs, then
    common attrs; ENDOBJECT runs container_finish,
    EOF succeeds, unhandled fails.

    **Tested:** `test_spt.c` drives a full factory
    parse (LABEL and BUTTON children through one
    shared fake allocation buffer, so the surviving
    record is the button's: head int, class pointer
    and +0xCC marker asserted, container count 2
    with both slots holding the child pointer) and
    container_finish's bounds at the outer END.
    Live: hook installs and the game stays at the
    shell for 25s - container bodies are exactly
    what shell screens parse, so this path is
    exercised by the shell run itself.

74. **`spt_parse_animation_body` (0x498290),
    `spt_parse_object3d_attrs` (0x4983A0) and
    `spt_parse_object19_body` (0x4984D4)** - replaced
    in `spt.c` from full disassembly. The animation
    body (EDX control, EBX token buffer, ECX stream
    like the other standalone bodies) stores its
    head int, copies the name token to +0xDC with
    the original's two-char copy loop, reads the
    frame count to +0x2DC and calls the BVH loaders
    (0x492B38 with the parsed index for "#n" names,
    else 0x492A6C - both still by VA), then runs a
    common-attrs-only loop. Object3d attrs are three
    keywords: LOCATION's ints <<5 to +0xDC..,
    HEADING's degrees as (v<<12)/360 words (signed
    division, wrapping shifts transcribed) and
    DRAWORDER's single int. The object19 body reads
    its head int and the u16 at +0xF4, then loops
    object3d attrs before common attrs.

    **Tested:** `test_spt.c` covers LOCATION/HEADING
    arithmetic (90/180/270 degrees landing at
    1024/2048/3072), DRAWORDER, the animation body's
    file-name and "#2" paths with loader selection
    and a trailing common LOCATION proving the loop
    continues after loading, and the object19 body's
    head/u16 plus an object3d keyword mid-body.
    Live: all three hooks install and the game stays
    at the shell for 25s.

75. **`spt_parse_transrot_attrs` (0x498674) and
    `spt_parse_moveto_attrs` (0x4987B8)** - replaced
    in `spt.c` from full disassembly. Transrot takes
    DURATION (0x51: one int to both +0x10 and +0x14)
    and DELTAS (0x54: xyz <<5, three angles as
    (v<<12)/360 signed divisions, seventh int raw).
    Moveto answers only LOCATION (0x15) with the
    same seven-int shape as targets at +0x2C.. and
    +0x10 zeroed; every other id returns 0 unread.
    The register walks for both angle conversions
    were verified against the dumps (which value
    lands in which field differs between the two
    orderings in the originals and is transcribed
    per function).

    **Tested:** `test_spt.c` covers the duration
    double-store, the full DELTAS conversion set,
    unknown-id refusal, and moveto's target fields
    with its +0x10 zero and wrong-keyword refusal.
    Live: both hooks install and the game stays at
    the shell for 25s.
76. **`spt_pic_table_add` (0x498E8C, newly mapped)**
    - the pic-table append behind parse_pictures'
    "#n" references: loads the EDX name through
    spt_load_picture (dir string at 0x52372A, ECX 0)
    into table[count] at 0xF850B8 and increments the
    count at 0xF850B4. Replaced in `spt.c` on top of
    the #63 loader core; its hook records that the
    game entry takes the name in EDX only (the
    adapter carries a dummy first parameter for the
    __watcall slot EAX holds at entry).

    **Tested:** a fake .pcx load lands in slot 0 with
    the count bumped, through the same fakes as #63.
    Live: hook installs alongside runanimation's and
    the game stays at the shell for 25s (the earlier
    run of this batch also caught a C89
    declaration-after-statement error in the adapter
    before it ever linked).

77. **`label_set_text` (0x491818)** - replaced in
    `spt.c` from full disassembly, the last by-VA
    piece the body parsers depended on. A NULL text
    goes straight to the closing display call (the
    game reads an uninitialized local for it; the
    core passes zeroed fields instead, documented).
    Otherwise the text is copied to label+0xDC
    (bounded to the 0x1000 field here; the game
    strcpy through [0x14106D4] is unbounded), the
    +0x1114/+0x10F0 stamps land, and each
    '~'-separated line is measured through the
    display/font helper pair bundled as
    measure_begin/seg/end ops (0x4EFA68 + font grab
    0x48D85C, the extent call at [0x1410218] with
    (control, seg, len, &fields), the release at
    [0x141022C] and the closing 0x4EFA7C - the game's
    two discarded strlen calls are not reproduced).
    The control then grows but never shrinks to the
    widest line and to tilde-count*15 + the measured
    height base. The first live run caught a wrong
    hook signature (the prologue has no EDX push -
    the site check rejected it cleanly and the
    corrected bytes hook); since shell labels render
    through this function, the shell run is real
    traffic for it, the game staying up 25s.

    **Tested:** `test_spt.c` with fake measure ops:
    the copy, stamps, max-width/height growth over a
    two-line string, no-shrink on a shorter second
    set, and the NULL path hitting only measure_end.
    Live as above.

78. **Container factory now builds
    textbox/listbox/listview children through the
    existing cores** (`ow_textbox_ctor` 0x4A3064,
    `ow_listbox_ctor` 0x449528, `ow_listview_ctor`
    0x44C488) - `ow_spt_parse_container_body`
    previously stubbed these three child kinds. The
    factory passes the pre-existing cores their real
    signatures: textbox gets the empty-string table
    at 0x52396C as its fn_table, listbox/listview
    share the item fn table at 0x5211F0; both VAs
    join `ow_spt_vtables` (textbox_empty,
    listbox_fn_table) and are filled by the proxy
    factory adapter.

    Written first as fresh standalone cores, this
    batch collided with the PR-era cores at assembly
    (duplicate thunk labels) and was rewritten as
    this deduplication: a stale duplicate
    `ow_listview_ctor` declaration in `owhook.h`
    (pic_ops flavour, contradicting the
    item_fn_table definition) is gone, and the three
    ctor adapters in `dinput_proxy.c` now match the
    real core signatures (textbox gained its missing
    ctor_ops argument, listbox dropped a spurious
    pic_ops, listview passes the item fn table
    instead of pic_ops). No new hook rows or thunks;
    the standalone ctor hooks from the PR era are the
    only ones live.

    **Tested:** full Watcom build green with all 18
    suites (`test_spt.c` factory coverage exercises
    the rewired calls with fake vtables, including
    textbox_empty="" and listbox_fn_table). Live:
    all ctor hooks install, no mismatch lines, game
    stays at the shell for 25s. Symbols unchanged
    (all three functions already mapped; 715 rows).

79. **`spt_parse_file` (0x498EB4)** - the whole
    .SPT top-level parser (~2,900 instructions),
    replaced in `spt.c` on top of every body/attrs
    core from the earlier batches. Open order: the
    path as-is, then each search dir of the globals
    at 0xFA2B6C through `ow_path_join` (its result
    ignored, like the game); all opens failing
    returns 0 with no close. The dispatch matches
    the original's compare tree id for id, including
    the details that differ from the standalone body
    functions: the inlined label/button/toggle/
    textbox/scrollbar/slider/textdisplay/movie/
    object3d loops END the block (and still append
    the control) on an unhandled keyword instead of
    failing; the button stamps write +0x111C = 0
    where the container factory's `ow_button_ctor`
    writes -1; H/VSCROLLBAR append straight after
    the ctor with no head int or attrs at all;
    TEXTURE_FILE is silently ignored so its argument
    is re-read as a keyword; PLAYMOVIE's loop ends on
    any keyword but END/INACTIVE. Keyword id 0x13
    has no table entry and is unreachable from files,
    but its arm is transcribed anyway: it calls the
    0x49858C object19 body variant (head int, words
    at +0xF4 and +0x100). The standalone sibling
    `ow_spt_parse_object19_body` at 0x4984D4 reads
    only the +0xF4 word. The symbol map records
    the file arm and the hooked sibling separately.
    BACKGROUND goes through the stdcall indirects at
    [0x14106D4]/[0x14106DC] via a new file-ops pair,
    and the exit finalize releases a loaded bg
    picture through its class vtable (adapter-side
    __watcall pair, the slot re-read between the two
    calls) before reloading it with
    `ow_spt_load_picture`; the original's ECX=1 at
    that call is a dead argument (0x490650 never
    reads ECX - verified in its dump). CONTROLS at
    EOF before any device name spins in the original
    (its done flag is only set by the comma peek);
    transcribed as-is. The adapter counts calls and
    logs the first path.

    **Tested:** `test_spt.c` gains a parse-file block
    over fake file ops (arena operator_new, recorded
    opens): DB copy, IMAGE_FILE table add, CONTROLS
    keyboard|mouse = 9 through the comma peek, LABEL
    with STRING + LOCATION, HSCROLLBAR append,
    BUTTON with the +0x111C = 0 flavour, TRANSROT
    target-by-id + DURATION, RUNANIMATION time stamp
    (4242 at +0x18), the BG finalize loading bg.pcx,
    the search-dir fallback joining
    "somedir\x.spt", and the all-opens-fail 0 with no
    fclose (test_spt now also links ff.obj for
    `ow_path_join`). Corpus: a throwaway %TEMP%
    harness ran the core over all 16 real
    shelldb/*.spt scripts with the game's own ctype +
    keyword tables - every file returns 1 with sane
    counts, and MAIN.SPT matches its text exactly
    (5 pics, controls 100/101/102/103/301/1000, 1
    runanimation). Live: hook installs, game stays
    up 25s and 60s minimized; no parse calls were
    observed in that window (read_token's counter
    also stayed at zero, so the unattended minimized
    shell does not reach screen loading - live
    traffic for this hook is still outstanding).
    Symbols: `spt_parse_file` likely -> confirmed with
    the full dispatch map (715 rows unchanged).

80. **`shell_screen_load` (0x49BA44)** - the screen
    loader over #79, replaced in `spt.c`. It stamps
    the fresh screen (the 0x47ADC0 constant 0x748534
    at +0/+4 - that function is `mov eax,748534; ret`,
    so the value arrives through globals, newly
    mapped as `display_obj_47adc0`), resets the pic
    count through the file globals and the unknown
    dword at 0xF8524C, runs the eight-function
    display-setup cluster by VA, zeroes both record
    counts, parses, and installs the EBX handler at
    +0x494 (clearing byte +0x498) only on success.

    **Convention finding (affects older batches):**
    Watcom __watcall callees clean their own stack
    words (`ret N`), and the shared `game_tu_call_regs`
    always pushes five - verified in the compiled
    proxy object (five pushes, only the fn-pointer
    slot undone after the call). Any regs9 call into
    a callee whose stack-word count is not five
    therefore unbalances the stack by 4*(5-N) bytes
    and restores saved registers from the pushed
    words. No live traffic has yet exercised the
    mismatched paths (unattended runs stay near-idle),
    so this is latent, not observed - but every
    regs9 call site in earlier batches should be
    audited against its callee's `ret`, or the caller
    reworked stack-neutrally (save/restore ESP around
    the call in asm). That audit is owed as its own
    batch. This batch avoids regs9 entirely: the
    setup cluster goes through exactly-matched
    typedefs (plain-ret via a 4-register shape with
    zero pushes, 0x4EDD6C's `ret 4` via one stack
    word, 0x4E1444's `ret 0x18` via EAX plus six
    stack words with dummy EDX/EBX/ECX - its dump
    shows those registers are overwritten before
    any read), and the compiled shapes were verified
    in the proxy object disassembly (push counts and
    order: vals[0] on top).

    The parse argument bundle shared with #79's
    adapter is factored into `game_spt_parse_bundle`
    (single fill site; the #78 duplicate-wiring bug
    is the cautionary tale).

    **Tested:** `test_spt.c` screen-load block over
    the #79 fakes plus a recording setup-ops fake:
    stamps (display ptr, -1000s, 640x480, +0x20 =
    0x3C, -1s), pic-count and 0xF8524C resets, parsed
    LABEL lands, handler + byte install, the full
    setup sequence (VAs in order, EDX 0x7F02 first,
    the six stack words 0/0/1.0/1.0/0x46/0x23, index
    loops, final 0x20s), and the parse-failure path
    leaving handler and byte untouched. Full build
    green, 18 suites. Live: hook installs next to
    `spt_parse_file`, game stays up 25s minimized (no
    screen-load traffic in that window, as with #79).
    Symbols: `shell_screen_load` confirmed with the
    setup cluster, `display_obj_47adc0` added
    (716 rows).

81. **Stack-neutral regs9 caller (convention repair,
    no new replacement).** The #80 finding made
    concrete: the compiled `game_tu_call_regs`
    pushed all five ow_cb_args stack words and undid
    only its fn-pointer slot after the call, so every
    callee whose own cleanup was not exactly `ret 20`
    left ESP low by 20-N bytes and the caller's saved
    ESI/ECX/EBX were restored from the pushed words.
    Census over this batch: 109 VAs reachable through
    regs9-shaped callers (cores' call_regs/call ops
    bound to `game_tu_call_regs`/`game_fog_call_regs`,
    the six settings sites, unit_create, operator_new
    0x4D91AC) - essentially none cleans 20 bytes
    (53 show only plain `ret` in-window, operator_new
    included; spot checks with function bounds:
    0x4A4750/0x4F996C/0x501187 plain, 0x4FEDB8 a real
    `ret 16` whose render.c call site already passes
    exactly stack[0..3]). The imbalanced paths have
    evidently never fired live (unattended runs stay
    near-idle), so this was latent stack corruption
    armed behind most by-VA calls since the regs9
    caller was introduced.

    `ow_regs9_neutral` in `regs.asm` pushes the
    five words, loads EAX/EDX/EBX/ECX, calls, then
    restores ESP from EBP (callee-saved under
    __watcall) regardless of the callee's `ret N` -
    value delivery is unchanged (stack[k] at entry
    [esp+4+4k]). `game_tu_call_regs` now routes
    through it; `game_fog_call_regs`, game_unit_create
    and the six registry settings sites were converted
    from their own 9-arg typedefs onto it (the dead
    typedefs are gone). Already-exact callers were
    left alone: the per-address shapes in
    `game_cb_call` (cb2/cb4/cb5/cb6), `game_ms_call0`,
    `game_ms_call_regs` (4-register), #80's
    screen-load cluster, and the small fn-ptr
    typedefs.

    The review also found callers retaining data in EBX and ECX.
    Both assembly bridges take two arguments in EAX and EDX.
    They now save the outer EBX and ECX before loading the nested
    call's arguments and restore them after resetting ESP.
    `test_regs.c` links the DLL's `regs.obj` and checks register
    values, ESP and argument delivery for `ret`, `ret 4`, `ret 20`
    and `ret 40`. All five original cases failed the EBX check
    before this change. The sixth covers the blend factor.
    **Tested:** a %TEMP% probe (verbatim proc extracted
    from thunks.asm, asm callees ending ret / ret 4 /
    ret 20 with an ESI/EDI/EBP-clobbering third) shows
    ESP identical before/after and correct arg
    delivery for all three forms; an -ox first draft
    of the probe misreported via its own frame
    variance, the unoptimized volatile run is the
    evidence. Full build green, 18 suites (offline
    tests use fakes, so they pin nothing here - the
    probe plus the disassembly checks are the proof).
    Live: game stays up 25s minimized, 209 hooks
    installed. Still unaudited and noted: the
    __cdecl-typedef'd indirects at [0x1410218] /
    [0x141022C] (label measure, #77) call through
    game-installed pointers whose convention was not
    verified against an identified target.

82. **Small confirmed getters/setters** -
    `live_unit_at` (0x453450, the core already backed
    the action helpers; this batch adds the standalone
    hook, shadow-checked through the Jcc-widening
    trampoline - note the signed `jl`: a negative
    index passes the bound check and reads before the
    table, transcribed), `player_record` (0x47271C,
    32-bit imul/add wrap), `world_get` (0x4843D4, the
    constant via adapter va), `spt_zero8` (0x490A58 -
    the ctors' shared zeroing helper, promoted from
    static to `ow_spt_zero8` and hooked; the game's
    +4..+0x1C-then-+0 store order vs the core's loop
    is unobservable in plain memory), frame getters
    `frame_dt_ms` (0x4CC53C - `mov ax` only in the
    game; upper EAX is caller residue there, while
    the core returns the sign-extended word every
    consumer uses; the shadow compare sign-extends
    the original's AX the same way) and
    `frame_scale_get` (0x4CC544), `set_startup_callback`
    (0x4CCAF8). All but zero8 shadow-check through
    `ow_approach_note` (the callback store is
    idempotent, so re-running the original is safe).
    Survey count this batch: 314 mapped funcs, 213
    carrying "reimplemented" notes before it (the word
    is an undercount - several older rows describe
    hooked replacements without it, e.g. the mat3
    clone, whose note now says so).

    **Tested:** new cases in test_mission (record
    offsets + wrapped index, callback store/return),
    test_angles (dt sign extension -5/0x7FFF, scale
    passthrough; the suite gained an expect_i),
    test_world (world_get identity) and test_spt
    (zero8 bounds). Full build green, 18 suites.
    Live: all seven hooks install (six
    shadow-checking), game stays up 25s; the shadow
    counters showed the crt/ff traffic only, so no
    live calls to the new getters were observed in
    the idle window. Symbols: seven rows to
    reimplemented (frame getters likely -> confirmed
    on their one-instruction dumps), spt_zero8_490a58
    renamed `spt_zero8`, mat3 clone note corrected to
    mat3.c (716 rows).

83. **CD disc helpers and `world_clear_ramps`** -
    `cd_detect_discs` (0x4CEC78), `cd_get_drive`
    (0x4CECA8) and `cd_require_disc` (0x4CECEC) in
    `cd_find.c` over the find entry, plus
    `world_clear_ramps` (0x4EC950, the three count
    stores in game order) in `world.c`. The helpers
    call the find through an injected entry callback;
    live, the adapter calls the game entry 0x4CE89C
    itself, so the OW_CD_FINDER mode (restored label
    walk vs GOG's return-'A' stub) governs these
    exactly as it governs the game's own calls. The
    game's sprintf through [0x14106FC] becomes a
    bounded single-%i formatter (negative discs
    format signed, as %i would). `cd_require_disc`
    transcribes the retry loop including its dead
    disc==1 direct-label branches (the second `jne`
    reuses the disc==0 test's flags, so disc 1 goes
    through the formatted path and never falls back
    to CD2 - the loop structure and prompt ids are
    in the symbol note); its prompt goes through a
    __cdecl varargs typedef like the existing
    ow_prompt_fn use, always passing the second
    argument (the game pushes only the id for the
    0x19 prompt; an extra unused vararg is inert),
    and the fatal exit at 0x4D9980 is newly mapped
    as `insert_disc_4d9980` (guess). The four-byte
    setters at 0x4EFABC and 0x4F70D8 were too short
    for separate installs. Batch 143 replaces the
    calls from mission.c. Their getters and the
    texture stub at 0x4D4014 remain unhooked.

    **Tested:** test_cd_find cases over the fake drive
    table and a scripted finder (detect bit patterns,
    get_drive fallback order and formatted labels,
    require immediate hit, two plain prompts then
    found, cancel at the third prompt with id/arg
    checks, fatal exit exactly when flag+cancelled)
    and a bounds case for clear_ramps in test_world.
    Full build green, 18 suites. Live: startup itself
    exercises the path - the log shows the game's
    own cd_find_drive_by_label calls for OUTWARS_CD1/
    CD2 (-1, no discs present) under the new hooks,
    game stays up 25s. Symbols: four rows confirmed,
    `insert_disc_4d9980` added (717 rows).


84. **Lightning bolt spawn and the voice/sound-name
    path** - `lightning_bolt_spawn` (0x43852C),
    `sound_play_named` (0x4B631C) and `voice_play`
    (0x487A10) in `mission.c`. The bolt spawn is pure
    memory work (its threshold read is the game's
    unaligned stride-8 dword at 0x657425 taken from
    the top byte, `g_bolt_thresholds` newly mapped;
    the fill loop copies the same source vec3 17
    times, the last dword landing at +0xCC), entered
    through a tail-jmp thunk for its stack kind byte
    (`ret 4`). sound_play_named drives the three
    unmapped sound helpers by VA through the neutral
    caller - its entry EAX is ignored by the game
    (the sound object is reloaded from [0x135638C]
    before every helper call, not the [0xA045A4]
    state its callers pass), the exists-check tests
    AL only, and the ECX fallback plays the
    headset-message slot 0x3039 before the requested
    slot. voice_play reuses #82's `ow_player_record`
    for the selector -1 gender byte (+0x46) and the
    new sound core; the five distinct "voices\\%s"
    format strings stay five adapter globals, and
    the name tables are read as the game's stored
    dwords. (`skeleton_add_node` was surveyed for
    this batch and found already replaced in an
    earlier batch - only its symbol note lacked the
    word "reimplemented", fixed in #82's pass.)

    **Tested:** test_mission cases over a recording
    sound-ops fake: bolt spawn fills and refusal
    (threshold 0 leaves only the leading clear),
    kind clamp above 2, back-link and end vec3;
    sound exists/load/play sequencing including the
    fallback pair and the 0x29E flag byte; voice
    table picks verified through the actual formatted
    paths reaching the loader ("voices\\a2" selector
    0, B/A by the +0x46 byte for selector -1, taunt
    table at id 0x32). Full build green, 18 suites.
    Live: three hooks install, game stays up 25s (no
    voice/lightning traffic in the idle window).
    Symbols: three rows confirmed with full register
    contracts, five added (local_player_435af0, the
    three snd helpers, g_bolt_thresholds; 722 rows).

85. **`string_load` (0x4D9BB4)** - the __cdecl
    string-table loader behind ~560 call sites,
    replaced in `mission.c` over injected
    LoadStringA/FormatMessageA ops. The signature
    was decoded from call sites (push size, buf, id,
    handle-slot pointer; caller cleans 0x10):
    a NULL *handle_slot or a failed LoadStringA
    returns 0 with the output buffer untouched;
    otherwise the loaded string runs through
    FormatMessageA (FROM_STRING) and its result is
    returned. FormatMessage's Arguments is a
    va_list*: the game stores the address of its
    first insert argument into a local dword and
    passes that dword's address - replicated
    verbatim (our insert address comes from the
    adapter's own varargs frame), including the
    post-call zeroing of the slot. The hook thunk
    tail-jmps so the varargs frame stays put. The
    pre-existing `game_load_string` ops helper (the
    mission-load path) already calls this entry by
    VA, so it now composes over the replacement
    unchanged; the new Win32 wrapper had to be
    renamed to avoid colliding with it.

    **Tested:** test_mission cases with a fake
    FormatMessage implementing documented va_list*
    semantics: null handle and load-failure both
    return 0 without formatting (buffer untouched),
    the full path formats "Hello %1!s!" to
    "Hello World" through the double indirection,
    LoadString is capped at 0x400, and the first
    insert dword seen by the formatter is the
    caller's. The compiled adapter was checked in
    disassembly: the inserts pointer lands exactly
    on the first vararg (entry+20) and the adapter
    returns with a plain ret. Full build green, 18
    suites. Live: hook installs, game stays up 25s.
    Symbols: `string_load` confirmed with the full
    contract (722 rows).

86. **Sound events, nearest trackers, spawn finalize** -
    `sound_event` (0x4AEC04, the mode switch; its sound_play
    calls ride the neutral caller), `force_field_tick`
    (0x4AEE20) with its two previously unmapped siblings
    (one-slot 0x4AEDCC, two-slot demoting 0x4AECC4 - all
    three keep the nearest position to the target at
    0xF8C2B8 through the existing `ow_vec3_distance`
    core), and `player_spawn_finalize` (0x482940, pure
    list building). mission.obj now links mat3.obj in
    test_mission for vec3_distance.

    **Tested:** test_mission cases: every sound_event mode's
    stamps plus the mode-2/5 play calls (snd_id sequence
    0x92, 0x54, 0x4E), tracker take/demote/keep-out
    walks for both forms, finalize type filtering,
    ordering and the 0x18 cap (indices still advance).
    Full build green, 18 suites. Live: five hooks
    install, game stays up 25s (no tracker/finalize
    traffic in the idle window). Symbols: three rows
    confirmed with corrected register contracts
    (force_field_tick's EAX and the slot-flags reading
    were wrong - EDX is the position), two tracker
    rows added as guess (724 rows).

87. **`string_load_args` (0x4D9C3C, newly mapped)** -
    the non-variadic sibling of #85's string_load,
    in `mission.c` over the same ops: LoadStringA
    into a 0x400 local, then FormatMessageA with the
    caller's arguments pointer forwarded verbatim (no
    synthesized local slot). __cdecl five-arg shape
    read off its stack reads and the
    ui_message_box_res call site (caller cleans
    0x14). `ui_message_box_res` itself (0x5023B0) is a
    full custom-dialog build (window creation past the
    two string loads) and stays for a later batch.

    **Tested:** test_mission strload cases extended:
    the args pointer reaches the formatter by
    identity, plain formatting passes through, null
    handle returns 0. (The first cut of the test
    modeled the caller's va_list one indirection
    short and crashed on a garbage insert pointer -
    the core's verbatim forwarding was not the bug.)
    Full build green, 18 suites. Live: hook installs,
    game stays up 25s. Symbols: `string_load_args`
    added confirmed (725 rows).

88. **Sound set-fields and the stop-all event** -
    `sound_set_fields` (0x4B34E4) and
    `sound_event_4b679c` (0x4B679C) in `mission.c`
    over the existing sound ops (neutral regs9
    caller). Both reload the sound object from
    [0x135638C] exactly where the game does and
    ignore their entry EDX/state registers where the
    game does; the AL-only result test in
    set_fields is the sign-extended byte, as dumped.
    The stop-all's own callees (per-slot stop
    0x4B6C1C, the big state reset 0x4B6838, stop
    0x4D31D4, tail 0x4D2200) stay by VA.

    **Tested:** test_mission cases over the recording
    sound fake: set_fields both helper branches
    (word/flag stores, -1 pair + byte clear only on
    the true path), stop-all call census (50 stops +
    reset + 50 exists probes + tail = 102), flag
    bytes. test_mission now links mat3.obj for
    vec3_distance (batch 86 left that dependency;
    first attempt used vec.obj, which does not define
    it). Full build green, 18 suites. Live: hooks
    install, game stays up 25s. Symbols: both rows
    confirmed with corrected contracts (725 rows).

89. **`sound_event_4b3544` (0x4B3544)** - the
    heavier sound stop/reset in `mission.c` over the
    same sound ops: two lead calls (0x4B343C state,
    0x4D288C snd-obj/1), the -1 pair and flag clear,
    the 50-slot stop loop skipped exactly when the
    mode word at [0xF8C094]>>0x10 is 0x1A, the 0xFFFF
    word stamps over that dword, the 0x4B6838 reset
    shared with #88, per-loaded-slot stops, and the
    tail call to 0x4F9630 carrying the last
    exists/stop result in EAX as the game leaves it.

    **Tested:** call census in test_mission for both
    mode paths (104 calls with the stop loop, 54
    without), stamp checks. Full build green, 18
    suites. Live: hook installs, game stays up 25s.
    Symbols: row confirmed with the full sequence
    (725 rows).

90. **`sound_play` (0x4AE6B4)** - the central sound
    trigger in `mission.c`: table stamps from the
    24-byte entries at 0x52BE80, the per-id override
    cascade (0x77 level shapes, the 0x22/28/2B gate,
    the 0x52 fallback), the 0x88/0x38 flag bytes, the
    0x99 volume curve (94x/127 ramps around 0x7F, the
    [0xF89C50] reset at 0xFF, and the movsx-AL clamp
    to 0..0x63), the 0x49 "oasis02" name gate, and the
    4CCCD8/4CCDE0 + 4CD1D4 tail with the EAX chain as
    dumped. The strcmp in the gate uses the existing
    ow_strcmp core (exact -1/0/1); the sibling entry
    at 0x4AE940 (device check then jmp 0x4CD044) was
    spotted in the dump and left unhooked.

    **Tested:** test_mission cases over the recording
    sound fake: device-off and id -1 bail-outs, table
    stamps, the A0 flag byte, both 0x77 shapes, the
    volume curve at 10 and the 0xFF wrap/reset, and
    the 0x49 gate taking and skipping the flag call.
    Full build green, 18 suites. Live: hook installs,
    game stays up 25s. Symbols: `sound_play`
    confirmed with the full sequence (725 rows).

91. **Startup callback, input state, mode-enum
    callback** - `startup_callback` (0x44425C, the
    two-range dispatch stored by #82's setter),
    `input_state_4cdc84` (0x4CDC84; EAX-upper residue
    from the last helper is transcribed like the
    game's AL-only writes), and
    `dd_enum_modes_callback` (0x4F0304, the __stdcall
    DirectDraw mode filter, tail-jmp thunk into a
    __stdcall adapter).

    **Tested:** dispatch range edges (code 0 and
    0x3E9), input recompute/cache/range paths
    including the binding-7 EAX chain, mode filter
    accept/bpp/width/full skips. Full build green,
    18 suites. Live: hooks install, game stays up
    25s. Symbols: three rows confirmed (725 rows).

92. **Textbox helper family and `local_player`** -
    the fifteen helpers at 0x4A4710..0x4A4908 the
    textbox attrs parser used to reach by VA, now
    cores in `spt.c` (quad ret-4 via tail-jmp, the
    1/2-gated setter, two single stores, nine colour
    packers over one shared pack routine, and the
    text set/get pair through the [0x14106DC]/[0x14106E4]
    indirects with the get form's reversed argument
    order), plus `local_player` (0x435AF0, the
    [0x527C44] getter, shadow-checked). The attrs
    core now calls the helpers directly (the by-VA
    `tb_triple` stays for the scrollbar/listbox/
    listview colour families, renamed apart).

    **Tested:** the VA-based textbox expectations in
    test_spt became field-effect checks (packed
    colours and flag bits, quad fields, the keyword
    0x37 store), plus direct helper cases (473C
    gating, cursor packing with byte masking, the
    48C8 assign + measure store) and the full build
    green at 18 suites (test_mission also links
    mat3.obj since #86). Live: hooks install
    (20 textbox/local lines in the log), game stays
    up 25s. Symbols: three rows confirmed, twelve
    helper rows added (737 rows).

93. **`sound_load_named` (0x4B63B4)** - the
    level-name to GRY/music dispatch in `mission.c`:
    a stricmp chain over the string cluster at
    0x523ECF (passed as one base, offsets in the
    core), the sentinel-template buffer the tail
    strcmp checks before calling the loader at
    0x4D1EC8, and the [0x52BC18]/[0x52BC14] level
    fields some names stamp. The game's sprintf
    calls have no conversions (plain GRY literals),
    so the core uses bounded copies; name compares
    reuse `ow_ff_stricmp`, the tail compare
    `ow_strcmp`.

    **Tested:** dispatch cases over a synthetic
    cluster at the real offsets in test_mission
    (anub/jug level fields, dead03/dead04 sete byte,
    rag 52BC14 pair, dead01/mik01 no-load, unknown
    -> 0xFF no load) with the loaded path captured
    inside the fake at call time (the core's buffer
    is stack-local - recording the pointer and
    comparing later reads reused stack, caught and
    fixed during the batch). Full build green, 18
    suites. Live: hook installs, game stays up 25s.
    Symbols: row confirmed with the full dispatch
    (725 rows).

94. **Stat adders at 0x436764** - four bounds-checked
    accumulator leaflets (`stat_add_436764/436778/
    43678c/4367ac` in `mission.c`): two 8-entry dword
    tables (0x656D6C/0x656D4C) and two [a][b] matrices
    (0x656B4C/0x656C4C, row stride 0x20), signed index
    checks exactly as dumped. The first was symboled
    `net_session_end_436764` from a call site, which
    the dump does not support - renamed with its
    siblings mapped alongside.

    **Tested:** add/bounds/matrix-corner cases in
    test_mission. Full build green, 18 suites. Live:
    four hooks install, game stays up 25s. Symbols:
    one row renamed+confirmed, three added
    (740 data rows by CSV record count; earlier tallies in this ledger counted physical lines minus two and read ~15 lower).

95. **Listbox/listview field helpers** - the twenty
    colour packers (0x44AA18..0x44AB5C listbox,
    0x44E240..0x44E384 listview, stride 0x24, fields
    in lockstep at +0x14234/+0xC4400 + index*4), the
    two TEXT_AREA quads (0x44A9DC/0x44E1E4, ret 4),
    the TEXT_MODE gated stores and the keyword-0x37
    single stores, in `spt.c` over shared
    pack/quad/gated/store shapes. The listbox and
    listview attrs cores now call them directly
    (`tb_triple_fn`/`lb_triple`/`lv_triple` readers);
    the by-VA `tb_triple` remains for the scrollbar
    colour family. The textbox smalls from #92 moved
    onto the same shared shapes. Refresh/finish
    measure functions (0x44A880, 0x44AB94, 0x44B9FC,
    0x44E090) stay by VA for a later batch.

    **Tested:** the VA-based expectations in
    test_spt became field-effect checks (packed
    0x030201, quad latch/fields for both families);
    all other suites untouched. Full build green, 18
    suites. Live: 26 new hooks install (33
    listbox/listview lines in the log), game stays
    up 25s. Symbols: 26 helper rows added, all
    confirmed from the dumps (766 data rows).

96. **Scrollbar field helpers** - the 0x48ADxx/
    0x48AFxx family behind the scrollbar attrs
    parser: eleven colour packers (fields at
    +0x180.. in dumped order, the 178/17C pair out
    of sequence), six single stores, three pair
    stores (EDX low, EBX high, high stored first)
    and the 0/1/2-gated store, over shared
    pack/pair/gated shapes in `spt.c`; the scrollbar
    attrs core and the scrollbar keyword cases in
    listbox attrs now call them directly, and the
    by-VA `tb_triple` (dead after #95) is gone. The
    keyword-0x39 case in both parsers reads a pair
    but the game helper at 0x48AD3C stores only the
    first int - transcribed (the second int is read
    and dropped). Layout helpers (0x48AD4C,
    0x48AF7C, 0x48B0F8) stay by VA for the finish
    batch.

    **Tested:** VA-based scrollbar expectations in
    test_spt became field checks (packed colour,
    gated store rejecting 77, pair fields; the
    MIN_MAX body case now asserts the pair is
    stored - the old "clamp lives inside it"
    comment was wrong, the helper stores plainly).
    Full build green, 18 suites. Live: 21 new hooks
    install, game stays up 25s. Symbols: 21 helper
    rows added, all confirmed (787 data rows).

97. **Scrollbar finish audit + `scrollbar_rects_48b19c`**
    - aimed at the layout/finish family and found
    layout_a, layout_b, thumb and finish already
    replaced and hooked in the PR-era batches
    (finish splits into scrollbar_finish +
    scrollbar_finish_tail over the ctor ops). The
    fresh transcriptions written for this batch were
    compared store-for-store against the existing
    cores (identical) and deleted; the one genuinely
    missing sibling - the rect reseeder at 0x48B19C
    right after layout_b, doing finish's head stores
    standalone - is now implemented and hooked.

    **Tested:** rect field checks in test_spt,
    cross-check of both layout branches against the
    existing cores during the audit. Full build
    green, 18 suites. Live: hook installs, game
    stays up 25s. Symbols: `scrollbar_rects_48b19c`
    added confirmed (788 data rows).

98. **`listbox_refresh` (0x44A880) and
    `listview_finish` (0x44E090)** - one offset-twin
    core in `spt.c` over a new `ow_font_ops` (the
    DC from 0x4EFA68, font lookup at 0x48D85C
    by the unaligned font-index dword >> 0x18).
    Use that same HDC for SelectObject, font metrics,
    the 0x50-byte face name, font restoration and
    release. GetTextMetricsA writes a 0x38-byte
    TEXTMETRICA (0x44A8D3..E0). Its first dword
    is the row height. If metrics fail, use zero
    rows. The core handles quad seeding, row counts
    and child scrollbar setup when +0x22C is still 0.
    Evaluating this family first showed
    layout_a/layout_b/thumb/finish were already
    replaced (see #97); these two complete the
    measure side. The listbox TEXT_FILE loader at
    0x44B9FC and the 0x44AB94 item helper stay by VA.

    **Tested:** test_spt cases over a recording font
    fake (release argument order and the kept first
    result, quad seeding and the latch, metrics,
    rect copy, child setup gating) for both twins.
    Full build green, 18 suites. Live: hooks install,
    game stays up 25s. Symbols: both rows confirmed
    (788 data rows).

99. **Leader query and player iterator** -
    `net_leader_4367cc` (0x4367CC, newly mapped: the
    1/2/0 outright/tied/not-leader scan over
    0x455704 actives and 0x436BEC scores) and
    `hud_broadcast_text` (`0x471C2C`) in `mission.c`.
    The latter forwards the EAX string in EDX to `0x4740E4`
    at `0x471C54` for each of eight active player records
    (byte +0x10). The receiver checks duplicates at `0x47410B`,
    writes 80-byte slots starting at +0x4654 and tracks count and
    write index at +0x48D8 and +0x48DC. The adjacent routine at
    `0x471C5C` handles damage (batch 121).

    **Tested:** leader outright/tie/beaten/inactive/
    inactive-tie cases and the iterator's record
    selection in test_mission. Full build green, 18
    suites. Live: hooks install, game stays up 25s.
    Symbols: two rows added, one renamed with its
    successor noted (790 data rows).

100. **`listbox_add_item` (0x44AB94, newly mapped)** -
    the item allocator behind the listbox STRING case
    in `spt.c`: current-flag clear, the at-capacity
    4491E8/4493E0 pair, first-free-slot scan over the
    150 item records, pointer-table link, string
    assign through the [0x14106DC] indirect (via the
    #92 textbox text ops), tail marking, and the
    4493E0/44B70C finish. The compares before both
    flag stores are dead in the game (stores are
    unconditional) - transcribed; on the very first
    add the "previous tail" is the new item itself,
    and the next add's head store clears it again,
    which the tests now pin. The listbox STRING case
    still reaches it by VA through the hook (no ops
    plumbing change).

    **Tested:** test_spt cases (slot pick skipping a
    busy slot, table link, self-tail marking then
    head-clear on the second add, full-table -1 with
    no assign). Full build green, 18 suites. Live:
    hook installs, game stays up 25s. Symbols:
    `listbox_add_item` added confirmed (791 data
    rows).

101. **`listbox_load_file` (0x44B9FC, newly mapped)** -
    the TEXT_FILE loader in `spt.c` over #98's font ops
    plus a file ops bundle (size/alloc/read/free and
    the display char-step helpers at
    [0x1410398]/[0x141039C]): refresh first, font
    session, whole-file read into a size+2 malloc, then
    the wrap loop transcribed from the dump (classify
    at the top - newline emission, tab/CR to space -
    measure below with the char-count prefix length,
    word break at the last separator, hard break via
    str_prev, and the first-byte tail gate). The
    listbox attrs TEXT_FILE case still reaches it by
    VA through the hook.

    **Tested:** wrap/emit cases over fakes in test_spt
    (three items from "aaa bbb\ncc" at width limit 4,
    last text, single free, missing-file 0). Two test
    bugs were chased down along the way (a span-cut
    that ate the batch-85 strload test block - restored
    - and the child-pointer setup lost in the same
    move, which was the actual crash).
    test_spt now links mission.obj + mat3.obj. Full
    build green, 18 suites. Live: hook installs, game
    stays up 25s. Symbols: `listbox_load_file` added
    confirmed (792 data rows).

102. **`ui_message_box_res` (0x5023B0)** - the message
    box entry in `mission.c` over direct Win32
    GetStockObject/SetClassLongA and neutral-caller
    helpers (get mode 0x4D94F8, set mode 0x4D94B0,
    hwnd 0x4D99A0 stay by VA). The packed `which`
    argument's low signed byte indexes the
    {buttons, title id, body id} table at 0x52D57C -
    the game reads it through an unaligned dword
    spanning the return address, the core reads the
    byte directly. Title and body load through the
    #85/#87 string cores, the body with the title as
    its va_list slot exactly as dumped. Of note: 18
    NOPs sit where retail derived the dialog answer -
    as shipped the function returns the previous
    class brush from the first SetClassLongA, and the
    ==2 cancel checks in its callers ride on that;
    transcribed as-is. __cdecl varargs, tail-jmp
    thunk; the adapter reads the first insert from
    its own frame like string_load's.

    **Tested:** sequence/order and return-value cases
    over recording fakes in test_spt. Full build
    green, 18 suites. Live: hook installs, game stays
    up 25s. Symbols: row confirmed with the table
    layout and return semantics (792 data rows).

103. **`game_reset_all` (0x4359DC)** - the no-arg
    world reset in `mission.c`: four dword globals
    zeroed, then a 14-call subsystem-reset cascade
    through the stack-neutral regs caller with eax
    threaded call to call as in the game. String ids
    0x75F8..0x7606 (15 loads - the dumped loop exits
    when the counter *becomes* 0x7607) load through
    the #85 string core into the 0x656DB0 block at a
    0x80 stride, cap 0x40, handle slot [0x12B20F8]
    dereferenced by the core like #102. Then
    `mission_end_queue_clear`, three more reset
    calls, word [0x64AC34]=0, and the zeroing loops:
    block 0x64B1D8 at byte offsets +4..+0x408, the
    8-dword stat tables, and both matrices at row
    offsets row*32+4..+32 (dword indices 1..64 -
    index 0 of each matrix is never written, a game
    quirk kept). The block's first dword is zeroed
    only after the matrices, and the final call
    (0x4A2CD8) receives the eax=0x100 loop residue.
    Two of this batch's test failures were the test's
    own (16 expected loads, 64-dword matrix arrays
    where the game writes 65 slots) - one was the
    core's loop bound, fixed against the dump.

    **Tested:** cascade order, string count/stride,
    every zeroed range and the untouched matrix
    index-0 slots in test_mission. Full build green,
    18 suites. Live: hook installs, game stays up
    25s. Symbols: row confirmed with full semantics
    (792 data rows).

104. **Small getters, net forwarders, CD-ROM drive
    tests** - seventeen tiny entries. In
    `mission.c`: `display_obj_47adc0` (returns the
    constant 0x748534) and its neighbour at 0x47ADC8
    (returns [0x5299C4]); the whole 0x455578..0x455630
    forwarder cluster over g_net and the [0x71EAFC]
    session object (`net_game_active` = [g_net+0x14]
    through its 0x4DB2EC tail target, the gated
    0x455584/0x4555A4 reads, `net_local_player`'s
    [session+0x5C] -> find-by-id chain, and siblings) -
    the 4-byte field getters they jump to are inlined
    in the cores, the find-by-id helpers stay by VA
    through the neutral caller; the session split-word
    pair (`net_split_4f70e8` / `net_combine_4f7100`,
    word-zeroing stores kept) and its +0x208 mutex
    wrappers over direct Win32 WaitForSingleObject /
    ReleaseMutex. In `cd_find.c`: `drive_is_cdrom`
    and `cd_next_cdrom_drive` over the existing
    drive_type seam (the game inlines the former into
    the latter; the core calls it). The dumps also
    exposed the surrounding 4-byte accessor families
    (display +0x6C, net +0x48..+0x70 getters/setters,
    the 0x4DB2EC/0x4F617C tails): too small for the
    5-byte patch, mapped with symbol rows instead of
    hooks. Housekeeping from the same dumps:
    `local_player_435af0` was already hooked as
    local_player but its row still said guess (now
    confirmed/reimplemented), and `savegame_path` is
    an EAX+0x24 field getter - the "outwars.sav"
    strcpy is an unmapped neighbour near 0x482590.

    **Tested:** every getter/forwarder branch
    (active/inactive gate, VA/edx/eax of the finder
    calls), split/combine round-trip through a
    dirtied +0x6C, mutex handle/-1 forwarding in
    test_mission; clamp/walk/miss edges of the drive
    pair in test_cd_find. Full build green, 18
    suites. Live: all 17 hooks install, game stays
    up 25s. Symbols: 31 rows added, 9 updated (823
    data rows).

105. **The session slot finders/setters**
    (0x4F5B44..0x4F610C, 22 entries) - the matrix
    batch #104 called by VA, now replaced in
    `mission.c` over one shared scan core: 8 slot
    pointers at obj+8, first match wins. Checked
    variants range-check the id to 0..7 and match
    [slot+0xC]; unchecked variants match [slot+0]
    with any key; projections return the slot,
    slot+0x18/+0x98, [slot+0]/+8/+0xC/+0x10, or the
    1..4-selector stride fields at +0x118..0x124,
    with 0/-1 miss defaults as dumped. The setters
    (+8, +0xC, +0x10 store-vs-masked-merge and the
    inverted merge-vs-bit-clear pair, stride stores)
    keep their return residues exactly: 9 on a match
    (the loop breaks by setting the counter to 8 and
    incrementing), 8 on an in-range miss, the object
    pointer itself for an out-of-range checked id,
    the selector for the stride setters, and - for
    0x4F5FDC's bit-clear path only - the new field
    value. Slots are dereferenced unchecked, as in
    the game. Batch #104's forwarders still call
    these by VA and now land in the replacements.

    **Tested:** hit/miss/out-of-range per projection,
    selector edges, every setter's store form and
    residue return in test_mission. Full build
    green, 18 suites. Live: all 22 hooks install,
    game stays up 25s. Symbols: 18 rows added, the
    4 batch-104 likely finder rows confirmed (841
    data rows, 359 of 438 mapped functions
    reimplemented).

106. **Display selector family, savegame name, net
    start/close** (14 entries) - the [0x5299C4]
    selector setter (0x47ADD0) and its sete/setne
    tests, two more constant getters (0x47AE10/
    0x47AE18, on the #104 identity core), the
    "outwars.sav" pair-copy at 0x482590, the +0x68/
    +0xE8 lstrcpyA string fields (the +0x68 pointer
    getter is 4 bytes in imm8 form and stays mapped),
    `net_start` with its [0x71EC54] notify pair, the
    offline gate at 0x4555F0 (mapped as net_send but
    in fact local-id-or--1), and `net_close_455c84` -
    the first replacement to forward the incoming
    EBX as a stack word (0x4DC328 is `ret 8`; stack[0]
    = incoming EBX, stack[1] = role-1 from the batch
    #105 finder called as a core).

    **Tested:** selector set/test both ways, pair-copy
    odd/even lengths without overrun, string-field
    copies, net_start call order and started flag,
    notify empty/installed paths, and the close
    packet's full register/stack frame in
    test_mission. Full build green, 18 suites. Live:
    all 14 hooks install, game stays up 25s. Symbols:
    12 rows added, 3 confirmed (853 data rows, 373 of
    450 mapped functions reimplemented).

107. **Tiny utility entries** - `file_set_buffer`
    (the FA3474/FA3470 store pair in `ff.c`),
    `snd_exists_4d2ee4` (the 50-record id scan in
    `mission.c`, transcribed register-faithfully: its
    xor al,al / mov al,1 exits keep the scan counter -
    or the incoming EAX on the muted/off gates - above
    AL), and `insert_disc_4d9980` in `cd_find.c`. The
    last resolves the old "dialog thunk" guess from the
    dumps: with [0x12B20EC] clear it bounces off the
    `pop edx; ret` stub at 0x4D9520 and simply returns;
    armed, it is a Watcom longjmp (jmp_buf 0x12B20B8,
    value 2) through 0x50BCC3, which the replacement
    reaches through the neutral caller.

    **Tested:** buffer/size stores in test_ff,
    hit/no-handle/miss/muted/off residues in
    test_mission, disarmed return and armed
    buf/value forwarding in test_cd_find. Full build
    green, 18 suites. Live: all 3 hooks install, game
    stays up 25s. Symbols: 3 rows confirmed (853 data
    rows, 376 of 450 mapped functions reimplemented).

108. **Effect constructors + `time_now_us`** - the
    three pool constructors at 0x4E7020/0x4E70A0/
    0x4E7138 (the last two newly mapped) over the
    no-arg pool allocator at 0x4E7258, with their x87
    float fields transcribed in double (256.0
    half-extent scale, radius and its square, the
    1/4096 position scale at 0x4E70A0); stack-arg
    watcall entries on tail-jmp thunks (ret 4 /
    ret 0xC as dumped). Plus `time_now_us`
    (0x4CC318): the QPC path modelled as
    (hi*2^32 + lo) * [0xF90004] truncated through
    int64 (float_round's chop), the flag rewritten
    with QueryPerformanceCounter's BOOL exactly as
    dumped, and timeGetTime read through the game's
    own _INMM import slot so the GOG wrapper's
    behaviour is preserved. Housekeeping: the
    batch-70 `spt_parse_listbox_body` /
    `spt_parse_runanimation_body` symbol rows never
    got their reimplemented marks; both cores were
    cross-checked against fresh dumps (keyword sets
    and field stores match) and the rows are now
    confirmed.

    **Tested:** every field and float of the three
    constructors plus the allocation-failure path,
    both clock paths, in test_mission. Full build
    green, 18 suites. Live: all 4 hooks install,
    game stays up 25s. Symbols: 2 rows added, 4
    confirmed/updated (855 data rows, 382 of 452
    mapped functions reimplemented).

109. **First COM-facing wrappers** - introduces the
    `ow_d3d_ops` vtable seam (stdcall this-first
    calls in the proxy) with three small entries in
    `render.c`: `d3d_set_texture_filter` (cached
    gate at [0x1355B34], two SetRenderStates),
    `d3d_release_device` (ordered Releases with the
    0x4D470C call kept by VA on the threaded EAX
    residue), and `ddraw_get_caps` (struct zeroing
    in dumped order, GetCaps, four flag extracts,
    HRESULT passthrough).

    **Tested:** filter cache/store/modes, release
    order + zeroing + residue + empty-object path,
    caps flag extraction and error passthrough in
    test_render over recording fakes. Full build
    green, 18 suites. Live: all 3 hooks install,
    game stays up 25s (shell-level evidence only -
    the D3D device paths need interactive gameplay
    to exercise). Symbols: 3 rows confirmed (855
    data rows, 385 of 452 mapped functions
    reimplemented).

110. **Surface/clipper/device creation** - five more
    COM entries on the `ow_d3d_ops` seam:
    `ddraw_create_surface` (desc built in dumped
    field order, surfaces counter at [0x1355BB0]),
    its 0x4EF050 release sibling, the clipper
    attach/detach pair (message-box 0xB/0xC on the
    masked HRESULT, incoming-ESI return residue
    captured by a bespoke thunk), and
    `d3d_create_device` end to end (CreateDevice,
    viewport create/add, the 0x2C viewport struct,
    SetViewport2/SetCurrentViewport, then 0x4F0A8C
    and `d3d_viewport_setup` by VA; the 0x1355958
    helper argument comes through globals since the
    loader relocates that constant in the original).
    The mystery sibling at 0x4EF080 (single vcall at
    [iface+0x0C] without a vtable deref) is left
    unmapped until its call convention is pinned.

    **Tested:** desc fields/flags/counter both ways,
    release paths, clipper create/attach/failure/
    residue/detach, and the full device-creation
    sequence incl. viewport struct bytes and the
    SetViewport2 error stop, in test_render. Full
    build green, 18 suites. Live: all 5 hooks
    install, game stays up 25s (shell-level only).
    Symbols: 2 rows added, 3 confirmed (857 data
    rows, 390 of 454 mapped functions reimplemented).

111. **`display_set_mode` (0x4EED54)** - the mode
    switcher in `render.c`, reusing the #109/#110
    cores directly (release/create device) with the
    rest by VA: mode-table lookup (EDX/EBX/ECX
    triples), the windowed style rewrite and cached
    SetCooperativeLevel (cache stored before the
    call, as dumped), the fullscreen ShowCursor
    dance, and the long tail including the GOG
    build's NOP'd-out [obj+0x70] gate before
    0x4F0350 (transcribed as an unconditional call
    with a frame pointer, matching the shipped
    bytes). The original passes the DD vtable
    value in EDX to the windowed clipper attach.
    The replacement now passes zero and checks
    CreateDevice before the caps helper. It can
    retry a rejected windowed system-memory
    surface once in video memory. See the
    [dgVoodoo2 tests](renderer.md#direct3d-on-dgvoodoo2)
    for the exact error and ownership rules.
    test_render links cd_find.obj for the
    insert-disc core.

    **Tested:** windowed happy path (table index,
    stored dims/extents, style mask, coop set),
    coop-failure message path, both fullscreen
    outcomes and the D3D release/create round trip
    in test_render. Full build green, 18 suites.
    Live: hook installs, game stays up 25s
    (shell-level only). Symbols: row confirmed
    (857 data rows, 391 of 454 mapped functions
    reimplemented).

112. **Fullscreen/flip-chain cluster** - five more
    display entries on the expanded `ow_d3d_ops`
    seam: `display_set_fullscreen` and its windowed
    twin at 0x4EF210 (the body `display_set_mode`
    carries inlined - transcribed separately from
    its own dump, including its [obj+0x70]=0 store),
    `display_create_flip_chain` with its gated
    three-try caps ladder and explicit-back-buffer
    upgrade, the 0x4EF2B8 windowed surface pair, and
    the 0x4EF1F0 ShowCursor gate (returns the old
    cached value). The three-insert message-box call
    and the remaining vcalls (SetDisplayMode,
    GetAttachedSurface, GetSurfaceDesc) join the
    seam here.

    **Tested:** flip caps ladder (incl. the gated
    E_FAIL entry), surface pair caps/marker,
    fullscreen style/coop/mode plus the message-5
    failure, windowed twin, cursor gate in
    test_render. Full build green, 18 suites. Live:
    all 5 hooks install, game stays up 25s
    (shell-level only). Symbols: 3 rows added, 2
    confirmed (860 data rows, 396 of 457 mapped
    functions reimplemented).

113. **`d3d_viewport_setup` (0x4F1098)** - the two
    material creations (background from the fog
    colour via the 0x4F11A0 helper kept by VA, white
    material whose handle lands at obj+0x4C); only
    the CreateMaterial HRESULTs gate the return,
    the GetHandle/SetBackground/SetMaterial results
    are discarded as dumped.

    **Tested:** material slots, fog-colour byte
    unpacking, background handle, white-material
    struct bytes, create failure in test_render.
    Full build green, 18 suites. Live: hook installs,
    game stays up 25s (shell-level only). Symbols:
    row confirmed (860 data rows, 397 of 457 mapped
    functions reimplemented).

114. **`d3d_set_background_colour_4f11a0`** - the
    fog-colour material setter (newly mapped):
    E_FAIL gates, byte-scaled diffuse through the
    1/255 double at [0x524BE1] (supplied via globals
    so `d3d_viewport_setup` (#113) now calls the core
    directly instead of the VA). The fild-word reads
    of single bytes are modelled as byte & 0xFF.

    **Tested:** gates, diffuse floats, ramp value in
    test_render (the colour-unpack check now reads
    the first SetMaterial struct). Full build green,
    18 suites. Live: hook installs, game stays up
    25s (shell-level only). Symbols: row added (861
    data rows, 398 of 458 mapped functions
    reimplemented).

115. **`net_session_update` + string accessors** -
    the DPSESSIONDESC2 fill from the inner session
    object (its 4-byte getters inlined, SetSessionDesc
    through the COM adapter). At `0x4DA91F` the game reserves
    0x84 stack bytes. `0x4DA927` passes ESP in EAX to the
    error-frame initializer at `0x50C660`. This runs **before**
    the +0x14 session gate, including in single-player. Passing
    zero caused a write to address zero at `0x50C66D` on the
    `mission_start` route. The C core supplies a local frame
    and preserves the early EAX result. This batch also covers the
    +0xF4/+0x174 lstrcpyA string setter/getter pairs
    beside it. The surrounding +0x54/+0x58/+0x64/+0x74
    accessor family is 4-byte bodies: mapped with
    symbol rows. test_render's ops table gained the
    matching fake slot.

    **Tested.** A fake initializer writes the full frame on both
    sides of the gate. The suite checks the early return, every desc field
    (incl. the combined pair and desc+0x4C tail),
    SetSessionDesc target/pointer, string copies in
    test_mission. Full build green, 18 suites. Live:
    all 5 hooks install, game stays up 25s. Symbols:
    11 rows added, 1 confirmed (872 data rows, 403
    of 469 mapped functions reimplemented).

116. **`net_host` / `net_join` + player helpers** -
    the DirectPlay session openers in `mission.c`
    use Open, Close, GetCaps and GetSessionDesc.
    DPSESSIONDESC2 fills (the app GUID is a pointer
    field at [obj+0x2BC8] - the movsd source is its
    pointee, caught by the new test), the failure
    unwind (Close only on the create-player edge in
    host), join's size-then-malloc desc readback
    folded into the inner object, and the shared
    local-player registration (reset/claim/bump
    helpers at 0x4F581C/44/7C plus the batch-#105
    slot writers). 0x4DB188, malloc/free and operator
    new stay by VA. Both host variants (`0x4DAA60`,
    `0x4DACEC`) call GetCaps at vtable +0x38 after
    Open with inner +0x248 and flags 0. Join
    (`0x4DAF7C`) reads the session description.
    The increment at `0x4F5823` clears all eight
    claim slots (+0x28 through +0x44). See
    [the paired test](multiplayer.md#offline-session-test)
    for the current host and guest checks.

    **Tested:** E_FAIL gate, desc fields/GUID copy,
    open flags, registration side effects (claim
    marked, new stored), join readback folds and
    name copy, helpers standalone, in test_mission.
    Full build green, 18 suites. Live: all 6 hooks
    install, game stays up 25s (shell-level only -
    no network session exercised). Symbols: 4 rows
    added, 2 confirmed (876 data rows, 409 of 473
    mapped functions reimplemented).

117. **`net_host_4dacec`** - the second host entry:
    desc tail fields from the saved EDX/EBX/ECX and
    one stack int (ret 4, tail-jmp thunk), both name
    strings set, otherwise the #116 flow. Two slips
    caught along the way: the new core first landed
    inside `ow_net_join` (relocated, join verified
    intact) and the hook signature's 8th byte came
    from the wrong instruction (live log refused it;
    fixed to 0xC5).

    **Tested:** desc tail fields and both name
    strings in test_mission. Full build green, 18
    suites. Live: hook installs, game stays up 25s.
    Symbols: row added (877 data rows, 410 of 474
    mapped functions reimplemented).

119. **`net_init` + shutdown + name pair** - the
    constructor/destructor around g_net: three
    operator-new sub-objects with their VA ctors,
    the 1/0 field pattern, the four skip-first-slot
    table wipes at 0x12B210C (stride overlap means
    only the very first dword survives - a test
    expectation had to be corrected to the dumped
    loop), shutdown's ordered dtor+delete pairs and
    its dead repeated release blocks, and the
    +0x2B40 name setter/getter. The shutdown hook
    signature first came from the desynced span dump
    (phantom push edx); re-dumped from the exact VA.

    **Tested:** sub-object slots/sizes, GUID kept,
    field pattern, table wipe coverage, shutdown
    close/release counts and zeroing, name round trip
    in test_mission. Full build green, 18 suites.
    Live: all 4 hooks install, game stays up 25s.
    Symbols: 3 rows added, 1 confirmed (882 data
    rows, 417 of 479 mapped functions reimplemented).

120. **`rand_seed_ptr` + particle/comet spawns** -
    the three-instruction seed getter in `crt.c`
    (its adapter calls the [0x52DBAC] thread-data
    import slot), `particle_spawn` over the 100-slot
    pool at 0x6488F8 and `comet_spawn`'s stack-record
    build in `mission.c` (rand and the spawn sink by
    VA). Incident note: the first live deployment in
    this batch hit ENOSPC mid-copy (276 MB free on
    C:), which deleted the deployed DLL - the
    "alive" reading taken then was the *unproxied*
    game and has been discarded; the copy was retried,
    hash-verified against the build, and the live
    check re-run below. C: is nearly full (large
    unrelated TEMP trees) - future live runs may
    need space freed first.

    **Tested:** seed offset/round-trip in test_crt;
    slot scan/kind gate/full pool, comet record
    fields with scripted rand in test_mission. Full
    build green, 18 suites. Live (hash-verified DLL):
    all 3 hooks install, game stays up 25s. Symbols:
    3 rows confirmed (882 data rows, 420 of 479
    mapped functions reimplemented).

121. **`player_take_hit` (`0x471C5C`).** The slot at `0x526CF4`
    points here. The player record is in EAX, the amount or
    special mode in EBX and a direction pointer on the stack.
    The routine updates health (+0x20), armor (+0x4604), hit timer
    (+0xAA) and effects. `mission.c` models the overlapping words
    in its stack frame. The first launch fault led to temporarily
    disabling the hook. Its cause was inconclusive. Batch 142
    restored the hook after startup fixes.

    **Tested.** `hit121_cases` checks the early gates, hit effects,
    the record pointer returned for mode -4 (`0x471CE7`), remaining
    health on a surviving hit (`0x471FED`) and the signed byte at
    +0x47 copied to `0x748510` on network death (`0x47206E`).
    The [mission comparison](phase2-batch-log.md) covers two controlled
    calls against the original.

    Coda's 10 December pickup corrected the direction components passed to
    `atan2_fixed` at `0x471D1F`. The GOG game passes Y in the signed low
    word and X in the signed high word, both negated. The Watcom mission
    suite verifies the rear indicator at heading zero, normalization of a
    zero high word, and hit-particle flags using a full kind-12 record.
    Live multiplayer and visual hit indicators remain unverified.

118. **`d3d_query` + release-all + device caps** -
    the QueryInterface entry (state seeding at
    0x1355B30, fog byte through the 0x4E7E84 VA), the
    0x4F06AC release-all companion of #109, and the
    0x4F06EC caps extraction the device creation in
    #110 kept by VA - now a core. Caught here: the
    linear-sweep span dump had desynced before
    0x4F06AC (a phantom push edi poisoned the hook
    signature; the body re-verified from the exact
    VA matches the transcription).

    **Tested:** QI forwarding + state seeds, release
    ordering/count, caps source selection/flags/
    defaults in test_render. Full build green, 18
    suites. Live: all 3 hooks install, game stays up
    25s. Symbols: 2 rows added, 1 confirmed (879
    data rows, 413 of 476 mapped functions
    reimplemented).

122. **`mission_load_assets` + `net_player_present_455704`
    + `strnicmp`** - the unit-model list builder at
    0x48CFB0 (full read from the exact VA: setup
    records at 0xA04630 stride 0x1C, name index
    (int8)rec[5] + 2*(int8)rec[6] from the unaligned
    sar-0x18 loads, table selected by world+0x138
    across 0x529D88/0x529DB0/0x529D60 - the 30 marine
    names at 0x523464 - sprintf "%s.dpc" at 0x523423
    built by hand in the core, dedup over
    world+0xAA4 entries under strnicmp on the shorter
    string, so a shorter prefix entry suppresses a
    longer name exactly as in the original). The
    gate at entry tests only AL of net_game_active,
    kept byte-exact. The 0x455704 slot-presence
    helper (10 callers, previously unnamed) and the
    Watcom strnicmp at 0x500AE9 (folds A-Z only,
    returns the folded byte difference, signed n
    tested at the loop head) are replaced with it;
    the present check calls the batch-105
    ow_net_find_slot_4f5b44 core directly. The
    mission_start ops wrapper still calls 0x48CFB0
    by VA, which now detours here.

    **Tested:** strnicmp fold/difference/cutoff/NUL
    and negative-n cases in test_crt; solo and net
    paths, selector mapping, signed record bytes,
    class-clear flag and writeback, the AL-only
    gate, exact/case/prefix dedup, and the presence
    bounds in test_mission (assets122_cases). Full
    build green, 18 suites. Live (hash-verified
    DLL): all 3 hooks install (414 distinct installs
    in owhook.log, no mismatch warnings) and the
    game stayed up 30s at the shell; the functions
    fire on mission load, so in-mission behavior is
    not yet verified. Symbols: 2 rows added, 1
    confirmed from guess (884 data rows, 423 of 481
    mapped functions reimplemented).

123. **`snd_load_4d2f20` + `snd_free_4d31d4` +
    `snd_channel_done_4d32ac`** - the QMIXER sound
    slots. The indirect calls in the dump are
    QMIXER.dll IAT entries (QSWaveMixEnableChannel
    and kin at 0x1410918..); the batch adds a typed
    ow_qmixer_ops seam resolved through those slots
    in the proxy. snd_load claims the first
    (id -1, wave 0) pair at 0x12855B8 - including
    the id-of--1 claim-then-refuse quirk - enables
    the channel, takes the wave from the stdcall
    loader 0x4D363C by VA through the stack-neutral
    regs caller (register fields carry the dumped
    residues), and sets the polar position from a
    copy of 0x12857A0; it returns 0 on load, which
    corrects the symbol comment's old guess (its
    only callers, in sound_play_named, treat 0 as
    loaded and now detour here). snd_free reproduces
    the once-only error-0xB message (GetLastError /
    GetErrorText against error 0x12's text, flag
    0xFA3724) and the pair clearing, with the early
    gates returning without clearing; the message
    goes to ui_message_box_res by VA. The 0x4D2FF8
    sibling (3 stack args, play-position phase) and
    snd_play stay for a later batch.

    **Tested:** load gates/first-free/id--1/full,
    VA stack args and polar copy, free
    gates/clearing and the error-message matrix
    (0xB match once, differing text, other error),
    channel-done gates and forwarding, all over
    recording fake QMIXER ops in test_mission
    (snd123_cases). Full build green, 18 suites.
    Live (hash-verified DLL): all 3 hooks install
    (417 distinct installs, no warnings), game
    stayed up 30s at the shell; first real firing
    still needs a mission with sound. Symbols: 2
    rows added, snd_load confirmed and its return
    sense corrected (886 data rows, 426 of 483
    mapped functions reimplemented).

124. **`snd_play_4d32e0` + `snd_free_callback_4d2ff8`
    + `snd_stop_4d34f0`** - the rest of the QMIXER
    family, over batch 123's seam extended with
    QSWaveMixGetPlayPosition, QSWaveMixSetVolume,
    QSWaveMixPlayEx and QSWaveMixFlushChannel. The
    family's six near-identical error-0xB reports
    converge on one core helper that also reproduces
    the EAX each block leaves, because snd_play's
    callers keep its return (incoming object on the
    gates, scan index on a waveless match, found*8
    on an empty pair - found otherwise starts at 0,
    so an unmatched id with a loaded pair 0 plays
    pair 0 exactly as dumped). The 0x4D2FF8 callback
    has no direct callers: snd_play hands its address
    to QMIXER in the PlayEx params (zeroed 0x24
    block, callback at +0xC, found index at +0x10),
    so its adapter supplies the original VA and the
    hook detours QMIXER's calls; being __stdcall it
    takes the stack-copying thunk (ret 0xC) first
    used for colour_lerp. It keeps the wave while
    the play position's second out-dword equals its
    a2 argument. snd_stop is SetVolume 0 +
    FlushChannel under the family gates.

    **Tested:** play gates and EAX residues, scan
    outcomes (waveless, no match), volume halving,
    params block, PlayEx/SetVolume error flows;
    callback keep/passed/done/negative-slot paths;
    stop order and gates, over the same recording
    fakes (snd124_cases). Full build green, 18
    suites. Live (hash-verified DLL): all 3 hooks
    install (420 distinct installs, no warnings),
    game stayed up 30s at the shell; first real
    firing still needs a mission with sound, and
    the callback's first live invocation comes
    through QMIXER, not a game call site. Symbols:
    2 rows added, snd_play confirmed (888 data
    rows, 429 of 485 mapped functions
    reimplemented).

125. **`lightning_sweep` + `sin_4c51c4`** - the
    per-frame bolt animator at 0x4385C4 (full read
    from the exact VA: 183 instructions) and the
    sine-only table helper it and the renderer
    call. The interpolation is the x87 chain
    trunc((float)(d*i) * 0.0625 + base) with the
    constant read back out of the exe at 0x520ED0
    (exactly 1/16, so the core's double product is
    exact where the 80-bit original is, and the
    cast reproduces float_round's chop). Points
    land in the same +4..+0xCC area
    lightning_bolt_spawn fills, target/base fields
    are re-read per point as dumped, rand stays by
    VA, and the distance is the batch-#105-era
    ow_vec3_distance core. sin_4c51c4 duplicates
    ow_sin_cos' sine folds raw, including the
    negative-full-turn table[-1] read that
    ow_sin_cos documents as cleaned up for its i16
    inputs; mission.o now needs angles.o, so the
    build script's test link lines for mission and
    spt gain it.

    **Tested:** sin_4c51c4 against ow_sin_cos'
    sine over the real sintab across +/-8192 in
    test_angles (step chosen to skip the raw
    full-turn read, which is then checked
    separately over a guarded table copy);
    endpoints, phase advance/wrap, tapered sine
    and damp-flag z values hand-computed over a
    ramp table, jitter branch offsets from a
    scripted rand (distance 440 -> half 13), and
    the count/inactive gates in test_mission
    (lt125_cases). Full build green, 18 suites.
    Live (hash-verified DLL): both hooks install
    (422 distinct installs, no warnings), game
    stayed up 30s at the shell. Symbols: 1 row
    added, lightning_sweep confirmed (889 data
    rows, 431 of 486 mapped functions
    reimplemented).

126. **`mission_post_ramps_setup` +
    `player_records_base_472714`** - the post-load
    setup at 0x435668 (212 instructions from the
    exact VA; the symbol name is a Phase-1 guess
    and no ramps are touched). An orchestrator in
    the mission_start style: entry registers are
    threaded through the core as locals so each of
    the 28 still-unnamed VA callees sees the
    dumped residues, replaced callees
    (net_game_active, player_record, world_get,
    angles_to_matrix, render_set_clip_range,
    string_load) run as cores, and the 6-byte
    records-base getter directly above
    player_record is hooked with it. One overlap
    worth recording: the stamp word the net loop
    writes at record+0x38 is the high word of the
    +0x36 dword the session-slot walk then passes
    on, so those EDX values are the stamps (the
    test caught an expectation to the contrary).
    The mission and spt test link lines gain
    world/render/cd_find for the new core calls.

    **Tested:** solo append + full-table -1 path,
    net flag/count gates both ways, 8-player
    appends with table values and +0x38 stamps,
    session-slot local/non-local routing, EBX
    carry into 0x46E4C0, the 0x438244 stack args,
    field zeroing with the identity matrix rebuild,
    clip-range float, and the closing string_load,
    over recording VA fakes (pl126_cases). Full
    build green, 18 suites. Live (hash-verified
    DLL): both hooks install (424 distinct
    installs, no warnings), game stayed up 30s at
    the shell; the function fires on mission start,
    so its cascades are not yet live-verified.
    Symbols: 1 row added, mission_post_ramps_setup
    confirmed with its real behavior (890 data
    rows, 433 of 487 mapped functions
    reimplemented).

127. **`ddraw_init`** - the renderer entry at
    0x4EE4AC (full read from the exact VA). The
    d3d ops seam grows the Win32/DDraw calls it
    needs (client rect/DC/metrics/caps through
    the proxy's own Win32 declarations,
    DirectDrawCreate/EnumerateA through the exe's
    import thunks, EnumDisplayModes on the COM
    vtable). Batch 151 folds in the HWND getter. The config helpers,
    0x4EEB28 (replaced in batch 145) and the mode sort stay by VA with
    dumped arguments, and the three message boxes
    go to ui_message_box_res by VA so the no-insert
    forms stay exact. Two dumped quirks are kept:
    the create sequence treats the post-QI
    Release result as the HRESULT (so success
    requires it to read 0), and the cooperative
    level is only set on an already-live device or
    around mode enumeration, never on first
    create. The cleanup/retry/guid logic follows
    the asm branch for branch, including both
    software early-outs.

    **Tested:** fresh create (window block counts,
    QI/release, HAL copy, coop 0x17->8 sequence),
    closed-gate DDERR, both named error messages
    plus the generic low-bits form, config-GUID
    fallback to NULL with the D3D flag path,
    software early-out, and re-init releases, in
    test_render (ddinit127_cases). Full build
    green, 18 suites. Live (hash-verified DLL):
    the hook installs (425 distinct installs, no
    warnings) and the game stayed up 30s at the
    shell - the shell does create its device, but
    with no live-call logging on this hook the
    firing itself is not separately proven.
    Symbols: ddraw_init confirmed (890 data rows,
    434 of 487 mapped functions reimplemented).

128. **Surface present + HAL probe trio** - the
    full read from 0x4F2BF4 corrects the Phase 1
    symbol guess: 0x4F2BF4 is the windowed
    surface present (pre-blit under [obj+0x9C],
    client-rect Blt of the work surface at an
    explicit or cursor-derived origin, globals
    stamped), not a hardware probe. The real
    probe is the DirectDrawEnumerateA callback at
    0x4F2DFC behind the 11-byte wrapper 0x4F2DE8:
    per-device throwaway create + QI, FindDevice
    HAL search (hardware = device-desc byte
    +0x21 & 0x13), DDERR 0x887600DE stops the
    enumeration, and only the primary or a
    hardware device earns a 0x508 record (cap 5)
    with its modes enumerated between
    cooperative 0x17/8 and sorted. Both reuse
    the d3d ops seam; the coop setter (cached
    level 0x52D2C8) and mode sort stay by VA.
    One dumped quirk kept, as in ddraw_init:
    the post-QI Release result is the HRESULT
    the next stage branches on.

    **Tested:** explicit-origin intersected
    blit + rect/surface stamps, cursor origin
    through ScreenToClient, pre-blit flag form,
    no-surface early-out; wrapper forwarding;
    callback primary/HAL/software-skip/DDERR
    paths with name/description/GUID record
    stamps, in test_render (present128_cases).
    The asm settled one test expectation (the
    0x13 mask, so a 0x10 desc byte still counts
    as hardware). Full build green, 18 suites.
    Live (hash-verified DLL): all three hooks
    install (428 distinct installs, no
    warnings), game stayed up 30s at the shell;
    the probe fires during device setup, the
    present during windowed drawing, so neither
    firing is separately proven here. Symbols:
    0x4F2BF4 renamed surface_present_4f2bf4
    (confirmed), 2 rows added for the wrapper
    and callback (892 data rows, 437 of 489
    mapped functions reimplemented); the same
    correction is applied in renderer.md and
    handoff.md.

129. **`dpc_tpc_load_named`** - the standalone
    environment-model loader at 0x48D3A8 (full
    read from the exact VA, cross-checked
    against a Ghidra decompile; the two agree
    instruction for instruction, including the
    quirks). It builds NAME.DPC/NAME.TPC,
    publishes the .dpc buffer through the
    0x4DD420 setter (modelled as the
    current_data store, like units_load), reads
    the .tpc and fills g_textures from slot 0:
    bad magic/version calls the fatal at
    0x500B3D and carries on if it returns; the
    count is the signed 16-bit word at +12
    (tpc_load reads the full dword); plain
    entries read packed w/h 4 bytes earlier
    than tpc_load and store a NULL palette,
    whose 256-word colour-0 scan then
    dereferences address 0 - a latent original
    bug, transcribed as dumped (2,256 of 6,623
    shipped .tpc entries are plain; whether the
    three callers ever feed it one is unproven).
    The palette is always replaced through
    0x4FEDB8 by VA, the first entry's palette is
    expanded to the RGB array at 0xF84734, and
    the tail reads the .dpc and calls
    environment_dpc_setup with the timestamp.

    **Tested:** two own-palette entries (paths,
    current-data stamp, dims/mode/pixels,
    colour-0 flag both ways, converter
    registers + stack words, palette left
    byte-identical by the scan, RGB expansion
    bytes for three known words), bad
    magic/version fatal-and-continue, and the
    negative-16-bit-count skip, in test_tpc
    (named129_cases). The plain-entry scan is
    deliberately not unit-tested: it reads
    page 0 like the original, which a test
    process cannot do. Two RGB byte
    expectations were corrected against the
    asm masks during testing (the core was
    right both times). Full build green, 18
    suites. Live (hash-verified DLL): the hook
    installs (429 distinct installs, no
    warnings), game stayed up 30s at the shell;
    it fires on model load, so the firing is
    not yet live-verified. Symbols:
    dpc_tpc_load_named confirmed with its real
    behavior (892 data rows, 438 of 489 mapped
    functions reimplemented).

130. **`net_build_address`** - the DirectPlay
    compound-address builder at 0x4D9F24 (full
    read from the exact VA, esp-relative frame
    reconciled against a Ghidra decompile).
    Lobby create stays by VA (j_ord4 through
    call_regs with dumped stack args); QI,
    Release and CreateCompoundAddress go
    through COM ops; the string copies reuse
    the textbox assign/measure indirects at
    [0x14106DC]/[0x14106E4], and the
    GlobalAlloc/Lock/Handle/Unlock/Free slots
    at [0x1410678]-[0x1410688] get typed
    wrappers in the proxy. Quirks kept: only
    0x8877001E from the size probe continues;
    success returns 0 without releasing either
    lobby interface (the buffer's ownership
    passes to the caller, the interfaces
    leak); the unknown-kind element takes the
    raw dword at record+0 as its data pointer;
    cleanup calls GlobalHandle twice, once
    for the unlock and once for the free.

    **Tested:** TCP/IP success (element bytes,
    string copy + length-with-NUL, probe/fill
    call forms, alloc flags/bytes, single
    lobby release), modem's three elements,
    serial and unknown single-element forms,
    and the create/QI/first-CCA/lock/second-CCA
    failure ladder with its exact release and
    global-free counts, in test_mission
    (addr130_cases). Full build green, 18
    suites. Live (hash-verified DLL): the hook
    installs (430 distinct installs, no
    warnings), game stayed up 30s at the shell;
    it fires on net setup, so the firing is
    not yet live-verified. Symbols:
    net_build_address confirmed (892 data rows,
    439 of 489 mapped functions
    reimplemented).

131. **`texture_upload_507c34`** - the Direct3D
    texture creation at 0x507C34 (full read from
    the exact VA; the esp-relative frame was
    normalized mechanically - displacements
    shrink as pushes accumulate - and the result
    cross-checked against the COM call shapes).
    The scale adjuster 0x5079B8 and the pixel
    copy 0x5081B4 stay by VA (the copy's 10
    stack words get a new wide neutral caller,
    ow_regs14_neutral + ow_cb_args10); the
    record cleaner 0x508D8C runs on entry and
    on checked failures; new COM ops ride on
    ow_d3d_ops (appended: addref, +0x40/+0x90
    getters, CreatePalette, SetPalette,
    SetColorKey, texture +0xC/+0x14). Quirks
    kept: the +0x90 factory interface is
    released and then used anyway; device-chain
    failures return 0 while later checked
    failures return the HRESULT after the
    cleaner. A palette is created for bit depths
    up to 8 (desc+0x54, 0x507E61 to 0x507FA6
    and 0x507FCE). The colour key picks
    {FF,FF} or {0,0} by this depth and the
    template popcount; scaled dims truncate
    through float_round's chop (C cast from
    double here).

    **Tested:** caps path end-to-end (desc
    bytes, both caps stamps, dest record
    fields, palette ARGB expansion for four
    known words, SetPalette/colour-key/Load
    calls, the 10-word copy arguments register
    by register, five releases), the
    single-surface AddRef, high index at 8 bpp
    and low index at 16 bpp,
    no-device and get-target early-outs, the
    CreateSurface/copy/GetHandle failure rungs
    with cleaner counts, and both colour-key
    forms plus its popcount veto, in
    test_render (upload131_cases). Full build
    green, 18 suites. Live (hash-verified
    DLL): the hook installs (431 distinct
    installs, no warnings), game stayed up 30s
    at the shell; it fires on texture bind in
    mission load, so the firing is not yet
    live-verified. Symbols:
    texture_upload_507c34 confirmed (892 data
    rows, 440 of 489 mapped functions
    reimplemented).

132. **`light_accumulate`** - the per-polygon
    dynamic lighting at 0x4D6884 (full read from
    the exact VA). No register inputs: everything
    rides on the 0x1291Dxx render globals, which
    the core takes as a pointers struct. The
    replaced sin_4c51c4 core is called directly
    (angles.o joins the render test link).
    Quirks kept: an in-range point light returns
    from the whole function immediately, before
    the renderFlags 0x80 magnitude check; the
    sin sums clamp by signed bit-pattern
    comparison against 8191.0f; the per-corner
    cursor advances twice across three corners
    (0x4D6CFB and 0x4D6D68). Gated corners
    skip the normal read. The face form's third
    normal component is the sign-extended low
    word of the dword at obj+0x10.

    **Tested:** idle zeroing, best-distance
    choice across two point lights, in-range
    early return suppressing a later light, face
    form value and its renderFlags 0x20 veto,
    per-corner gates with cursor advance, the
    three sin blocks with an identity table
    (angle forms verified per accumulator), and
    the bit-pattern clamp, in test_render
    (light132_cases). Full build green, 18
    suites. Live (hash-verified DLL): the hook
    installs (432 distinct installs, no
    warnings), game stayed up 30s at the shell;
    it fires per polygon in mission, so the
    firing is not yet live-verified. Symbols:
    light_accumulate confirmed with the full
    contract (892 data rows, 441 of 489 mapped
    functions reimplemented).

133. **`net_probe_providers`** - the small list
    probe at 0x4F7900 (full read from the exact
    VA; the Phase 1 extent worry was unfounded -
    it ends at 0x4F79D8). The error-frame helpers
    0x50C660/0x50C6CC and DirectPlayCreate
    (j_ord1) stay by VA through call_regs, the
    latter with its dumped stack arguments;
    Close (+0x10) and Release get a three-entry
    ops struct. One Phase 1 detail corrected:
    the availability flag at node+0x8C is set to
    1 on SUCCESS and 0 on failure, not the other
    way round. Quirks kept: the count gate is
    checked twice before the walk, the count is
    re-read for the loop bound, and the advance
    dereferences the current node's +0x98
    unconditionally (a NULL node faults exactly
    where the original does).

    **Tested:** three-node ok/fail/ok walk
    (flags, formatter HRESULT, close/release
    counts, final cursor), +0x14 gate, zero
    count, and count-bounded walk, in
    test_mission (probe133_cases). Full build
    green, 18 suites. Live (hash-verified DLL):
    the hook installs (433 distinct installs,
    no warnings), game stayed up 30s at the
    shell; it fires on net setup, so the firing
    is not yet live-verified. Symbols:
    net_probe_providers confirmed with the flag
    sense corrected (892 data rows, 442 of 489
    mapped functions reimplemented).

134. **`motion_read_bvh` supersedes
    `motion_load_system`** - the full read from
    the true entry 0x415E54 shows the earlier
    0x415E59 "motion_load_system" core (an
    approximation: wrong alloc sizes and bulk
    loop, substring extension match, a 0x30-byte
    stand-in for the stream object) was the same
    BVH/PRN-to-.mc converter hooked five bytes
    in, past its register pushes. The new core
    at the true entry replaces it wholesale: the
    0x1254 frame is replicated byte for byte
    (stream object at ebp-0x4E, 0x1000 token
    buffer), the CRT stream family stays by VA,
    strcmp/strrchr go to their replaced cores,
    and float_round's chop is emulated by
    double truncation. The old core, its adapter,
    thunk, hook row, globals type and tests are
    deleted; the 0x415E59 symbol row merges into
    0x415E54. PRN reopen uses EDX for the filename,
    EBX = 1 and ECX for the mode (0x416090..A9).
    The replacement rejects inconsistent PRN rows,
    incomplete data and widths below 57 doubles
    (three translations and 18 rotation triplets).
    It guards allocation sizes and output name length.

    **Tested:** BVH token flow to a written .mc
    (output name, header count, 39 writes, first
    triplets in independent 57-value rows),
    bad-open teardown, one-line PRN (line and
    double counting through the faked stream
    state word), fopen failure, and a stand
    file's halved header with every-second-frame
    writes, in test_motion (bvh134_cases).
    Full build green, 18 suites. Live
    (hash-verified DLL): the hook installs at
    the true entry (433 distinct installs - the
    same count, the old +5 hook retired - no
    warnings), game stayed up 30s at the shell;
    it fires on motion load, so the firing is
    not yet live-verified. Symbols:
    motion_read_bvh confirmed, 0x415E59 row
    removed as the same function (891 data
    rows, 442 of 488 mapped functions
    reimplemented).

135. **`textures_fit_memory` (0x4D4024)** - the
    D3D texture-fit pass, core in render.c. The
    0x1850 frame is replicated for the
    eax=frame callees (0x508E20 writes [0]=0,
    word[0x1784]=-1, [0x1788]=0x527664 - a
    display-context init; 0x508F18/0x508E3C/
    0x5093A8/0x508F48 share it). Everything
    else stays by VA through ow_render_ops:
    the string_load call goes by VA with its
    four stack words (id 0x7941 into the
    frame buffer at +0x178C, 100 bytes), the
    CRT qsort at 0x509431 receives our
    `ow_texture_fit_compare` callback (0x4D46B0).
    It orders empty entries last and truncates
    the difference of the two scale products
    after subtraction. A zero difference breaks
    ties by descending fit. The shrink/keep logic,
    progress bar and OOM budget recompute are
    transcribed exactly, float_round's chop
    emulated by truncation. Two residue
    threads are followed as dumped (the 5 in
    ecx/edx/ebx into 0x507B7C, the i*0x30
    table offset in ecx into 0x5079B8); pure
    residues with no deterministic source
    (edx/ebx into the bar calls) are zeroed -
    the known residue risk of this batch.
    Assembler checks settled the stack
    cleanup census for its stack-arg callees
    (0x507B7C, 0x509148, 0x4ECFC0 all ret 4;
    the neutral caller absorbs any of these).

    **Tested:** D3D-off gate (only init+gate
    calls), empty table (entries built, no
    qsort, no 0x4E7B1C restore - as dumped),
    two textures fitting at once (largest
    uploaded first per the comparator, bar
    counts, budget untouched), over-budget
    shrink x4 with the keep dword honored,
    and an OOM first upload (budget becomes
    -512 per the dumped formula, retry
    succeeds), in test_render (fit135_cases,
    the fake qsort implementing the dumped
    comparator). Full build green, 18 suites.
    Live (hash-verified DLL): the hook
    installs (434 distinct installs, no
    warnings), game stayed up 30s at the
    shell; it fires on mission texture load,
    so the firing is not yet live-verified.
    Symbols: textures_fit_memory confirmed,
    texture_fit_compare newly mapped (892
    data rows, 443 of 489 mapped functions
    reimplemented).

136. **`render_mesh` (0x4D4EA4)** - the
    software renderer's per-mesh polygon
    loop, core in render.c. The render-state
    block at 0x1291D20 and the 0x60 frame
    scratch are kept byte-exact (the sprite
    wobble reads overlapping unaligned
    dwords from the scratch, and the texture
    index rides the unaligned dword at
    state+0x16E). Everything else stays by
    VA: the six plane clips at 0x4D5BD4
    (EAX source list, EDX dest list, ret 4 -
    settled from the gate reads), colour_lerp
    with its five stack words (ret 0x14),
    vec3_xform_f16/vec3_project/sin/
    pixel16_to_rgb/light_accumulate and the
    unmapped draw family. The one fistp
    (depth from max z) has no float_round in
    front of it, so it uses fist_nearest.
    The tail-jmp thunk keeps the unused
    stack word in place for the Watcom
    adapter (ret 4). Residue note: ECX/EBX
    residues into several no-arg callees are
    zeroed; the deterministic ones (a0 into
    the draws, entry/entry+4 into 0x4C5624,
    the sin angle construction) are followed
    as dumped.

    **Tested:** count-0 prologue (context
    scales, time offsets 50/34, save/
    restore of a0+0x8008 and its return), one
    textured triangle end to end (bind once,
    six clips with the dest-gate census,
    three projects, depth 3 from the scan,
    DD8 from the texture word, fog colour
    applied, software draw), both sprite paths
    starting the clip scratch index at the updated
    vertex count (0x4D570C), backface skip,
    and the 0x4E1AE4 type-gate mesh skip, in
    test_render (mesh136_cases). Full build
    green, 18 suites. Live (hash-verified
    DLL): the hook installs (435 distinct
    installs, no warnings), game stayed up
    30s at the shell; it fires in mission
    rendering, so the firing is not yet
    live-verified - this is the hottest path
    replaced so far and the first candidate
    for the in-mission comparison pass.
    Symbols: render_mesh confirmed (892 data
    rows, 444 of 489 mapped functions
    reimplemented).

137. **`render_hierarchy` (0x4DDB1C)** - the
    .dpc hierarchy walk, core in render.c. An
    explicit-stack DFS over the work records
    at 0x12B3978; the function's blocks are
    contiguous 0x4DDB1C-0x4DE933 with the
    opcode dispatch last (jump table at
    0x4DDADC, just before the entry), and the
    eight small functions after the dispatch
    are helpers/other callers, not part of it.
    All ten opcode cases are transcribed from
    the raw dump cross-checked against
    Ghidra: the 1000-cap push semantics
    (write, advance only under the cap), the
    case-B early count bump through the
    shared store at 0x4DDC11, the LOD band
    test as unsigned compares against
    [band+4]/[band], and the case-5 matrix
    composition with the frame itself as the
    callee scratch. Callees stay by VA: the
    visibility test 0x4DE950 (ret 8, settled
    from its epilogues), the case-3 helpers,
    mat3_mul_vec and the 0x4C57DC/5500/55E8/
    5AA0 composition family. The exit EAX is
    a case residue in the original; the core
    returns 0.

    **Tested:** group of two meshes (LIFO
    draw order, draw-record fields, stack
    drained to -1), translate accumulation,
    LOD band selection at distance 0, scale
    shift into the child record, and zone
    inside/outside child selection under an
    identity mat3 fake, in test_render
    (hier137_cases). Full build green, 18
    suites. Live (hash-verified DLL): the
    hook installs (436 distinct installs, no
    warnings), game stayed up 30s at the
    shell; it fires in mission rendering, so
    the firing is not yet live-verified.
    Symbols: render_hierarchy confirmed (892
    data rows, 445 of 489 mapped functions
    reimplemented).

138. **`hierarchy_collide` (0x4E82E4)** - the
    collision-side hierarchy walk, core in
    heightfield.c next to hierarchy_raycast.
    Slot-transcribed over a replicated 0x20C
    frame. Ghidra's 7262-byte body merges
    sibling functions past the dispatch; the
    jump table at 0x4E82A4 pins the real cases
    to 0x4E837D-0x4E99A3. The push helper
    0x4E81B0 (ret 8) is reimplemented in C
    (newly mapped as collide_push, not
    hooked); mat3_mul_vec/_t/_i16 and the
    0x4C5140 normal extraction stay by VA,
    and case 0xF calls the replaced
    ow_heightfield_point_test core directly.
    Transcription hazards settled from the
    asm: the push-order of the two stack words
    per call site, the pre-incremented child
    walkers (first child at +0x14/+0x38/+8),
    the type byte as ([node+2] >> 0x18), the
    neg/sub/neg depth idiom (= quot + z), and
    the zero-based matrix stack at `0x1353058`.
    Type 5 writes slot depth before incrementing.
    Types 8 and 15 read slot depth − 1 first.
    An extra four bytes here selected a stale or
    null matrix. The exit read of the last work
    record's +0x10 through the saved slot is
    kept, initialised to NULL in the core
    (the original reads uninitialised stack
    when the remaining counter starts at 0).

    **Tested:** group-to-mesh contact (state,
    depth and normal into the mover record,
    stack drained), hidden-group skip, and a
    heightfield root over the synthetic grid
    (contact at the computed depth 38 with
    the negated plane normal), in
    test_heightfield (collide138_cases).
    The original batch passed 18 suites and
    installed 437 hooks in a 30-second shell test.
    `nested_contact` now checks that both leaf
    types apply the child matrix before the
    parent. See the [native Mik01 comparison](phase2-batch-log.md#native-windows-mission-check)
    for gameplay after the correction. The batch
    confirmed hierarchy_collide and added collide_push
    (893 data rows, 446 of 490 mapped functions
    reimplemented at that point).

139. **`mission_run` (`0x47916C`).** This runs the mission from
    briefing setup through the timed outcome. `0x47A7F2` tests
    the state at `0x954B74`, `0x47A816` calls the simulation
    at `0x433F70`, and `0x47A82E` calls `0x4DF338` to draw.
    Drawing can continue while simulation is paused. The
    C core in `mission.c` models the 0x8B8-byte frame.
    String loads go to the replaced
    ow_string_load core directly (the varargs
    inserts travel as its args array, which
    the five-stack-word caller could not
    carry); everything else stays by VA,
    including the two 0x4E1444 calls through
    the existing six-stack-word caller and
    the tick through the pointer slot at
    0x141056C. Transcription hazards settled
    from the asm include the distinct `hud_broadcast_text`
    and `listbox_add_item` paths,
    the push order of every stack-arg call,
    the queue's last-expired-wins scan, and
    the neg/sub depth idioms are plain
    truncating divisions. Known residue
    deviations: the dozen distinct
    single-space literals collapse to the
    first, `hud_broadcast_text`'s incoming EDX in the loop
    sections is the buffer pointer (the
    original carries a residue there), and
    the return is the queue result byte
    zero-extended (the original's high EAX
    bytes are a call residue).

    **Tested:** single-player setup (header
    string ids, misn sprintf then undef
    fallback on a failed exists check,
    listbox file load) with a queue entry
    firing on frame one, and two entries
    where the first expires and the second
    shifts down intact. A delayed exit exercises
    the live loop arguments in test_mission
    (`run139_cases`), including the table at
    0x479E1F, player from 0x435AF0, view buffers
    and elapsed ticks at 0x47AB27/3B. The initial
    18-suite build and 438-install shell test did
    not exercise the mission. See the later [mission checks](phase2-batch-log.md).
    The batch 139 map had 893 data rows with 447 of 490 functions
    reimplemented.

140. **`main_menu_event_handler` (0x4B6E9C)** -
    the main.spt screen handler turns out to be
    45 instructions (the 0xE328 span to the next
    symbol is sibling handlers and their jump
    tables). Core in spt.c; the thunk follows
    the dd_enum_probe_callback pattern (args
    copied over the saves, __stdcall adapter,
    ret 0x10). Callees by VA, including the
    GOG help thunk.

    **Tested:** commands 9/0xA (flag byte),
    0xC (sound word + bracketing calls), 0x11
    (help path buffer and ShellExecute stack),
    and an unhandled command, in test_spt
    (menu140_cases). Full build green, 18
    suites. Live (hash-verified DLL): the hook
    installs (439 distinct installs, no
    warnings), game stayed up 30s at the
    shell; it fires on main-menu clicks, so
    the firing is not yet live-verified.
    Symbols: main_menu_event_handler
    confirmed (893 data rows, 448 of 490
    mapped functions reimplemented).

141. **`mission_loading_screen` (0x48BAF0)** -
    the last Phase 2 holdout is the WinMain
    body itself (argc in EAX, argv in EDX,
    sole caller the CRT glue at 0x4D981E;
    the true extent is 0x48BAF0-0x48C6A7).
    Core in mission.c over the 0x7D0 frame's
    buffer inventory (two 300-byte movie
    templates, three 300-byte name buffers,
    the 0xB8 pcx struct, font scratch). State
    init stores 0xA045A8 into 0xA045A4 through
    the EDX-preserving 0x41EC88/0x41E6EC pair;
    the FA265C sound word keeps the 0x7B the
    original carries in ECX across the
    ECX-preserving calls. GDI/USER/QMIXER go
    through the game's own IAT slots (font
    enum through its 0x48DCC0 callback, which
    sets the found flag); the movie player
    0x500764 and wait 0x48BA44 take two stack
    words each (ret 8) via a 6-word watcall
    trampoline. Register residues are pinned
    where the asm sets them (set_mode EBX/ECX,
    0x4578A0's font handle, rpc_path into
    sound_event) and approximated where it
    does not: mission_read_file's is_net EDX
    as 0, the logo tail's final EDX as its
    pre-call 1, and the tail's ECX-residue
    return as 0. units_load receives the
    original's never-set local flag byte (0,
    so the uninitialised name buffer is
    ignored by the callee, as in the game).

    **Tested:** display-error exit, logo path
    with -G suppression and first-try font,
    both movies with the Verdana fallback,
    the direct oasis01 load (fog clamps and
    factors bit-exact, STRUCTS paths, oasis05
    to oasis04 remap, 29-step audio loop,
    font teardown), and /n parsing, in
    test_mission (loadscr141_cases). The suite
    now checks that 0x4CE038 receives the file
    buffer and limit from 0x47AE10/18 (0x48BBAC
    through 0x48BBB8). String loads read the current
    handle in slot 0x12B20F8. The 18 suites passed
    in batch 141, but its 440-install hidden launch
    hit an error dialog (see batch 142). Symbols:
    mission_loading_screen confirmed with its
    real role (893 data rows, 449 of 490
    mapped functions reimplemented).

142. **Startup crash debug + `player_take_hit`
    hook enabled** - the batch-141 live run
    turned out to sit on a hidden Application
    Error dialog (fault executing the
    display-device address 0x1353B38). A
    temporary vectored-exception logger and
    per-call checkpoints pinned three stacked
    faults, all fixed here:

    - `ow_game_d3d_ops.call_regs` pointed at
      the regs-only `game_ms_call_regs`, which
      ignores `ow_cb_args.stack[]`. Inside
      `display_set_mode`, the call to 0x4F0458
      (a `ret 4` callee) never got its stack
      word, so its return consumed the device
      pointer as a return address. The table
      now uses the stack-neutral
      `game_tu_call_regs` like every other
      ops table. (This bug predates batch
      141 - a batch-140 build crashes the
      same way; earlier "stayed up" live
      checks were reading the same dialog.)
    - `ow_mission_loading_screen` passed
      EDX=0 into 0x4B63A8; the original
      relies on 0x4AE040 preserving EDX (and
      ECX), and the tail-jumped 0x4D1E90
      behind 0x4B63A8 opens the EDX name
      ("GRY\\OC.GRY") through file_open.
      Both registers are now carried over.
    - With the name NULL, `ow_file_open`'s
      search fallback ran `strcat(joined,
      path)` on NULL. The original's
      lstrcpyA/lstrcatA tolerate NULL
      sources, so the join sites in world.c
      and `ow_path_join` in ff.c now treat
      NULL as "".

    A static re-audit of the batch-121 core
    against a fresh dump also fixed the
    0x47203B `sound_play` registers (EAX is
    0 there; the position pointer rides
    ECX, not EAX). The `player_take_hit` hook
    row removed in batch 121 is restored:
    with the startup faults fixed the game
    stayed up at the shell with the row present (the
    121 AV may have been the same
    set_mode stack fault, observed before
    the row bisect could see it).

    **Tested at batch 142.** The 18 suites then present passed.
    Muse Code reported 441 distinct installs, including the
    damage hook, and no startup dialog. That test stopped in the
    shell. The later [mission comparison](phase2-batch-log.md) records
    both the damage and the HUD queue paths, 440 hooks with the
    GOG CD option, and the limits of those checks. At PR #2 the map had
    893 data rows and 450 of 490 functions marked as reimplemented.

143. **Segment tests and mission field stores**

    - `segment_sphere_test` (`0x4C85DC`) compares the squared distance
      to a finite segment with the square of the radius plus the margin
      at `0xF8D390`. The test is strict at `0x4C8775`. A radius above
      `0xB504` passes before adding the margin. The two dot products
      select the nearer endpoint or the projection. The first product
      and the squared distance round to float at `0x4C8684` and
      `0x4C8759`. Calls include `0x4C7317`, `0x4C93AB` and `0x4C9C24`.
    - `clip_grid_segment` (`0x4CBAFC`, ret 8) edits XYZ in place.
      Bounds are X min, X max, Y min, Y max. Only opposite nonzero
      signs trigger interpolation. The signed 16.16 fraction truncates,
      the product wraps to 32 bits, then the arithmetic shift rounds
      down. Upper bounds add the scaled difference to the first point
      (`0x4CBC01`, `0x4CBD6D`) but subtract it from the second
      (`0x4CBC4A`, `0x4CBDBA`). With both axes bounded by 0 and 10,
      (9,13,4) towards (2,4,-6) becomes (11,10,7). X is never revisited.
      Calls include `0x4C7D74`, `0x4CA732` and `0x4CAFA0`.
      [Heightfield tests](../src/hook/test_heightfield.c) cover both
      directions, boundary equality and a rejection after a partial edit.
    - `display_set_field6c` (`0x4EFABC`) and `net_set_field5c`
      (`0x4F70D8`) store EDX at object +0x6C and +0x5C respectively.
      Their adjacent getters begin four bytes later. All eight explicit
      calls in [mission.c](../src/hook/mission.c) now write the fields
      directly. Other original callers still reach the game entries.
      [Mission tests](../src/hook/test_mission.c) observe display 1
      then 0 and session 3 then 1 before the next operations. They
      check the neighboring words and the loading screen error path.
      Four checks failed before the stores were added (`careRayStoreRed`).

    The [native tests](phase2-batch-log.md#segment-and-mission-verification)
    compare both geometry routines with GOG and then run with the
    replacements in control. The local inventory also records the
    earlier folded queue operations in section 39 and `col_push`
    in batch 138. These map corrections add no installs.

144. **Input poll, resets and display state**

    - `input_poll` (`0x4CDD80`) checks the full display state. Zero
      selects the raw bank reset via `0x4F37E8`. Otherwise the game
      calls a bare return at `0x4F37DC`. The C poll folds that return
      and the jump at `0x4F37E0`, clears the event and device tables,
      then calls the three device stages replaced in batch 146. A nonzero
      merged byte for scan 0x29 changes the dword at `0xFA2B54` to
      one minus its old value before clearing that scan.
    - `input_key_read` (`0x4DD090`) and `input_key_set` (`0x4DD09C`)
      index the merged table at `0x12B262C` with AL. `input_key_clear`
      (`0x4DD108`) instead writes raw banks at `0x12B242C` and
      `0x12B252C`. Mode 0 selects the first, 1 and 2 the second, and
      3 both. Other modes leave the key and EAX intact.
    - `input_reset_events` (`0x4DD3F4`) clears AH, a byte at
      `0x12B272C` and four dwords at `0x12B282C`. `input_reset_merged`
      (`0x4DCFD0`) also clears 256 keys. `input_reset_banks`
      (`0x4DD008`) uses the raw selection above. Modes 2 and 3 still
      call `0x4D98D4` and `0x4DCBEC` respectively before the fills.
      `input_device_status` (`0x4CD890`) maps 1, 2 and 4 to the three
      bytes at `0xFA2B44`. Other selectors receive 2 in AL.
    - Four small entries live in [dinput_proxy.c](../src/hook/dinput_proxy.c).
      `display_get_mode_state` (`0x4D94F8`) reads the dword stored at
      `0x12B20B4` by `0x4D94B7` or `0x4D94D7`. Section 102 now names
      the saved mode correctly. `input_bank_mode` (`0x4DCFA4`) reads
      `0x52D204`. `input_clear_8` (`0x4F3AFC`) and `input_clear_50`
      (`0x4E5D08`) clear 8 and 50 bytes at `0x1355EC8` and `0x12D8348`,
      returning the destination like `0x4F7D70`.

    [Mission tests](../src/hook/test_mission.c) check both poll paths,
    byte spans, wraparound, callback arguments and EAX results.
    [Native runs](phase2-batch-log.md#input-poll-verification) distinguish
    entry calls from installs in both renderers.

145. **Presentation and scene boundaries**

    - `display_present_frame` (`0x4E74C0`) presents the display at
      `0x1353B38` through `display_present` (`0x4EFAEC`). Both paths
      carry the caller's ESI through the thunk. A missing primary
      gives zero. Otherwise IsLost precedes the two dispatch tables
      at `0x4EFAC4` and `0x4EFAD8`. Mode 0 copies into the screen
      rectangle at +0x78. Mode 1 copies to the full primary. Mode 2
      and values above 4 leave ESI as the result. With +0x6C zero,
      modes 3 and 4 also copy to the primary. With +0x6C nonzero,
      mode 3 copies into the back buffer before flipping and mode
      4 only flips. The intermediate copy result is discarded.
    - `display_restore` (`0x4EECBC`) handles `0x887601C2` from IsLost
      or the final operation. It restores the primary and the
      independent render target, skipping the attached back buffer.
      In Direct3D it then calls `textures_fit_memory` at `0x4D4024`.
      Presentation keeps the original operation's result.
      `display_release_surfaces` (`0x4EEB28`) detaches the clipper,
      releases the independent target before the primary, decrements
      `0x1355BB0` per release and clears all three slots on final EDX zero.
    - `render_begin_scene` and `render_end_scene` (`0x4E7CCC`, `0x4E7CFC`)
      branch on the full mode result. `d3d_begin_scene` (`0x4F0A58`)
      sets the material, reloads the device and calls BeginScene.
      `d3d_end_scene` (`0x4F0A7C`) returns EndScene's result.
      `sw_begin_scene` (`0x4F9F98`) writes the 565 or 555 mask to
      `0x13FAF6C`, calls `0x4F97D4` (batch 150), then complements `0x52D404`.

    [Render tests](../src/hook/test_render.c) exercise all dispatch
    cases, repeated loss, release counts, aliasing, the two software
    masks, device reload and HRESULT propagation. See the
    [three live paths](phase2-batch-log.md#frame-and-device-checks).

146. **Device polling**

    - `input_keyboard` (`0x4F3870`) calls the message pump
      at `0x4D98D4` (batch 149). It samples keyboard status twice. All four
      targets in the table at `0x4F3860` converge at the second query.
      `input_merge_keys` (`0x4DCF1C`) refreshes both banks in mode 3
      but copies only the first. Modes 0 and 1 refresh and copy one
      bank each. Mode 2 copies the second without refreshing it.
      The three special-key checks use mask `0x8001`. The flag reader
      at `0x4CDC1C` replaces only AL.
    - `input_pointer` (`0x4F3CBC`) reads signed axes at `0x51001C`
      and `0x510058` again for magnitude. Both apply the binary32
      factor at `0x525200` or `0x525204` before truncation. Buttons
      at `0x5100F4`, `0x510134`, `0x510114` keep bit 7. The second
      returns incoming EDX when inactive. `pointer_refresh` (`0x50FF60`)
      reads 16 bytes and preserves the prior sample on failure.
    - `input_joystick` (`0x4E6994`) reads buttons in groups of
      4, 10, 18 or 32 using `0x502AC0` and `0x502C88`. The 12 axis
      getters between `0x502AE4` and `0x502BE8` split six axes by sign.
      Each negative half multiplies the low byte by 255 into AX for
      nonpositive values. `0x502C30` selects the capability record.
      `0x502C00` compares exact POV angles or returns the raw angle
      for a request of -1. `joystick_refresh` (`0x502A58`) polls
      before reading 80 bytes. Both devices try Acquire once on
      `0x8007001E` or `0x8007000C`. Both menu timers use a signed
      difference and wait until the poll after expiry to refresh.

    [Mission tests](../src/hook/test_mission.c) simulate state reads,
    device loss, timing, wraparound, register results and scan order.
    The native runs count stage entry separately from hardware reads.

147. **Keyboard state, events and sequence dispatch**

    - `input_read_keys` (`0x4DCAA0`) reads 256 bytes at `0x12B242C`.
      It reduces bytes with bit 7 set to 1 and retains other values.
      `input_read_events` (`0x4DCBEC`) drains 16-byte records into
      the second bank at `0x12B252C`. A press stores 0x80. Releasing
      a 0x80 byte stores 1, other releases store zero. All presses
      and the two Shift releases enter the ring at `0x12B272C`.
      Index changes from callbacks are visible to the next event.
      Both readers update Shift, Alt, Control and the Caps Lock latch.
    - `input_sequence` (`0x4D939C`) follows the tree constructed at
      `0x4D9270` with 0x204-byte nodes starting at `0x1291E94`.
      A terminal match dispatches through `0x12B2094` for a signed
      average below 500 ms. A failed edge retries from the root,
      where an immediate terminal skips the timing test.
    - Defensive limits for malformed input differ from the original.
      The event count is bounded by the ten-record buffer (GOG
      `0x52D20C` is 10), scans outside the bank are ignored and
      ring indices stay in range. Sequence reads beyond the pool
      and invalid links are treated as misses. A nonpositive depth
      suppresses the timed dispatch.

    [Mission tests](../src/hook/test_mission.c) cover both banks,
    multiple batches, overflow, ring wrap, lost devices, a callback
    changing the tail, sequence restarts and the 500 ms boundary.
    [Live keyboard checks](phase2-batch-log.md#frame-and-device-checks) use
    synthetic device data in a private desktop session.

148. **Binding readers**

    - `binding_keyboard` (`0x4F380C`) ORs both keys from the table
      at `0x1355BC4`. If the accumulated byte is nonzero and the
      display mode permits it, the game reloads the current scan and
      calls `0x4DD108`. A match in slot one can therefore clear the
      second scan too. `binding_pointer` (`0x4F3C7C`) and
      `binding_joystick` (`0x4E6960`) sample and optionally consume
      the mapped device byte.
    - For binding 7, `binding_first_key` (`0x4F37F0`) gates the
      first nonzero scan. `input_first_key` (`0x4DD250`) keeps bit 8
      set even on a miss. `input_clear_merged_key` (`0x4DD0AC`)
      clears only the merged byte. `binding_first_pointer`
      (`0x4F3BB0`) gives priority to 5, then 6, then 7. The inactive
      middle getter can still see the upper bits of EDX.
    - `binding_first_joystick` (`0x4E6354`) checks the four cardinal
      angles, then buttons in groups ending at 4, 8, 20 and 32.
      The first match within each enabled group overrides earlier
      selections. The polling ranges in batch 146 are different.

    [Offline cases](../src/hook/test_mission.c) include a changed
    mapping during the mode query, simultaneous button groups,
    inactive devices, empty keys and scan 255. The external driver
    [repeated the original comparison](phase2-batch-log.md#binding-checks)
    after installing the readers.

149. **Input sequence setup and the Windows message pump**

    - `input_tree_init` (`0x41EF00`) registers 320 bytes from
      `0x5279F4` and the original action handler `0x41EFD4`. It resets
      the dwords at `0x647418..0x647484` and `0x64750C..0x64751C`,
      then writes zero to `0x647488` and one to `0x647418` (`0x41EF40`
      and `0x41EF46`).
      `input_tree_build` (`0x4D9270`) appends nodes to the pool at
      `0x1291E94`. A zero byte consumes the next byte as an action.
      The counter at `0x12B2090` survives initialization. The builder
      links node 255 before stopping. The C version guards null or
      truncated streams, high child indices and exhausted storage.
    - `message_pump` (`0x4D98D4`) caches the HWND, reloads the
      accelerator table, and checks the activity field on an empty
      poll when the mode at `0x52D200` is enabled. `pump_mode_set`
      (`0x4D9978`) sets that mode. A first empty peek sees a zero
      message in C. The original leaves the record uninitialized.
      Later empty peeks reuse the previous message.
    - On WM_QUIT, `movie_close` (`0x50017C`) clears the active flag
      at `0x13FB01C` before issuing the applicable close commands
      through the MCI import at `0x1410544`. The pump transfers
      control through the game's Watcom jump routine at `0x50BCC3`
      with the buffer at `0x12B20B8` and value 1.
      [Tests](../src/hook/test_mission.c) cover accelerated and
      dispatched messages, empty polls, movie state, a simulated
      jump, duplicate sequences, capacity and the parser handoff.

150. **Software viewport and coverage tiles**

    - `sw_view_setup` (`0x4F9B24`) takes the index, width, height
      and left edge in registers, then right, top and bottom on
      the stack. It updates the selected record at `0x13A21C0`
      plus index times `0x1958`, then the full record at `0x13A5470`.
      The C implementation folds in `sw_view_spans` (`0x4F9914`)
      and `sw_view_flags` (`0x4F9E64`). The first stores the two
      positions just outside each inclusive span. The latter
      marks cells inside the rectangle at offset `+0x454`.
    - `sw_view_select` (`0x4F9D30`) updates the two cursors at
      `0x13FAE2C` and `0x13FAE30`. `sw_target_set` (`0x4F9F7C`)
      assigns the current target at `0x1329B14`.
    - `sw_tiles_init` (`0x4F98EC`) writes three sentinels in all
      5,376 cells at `0x13A6DC8`. `sw_tiles_pitch` (`0x4F9EB0`)
      uses the raw byte pitch for the 80 by 60 interior and signed
      division for the strides beginning at `0x13FADE8`.
      `sw_tiles_begin` (`0x4F97D4`) resets two scratch fields per
      active tile. The right and bottom masks intersect at the last
      cell. On a partial bottom row the final decrement leaves AL
      at 255. The C version guards invalid indices, dimensions and
      grid extents. [Tests](../src/hook/test_render.c) check all 64
      edge combinations, every padded tile and odd and negative pitches.

151. **Short window getters**

    The four-byte entries at `0x50150C`, `0x501514` and `0x4F8B58`
    read the HWND, accelerator and activity dwords at offsets 0,
    12 and 56 from `0x1356430`. Batch 149 used those fields in the
    pump. DirectDraw initialization, the help command and the
    mission loop now read them directly as well. No entry patch
    touches a neighboring function. Original callers can still
    use the executable's getters. The [mission comparison](phase2-batch-log.md#window-and-viewport-checks)
    measures the two renderer paths with these changes.

152. **Action flags, input and display helpers**

    - `action_flags_reset` (`0x42018C`) clears 28 dwords at
      `0x647418` and returns `0x70`. `action_flags_reset_extra`
      (`0x4201A4`) clears five at `0x64750C` and returns `0x84`.
      Input tree initialization uses both. `action_flag_enable`
      (`0x4201C0`) stores one and returns the index. `action_flag_set`
      (`0x4201CC`) stores and returns the truth value of EDX. Both
      index the first array directly. `action_flag_get` (`0x420254`)
      reads full dwords only for IDs 0 through 12, 20 through 24 and
      28 through 32. Other reads return zero. `action_gate_set`
      (`0x420280`) stores EAX unchanged at `0x527B34`. The registered
      action handler at `0x41EFD4` remains original.
    - `input_flush` (`0x4CDC24`) clears the first byte of each of
      128 eight-byte records at `0xFA273C`, then calls `0x4DCFD0`,
      `0x4F3AFC`, `0x4E5D08` and `0x4DD008` in order.
    - `display_width` (`0x4E72C8`) and `display_height` (`0x4E72D4`)
      fold in the reads at `0x4F03D8` and `0x4F03D4` from offsets
      `+0x58` and `+0x5C` of the display at `0x1353B38`.
      `display_flip_gdi` (`0x4E7B10`) folds in `0x4EEFA4`. It returns
      zero without a device and otherwise calls the DirectDraw2
      `FlipToGDISurface` method. See the [render tests](../src/hook/test_render.c)
      and [mission checks](phase2-batch-log.md#movie-and-shutdown-checks).

153. **AVI playback and shutdown**

    - `movie_play` (`0x500764`) takes the path, x, y and width in
      registers and pops height and flags from the stack. A nonzero
      AL from `0x4E729C` bypasses playback in Direct3D. Flags 1, 2
      and 4 request device open, playback and device close. Flag
      `0x10` suppresses skipping. A failed play can leave an open
      alias until a close request.
    - `movie_open` (`0x500340`) pops height from the stack. It tries
      the name first, then the search directories at `0xFA2B6C`
      via `0x4CEC10`. It stores the child window at `0x13FB00C`
      after a successful handle query. C bounds names to the
      300-byte buffer and skips failed joins. `movie_place`
      (`0x5001E4`) substitutes the MCI source dimensions for -1
      and doubles the dimensions only when `movie_scaling`
      (`0x5001DC`) has stored 1 at `0x13FB018`. The C parser stops
      at the string terminator even on a truncated reply.
    - `movie_start` (`0x50050C`) sends volume times ten, then
      pauses, plays forward after pumping messages, or plays in
      reverse. `movie_seek` (`0x5005D4`) and `movie_step`
      (`0x500678`) pause active playback before selecting an
      operation by AX. `movie_stopped` (`0x50071C`) compares the
      mode to `stopped` or returns the MCI error.
    - `movie_wait` (`0x5009E8`) drains input edges and pumps
      messages after each successful wait until the window is
      active. Escape takes priority and returns 2. Other permitted
      skips return 1. Completion returns 0. `movie_playing`
      (`0x5009C4`) reads `0x13FB010`. The notification path at
      `0x4F9263` calls `movie_finished` (`0x5009DC`) to clear that
      field while preserving EAX.
    - [Offline cases](../src/hook/test_mission.c) cover controls,
      key edges, failures and state transitions. The [two live runs](phase2-batch-log.md#movie-and-shutdown-checks)
      cover natural completion and quitting during playback through
      batch 149's pump. Some controls are called directly from C.
      The live runs do not establish coverage of every entry point.

154. **Frame timing, display state, transforms and clipping**

    - `frame_rate` (`0x4CC5DC`) divides 1,000,000 by the unsigned
      elapsed microseconds, or uses the cap at `0xF90000` on a zero
      interval. The result has a signed minimum of one. The wait
      loop at `0x47AB29` can call this many times per frame.
    - `frame_clock_update` (`0x4CC38C`) samples the microsecond
      clock, updates `0xF8FFF8` and `0xF8FFFC` and uses a wrapping
      subtraction. A repeated timestamp substitutes one display
      interval. Raw FPS goes to `0x52CECC`. The scale at `0x52CEC4`
      is the smaller of the cap and the greater of 12 and raw FPS.
      The previous scale goes to `0x52CEC8`. Despite the historical
      function name `frame_dt_ms`, `0x52CEC0` holds 70 Hz ticks
      (70 divided by the scale, at least one). The floats at
      `0xF8FFE8` and `0xF8FFEC` are frames at 60 Hz and seconds,
      with a half-second ceiling on the latter. The C version
      guards invalid divisors, using the default 70 from `0x4CC22E`
      for a zero cap and at least one microsecond on a repeated
      sample. The two callers ignore the final register residue.
    - `display_change` (`0x4D94B0`) accepts modes 0, 1 and 2.
      It sets `0x12B20B4`, disables flipping in mode 0, switches
      to GDI in that mode and hides the cursor only in mode 1.
      Valid changes return the prior cursor field. Invalid ones
      return the argument unchanged. `display_flip_set` (`0x4E74A4`)
      writes the dword at display +0x6C. `display_cursor` (`0x4E7B1C`)
      delegates to the existing cursor gate. `main_window`
      (`0x4D99A0`) reads the HWND via the folded getter at `0x50150C`.
    - `transform_basis` (`0x4C5500`) and `transform_offset`
      (`0x4C55E8`) copy the first nine and last three dwords of a
      transform to `0xF8D2E0` and `0xF8D304`. `transform_transpose`
      (`0x4C57DC`) writes the transposed matrix in destination
      order, including when the arguments alias. `transform_float_basis`
      (`0x4C5554`) uses the double 1/4096 at `0x5246B4` before the
      float stores to `0xF8D310`. `transform_float_offset`
      (`0x4C5624`) converts three signed integers without scaling
      at `0xF8D334`. `mesh_slot` (`0x4E1AE4`) reads `0x12D6CC8` by
      signed index with a fallback to slot zero for indices >= 2.
    - `clip_plane` (`0x4D5BD4`) takes two pointer lists and two
      component indices in registers and pops the operation from
      the stack. It keeps vertices on the plane, interpolates
      across strict sign changes and handles a two-point line
      once. The C version skips an invalid read for empty lists
      and returns zero on the line path. The original leaves x87
      status in AX there. All 27 direct sites test the output
      count. See [renderer notes](renderer.md#plane-clipping)
      and the [live comparison](phase2-batch-log.md#measured-calls-and-rendering-checks).

155. **Hierarchy visibility and sound request state**

    - `hierarchy_visible` (`0x4DE950`) takes center, radius, offset
      and the first matrix in registers. The second matrix and
      shift are the two stack words. A nonzero `0x12D6A4C` bypasses
      the test. Otherwise the code adds the center and offset
      with wrapping arithmetic and uses `mat3_mul_vec_t`
      (`0x4C6684`) for each set of three planes. The last test
      includes `0x52D210` shifted by the low five count bits.
      Equality at any plane passes. [Tests](../src/hook/test_mat3.c)
      cover all six boundaries, bypass, shift and sum wraparound.
    - `sound_device_state` (`0x4D03CC`) reads the full dword at
      `0x1285598`. `sound_request_reset` (`0x4CD1D4`) writes -1 to
      the first six dwords and both words at +0x24 and +0x26 of
      the request at `0xFA265C`. It zeros the next nine bytes and
      leaves the other fields intact. `sound_channel_state`
      (`0x4D1BD0`) returns zero in AL when muted at `0x1285594`
      or without a session at `0xFA38C8`. Otherwise AL comes from
      the byte array at `0xFA3728`. [Tests](../src/hook/test_mission.c)
      cover all request bytes and the upper bits of EAX. The
      [live comparison](phase2-batch-log.md#measured-calls-and-rendering-checks)
      checks the device reads and resets. Mixing remains separate.

156. **Mesh projection and drawing commands**

    - `current_node` (`0x4CC834`) reads `0xF90018` without changing EDX.
      `project_corner` (`0x4D7270`) uses that node's matrix and position,
      the face normal and two sign tests before writing XYZ. The
      [corner tests](../src/hook/test_render.c) include a dot product
      that becomes zero if rounded early.
    - `polygon_gradients` (`0x4D5E70`) prepares reciprocal depth, UV
      and lighting slopes in the pending software packet. Mask bits
      `0x4081` select channels. A skewed triangle tests 14 slope words
      and all eight channel combinations have separate packet checks.
    - `packet_software` (`0x4D638C`) emits types 40, 90, A0 and B0
      in hex. `rgb_to_pixel16` (`0x4E8000`) packs 555 or 565 for the
      solid header. `packet_d3d` (`0x4D7950`) emits lines or transformed
      and lit vertices with an optional texture. Both use the C
      `depth_quantize` and update the cursor at `0x1291DD4`.
    - The two calls to `bucket_link_software` (`0x4F3150` at
      `0x4D648E` and `0x4D686A`) and both calls to `bucket_link_d3d`
      (`0x4F319C` at `0x4D7A2E` and `0x4D7E4E`) are folded into
      the emitters. [Packet details](renderer.md#mesh-drawing-commands)
      and [measurements](phase2-batch-log.md#mesh-packet-and-sprite-checks)
      distinguish the exercised polygon paths from offline line tests.

157. **Sprite expansion and texture animation**

    - `sprite_point` (`0x4D6E10`) uses the four pointers at
      `0x1291E40`. Only one right corner uses the unrounded left
      edge. `sprite_segment` (`0x4D6F40`) uses fixed pool slots 4
      and 5, the difference in slot 6 and a cross product in slot 7.
      On success both select four vertices at `0x1291E3C` and set
      bit `0x20`. Only the point case clears `0x10`. Tests cover
      both rejection stages, scratch data and vertex order.
    - `uv_pair` (`0x4D7504`) selects a pair by the 2048.0 V test.
      `uv_waves` (`0x4D77AC`) adds two sine offsets per component
      with a float store between them. Both use `ow_sin_4c51c4`.
      The [offline tests](../src/hook/test_render.c) exercise pair
      selection and rounding. The [driver](phase2-batch-log.md#mesh-packet-and-sprite-checks)
      checks both against the originals using generated inputs.

158. **Sound requests and channel refresh**

    - `sound_queue_init` (`0x4CCC00`) resets selected fields of the
      52-byte request at `0xFA265C` and clears 20 pairs at `0xFA2690`.
      `sound_first_empty` (`0x4CCC7C`), `sound_count_id` (`0x4CCCAC`)
      and `sound_clear_slot` (`0x4CD1B8`) implement the searches and
      pair clear also present inline in the original. The C callers
      share these helpers directly.
    - `sound_update` (`0x4CCCD8`) matches both dwords of the pair
      even for key -1. `sound_submit` (`0x4CCDE0`) skips that match
      for key -1 and applies the signed per-ID limit. Only a nonzero
      AL from `0x4D0BAC` commits a pair. Even successful allocation
      returns -1. Bit 3 at request offset `0x30` invokes the stop and
      sweep paths before the next lookup reads the reset fields.
    - `sound_stop_request` (`0x4CD044`) stops one exact pair or all
      matching IDs for key -1. `sound_flush_slots` (`0x4CD280`)
      forwards EDX and clears the pairs without resetting the request.
      `sound_sweep` (`0x4CD22C`) drops occupied pairs on zero channel
      AL. `sound_refresh` (`0x4D1DD4`) queries 20 physical channels
      through `QSWaveMixIsChannelDone` at `[0x141093C]`. It rebuilds
      the logical flags at `0xFA3728` from the third dword of each
      16-byte record at `0xFA373C`. The replacement guards against
      negative clear indices and out-of-range logical writes.
    - Two earlier callers changed. A ready device and ID -1 now
      reach the reset at `0x4AE92C` via `0x4AE6DE`. A failed device
      check still exits directly. `startup_callback_44425c` now
      forwards the wrapping subtraction in EDX from `0x44425D`.
    - [Mission tests](../src/hook/test_mission.c) cover the gates,
      occupied and full tables, stale fields, register values, mixer
      session changes and slot selection. The [native checks](phase2-batch-log.md#sound-queue-checks)
      separate live queue comparisons, muted fixtures and the four
      mapped mixer routines still provided by the game.

159. **Node dispatch, selectors and view transforms**

    - `dispatch_node` (`0x4CCB00`) forwards the code at node offset
      `0x15C` to the callback at `0xFA1CF8`, returning the node if
      unset. The adapter at `0x44425C` now forwards EBX and ECX and
      returns the selected branch's EAX. `dispatch_object` (`0x452100`)
      uses the unsigned type at `+0x148` and table at `0x452070`.
      Types 10 and 16 return the index, 20 through 27 dispatch an
      actor, and 11 or values above 35 select slot zero. Other types
      use the live method at offset `0x1C` of the table at `+0x3C`.
    - `selector_reset` (`0x4CCB20`) clears eleven flags per 60-byte
      row at `0xFA1CFC` and leaves pointers intact. `selector_parent`
      (`0x4CCB58`), `selector_bind` (`0x4CCB6C`), `selector_attach`
      (`0x4CCB88`) and `selector_child` (`0x4CCBA8`) access the parent
      and ten children. `selector_set` (`0x4CCBC4`) tests both flags
      and compares the signed value to an unsigned count at child
      offset 6 before storing the low byte at offset 7. The C setter
      treats out-of-range rows and slots as inactive. The original
      lacks that guard. Bind, child and set return both EDX and EAX
      via `selector_thunk` in [thunks.asm](../src/hook/thunks.asm).
    - `dispatch_player` (`0x474640`) selects slots 4, 0, 1, 3 and 2.
      Its two angle adjustments wrap as words before the signed
      clamps to ±768. It undoes the offsets with the live fields
      after applying motion. `dispatch_actor` (`0x49E128`) tests
      the previous state at `+0x4A5` for transition 19. It folds
      the word clears at `0x441E20` and `0x441E34` for the two cases
      of `0x441754` it uses. Other cases remain original. The
      [motion routine](../src/hook/motion.c) at `0x4159AC` preserves
      the high half of the last result when AX reloads at `0x415AB8`.
      [Motion tests](../src/hook/test_motion.c) include a 64 KiB carry.
    - `view_transform` (`0x4CCAA8`) gets the offset and basis through
      `view_offset` (`0x4E1D00`) and `view_basis` (`0x4E1D20`), then
      applies the basis before the offset. Three calls to the bare
      return at `0x4C57D8` are folded. [Native checks](phase2-batch-log.md#node-dispatch-checks)
      separate the selector comparisons from the two virtual targets
      subsequently replaced in batch 160.

160. **Animation tracks and frame sounds**

    - `dispatch_object_track` (`0x448730`, including table slot
      `0x525AA4`) passes the component at `[object+0x188]+0x174` to
      `track_update` (`0x416BBC`). A disabled track preserves its
      pending state. Otherwise a pending state resets the selected
      cursor, then the parent selection precedes the frame selection.
      Only states 0 through 7 enter the table at `0x416B9C`. States 1
      and 2 scale the step by signed speed and a per-state threshold.
      The comparison at `0x416D0D` sees a negative magnitude for
      `INT_MIN`. The C version guards a zero divisor and limits pending
      cursor resets to the ten records constructed at `0x416A60`.
    - `track_step` (`0x4169B8`) publishes the old cursor, reloads
      the frame fields and wraps or clamps the next signed position.
      Mode 2 returns the unclamped sum. Modes 0 through 3 keep the
      selector's EDX. Other modes return the candidate cursor in EDX.
    - `dispatch_object_frame` (`0x432704`, table slot `0x525D7C`)
      sets the word at `+0x160` to 200. `object_frame_flag`
      (`0x453540`) writes the dword at `+0x40` and returns 1.
      The live path wraps a copy of the angles and selects 2 for a
      first angle from 113 through 1024, otherwise 1. When `+4` is
      nonzero the sound test always reads row 5, slot 1, including
      after a rejected change. It can stage ID `0x6B`, flag `0x20`
      and a position at `0xFA2730` before calling `0x4AE6B4`. The two
      history dwords use the bytes read after the call.
    - [Mission tests](../src/hook/test_mission.c) cover both register
      results, cursor aliasing, signed wrap, special rows, queued
      state changes, a rejected selection and post-call reloads.
      [Native checks](phase2-batch-log.md#animation-track-checks) compare the
      original methods with the [C implementations](../src/hook/mission.c).

161. **Mission pause, frame state and viewport fills**

    - `input_pause_key` (`0x4F3858`) replaces only AL using the
      sample at `0x1355DC4`. The [mission loop](../src/hook/mission.c)
      had reused the first Pause sample at `0x47A5C5`. The conditional
      read at `0x47A615` now controls rearming when `0x5299D4` is
      zero. `mission_menu_active` (`0x46CFEC`) returns the full dword
      at `0x7207F8`. `mission_overlay_enabled` (`0x433F1C`) reads
      `0x64B1D8`, gating the draw calls following `0x47A900`.
      `triggers_pause` (`0x484E8C`) sets the byte at `0xA031A4`.
      `triggers_resume` (`0x484E94`) clears it before sampling the
      microsecond clock at `0x4CC318` for the `0xA0319C` baseline.
    - `player_setup_enable` and `player_setup_disable` (`0x46E008`,
      `0x46E010`) write the byte at `0x7210D2`. Only disable clears AH.
      `player_body` (`0x46E4C0`) computes `0x72365C + index * 0x48E4 + 0x44`.
      `overlay_set_104` (`0x44A870`) writes the object field and
      returns its base. `session_exchange` (`0x4DB2D8`) returns the
      old dword at `+0x2978` in both EAX and EDX.
    - `frame_count_get` (`0x4CC55C`) reads `0xF8FFF0`. The C body of
      `render_latch_frame` (`0x4DF30C`) saves the previous index at
      `0x52D220`, selects the low frame bit at `0x12D6A48`, then
      stores and returns the signed low tick word at `0x12D6A58`.
      `render_set_range_pair` (`0x4DF840`) updates both dwords at
      `0x52D210`. `render_force_visible_enable` (`0x4DF88C`) sets
      `0x12D6A54`. `render_switch_updates_disable` and
      `render_switch_updates_enable` (`0x4DF9B4`, `0x4DF9C0`) gate
      the list at `0x12D6AAC` via `0x12D6C40`. The three shift
      notifications `render_shift_a`, `render_shift_b` and
      `render_shift_c` (`0x4EB5DC`, `0x505608`, `0x50EDBC`) update
      `0x52D2B8`, `0x52DBF4` and `0x52DFBC` in order from `0x4DF84C`.
      The simple loads and stores live in the [adapters](../src/hook/dinput_proxy.c).
    - In [render.c](../src/hook/render.c), `view_rect` (`0x4E07F8`)
      uses the view mapping at `0x12D6CE0`, stride `0x94` and integer
      origins for the right and bottom calculations. `fog_rgb`
      (`0x4E1C5C`) packs three low bytes starting at `0x12D6D60`.
      `display_fill_view` (`0x4E751C`) builds the rectangle, then
      `display_fill_rect` (`0x4EF5CC`) uses the surface at `+0x14` or
      returns `0x80004005` if absent. Blt gets flags `0x01000400` and
      the converted colour at offset `0x50` of a 100-byte DDBLTFX.
    - [Mission tests](../src/hook/test_mission.c) vary the two Pause
      samples independently. [Renderer tests](../src/hook/test_render.c)
      cover the complete fill structure, coordinate truncation, view
      aliasing, no-surface path and error returns. [Native checks](phase2-batch-log.md#mission-loop-and-viewport-checks)
      compare frame updates and separate viewport fills from presentation.

162. **Packet order, backbuffer access, timed switches and impact particles.**
    - [render.c](../src/hook/render.c) implements `buckets_begin`
      and `buckets_begin_alt` (`0x4F31A8`, `0x4F31C8`) using
      `buckets_reverse` and `buckets_forward` (`0x4F31E8`, `0x4F3244`).
      Both store the owner at `0x1355BC0`. The C initializers reject
      counts outside 1 through 4,096. See [packet order](renderer.md#packet-order)
      for the sentinel, tail and register differences.
    - `buckets_draw`, `buckets_device` and `buckets_d3d` (`0x4F32EC`,
      `0x4E7D20`, `0x4F1564`) walk the grouped lists. The
      [entry adapters](../src/hook/thunks.asm) pass the incoming EDI.
      `packet_draw` and `packet_device` (`0x4F32C4`, `0x4E7D54`)
      handle individual packets. The original consumers remain at
      `0x4F9FC4` and `0x4F15B4`.
    - `backbuffer_lock` and `backbuffer_unlock` (`0x4E7B5C`, `0x4E7B78`)
      fold the default paths of `0x4EEBCC` and `0x4EEC98`. Batch 168
      adds the general entries. `view_parameters` (`0x4E06B0`)
      indexes `0x12D6DA4` by `[0x12D7334] * 0x94`. `view_slot_free`
      (`0x4E7258`) scans 16 records at `0x1329050` for a zero dword at +4.
    - `node_cycle`, `node_bounce`, `node_random` and `node_weighted`
      (`0x4DEF30`, `0x4DEFB0`, `0x4DF040`, `0x4DF0B4`) advance when
      the 16-bit timer at +0x0E exceeds the delay at +6. The two
      random modes consume a draw and select zero on a zero divisor.
      `node_delay` (`0x4DF154`) uses the pair at +0x14 or +0x18 and
      skips a draw for intervals of width zero or one. `node_command`
      (`0x4DF204`) handles types 3 and 9 and follows linked commands.
    - [mission.c](../src/hook/mission.c) implements `impact_reset`,
      `impact_first_free`, `impact_spawn`, `impact_step` and `impact_draw`
      (`0x433B18`, `0x433B30`, `0x433B54`, `0x433BE8`, `0x433CA0`).
      The 20 records at `0x64A950` have stride 36 and lifetime at
      +0x1C. Spawning takes three random draws per allocated slot.
      Gravity and life use at least two ticks. The frame advances on
      the expiring step. The local sprite packet zeroes unspecified
      bytes and still goes to `0x4D4E18`.
    - [Renderer tests](../src/hook/test_render.c) and [particle tests](../src/hook/test_mission.c)
      cover both list orders, lock failures, timed switches and the
      particle pool. [Native comparisons](phase2-batch-log.md#packet-order-and-animation-checks)
      replay the switch inputs and compare pool state and packet order.

163. **Scene collection, compact rendering, HUD and sound passes.**
    - [render.c](../src/hook/render.c) implements `render_collect`
      (`0x4DF338`). It clears nine counters at `0x12D6A1C`, visits the
      current root, additional roots, the selected view and linked parts,
      runs `mesh_bounds` and advances queued switches. The
      [adapter](../src/hook/dinput_proxy.c) for `render_part_head`
      (`0x4CC82C`) reads `0xF90014`.
    - `render_part_transform` and `render_part_visible` (`0x4CC630`,
      `0x4CC7A8`) use three parent planes at +0x54 and two at +0x84
      for type 1 without flag 4. Force overrides rejection. On success
      the transform leaves EBX at part +0x18 and EDX:EAX pointing at
      the output. On rejection the adapter keeps EBX at part +0x18
      in place of the expired stack address. The caller skips the
      callback on rejection. See the [matrix return correction](phase2-batch-log.md#matrix-return-regression).
    - `render_scale_entry` and `render_scale` (`0x4D48A8`, `0x4D4DC4`)
      save the full shift and the reciprocal of the signed shifted
      one at `0x52D1E8` and `0x52D1E4`. `render_clip_integer`
      (`0x4D4E00`) truncates the float at `0x52D1D8`. `render_option`
      (`0x4DCFAC`) accepts 0 through 3 at `0x52D204`.
    - `sprite_bounds`, `mesh_bounds` and `sprite_submit` (`0x4D4E18`,
      `0x4D4E58`, `0x4D7E70`) set the [screen limits](renderer.md#screen-bounds-before-sprite-and-mesh-submission)
      and feed the existing clip, projection and packet builders.
      `view_words` (`0x4E0704`) copies the current bounds to
      `0x12D6C8C`. `view_setup` (`0x4E1444`) clears mode +0x7C and
      +0x80 for indices below two and forwards six stack arguments
      to the original `0x4E1498`.
    - `part_effects` (`0x4E409C`) updates eight records at `0x12D7374`
      and four groups at `0x12D7784`. `prepare_lights` (`0x4E6E88`)
      processes 16 slots and writes `0x52D2A0`. Its caller replaces
      EAX at `0x47A8A8`, so the adapter omits the x87 status residue.
      `surface_get_dc` and `surface_release_dc` (`0x4EFA68`, `0x4EFA7C`)
      use the explicit surface or display +0x14 and return the chosen
      surface in EBX. `d3d_set_blend` (`0x4F0DEC`) updates the enable,
      source and destination caches even when a device call fails.
    - In [mission.c](../src/hook/mission.c), `hud_prepare`, `hud_finish`,
      `hud_clear` and `hud_draw` (`0x472594`, `0x4725CC`, `0x472600`,
      `0x4726A0`) traverse eight player records with stride 0x48E4.
      `local_hud_refresh` and its jump entry `hud_update` (`0x471B9C`,
      `0x4ADFEC`) sample each local player's words after `0x474354`.
      `hud_set_triple` (`0x4415A0`) writes two triples and
      `hud_clear_field` (`0x442024`) clears HUD +0x14. `hud_view_packets`
      (`0x4ADDCC`) tests endpoints against the view and sends accepted
      packets to `0x4F32C4`. The C guard limits access to bank zero,
      the value supplied at `0x47AA9A` and `0x47AB05`.
    - `sound_frame`, `sound_frame_38` and `sound_frame_positions`
      (`0x4AE960`, `0x4AEB88`, `0x4AF038`) prepare positional requests,
      retain the previous key on a stop for sound 0x38, skip the slot
      at `0xF8C250` and sample ticks separately at `0x4AEAB0`,
      `0x4AEACB` and `0x4AEAE3`. Several original calls remain.
      [Native checks](phase2-batch-log.md#scene-collection-and-sprite-checks)
      distinguish measured entries from state comparisons. See
      [test_render.c](../src/hook/test_render.c) and
      [test_mission.c](../src/hook/test_mission.c) for offline cases.

164. **Direct3D submissions and software tile edges.**
    - [render.c](../src/hook/render.c) implements `packet_submit_d3d`
      (`0x4F15B4`). It selects all nine packet kinds, changes cached
      device states, calls the existing blend and filter cores, and
      submits inline or generated TL vertices. The draw result passes
      through unchanged. The single-packet adapters at `0x4E7D54` and
      `0x4F32C4` now forward ECX for the unknown-kind return.
    - `edge_ratio` (`0x4FB868`) returns the signed division result and
      remainder or one of two axis-dependent endpoints. `edge_prepare`
      (`0x4FB8B4`) calls the C ratio directly and writes a 15-dword
      record for one of eight octants. Its [thunk](../src/hook/thunks.asm)
      passes back EAX, EDX and EBX.
    - `edge_scan` (`0x510790`) advances that record, ANDs coverage
      masks and updates row limits. The [original dispatcher](renderer.md#remaining-packet-consumers)
      still calls setup and scan. [Offline cases](../src/hook/test_render.c)
      check state order, vertex bits, failed draws, all octants, scan
      thresholds and repeated row stamps. [Live controls](phase2-batch-log.md#original-comparisons-for-batch-164)
      compared 783,583 Direct3D draws, 2,514,439 edge preparations
      and 19,645 sampled scans. Both replacement walks won Mik01.

165. **Software tile queues, solid fills and lines.**
    [render.c](../src/hook/render.c) adds nine replacement entries
    and two helpers folded into the masked line. This batch kept the original
    [dispatcher and seven draws](renderer.md#software-work-after-the-scan).
    - `solid_queue` (`0x4FBDE4`) clips and consumes stamped spans.
      It calls the C adapters for `solid_fill_mmx` (`0x510A10`) or
      `solid_fill_scalar` (`0x510B90`) directly. Both use scalar
      stores and the first retains EMMS.
    - `textured_queue` (`0x4FBF38`) computes UVs for three corners.
      `sw_perspective_lit` (`0x4FC22C`), `sw_perspective_simple`
      (`0x4FC9EC`) and `sw_perspective_mask` (`0x4FCF3C`) share
      projection, coverage and original draw selection.
    - `sw_line` (`0x4FDF0C`) incorporates `sw_line_probe`
      (`0x4F9780`) and `sw_line_clear` (`0x4F9730`).
      `sw_line_alt` (`0x4FE084`) writes directly.
    - The [native cases](../src/hook/test_render.c) cover both fill
      patterns, row advance on a missing stamp, UV precision, overlap,
      clipping and line ties. The [Mik01 checks](phase2-batch-log.md#software-tiles-and-lines)
      include 5,961 samples against the originals. The scalar fill,
      simple perspective path and alternate line have offline coverage
      only in this batch.

166. **Software tile drawing.**
    Seven [C replacements](../src/hook/render.c) now handle the draws
    selected by the batch 165 queues. The [adapters](../src/hook/dinput_proxy.c)
    preserve EMMS on the MMX paths and the [assembly thunks](../src/hook/thunks.asm)
    pass back EAX.
    - `sw_draw_lit` (`0x4FD404`), `sw_draw_overlap` (`0x4FD83C`) and
      `sw_draw_mask` (`0x4FDCA4`) share the corner gradients, coverage
      updates and scratch state. The mask pass leaves pixels alone.
    - `sw_draw_mmx_mode` (`0x510D20`), `sw_draw_mmx` (`0x511980`),
      `sw_draw_scalar_mode` (`0x512400`) and `sw_draw_scalar`
      (`0x512FB0`) share a pixel loop with explicit [addressing,
      colour key and duplicate-row rules](renderer.md#software-tile-draws).
    - [Native cases](../src/hook/test_render.c) exercise all seven.
      The [control](phase2-batch-log.md#original-comparisons-for-batch-166)
      matched 896 synthetic cases and 3,383 sampled calls across three
      paths used by Mik01. The first software walk missed the opening
      check. After a pixel loop change both replacement walks and
      both controls won with the same check enabled.

167. **Software packet dispatch.**
    [`ow_packet_submit_software`](../src/hook/render.c) replaces
    `0x4F9FC4` with twelve [packet paths](renderer.md#software-packet-dispatch)
    selected by the masked type at +7. The [adapter](../src/hook/dinput_proxy.c)
    and [thunk](../src/hook/thunks.asm) take the packet in EAX.
    - Prepare the closing edge before scanning. Preserve the four
      different returns on empty coverage or an unknown packet.
    - Select solid, affine, perspective or line routines through their
      installed entries. Share texture dimensions and per-tile steps
      across the fixed and variable formats.
    - [Native tests](../src/hook/test_render.c) include the 2C triangle,
      reversed UVs, zero determinants, palette adjustment, line endpoints
      and the A0 branch priority. The [control](phase2-batch-log.md#original-comparisons-for-batch-167)
      matched 12,406 live packets and 1,280 fixtures with the original.
      The [earlier discrepancy](phase2-batch-log.md#preliminary-runs-for-batch-167)
      of 56 missing queue calls remains unexplained.

168. **General surface lock and unlock.**
    [`ow_surface_lock` and `ow_surface_unlock`](../src/hook/render.c) replace
    `0x4EEBCC` and `0x4EEC98`. The [adapter](../src/hook/dinput_proxy.c)
    forwards the rectangle and unlock address to DirectDraw.
    - Resolve the default surface and selector 1. Respect separate
      pixel and pitch outputs. Apply the window offset only to the
      global target, including when local outputs are supplied.
    - The [thunks](../src/hook/thunks.asm) remove the stacked lock
      rectangle and clear EDX on unlock for the caller at `0x437971`.
    - [Native tests](../src/hook/test_render.c) cover pitch rebuilds,
      output aliasing and errors. [Original comparisons](phase2-batch-log.md#original-comparisons-for-batch-168)
      matched 240 lock and 30 unlock cases. [Direct3D](phase2-batch-log.md#general-surface-lock-and-unlock)
      used the general entries for 307 successful pairs. Software used
      the shared default paths. Two [preliminary runs](phase2-batch-log.md#preliminary-runs-for-batch-168)
      missed the opening position reference.

169. **Match settings and player slots.**
    [mission.c](../src/hook/mission.c) implements the mode reader
    at `0x4556F8`, the three-way slot check at `0x455730` and
    [eight read/write pairs](multiplayer.md#local-match-settings)
    at `0x45576C` through `0x455964`.
    - Read the current settings or session pointer on each call.
      The packed fields preserve unrelated bits. Setters return
      the settings object. Score conversion divides before masking.
    - The [thunks](../src/hook/thunks.asm) preserve EDX across
      the second minutes read at `0x435693` and the score read
      at `0x434BCB`.
    - [Native tests](../src/hook/test_mission.c) exercise duplicate
      and missing slots, full-width states, packed data and signed
      score limits. [Controlled comparisons](phase2-batch-log.md#original-comparisons-for-batch-169)
      matched 64 inputs at each of 18 entries. Only the mode reader
      was also observed outside those fixtures.

170. **Briefing controls and chat geometry.**
    [spt.c](../src/hook/spt.c) implements list layout at `0x4493E0`,
    reset at `0x44B654`, selection at `0x44B70C`, backward search
    at `0x44B844`, deselection at `0x44B920` and scrolling at `0x44B964`.
    - Use the pointer table at +0x13FC8 in display order. Share
      the reset loop with the constructor and keep the old selection
      through the scroll during deselection. The [selection thunk](../src/hook/thunks.asm)
      returns the index or -1 in EAX and the original residue in EDX.
    - [mission.c](../src/hook/mission.c) copies the environment name
      from `0x9FF620` at `0x4828A8`, selects a font slot at `0x48D85C`,
      writes four corners at `0x490DB0` and updates the keyboard flag
      at `0x4CDC04`. The rectangle consumes a stacked height.
      The chat record and polygon now use X = 10 from `0x479408`.
    - [List tests](../src/hook/test_spt.c) cover row order, scroll
      bounds, disabled rows, stale pages and empty lists. Guards
      avoid the original invalid read on backward search with no
      selection or a full disabled cycle, the invalid scroll loop
      and division by zero on an uninitialized thumb.
      [Mission tests](../src/hook/test_mission.c) check selector bytes,
      geometry, copying and both chat setup calls.
      [Comparisons](phase2-batch-log.md#ui-comparisons) cover 16 inputs per
      entry. The guarded fault cases run in C tests only.

171. **Mission cleanup, pause menu init, CD audio and display helpers.**
    - [mission.c](../src/hook/mission.c) implements `sound_activate`
      (`0x4D03D4`) and `sound_deactivate` (`0x4D0488`) via shared
      `ow_sound_set_active`, `live_object_release` (`0x453408`),
      `music_stop` (`0x4B59D0`), `cd_music_stop` (`0x4F96A0`),
      `cd_audio_command` (`0x4F86C4`), `cd_has_audio_tracks`
      (`0x4F84A8`), `cd_music_available` (`0x4B629C`) and
      `mission_menu_init` (`0x46BE14`). The sound pair checks the
      QMixer disabled/session globals, calls `QSWaveMixActivate`,
      reports errors via `snd_error_report` and stores the active flag.
      `live_object_release` iterates the live slot table, invoking each
      object's vtable destructor with flags `2` and zeroing the slot.
      `music_stop` resets `0xF8C028`/`0xF8C1D4`, forwards to
      `cd_music_stop` (`0x4F96A0`, command 5 of `cd_audio_command`),
      and clears track state entries. `cd_audio_command` dispatches
      commands 0–9 via `0x4CE970`/`0x4F7DCC`, `0x4F7F80`, `0x4F804C`,
      `0x4F811C`, `0x4F82DC`, `0x4F83A0` and direct
      `TerminateThread`/`mciSendCommandA` calls with MCI error retry
      handling, `cd_has_audio_tracks` queries `MCI_STATUS_MEDIA_PRESENT`
      via `mciSendCommandA`, and `cd_music_available` combines
      `0x4F84A8` with `cd_detect_discs` (`0x4CEC78`).
      `mission_menu_init` loads 17 shortcut keys and the
      pause-menu string tables from `owres.dll` via `ow_string_load`,
      selecting the CD or no-CD audio template and scaling menu layout
      from `display_mode_count` and `font_text_height`.
    - [spt.c](../src/hook/spt.c) implements `control_pictures_dtor`
      (`0x490A90`), `textbox_dtor` (`0x4A31D8`),
      `listbox_scrollbar_setup` (`0x44A708`) and
      `listview_scrollbar_setup` (`0x44DF2C`). `control_pictures_dtor`
      releases up to four owned picture slots; `textbox_dtor` handles
      array (`flags & 4`) and scalar (`flags & 2`) deletion, releases
      the optional picture at `+0x374` with a defensive null check on
      the picture pointer, and invokes `ow_control_pictures_dtor`. The
      scrollbar setup pair positions and sizes each child scrollbar
      against the parent control offsets and calls `0x48AD24`,
      `0x490DB0` and `0x48AB40`.
    - [render.c](../src/hook/render.c) implements `display_mode_count`
      (`0x4EED00`), returning `g_displayModeCount`, and
      `font_text_height` (`0x4ED7C0`), acquiring the display DC via
      `0x4EFA68`, measuring text via `GetTextExtentPoint32A`, releasing
      the DC via `0x4EFA7C` and returning `size.cy`.
    - [Thunks](../src/hook/thunks.asm) use `selector_thunk` for
      `0x490A90`, `0x4A31D8` and `0x4F84A8` and `reg_thunk` for the
      other 12 entries. [Mission](../src/hook/test_mission.c),
      [UI](../src/hook/test_spt.c) and [render](../src/hook/test_render.c)
      offline tests cover all 15 entries including fault-guarded cases.
      [Native comparisons](phase2-batch-log.md#batch-171-comparisons) matched
      all 120 cases (8 per entry) on both Mik01 walks, with 12 entries
      executed live during mission play and 732 total hooks installed.

172. **Mission HUD, camera, particles, pickups, hotkeys and view getters.**
    - [ff.c](../src/hook/ff.c) implements `file_size` (`0x4CE674`),
      opening a path via `file_open` (`0x4CE158`) with
      `(ebx=0, ecx=1, stack0=0)`, returning `0` when `handle == -1`,
      closing via `0x4CD6CC` when `*0xFA347C != NULL && *0xFA3480 == 1`
      or `KERNEL32!CloseHandle` otherwise, and returning the reported
      byte size.
    - [render.c](../src/hook/render.c) implements `text_draw`
      (`0x4ECE34`) and four pure view getters: `view_scale_x`
      (`0x4E0610`), `view_scale_y` (`0x4E0630`), `view_dimensions`
      (`0x4E06D4`) and `view_center` (`0x4E1C8C`). `text_draw` acquires
      the display DC via `0x4EFA68`, measures the string with
      `KERNEL32!lstrlenA`, resolves the font slot (inline `+0x40` when
      `font_id == -1`, otherwise `font_slot` `0x48D85C` with
      sign-extended low byte), draws an optional offset shadow pass and
      foreground pass via `GDI32!SelectObject`, `SetBkColor`,
      `SetTextColor`, `SetBkMode` and `TextOutA`, restores the previous
      GDI object, releases the DC via `0x4EFA7C` and returns the
      foreground `TextOutA` result. The four view getters read view
      scale, dimensions and center offsets from the `0x94`-byte view
      table at `0x12D6D74` indexed through `0x12D6CE0`.
    - [mission.c](../src/hook/mission.c) implements 15 routines:
      `qmix_open_wave_search` (`0x4D363C`, `__stdcall`), searching the
      `0xFA2B70` directory table (count at `0xFA2B6C`, skipping type `5`
      in `0xFA2BD4`) via `path_join` (`0x4CEC10`) and calling
      `QMIXER!QSWaveMixOpenWave`; `pickups_draw` (`0x46E184`), walking
      the `*0x7210D0` `0x94`-byte pickup records at `0x721158` against
      current node (`0x4CC834`) and view offset (`0x4E1D00`), filtering
      by active/hidden flags, distance (`0x4C68B8`) and two matrix
      transforms (`0x4C6684`) before drawing via `0x4D4E18`;
      `particles_step` (`0x431F88`) and paired leaf `nuke_clear`
      (`0x4E71CC`), advancing 100 `0x30`-byte particle slots at
      `0x6488F8` with signed-truncation half-scale velocity integration,
      frame-step accumulation, loop counters and `nuke_set_level`
      (`0x4E723C`) / `nuke_clear` flash ramping; `countdown_draw`
      (`0x437238`), formatting `"%s: %02d:%02d"` via `sprintf`
      (`0x4EE38A`) and drawing at `trunc(display_height * 0.6875)` plus
      the six status lines through `text_draw` (`0x4ECE34`);
      `player_camera_update` (`0x474CC0`, inlining the 4-byte
      `player + 0x24` getter `0x48257C`), `hud_view_project_offset`
      (`0x4ADFF4`) and `hud_reticle` (`0x4ADB58`), maintaining camera
      and reticle projection across `0x4C5DB0`/`0x4C6684`/`0x4C6610`/
      `0x4E0610`/`0x4E0630`/`0x4E1C8C`/`0x4E0704`;
      `player_hud_message_push` (`0x4740E4`), `player_hud_message_tick`
      (`0x474354`) and paired leaf `hud_msg_set` (`0x441614`, copying
      via `KERNEL32!lstrcpyA`), handling tail deduplication via
      `strcmp` (`0x4CEF20`), viewport-width word wrapping via `strncpy`
      (`0x5000D6`) and `view_words` (`0x4E0704`), 8-slot queue shifting
      and 240-tick expiry; `hud_overlay_draw` (`0x442644`) and paired
      `hud_panel_bg_draw` (`0x43DABC`), dispatching the five subpanel
      vtable draw calls, marking the six panel pairs dirty, and
      submitting the two scaled `0x28` background packets at
      `view_dimensions` (`0x4E06D4`) via `0x4F32C4` in order selected
      by `0x4E729C`; and `mission_hotkeys_poll` (`0x46E714`) with
      paired leaf `binding_key_code` (`0x4F36FC`), polling bindings
      `0x67`, `0x68`, `0x6B`, `0x6A`, `0x6C` and `0x69` (`1..6`) via
      `0x4CDC84` and clearing bound keys via `0x4F36FC` + `0x4DD0AC`
      when either player flag (`0x727C8B`) or clear gate (`0x748514`)
      is active.
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 19 entries,
      a tail-jump thunk for `text_draw` (`0x4ECE34`, 5th argument on
      stack with `ret 4`) and a register-preserving 5-argument
      `__stdcall` thunk (`ret 0x14`) for `qmix_open_wave_search`
      (`0x4D363C`). [File](../src/hook/test_ff.c),
      [render](../src/hook/test_render.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 21
      entries. [Native comparisons](phase2-batch-log.md#batch-172-comparisons)
      matched all 168 cases (8 per entry) on both Mik01 walks, with 20
      entries executed live during mission play and 753 total hooks
      installed.
173. **View transform/setup closure, pause menu cluster and particle draw**:
    - [render.c](../src/hook/render.c) implements six view routines:
      `view_scale_set_4c576c` (`0x4C576C`) and `view_center_set_4c56b0`
      (`0x4C56B0`), writing integer and float projection scale/center
      globals (`0xF8D340..0xF8D35F`) with software-vs-D3D branching via
      `d3d_is_enabled` (`0x4E729C`, software scale `((s << 5) - 0.5)`
      and center `c + 16` / `(c << 5) + 0x200`);
      `view_frustum_init_4e0d04` (`0x4E0D04`, 6 stack arguments,
      `ret 24`), computing viewport bounds, horizontal/vertical FOV
      tangents/cosines/sines (reloading 32-bit `float` `trig_f[0]` at
      `0x12D7340` before `tan`/`cos`/`sin` to match `0x4E0E5E`/`0x4E0E70`),
      Q12 trig cache (`0x12D7358`) and frustum matrices A/B in the
      `0x94`-byte view record at `0x12D6D6C`; `view_zoom_4e11b0`
      (`0x4E11B0`), clamping negative zoom deltas to `(100 - W) / 2`
      rounded to multiples of 8, updating viewport extents and
      re-invoking `sw_view_setup` (`0x4F9B24`); `view_setup_4e1498`
      (`0x4E1498`, 6 stack arguments, `ret 24`), initializing view
      index `< 2` via `0x4E0D04`, `0x4F9B24` and `0x4E11B0`, lazily
      allocating root/camera parts (`0x12D6CC4`, `0x12D6CD0`) via
      `part_alloc` (`0x4CC988`) and transposing frustum matrices A/B
      into `cam + 0x54..0xB0`; and `view_transform_4e1750` (`0x4E1750`),
      computing camera/parent rotation matrices (`0x4C5DB0`), view
      scale/basis/offset transforms (`0x4C5500`, `0x4C55E8`, `0x4C5AA0`,
      `0x4C6684`, `0x4C66F8`), saving camera pose/matrix (`0x12D6CE8`,
      `0x12D6D00`), rotating frustum planes through transposed bases
      (`0x4C57DC`) into `current_node` (`0x4CC834`), and committing
      scale/center via `0x4C576C` and `0x4C56B0`.
    - [mission.c](../src/hook/mission.c) implements five routines:
      `input_consume_key` (`0x4DD0DC`), testing enable flag `0x12B2418`
      and consuming/clearing `0x12B262C[key & 0xFF]`;
      `mission_menu_draw` (`0x46CC74`), rendering active pause menu
      titles, options (`kind == 1`), `USER32!wsprintfA` (`0x14106FC`)
      formatted `"%i"` sliders (`kind == 2`, `0x521FF4`) and aligned
      dot-leaders (`0x5292AC`) via `0x4ED8DC`, `0x4ED8B4`, `0x4ED774`,
      `0x4E72C8` and `text_draw` (`0x4ECE34`); `mission_menu_input`
      (`0x46CFF4`), polling navigation/camera actions via `0x4CDC84`,
      shortcuts/fog/taunts/hotkey-menu via `input_consume_key`
      (`0x4DD0DC`) and `net_game_active` (`0x455578`), and flushing
      input (`0x4CDC24`) while active; `mission_menu_update`
      (`0x46C698`), driving ESC open/close edge latching, first-open
      CD/no-CD audio-menu template cloning (`0x526A2C`/`0x52679C` ->
      `0x720E40`, `string_load` `0x4D9BB4`, `0x4B629C`, `0x4F8654`,
      `0x4F96B4`, `0x4F86C4`, `0x4D0488`), closed-menu CD/sound resume
      (`0x4B5A0C`, `0x4F86C4`, `0x4B4F08`, `0x4D03D4`) and latched
      Up/Down/Left/Right/Confirm option, slider and submenu callbacks;
      and `particles_draw` (`0x4320C0`), walking all 100 `0x30`-byte
      particle slots at `0x6488F8` through reusable local
      `ow_sprite_pkt_*` packet builders (`kind 5`, alpha, RGB0, UV
      rects/beam-rotated UVs, texture ID, vectors, mode `0`/`2`,
      preserving the original `0x43232E..0x432353` parent-offset `p->x`
      quirk) and submitting each active particle to `sprite_bounds`
      (`0x4D4E18`).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 9 entries
      and register-preserving 6-stack-argument thunks (`ret 24`) for
      `view_frustum_init_4e0d04` (`0x4E0D04`) and `view_setup_4e1498`
      (`0x4E1498`). [Render](../src/hook/test_render.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 11
      entries. [Native comparisons](phase2-batch-log.md#batch-173-comparisons)
      matched all 88 cases (8 per entry) on both Mik01 walks, with all
      11 entries executed live during mission play and 764 total hooks
      installed.
174. **World-FX dispatch/drawers, 3D health bars/beacon reticle and sky geometry**:
    - [mission.c](../src/hook/mission.c) implements eight world-FX
      routines reusing local `ow_sprite_pkt_*` packet builders (`kind 3`
      and `kind 5` raw headers, `flag2` at `+0x3F`): `fx_draw_dispatch`
      (`0x4A9F34`), dispatching beams (`0xF86DA4`, `0x28`), flares
      (`0xF893CC`, `0x0F`), streams (`0xF883AC`, `8`), ribbons
      (`0xF8846C`, `0x18`), lightning bolts (`0xF8991C`, `3`), active
      `state == 2` debris sync over `0xF85454` (`0x17E8` bytes, stride
      `0x44`) and trigger lightning, returning `1`; `fx_beams_draw`
      (`0x448C10`), submitting textured rotated-UV (`0x657610`) or
      untextured RGB mode-2 sprite packets to `sprite_bounds`
      (`0x4D4E18`) while wrapping frame index; `fx_flares_draw`
      (`0x41D750`), submitting billboard sprites (`0x643388`) with
      `flag2`, post-write size growth `((g + 8) * s) >> 3` and random
      (`0x4C65D9`) or sequential frame advance; `fx_stream_spawn`
      (`0x490160`), interpolating random (`w / 32`) or uniform endpoints
      and spawning particles via `particle_spawn` (`0x431EC8`) with
      `vz = (int8_t)rec[0x14]`; `fx_ribbons_draw` (`0x417028`), walking
      9-point ring buffers (`0 -> 8` wrap) with `0x643264` frame offset
      and clamp, RGB `0xAA` and `flag2`; `fx_lightning_draw`
      (`0x438324`), submitting 16 mode-2 bolt segments over 17 points
      with `0x657424` random/base frames and RGB `0xAA`;
      `fx_trigger_lightning_draw` (`0x4879E4`), forwarding to
      `0x438324` over the 4-slot pool at `0xA03CE0` when `0xA039B0` or
      `0xA039B4` is non-zero; and `fx_debris_sync` (`0x437C10`),
      copying world position into the debris sub-object and advancing
      Euler angles + basis via `0x4C5DB0` when rotation is enabled.
    - [mission.c](../src/hook/mission.c) also implements five 3D HUD
      bar, beacon and line-clipping routines: `health_bars_draw`
      (`0x438D54`), calling `beacon_reticle_draw` (`0x4392F8`),
      checking `0x527C48`, projecting up to 8 slots at `0x6574B8`
      through `0x4E0610`/`0x4E0630`/`0x4E06D4`/`0x4E1C8C`/`0x4E1D00`/
      `0x4E1D20`/`0x4C6610` and emitting clipped green/red `0x28` quad
      packets via `packet_draw` (`0x4F32C4`) with the `0.8` vertical
      cutoff and `bot + 1` clamp; `clip_point_to_rect` (`0x4391C4`,
      3 stack arguments, `ret 12`), clipping screen coordinates toward
      `(cx, cy)` onto `[xmin..xmax] × [ymin..ymax]` in Y-then-X order;
      `beacon_reticle_draw` (`0x4392F8`), projecting active waypoint
      `0x6575D8`/`0x6575E4`, setting clip bounds via `view_words`
      (`0x4E0704`) and `clip_rect_set` (`0x4ADA44`), clipping via
      `0x4391C4` and drawing a 4-segment yellow (`0xC8, 0xC8, 0`) or
      grey (`0xDC, 0xDC, 0xDC`) diamond through
      `line_packet_draw_clipped` (`0x4AD9E0`); `clip_rect_set`
      (`0x4ADA44`), writing bounds, width, height and center to
      `0xF89C28..0xF89C3A`; and `line_packet_draw_clipped` (`0x4AD9E0`),
      culling `0x40` line packets against inclusive X and strict Y
      bounds (`[y0 + 1, y1 - 1]`) before `0x4F32C4`.
    - [render.c](../src/hook/render.c) implements two sky/geometry
      routines: `poly_backface_cull` (`0x4D85C0`), returning `1` iff the
      2D signed area of the first three projected vertices of
      `*[0x52D1B4]` is strictly positive; and `sky_geometry_draw`
      (`0x4E427C`), walking the four `0x2B0`-byte sky slots at
      `0x12D7784`, composing camera-relative transforms via `0x4CC834`/
      `0x4C57DC`/`0x4C5500`/`0x4C5AA0`/`0x4C5554`/`0x4C5624`/
      `0x4C6610`/`0x4C5FF8`, saving/restoring `[ctx + 0x8008]` via
      `0x1291DD4`, applying mesh depth override (`+0x18`/`+0x1A`),
      texture flags (`0x1288908`, `0x1291E90`), 5-plane clipping via
      `clip_plane` (`0x4D5BD4`), projection (`0x4C623C`), culling
      (`0x4D85C0`) and software (`0x4D5E70` + `0x4D638C`) or Direct3D
      (`0x4D7950`) submission via `0x4E729C`.
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 14 entries
      and a tail-jump thunk (`ret 12`) for `clip_point_to_rect`
      (`0x4391C4`). [Render](../src/hook/test_render.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 15
      entries. [Native comparisons](phase2-batch-log.md#batch-174-comparisons)
      matched all 120 cases (8 per entry) on both Mik01 walks, with all
      15 entries executed live during mission play and 779 total hooks
      installed.
175. **HUD inner loop, widgets, radar and scoreboard (28 routines)** —
    - [angles.c](../src/hook/angles.c) implements two scalar helpers:
      `cos_4c5230` (`0x4C5230`), quarter-wave cosine lookup over the
      `0x1329B18` sine table (preserving the raw `table[0x400]` read on
      `-0x1000`); and `fps_get_4cc524` (`0x4CC524`), returning the
      32-bit FPS counter at `0x52CECC`.
    - [mission.c](../src/hook/mission.c) implements the four mission-active
      HUD inner routines: `hud_finish_inner` (`0x4424E0`), dispatching
      `hud_unit_names_draw` (`0x43F438`, gated by `0x455578`/`0x4557FC`),
      `hud_target_brackets_draw` (`0x43EE14`), `hud_damage_icon_draw`
      (`0x43E1F4`), five `hud_bar_draw` (`0x43E30C`) panels,
      `hud_panel_bg_draw` (`0x43DABC`), `hud_radar_draw` (`0x43F878`,
      gated by `0x455578`/`0x4557EC`), six weapon icon vtable calls
      (`+0xC`) and three bitmap vtable calls ordered before or after
      depending on `d3d_is_enabled` (`0x4E729C`); `hud_draw_inner`
      (`0x441E48`), drawing three `hud_label_draw` (`0x43D9D8`) strips,
      unit names (`0x43F438`), `hud_overlay_screen_draw` (`0x43B944`),
      optional FPS overlay (`0x420254` flag `0x0C` + `0x4CC524`), six
      weapon label panels via vtable `+0xC` and `hud_centered_label_draw`
      (`0x43DC14`); `hud_prepare_inner` (`0x442030`), polling the six
      edge-latched HUD hotkeys (`0x59`, `0x57`, `0x5C`, `0x5A`, `0x62`,
      `0x0B`) at `0x6575E8..0x6575FC` via `0x4CDC84`, updating viewports
      through `view_setup_4e1498` (`0x4E1498`), `hud_set_redraw_5299d0`
      (`0x47AC64`) and `hud_help_close` (`0x4375AC`), preserving the
      help-page `6 -> 1 -> 2` wrap and auto-minimizing below `512×384`
      via `0x4E72C8`/`0x4E72D4`; and `hud_stat_update` (`0x441754`),
      dispatching 12 stat kinds (`1..12` with 16-bit index wrap) across
      health (`0x43E0EC`), weapon slot icons (`0x43DF34` + fade refresh)
      and meter values.
    - [mission.c](../src/hook/mission.c) also implements ten HUD widgets
      and scoreboard routines: `hud_bitmap_draw` (`0x43D874`),
      `hud_weapon_icon_draw` (`0x43DFE8`), `hud_label_draw` (`0x43D9D8`),
      `hud_centered_label_draw` (`0x43DC14`), `hud_damage_icon_draw`
      (`0x43E1F4`), `hud_bar_draw` (`0x43E30C`, clamping value, applying
      jitter via `0x4C65D9`, swapping degenerate fill colour and flipping
      D3D vs software packet order), `hud_target_brackets_draw`
      (`0x43EE14`, projecting targets via `0x4E1C8C`/`0x4E06D4`/
      `0x4E0704`/`0x4E1D00`/`0x4E1D20`/`0x4C6610`/`0x4E0610`/`0x4E0630`,
      blinking locked targets via `timeGetTime` and mutating `vp[3]`),
      `hud_unit_names_draw` (`0x43F438`, mutating `e[+0x20] += 0x80` and
      `vp` inset bounds before `0x43DC14`), `hud_radar_draw` (`0x43F878`,
      preserving `((scale / 100) * out[1]) / out[2]` Y division,
      clamped waypoint edge arrows via `0x43B270`/`0x43E6D0` and the
      3-segment sweep line using `0x4C51C4`/`0x4C5230`) and
      `hud_overlay_screen_draw` (`0x43B944`, fast-returning when
      `sb[+0xC] == 0` and handling MP scoreboard page `0`, key-binding
      help pages `1..5` via `0x4F36FC` and objectives page `6` via
      `0x47AE88`).
    - [mission.c](../src/hook/mission.c) closes twelve transitive helper
      callees: `hud_help_close` (`0x4375AC`, clearing `0x72365C+0x462F`
      via `0x47271C`, `0x64AF44` and `0x472600`), `hud_set_redraw_5299d0`
      (`0x47AC64`, storing `0x5299D0`), `hud_icon_set_frames`
      (`0x43DF34`), `hud_damage_level_set` (`0x43E0EC`),
      `text_set_fg_rgb` (`0x4ED8B4`), `text_set_bg_rgb` (`0x4ED8C0`),
      `text_measure_4ed820` (`0x4ED820`, dual `0x4EFA68`/`0x4EFA7C` DC
      acquire around `GetTextExtentPoint32A`), `text_style_ctor`
      (`0x4ECB40`, `"Verdana Bold"` at `0x524BAC`), `text_style_dtor`
      (`0x4ECBD8`, `DeleteObject` via `0x1410200`),
      `hud_line_draw_clipped` (`0x43E644`, `[0, vw] × [1, vh - 1]` clip
      before `0x4F32C4`), `hud_blip_shape_draw` (`0x43E6D0`, 4 stack
      args, `ret 16`, 3× `rand` jitter and 8 shapes) and `clip_line_2d`
      (`0x43B270`, 4 stack args, `ret 16`, two-stage `+0.5` truncating
      clip).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 26 entries
      and tail-jump thunks (`ret 16`) for `hud_blip_shape_draw`
      (`0x43E6D0`) and `clip_line_2d` (`0x43B270`).
      [Angles](../src/hook/test_angles.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 28
      entries. [Native comparisons](phase2-batch-log.md#batch-175-comparisons)
      matched all 224 cases (8 per entry) on both Mik01 walks, with 26
      entries reached live during mission play, 807 total hooks
      installed and unresolved mission-active targets reduced from 8 to
      4.
176. **Audio event, ambient and music loops (29 routines)** —
    - [crt.c](../src/hook/crt.c) implements `crt_strstr` (`0x513A7C`),
      matching Watcom's `strstr` contract (empty needle returns haystack;
      otherwise returns first match or `NULL`).
    - [mission.c](../src/hook/mission.c) implements the three
      mission-active audio loops: `sound_event_loop` (`0x4AF288`),
      walking the 50 `0x18`-byte emitter records at `0xF8BB54` and
      mission-specific positional/event triggers across missions `7`,
      `9`, `0x0B`, `0x10`, `0x18` and `0x19` plus the `0xF89C86` branch
      (preserving the `0x0B` and `0x18` fallthrough into
      `sound_stop_request` at `0x4CD044`, inline `0xF89C86` 7-point
      closest-one selection over `0x52BE28` via `0x4C68B8`,
      `entity_slot_426958` at `0x426958`, `sound_mission7_emitter` at
      `0x4B2740`, `sound_play` at `0x4AE6B4`, `sound_request_reset` at
      `0x4CD1D4` and `rand` at `0x4C65D9`); `ambient_sound_tick` (`0x4B3BA0`), stepping ambient
      QMixer playback (`0x4D2B3C`, `0x4D2CAC`, `0x4D2D78`) across
      mission ID `0xF8C094`, active slot `0xF8C1D0`, 12-byte slot table
      `0xF8C17D`/`0xF8C17E`/`0xF8C1BA`, oscillation timer `0xF89C4C`,
      distance attenuation against `0x52BBF0` via `0x4C68B8` and
      priority/underwater flags `0xF8C2D1`..`0xF8C2D5`; and
      `music_mission_tick` (`0x4B5008`), gating on `0x52BC1D`/`0xF8C096`,
      checking CD segment stings via `0x4D03CC` and `0x4CC318`,
      dispatching mission `0x00`..`0x1B` music rules through `0x4B4DFC`
      and `0x4B4A24` (with dynamic cue updates into `0xF8A448`/`0xF8A46C`
      and `0xF8B82C`/`0xF8B8B0`) and resetting per-frame counters
      `0xF8C1DC`..`0xF8C1EC`.
    - [mission.c](../src/hook/mission.c) also implements the eight music
      and emitter helper callees: `entity_slot_426958` (`0x426958`,
      indexing the 44-byte table at `0x647920`), `sound_closest2_vec3`
      (`0x4B24D0`, `ret 4` stack arg, selecting the two nearest vectors
      via `0x4C68B8`), `sound_mission7_emitter` (`0x4B2740`, calling
      `0x4B24D0` on the 2-point table at `0x52BD98`, testing
      `<= [0x52CB34] * 300` and writing `0xFA265C`), `music_cue_set` (`0x4B29F8`, `ret 48`,
      copying 12 stack dwords into caller cue/header buffers),
      `music_track_switch` (`0x4B380C`, updating `0xF8C1D4`/`0xF8C1D8`,
      saving QMixer position via `0x4D2694`, stopping CD/QMixer music
      via `0x4F8654`/`0x4F96A0`/`0x4D288C`, starting QMixer `0x4D24E0`
      or CD `0x4F968C`/`0x4F96B4`/`0x4B5C9C` and setting CD volume via
      `0x4FF408`/`0x47AC64`), `music_state_transition` (`0x4B4A24`,
      stepping transition timer `0xF8C028` against `0xF8C1D4`, playing
      stings via `0x4AE6B4`, calling `0x4B380C`, refreshing dirty volume
      via `0x4D2770`/`0x4FF408`/`0x47AC64` and updating CD segment
      bounds via `0x4CC318`/`0x4F96B4`), `music_combat_check`
      (`0x4B4DFC`, evaluating `0xF8C1DC`/`0xF8C1E8`/`0xF8C1EC` against
      `0xF8C1F8`/`0xF8C1D4`/`0xF8C1D8`) and `cd_track_play_segment`
      (`0x4B5C9C`, packing `MCI_MAKE_TMSF` from `0xF8C09C` cues into
      `0x4F966C`).
    - [mission.c](../src/hook/mission.c) closes all seventeen QMixer,
      CD-MCI, timer and Windows mixer callees: `time_mark_us`
      (`0x4CC564`, sampling `time_now_us` via game IAT `0x14106A8`
      `QueryPerformanceCounter` and storing `0xF8FFF8`),
      `qmix_music_play` (`0x4D24E0`), `qmix_music_get_pos` (`0x4D2694`),
      `qmix_music_set_vol` (`0x4D2770`), `qmix_music_stop` (`0x4D288C`),
      `qmix_ambient_play` (`0x4D2B3C`), `qmix_ambient_set_vol`
      (`0x4D2CAC`), `qmix_ambient_stop` (`0x4D2D78`, using `0x141091C`,
      `0x1410928`, `0x141092C`, `0x1410930`, `0x1410948`, `0x1410970`,
      `0x1410978` and `0x5023B0`), `cd_set_play_range` (`0x4F8478`),
      `cd_status_pos` (`0x4F84F8`), `cd_status_mode` (`0x4F8654`, via
      `0x1410540` `mciSendCommandA`), `cd_music_play` (`0x4F966C`, via
      `0x4F8478`/`0x4F86C4`/`0x4CC564`), `cd_music_pause` (`0x4F968C`,
      via `0x4F86C4`), `cd_music_pos` (`0x4F96B4`, forwarding to
      `0x4F84F8`), `mixer_set_cd_volume` (`0x4FF408`, updating CD volume
      slots at `0x52D4F4`+`8` across `0x13FAFAC` devices and calling
      `0x4FF604`), `mixer_apply_preset` (`0x4FF604`, reading presets
      `0..3` from `0x13FAF70`, `0x52D4B8`, `0x52D4F4` and `0x52D530`,
      applying master/CD/wave lines via `0x4FFC50` plus bass and treble
      tone controls) and `mixer_set_line_volume` (`0x4FFC50`,
      using `0x1410524`, `0x1410550`, `0x1410554`, `0x141055C` and
      `"CD"` at `0x524CDB` with `0x513A7C`).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 27 entries, a
      tail-jump thunk (`ret 4`) for `sound_closest2_vec3` (`0x4B24D0`)
      and a custom `ret 48` thunk for `music_cue_set` (`0x4B29F8`).
      [CRT](../src/hook/test_crt.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 29
      entries. [Native comparisons](phase2-batch-log.md#batch-176-comparisons)
      matched all 232 cases (8 per entry) on both Mik01 walks, with 17
      entries reached live on Software and 18 on Direct3D, 836 total
      hooks installed and unresolved mission-active targets reduced from
      4 to 1 (`0x433F70`).
177. **Simulation sub-ticks, camera and demolition/shatter FX (37 routines)** —
    - [angles.c](../src/hook/angles.c) implements the two x87 `st(0)`
      frame-delta getters `frame_dt_sec` (`0x4CC52C`, returning
      `f32[0xF8FFE8]`) and `frame_dt_scaled_sec` (`0x4CC534`, returning
      `f32[0xF8FFEC]`).
    - [mission.c](../src/hook/mission.c) implements the seven remaining
      177a single-player leaves: `camera_set_look_target` (`0x4E1AF8`,
      copying 12 bytes to `[0x12D6CC8 + idx * 4] + 0xEC` when signed
      `idx < 2` and non-null), `sound_set_player_pos` (`0x4B5F08`,
      copying 12 bytes to `0xF8C2C4`), `player_health_pct` (`0x473B50`,
      returning `(i16[player + 0x20] * 100) / i16[player + 0x22]`),
      `sound_set_player_hp` (`0x4B5F18`, storing `i32[0xF8C1EC]`),
      `sound_set_underwater` (`0x4B5F20`, storing `u8[0xF8C2D1]`),
      `sound_set_splash_state` (`0x4B5F28`, playing sound `0x53` at
      `0xF8C2C4` via `0x4AE6B4` on rising edge, stopping `0x80` via
      `0x4D03CC`/`0x4CD044` when inactive and playing `0x6C` on falling
      edge while storing `u8[0xF8C2D0]`) and `mission_voice_timer_tick`
      (`0x4A2AEC`, adding `(int16_t)` `0x4CC53C` to `i32[0xF852BC]` and
      clamping at `0x2BC` with `u8[0xF852B8] = 0x13` and
      `i32[0x52BBCC] = -1`).
    - [mission.c](../src/hook/mission.c) implements the four 177a
      clusters (11 routines): `powerup_respawn_tick` (`0x46E01C`, gating
      on `u8[0x7210D2]`, `i16[0x7210D0] >= 1` and `0x455578`/`0x4555D0`,
      stepping `i16[0x7210D4]` to `0x4B0`, indexing `0x94`-byte slots at
      `0x7211E8` by `0x4C65D9 % count`, retrying `+0x258` on occupied
      slots or activating and calling `0x466F28` on net host) and
      `net_queue_event4` (`0x466F28`, writing `{0x2A, type, param, 0}`
      at `0x71F3E0 + i32[0x720630] * 0x24C + pos` while
      `i32[0x7205F8] < 0x201`, else calling `0x455578`);
      `unit_slot_436740` (`0x436740`, returning `0x64B1DC[idx]` for
      signed `idx < i32[0x64B5E8]`, else `NULL`) and
      `target_overlay_tick` (`0x438B88`, gated by `u8[0x527C48]`,
      stepping eight `0x24`-byte slots at `0x6574B8` by `0x4CC53C`,
      loading kind `0` via `0x436740` or kind `1` via `0x426958` and
      scaling bars across `< 0x20` using `16.0f`, `0x20..0x80` via
      `>> 1` and `> 0x80` using `64.0f`); `sound_stop_current`
      (`0x4AE940`, calling `0x4CD044` on `i32[0xFA265C]` when `0x4D03CC`
      is nonzero and id `!= -1`), `sound_door_pos_get` (`0x4AF21C`,
      returning `0xF89C88 + idx * 12` for signed `idx < 0x1E`, else
      `NULL`), `sound_special_door_pos` (`0x4AF264`, returning
      `0xF89DF0`) and `door_anim_tick` (`0x4235A0`, stepping twenty
      `0x14`-byte slots at `0x647754` across states `2 -> 1 -> 3 -> 0`,
      querying `0x4AF264` for IDs `0x1B69`/`0x1B66` else `0x4AF21C`,
      stopping `0x5C` via `0x4AE940` at `(0, 0x280, -0x65E0)` else
      playing `0x6E` via `0x4AE6B4`); and `vec3_look_angles`
      (`0x49DF20`, computing pitch and yaw via `0x4C68B8` and
      `0x4C52BC`), `sound_emitter_set_pos` (`0x4B6A94`, updating
      `0xF8BB54 + slot * 24 + 8` when `+0x14` is nonzero, returning `0`
      or `0xFF` in `AL`) and `patrol_mover_tick` (`0x427D84`, reading
      `0x4CC534` via native `st(0)` call, advancing `f32[0x648884]` by
      `dt * 0.05` across four waypoints at `0x648854` wrapping `3 -> 0`,
      orienting via `0x49DF20`/`0x4C5DB0`, updating emitter `0x4B6A94`
      and nudging the local player from `0x435AF0`/`0x47271C` when
      `0x4C68B8 < 0x1C0`).
    - [mission.c](../src/hook/mission.c) implements the six 177b camera
      routines: `angle_approach_i16` (`0x4C6404`, wrapping deltas into
      `[-0x7FF, 0x7FF)` modulo `0xFFF` and stepping through `0x4CC544`
      with a `±1` minimum step and overshoot clamp), `world_raycast`
      (`0x4C8F38`, `ret 8`, zeroing `u32[0xF8D390]` and forwarding
      `0x4CC834` and both stack words to `0x4C8FD0`), `view_set_angles`
      (`0x4E1B78`, copying 8 bytes to `[0x12D6CD0 + idx * 4] + 0xE4`),
      `view_set_pos` (`0x4E1BD0`, copying 12 bytes to
      `[0x12D6CD0 + idx * 4] + 0xEC`), `camera_wall_clip` (`0x4A8458`,
      raycasting via `0x4C8F38`, pulling local Y `+0x60` clamped to
      `<= -0x80` through `0x4C6610`/`0x4C6684` over `0xF853E8` and
      enforcing `z >= player.z + 0x60` when `player[0x19] == 0`) and
      `camera_tick` (`0x4A690C`, polling actions `0x50..0x55` via
      `0x4CDC84`, stepping modes `0x0A`, `0x0B`/`0x0C`/`0x0F` with local
      clamps, `0x0D`/`0x0E` with `-0xAA`/`-0x38` pitch bias and `0x10`
      with signed `/ 32` deltas, applying recoil shake `-((sh * 2) / 3)`
      at `+0x394` and committing pose through `0x4C6404`, `0x4C650C`,
      `0x4C5DB0`, `0x4C6610`, `0x4C6684`, `0x4A8458`, `0x4CC544`,
      `0x4CC55C`, `0x4C52BC`, `0x4C63DC`, `0x4C6324`, `0x4E1B78` and
      `0x4E1BD0`).
    - [mission.c](../src/hook/mission.c) implements the eleven 177b
      demolition and mesh-shatter routines: `vec3_jitter_rand`
      (`0x427C28`, writing `base[i] ± (rand() / range)` quotient via
      `0x4C65D9` into `0x647910` and preserving zero-range components),
      `particle_spawn_vel` (`0x431E0C`, spawning through `0x431EC8` and
      storing velocity at `+0x1C..+0x24`), `collapse_marker_trigger`
      (`0x433E68`, copying 12 bytes to `[0x64AC2C] + 0xEC` and calling
      `0x49DE00(0xC0A, 0, 1)`), `world_switch_set_state` (`0x49DE00`,
      mapping IDs `0x67`, `0xC08`, `0xC09`, `0xBBA`, `0xC0A`, `0xBE1`,
      `0x1B89` and `0x1B58` through `0xF8528C` into `0x4DF1CC`),
      `anim_node_set_frame` (`0x4DF1CC`, testing unsigned
      `frame < node[6]` and `node[0] == 9`, setting `node[7]` and
      calling `0x4DF204` when `node[7] == node[9]`),
      `shatter_collect_tris` (`0x4DF6CC`, clearing `0x12D6A1C..24`,
      setting `0x12D6A4C`/`0x12D6A50` and `0x52D210 = i32[0x52D214]`,
      calling `0x4CC630` with `i32[0x12D6A54]`, `0x4DDB1C` and
      `0x4E5960`), `shatter_spawn` (`0x4E4B08`, writing `[0x12D7780]`
      subtracting `node+4..C` when `node[0] == 4`, zeroing
      `[0x12D777C]+0x18..20`, allocating one of four `0x2B0`-byte slots
      at `0x12D7784`, seeding eight velocities via `0x4C65D9` and
      calling `0x4DF6CC`/`0x4C5DB0`), `shatter_record_parts`
      (`0x4E5960`, transforming up to 16 `0x20`-byte entries from
      `0x12BA6D8` by `0x12C23D8` via `0x4C6610` into
      `[0x12D8244] + 0x170`), `blow_tower_tick` (`0x426C94`, stepping
      `0x648294`, clamping pre-decrement `old_prob < 2` to `2`, calling
      `0x433E68`/`0x431E0C`/`0x427C28`/`0x431EC8`/`0x4E4B08`/`0x4AE6B4`
      and zeroing `0x6482A4..AC` before the final blast sounds),
      `structure_collapse_reset` (`0x4270C4`, resetting `0x6482B0..B6`,
      binding `part_id - 0x1B76` across `0x6482B8..E0` while preserving
      the unconditional clear of `0x6482BC` at `0x42713B`, and resetting
      `0x6482E4..0x648398`) and `structure_collapse_tick` (`0x427324`,
      stepping the nine parts at `0x6482C0..E0` via `0x4C5DB0`/
      `0x4C650C`, decrementing `0x6482B4` by `0x4CC53C` clamping
      post-decrement `< 2` to `2`, spawning blasts via `0x427C28`/
      `0x431EC8`/`0x431E0C`/`0x4AE6B4` and finishing with
      `0x49DE00(0x1B89, 0, 2)` and `0x4270C4(0, 0)`).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 36 entries
      (preserving x87 `st(0)` on `0x4CC52C` and `0x4CC534`) and a
      tail-jump thunk (`ret 8`) for `world_raycast` (`0x4C8F38`).
      [Angles](../src/hook/test_angles.c) and
      [mission](../src/hook/test_mission.c) offline tests cover all 37
      entries. [Native comparisons](phase2-batch-log.md#batch-177-comparisons)
      matched all 296 cases (8 per entry) on both Mik01 walks, with 29
      entries reached live during mission play, 873 total hooks
      installed and unresolved mission-active targets unchanged at 1
      (`0x433F70`).
178. **Units/AI tick and squad management (21 functions: `0x4117E8`,
     `0x411808`, `0x4119C4`, `0x411B7C`, `0x411E78`, `0x41230C`,
     `0x4124DC`, `0x412760`, `0x413FE0`, `0x4334B0`, `0x4335E4`,
     `0x436738`, `0x436754`, `0x453464`, `0x454A34`, `0x4824B0`,
     `0x4824F8`, `0x48250C`, `0x4843A8`, `0x485E2C`, `0x4860C4`)** —
     replaces the `0x411E78` units/AI sub-tick beneath `0x433F70` and
     all 20 of its unhooked sub-routines (plus four `<5B` trivial
     inlines: `0x4548C4` no-op, `0x482550` `actor+0x18=side`,
     `0x4824F4` `actor+0x30`, `0x48257C` `actor+0x24`), with zero
     relocation hazards, zero IAT dependencies and zero new active
     unresolved targets.
    - [mission.c](../src/hook/mission.c) implements the 13 core
      accessors, formation helpers, actor setters and trigger helpers:
      `unit_count_get` (`0x4117E8`, returning `i32[0x530010]`),
      `actor_list_count` (`0x436738`, returning `i32[0x64B5E8]`),
      `actor_list_base` (`0x436754`, returning `0x64B1DC`),
      `actor_bind_node` (`0x4824B0`, setting `u8[+0x08] = 1` and
      `u32[+0x04] = node`), `actor_set_pos` (`0x4824F8`, copying 3
      dwords into `+0x24..+0x2C`), `actor_set_angles` (`0x48250C`,
      copying 3 words into `+0x30..+0x34`), `nav_point_get` (`0x4843A8`,
      returning `0xA01AC0 + idx * 24`), `live_unit_attach_visual`
      (`0x453464`, calling `0x4824B0` on `[0x71B878 + idx * 4]`,
      setting `+0x10 = 1`, storing `idx + 1` at `vis+0x15C`, returning
      `1`), `live_unit_arrived` (`0x454A34`, validating
      `0 <= idx <= i32[0x71BC60]`, calling actor `vtable+0x04`,
      returning `AL = 1` when `+0x46 != 0` or `0x4C68B8 <= rad` and
      latching `+0x46 = 1`), `formation_offset_local` (`0x4334B0`,
      dispatching `0..7` via `0x433490`, zeroing for `rank == 0` or
      default, and indexing the 9-pair DGROUP tables `0x527B80` and
      `0x527BC8` for formations `6`/`7`), `formation_offset_world`
      (`0x4335E4`, `ret 4`, calling `0x4334B0` into a stack temporary
      and transforming by `mat` via `0x4C6684`), `trigger_event_fire`
      (`0x485E2C`, scanning `u32[0xA026EC]` triggers at `0xA026F0` via
      `0x485B98`, executing matching `u32[0xA02AD8]` actions at
      `0xA02ADC` via `0x484F30`, calling `0x41427C` and setting
      `+0x10 = 1` on kind-5 oneshots) and `mission_unit_find`
      (`0x4860C4`, comparing `mis_id` to `i16[0xA026D2]` for
      `*out_is_player` and scanning `0x4117E8`/`0x4117F0` for
      `s8[+0x20] == mis_id` else `-1`).
    - [mission.c](../src/hook/mission.c) implements the 8 squad AI and
      LOD routines: `squad_waypoint_tick` (`0x411808`, skipping
      `+0xA5 != 0`, testing materialized members via `0x454A34` or
      unmaterialized distance via `0x4C68B8` against `0x4843A8` radius
      `+0x0C`, calling `0x4843D4` and firing `0x485E2C` kind `1` with
      `s8[+0x20]`, code `4` and `nav_id`, advancing/wrapping `+0x98`,
      and resetting live `+0x46 = 0` / `+0x169 = 1` via `0x453450`
      twice on wrap), `squad_abstract_combat` (`0x4119C4`, resolving
      target `0x436740(i16[+0xDC])`, skipping when target kind `!= 2`,
      dead via `vtable+0x04` while clearing `+0xDA`, both materialized,
      or Manhattan distance to target squad `+0x48..50 > 0x3E80`,
      rolling `0x4C65D9` `&7 == 0`, `&3` hit type and `%5 + 1` damage
      into `vtable+0x08` (`ret 4`, 5th arg `NULL`), and setting
      `+0xE4 = (rand() & 0xFF) + 0xB4`), `squad_abstract_move`
      (`0x4124DC`, stepping `+0x48..50` using
      `min(|dx|,|dy|)/2 + max(|dx|,|dy|) + |dz|/4` clamped `>= 1` at
      speed `dt << 7` for flying models `0x1394`/`0x410`/`0x424`/
      `0x13A4`/`0x4B0`/`0x514` else `(dt << 5) / 2`),
      `squad_unmaterialized_order_tick` (`0x411B7C`, switching on
      `u8[+0xAC + oidx*16]` via `0x411B50` across orders `0..10` with
      `6`/`8`/`9`/`10` no-op, moving via `0x4124DC` toward `0x4843A8`,
      player `+0x24` from `0x472714`, or squad `+0x48` via `0x4860C4`,
      invoking `0x4119C4`, or dematerializing and clearing `+0x40` on
      order `7`), `squad_materialize` (`0x41230C`, building squad
      matrix via `0x4C5DB0`, resolving parent via `0x4CCB58`,
      allocating up to `s8[+0x39]` free slots in `0x533AD4[48]` with
      early return on exhaustion, attaching `0x533A14[slot]` via
      `0x453464`, positioning alive members via `0x4335E4`/`0x4824F8`/
      `0x48250C`, inline `0x482550` and `vtable+0x14`, and setting
      `+0x3F = 1`, `+0x42 = 0x5A`), `units_lod_materialize`
      (`0x412760`, decrementing `+0x42` by `(int16_t)dt`, scoring
      nearest focus `|dx| + |dy| + (|dz| >> 2)` with `>> 2`/`<< 2`
      hysteresis while `+0x42 > 0` and `>= 0x2000000` inactive penalty,
      keeping closest 9, dematerializing evicted squads via `0x453490`
      and freeing `0x533AD4[48]`, and materializing selected active
      squads via `0x41230C`), `squad_acquire_target` (`0x413FE0`,
      scanning `0x436738`/`0x436754` for alive opposing-side actors,
      scoring `u16[+0x12] - max(1, (mx + (mn>>1) + (az>>2)) / 32)` plus
      `+0x14` current-target hysteresis and `+0xC8` order-3 squad
      bonus with signed 16-bit comparison, updating `+0xDA/+0xDC/+0xDE`
      and `+0xA4`) and `units_update_tick` (`0x411E78`, reading
      `0x4CC53C`, running `0x412760`, then iterating `[0x530010]`
      squads for target acquisition `0x413FE0`, materialized
      `vtable+0x28`/`+0x04` live recount and leader sync, `0x4119C4`/
      order-7 dematerialize or unmaterialized `0x411B7C`, alive
      centroid sync `+0x54..5C` via `0x453450`, player squad sync
      (`+0xA5`) from `0x47271C(0)` and `0x4843D4`, and `0x411808`).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 20 entries
      and a tail-jump thunk (`ret 4`) for `formation_offset_world`
      (`0x4335E4`). [Mission](../src/hook/test_mission.c) offline tests
      cover all 21 entries.
      [Native comparisons](phase2-batch-log.md#batch-178-comparisons) matched
      all 168 cases (8 per entry) on both Mik01 walks, with all 21
      entries reached live during mission play, 894 total hooks
      installed, observed unresolved targets dropping from 144 to 143
      (`0x4335E4` promoted to installed) and unresolved mission-active
      targets unchanged at 1 (`0x433F70`).
179. **Projectile and environment pool tick (29 functions: `0x416F0C`,
     `0x41E59C`, `0x426AFC`, `0x431734`, `0x431E54`, `0x433698`,
     `0x433874`, `0x437F04`, `0x438070`, `0x45161C`, `0x451624`,
     `0x451760`, `0x451770`, `0x451A80`, `0x477AA0`, `0x48FEE0`,
     `0x48FF48`, `0x4A8B58`, `0x4A8C4C`, `0x4A8D28`, `0x4A9888`,
     `0x4AB374`, `0x4B2920`, `0x4C5140`, `0x4DFB18`, `0x4EAFF0`,
     `0x4EB8EC`, `0x4EBA08`, `0x4EBFB4`)** — replaces the `0x4A9888`
     projectile and environment pool sub-tick beneath `0x433F70` and 28
     Mik01-active sub-routines (`15,259B` total), with zero relocation
     hazards, zero IAT dependencies and zero new active unresolved
     targets (the cluster-burst callback `0x4AD57C` stays guarded and
     was never invoked on Mik01).
    - [mission.c](../src/hook/mission.c) implements the 14 pool, mover,
      burn and lifecycle routines: `trail_ribbon_tick` (`0x416F0C`,
      advancing ribbon rings in `0xF8846C[24]` stride `0x7C`),
      `proj_linear_step` (`0x41E59C`, `ret 8`, stepping projectile
      position in double precision `pos + v*dt` with optional gravity
      subtraction on `vz`), `ballistic_slot_free` (`0x45161C`),
      `ballistic_mover_tick` (`0x451624`, stepping `0xF8900C[48]`
      stride `0x14`), `homing_slot_free` (`0x451760`),
      `homing_steer_angles` (`0x451770`, `ret 4`, steering yaw/pitch
      toward target), `homing_mover_tick` (`0x451A80`, stepping
      `0xF87E0C[24]` stride `0x3C`, preserving the original x87
      ramp-down check), `swarm_slot_free` (`0x48FEE0`),
      `swarm_mover_tick` (`0x48FF48`, stepping `0xF8969C[20]` stride
      `0x20`), `burn_slot_step` (`0x433698`, `ret 4`, stepping one
      `0x64A60C[16]` slot stride `0x20`), `burn_pool_tick` (`0x433874`,
      `ret 4`, iterating all 16 burn slots and dispatching `0x433698`),
      `proj_free` (`0x4A8B58`, clearing slot state, stopping looping
      sound via `0x4AE940`, and releasing visual `+0x41`, mover `+0x43`
      and trail `+0x42` attachments via jump tables
      `0x4A8B24`/`0x4A8B34`/`0x4A8B48`, including `<5B` inlines
      `0x4172FC` and `0x438300`), `proj_loop_sound_id` (`0x4B2920`,
      mapping projectile type through jump table `0x4B2878`) and
      `proj_env_pool_tick` (`0x4A9888`, `ret 4`, ticking trails,
      ballistic/homing/swarm movers, lightning sweep `0x4385C4`, 90
      projectile slots in `0xF85454` stride `0x44`, light updates and
      `0x4E71CC` cleanup in `0xF87484`, and burn pool `0x433874`).
    - [mission.c](../src/hook/mission.c) implements the 15 collision,
      raycast, terrain, detonation and splash routines:
      `vec3_normalize_q12` (`0x4C5140`, scaling a 3D vector to Q12 unit
      length), `voxel_grid_cell_empty` (`0x4DFB18`, checking voxel cell
      occupancy in `0x12D6C44..0x12D6C70`), `collide_push_vec`
      (`0x431734`, computing push-out vector from collision hit),
      `part_collide_world` (`0x4EAFF0`, `ret 4`, culling probe points
      via `0x4DFB18`, colliding `current_node` `0x4CC834` gated by
      `test_terrain` and `render_part_head` `0x4CC82C` via `0x4E82E4`,
      testing plane/sphere boundaries in `0x1353758`, and dispatching
      queued `node_command` `0x4DF204` types 7/8), `world_cell_ray`
      (`0x4EB8EC`, setting ray mode `0x1353748=1`, calling `0x4E82E4`
      on `current_node` `0x4CC834` and copying the first hit
      `oid`/`sid`/point to `out`), `world_ray_segment` (`0x4EBA08`,
      populating the scratch probe part at `0x135379C` — midpoint
      `0x1353888` and probes `0x1353894..` — and passing caller `out`
      to `0x4EB8EC`), `terrain_height_at` (`0x4EBFB4`, 56B wrapper
      saving previous XY/XYZ per `u8[q+0x25]`, copying `pos` and
      tail-calling `0x4EBFEC` `world_ground_at`), `ground_height_query`
      (`0x438070`, combining `0x4EBFB4`, `0x4EAFF0` and `0x431734` in
      `0x657258`), `ballistic_ground_test` (`0x437F04`, combining
      `0x4EBFB4` and vertical `world_raycast` `0x4C8F38` while updating
      `0x657274`), `actor_segment_hit` (`0x477AA0`, `ret 8`, testing a
      segment against actor bounds via `0x4C68B8` and `0x4C8FD0` with
      the original `v = d1 - d0` projection sign), `proj_world_ray_hit`
      (`0x4A8C4C`, wrapping `0x4EBA08` into `0xF85424`),
      `proj_collide_step` (`0x4A8D28`, running `0x477AA0` plus actor
      `vtable+0x0C`/`+0x08`, grapple and MP damage, `0x438070` ground
      bounce/mine freeze, and `0x4A8C4C` world ray/Outball/destructible
      `0x426674`/`0x426A04` handling), `explosion_particle_spawn`
      (`0x431E54`, spawning explosion FX via `0x431EC8`),
      `destructible_splash_loop` (`0x426AFC`, applying radial damage
      across `0x647920` destructibles via `0x42649C`) and
      `proj_detonate` (`0x4AB374`, dispatching detonation type through
      jump table `0x4AB2DC` including `0x4AB4CF` `ecx=0x1A` and
      `0x4AB7E9` `0x1D` fallthrough, triggering nukes, radial actor and
      `0x426AFC` destructible splash damage, burn/napalm spawn, sound
      and guarded `0x4AD57C` cluster burst).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 22 entries
      and tail-jump thunks for the 7 stack-popping entries (`ret 4`:
      `0x4A9888`, `0x451770`, `0x433874`, `0x433698`, `0x4EAFF0`;
      `ret 8`: `0x41E59C`, `0x477AA0`).
      [Mission](../src/hook/test_mission.c) offline tests cover all 29
      entries. [Native comparisons](phase2-batch-log.md#batch-179-comparisons)
      matched all 232 cases (8 per entry) on both Mik01 walks, with 24
      entries reached live during mission play (5 fixture-only), 923
      total hooks installed and unresolved mission-active targets
      unchanged at 1 (`0x433F70`).
180. **Player helpers, HUD nav/auto-target, physics collision and keyboard readers** (35 hooks, `18,826B`, 180a 19 hooks `4,299B` + 180b 16 hooks `14,527B`):
    - [mission.c](../src/hook/mission.c) implements the 19 Batch 180a
      player-helper, HUD and auto-targeting routines:
      `player_world_bounds_check` (`0x470EA4`, checking the six world
      bounds at `w+0x3B8C..3BA0` with modes `w+0x3BA4..3BA9`,
      preserving the North `(max_y << 5) + 1` clamp quirk, Bottom
      `mode==2` `p+0x49` clamp, OOB warning edge messages
      `0x747E7C`/`0x747FFC`/`0x747EFC` and guarded MP callbacks
      `0x4569E4`/`0x456DAC`), `pickup_find_near` (`0x46E2B0`, scanning
      `0x721158` stride `0x94` up to `i16[0x7210D0]` with the original
      fixed `u8[0x7211E9]` check), `trigger_player_area_tick`
      (`0x485EB8`, Chebyshev-testing `0xA026A2` nav areas in `0xA01AC0`
      stride `0x18`, setting one-shot `0xA026BA[i]=1` for positive
      radius and firing `0x485B98`/`0x484F30`/`0x41427C` across
      `0xA026F0` and `0xA02ADC`), `player_hud_nav_markers` (`0x46E4D0`,
      pushing active kind-3 nav markers from `w+0x24A0`/`w+0x3081` via
      `0x43E598` and `0x441340`), `player_hud_trail_push` (`0x4412D0`,
      shifting `hud+0x33AC+0x97C..0x988` and wrapping `+0x978` by
      `0x80`), `hud_marker_init` (`0x43E598`, zeroing marker fields and
      terminating `m+0x18`), `hud_marker_add` (`0x441340`, computing
      `0x4C68B8` distance, range-gating with `0x420254(3)`, and
      dispatching jump table `0x44132C[5]` to `0x43EBE4` for kinds
      1–3 and guarded MP radar `0x410010`/`0x435EB0`/`0x4C8F38`/
      `0x43F29C` for kind 5), `hud_compass_marker_push` (`0x43EBE4`,
      maintaining 20-slot `c+0x14` stride `0x74`, farthest non-2/3
      `c+0x934` and nearest kind-3 `c+0x936`), `player_aim_origin_set`
      (`0x4392D0`, storing `{x,y,z,1}` at `0x6575D8..0x6575E4`),
      `auto_target_scan` (`0x436554`, `ret 4`, scanning `0x64B1DC`
      actors via `vtable+0x04`, `0x4C68B8`, `0x4C6610`, cone check and
      `0x4C8F38` LOS, calling `0x44F1E0` on miss and returning `AL`),
      `target_slot_clear` (`0x44F1E0`, zeroing `s+8`, `s+0x10`,
      `s+0xC`), `target_validate` (`0x44F21C`, `ret 4`, leaving
      inactive `s+8==0` slots untouched, checking `vtable+0x04`,
      `scale+0.01` Chebyshev range, model `0x44C` `+0x1E0` Z offset and
      `0x4C8F38` LOS), `reticle_state_set` (`0x4ADD90`, setting
      green/red vertex colours in `0xF89BE8 + (idx << 6)`),
      `target_box_update` (`0x4373B0`, writing `0x657130..0x657163`),
      `target_box_clear` (`0x4373F4`, clearing `u8[0x657130]`),
      `weapon_cooldown_tick` (`0x475808`, decrementing `w+0x10` or
      advancing regen `w+0x18` capped at `interval-1` and ammo `w+0xE`
      capped at `w+0xC`), `hud_ammo_format` (`0x441664`, formatting
      signed base-10 integers in pure C into `hud+0x26F0+(slot-3)*0x204`
      replacing Watcom CRT `0x4F3695`/`0x4F364B`),
      `hud_player_pos_update` (`0x441520`, updating `hud+0x3D0C..3D14`,
      `hud+0x24B0..24B8` and speed `hud+0x24C4` unless `-10000`), and
      `burn_zone_check` (`0x433A14`, testing `0x64A60C[16]` stride
      `0x20` burn zones via `0x4C68B8`).
    - [mission.c](../src/hook/mission.c) implements the 16 Batch 180b
      HUD-flag, input, keyboard, integrator, physics-collision,
      point-query and posture-animation routines: `hud_flag_get`
      (`0x4371F4`) and `hud_flag_set` (`0x4371EC`) on `u8[0x656DAC]`,
      `input_action_read` (`0x4CDCF8`, routing `slot==0 && act==7` to
      `0x505A1C` and caching keyboard/pointer/joystick bindings in
      `0xFA273C`), `input_dev_any_pressed` (`0x505A1C`),
      `input_any_move_pressed` (`0x4CDC6C`, calling `0x4F3BB0`,
      `0x4E6354` and `0x4F37F0` unconditionally and ORing results),
      `kbd_turn_read` (`0x42C314`), `kbd_walk_read` (`0x42CAE4`),
      `kbd_pitch_read` (`0x42D094`) and `kbd_airborne_read`
      (`0x42DD84`, updating `0x648898..9C` scratch and angular rates/
      banking), `player_angles_integrate` (`0x42B9D4`) and
      `player_pos_integrate` (`0x42BBCC`, clamping `frame_dt_sec`
      `0x4CC52C` to `10.0`, scaling by `float32(dt/3)`, handling
      underwater `>>1` and dead `approach_i32/16` without mutating
      `p+0x70/74`), `player_physics_collide` (`0x42F8E0`, running
      `0x4E32A0` trigger/water/acid/fog/`"anub05"`/lava/current/updraft/
      switch/MP-base checks, `0x4EAFF0` sphere collision, item/debris
      handling with DGROUP `0x527B74={0,0,32}`, pinch and wall-slide
      resolution via `0x4315CC`/`0x431734`/`0x4C6404`, ground raycast
      `0x4C8F38` + `0x4EBFB4`, landing snap/fall damage with the
      original `hits[3].nz` glider pitch read, and glider crash),
      `world_point_query` (`0x4E32A0`, iterative 200-slot DFS over
      `*(0x12D7368)+0x160` using stack `*(0x52D28C)` and `0x12D736C`
      through jump table `0x4E3268[14]` for node types `1..5,8,9,11..13`),
      `world_query_scale_get` (`0x4DF86C`, reading `i32[0x52D218]`),
      `player_slide_response` (`0x4315CC`, exact integer square-root,
      `ny`/`h` zero-clamp to `1`, `0x4C52BC` `atan2` and `±0x400`
      wall-slide yaw/speed attenuation), and `player_anim_posture_step`
      (`0x416434`, full dead/alive state priority chain, `0x29`
      `prev==0xA` -> `2` quirk, idle fidget jump table `0x416410[9]`
      with both original `rand()` calls and gender voice IDs,
      `0x414E88` transition start, and underwater speed halving).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for 33 entries
      and custom register-saving `ret 4` thunks (preserving
      `EBX/ECX/EDX/ESI/EDI/EBP` around `_win32`) for the two
      stack-popping entries (`0x436554` and `0x44F21C`).
      [Mission](../src/hook/test_mission.c) offline tests cover all 35
      entries. [Native comparisons](phase2-batch-log.md#batch-180-comparisons)
      matched all 280 cases (8 per entry) on both Mik01 walks, with 28
      entries reached live during mission play (7 fixture-only), 958
      total hooks installed and zero new mission-active unresolved
      targets (`0x433F70` on both walks plus pre-existing `0x452244`
      from `mission.c:2763` three times on `player180-soft`).

181. **Phase 2 closing batch: mission and player ticks, cheat dispatch
    and unit stats** (`0x41EFD4` `action_cheat_dispatch`, `0x428980`
    `player_body_control_tick`, `0x433F70` `mission_sim_tick`,
    `0x452244` `unit_stats_init_by_type`, `0x46E974`
    `player_local_actions_tick`, `0x47117C` `player_sim_tick`; 6 hooks,
    `36,815B` inclusive).
    - [mission.c](../src/hook/mission.c) implements all six closing
      routines behind `ow_close181_globals` and `ow_close181_ops`
      (`call_regs` via stack-neutral `ow_regs9_neutral`, `frame_dt_sec`,
      `vcall08`, and `time_get_ms` reusing `game_load_text_tick()` with
      zero new Win32 IATs):
      - `unit_stats_init_by_type` (`0x452244`, stolen 9B): writes HP
        (`+0x20`/`+0x22`), armor (`+0xC8`) and class/dispatch code
        (`+0x148`) on `[0x71B878 + slot*4]` for all 36 unit type IDs
        (`0x64..0x13C4`), leaving unknown IDs untouched.
      - `action_cheat_dispatch` (`0x41EFD4`, stolen 5B): entry gate on
        `0x4D94F8()==0 && [0x527B34]==0`, plays `snd_req=0x68` via
        `0x4AE6B4`, caches `0x472714` in `0x647524`, locates the local
        player (`+0x10!=0 && +0x00==0`), writes SP gate `0x455578` to
        `F[0]`, dispatches all 33 cheat/debug actions (`0..32`) with
        exact SP/MP/MP-host gates, call order (Case 14 `0x4740E4`
        before `0x473988`/`0x47399C`; Case 16 pre-flip HUD + `F[16]=0`;
        Case 28 `F[61..65]` clear + `0x4DC1B0`/`0x4DC328`; Case 30
        `BIGBROTHER` distinct DGROUP ON/OFF strings `0x520A00..0x520AC6`
        with `Hangman`/`Thrasher`/`Kirk`; Case 32 `0x7BA` on both
        edges), and returns `0x4D94F8()`.
      - `player_body_control_tick` (`0x428980`, stolen 5B): local action
        polling (`0x26 -> body[0x46]`, `0x27 -> body[0x45]`) or reading
        pre-populated remote `body` fields directly, walking/swimming/
        jetpack/glider acceleration, pitch/turn/roll/strafe/stall recovery (preserving
        the pitch mouse `9C - 9B` branch, dead remote glider flip, and
        16-bit `cwde` stores), fall damage (`0x472728` `ret 12` /
        `vcall08` `ret 4`), landing thud (`0x49`), flashlight (`0x56`),
        sex-change key (`0x65`), bitwise underwater bubble check
        `((int8_t)body[7] & ((rand()&7)==0)) != 0` spawning via
        `0x431E0C`, shadow/CTF/thruster attachments, and integration
        (`0x42B9D4`/`0x42BBCC`/`0x42F8E0`/`0x416434`).
      - `player_local_actions_tick` (`0x46E974`, stolen 5B): shield and
        cloak `<=0x12C` countdown warnings, weapon/satchel cycling
        (`0x32..0x39`/`0x6F`), squad order menu (`0x5B`), aim & two-pass
        target lock separated by `0x474CC0`, target box projection and
        reticle update, quick-fire (`0x3A..0x3F`) and weapon/satchel
        firing (`0x475418` `ret 8`, `0x475628` `ret 4`, `0x46720C`
        `ret 4`), burn hazard (SP `vcall08` / MP `0x472728` `ret 12`),
        death timers (`0x4612`/`0x4614`/`0x4610`, preserving `post==0x11`
        double `rand()`), and the nine looping audio channels.
      - `player_sim_tick` (`0x47117C`, stolen 5B): clamps `60/fps` via
        `0x4CC544`, iterates all 8 player slots (`0x72365C`, stride
        `0x48E4`), computes suit + glider (`+0x15E`) sensor signature
        and double-`0x4CC53C` decay, drives MP respawn (`timeGetTime`
        `>0x7D0`, `0x4732C0` `ret 4`), `p+0x290==0x18` gender frame
        sound, skeleton init/step (`0x414D68`/`0x41580C`), wing fold,
        pickup collection (`0x473B9C` reading `i16[pk+0x14]` vs
        `0x46E13C` reading `i32[pk+0x14]`), remote `0x47247C` (`ret 4`),
        bounds check (`0x470EA4`), and burn/HP clamp.
      - `mission_sim_tick` (`0x433F70`, stolen 5B): per-frame cascade
        (`0x46E01C`, `0x4A9888` float `ret 4`, `0x438B88`, `0x4235A0`,
        `0x427D84`), camera/HUD/glider/MP-chat hotkeys (`0x49..0x4F`,
        `0x58`, `0x63`, `0x64`, `0x30`, `0x55`, `0x57`), MP time/score/
        LMS rules (preserving mode-4 `0x436E08` return discard and
        5-arg `__cdecl` `0x4D9BB4` for `0x71F`), `0x47117C` + `0x4843FC`
        + `0x411E78(p0+0x24, 1)`, `0x4E1AF8` with `{body+0x364,
        body+0x368, 0}`, first/third/spectator/weaponcam cameras, and
        the spatial audio listener tail (`0x4B5F08`..`0x4A2AEC`).
    - [Thunks](../src/hook/thunks.asm) use `reg_thunk` for all six
      entries (all `ret 0`), with stack-arg outbound calls routed
      through `ow_regs9_neutral`. [Mission](../src/hook/test_mission.c)
      offline tests cover all six routines (all 19 Watcom suites pass
      with zero warnings). [Native comparisons](phase2-batch-log.md#batch-181-comparisons)
      matched all 120 live original-vs-replacement cases (`48` for
      `0x41EFD4`, `40` for `0x452244`, `8` each for the four ticks) on
      both Mik01 walks (`bad=0 diff=0`), with five entries active live
      outside fixtures (`0x41EFD4` fixture-only), 964 total hooks
      installed, and **0 unresolved targets during mission play**.
      Portable in-repo drivers and a fresh batch-181 rerun (replacing the
      removed Dec 13 external lab folders) are committed under
      [`tools/phase2/`](../tools/phase2/) and
      [`docs/evidence/phase2/`](evidence/phase2/); see
      [Reproducing the Phase 2 live comparisons](#reproducing-the-phase-2-live-comparisons).
