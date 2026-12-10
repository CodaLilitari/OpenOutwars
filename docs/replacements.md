# Replaced functions

Phase 2 of the [roadmap](roadmap.md) replaces original functions one at a
time, inside the running 32-bit game, through the hook DLL in `src/hook/`.
This file is the ledger the roadmap asks for: every replacement, with its
address and how it was tested. Nothing is listed here until it has been run
against the original it replaces.

## The hook build

- **Load slot:** a proxy `dinput.dll` beside the exe. The GOG exe imports
  exactly one function from DINPUT.dll (`DirectInputCreateA`), and GOG's own
  wrappers already occupy `ddraw.dll` and `_inmm.dll`, so the proxy forwards
  that one import to the system DLL and installs hooks on process attach.
- **Compiler:** Open Watcom 2.0 (chosen 9 December 2026 over MSVC/MinGW for
  this build: it speaks the game's `__watcall` convention natively, so a
  thunk only preserves the registers Watcom treats as caller-saved). The
  original was built with Watcom 11.0 ([binary-notes.md](binary-notes.md)).
- **Build:** `src\hook\build.ps1` (needs `WATCOM` or `-Watcom`). Output goes
  to `build\hook\`, which is gitignored; no binary is ever committed. The
  proxy exports only `DirectInputCreateA` (the Watcom object symbol
  `_DirectInputCreateA@16`, exported under the undecorated name through the
  linker directive the build script generates).
- **Safety gates:** hooks install only when the host PE timestamp is the
  GOG 1.0 build's (`0x35081BC4`) and every patch site still holds the
  expected bytes; otherwise the DLL only forwards. Every install and every
  hook call is appended to `owhook.log` beside the exe.
- **Shape of a replacement:** a 64-bit-clean core in plain C with OS queries
  injected as callbacks (so it can be parity-tested off Windows and reused
  by the standalone build), a Win32 adapter in the proxy, and a 5-byte
  `jmp` patch over the original prologue into a short assembly thunk
  (`src/hook/thunks.asm`) that preserves ECX/EDX around the `__watcall`
  body â€” the original saved them, `__watcall` does not.

## 1. `cd_find_drive_by_label` â€” `0x4CE89C`

**Original:** `EAX` = wanted volume label; returns the drive letter in
`EAX` (or âˆ’1) and stores it in `g_cdDriveLetter` (`0xFA3478`); saves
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
the `== 5` CD-ROM test, the âˆ’1 result past 'Z' and the cache store follow
the trial instructions one for one.

**Deliberate divergence, opt-in:** with the environment variable
`OW_CD_FINDER=gog` the hook is not installed and GOG's stub behaviour is
kept. Restoring the original walk is the parity-correct behaviour, but on
a disc-less GOG install it changes what the spawn logic sees, so the
escape hatch stays documented here rather than hidden.

**Tested:**
- Offline: `build.ps1 -Test` builds `test_cd_find.exe`, which drives the
  core with fake drive tables â€” no CD drives, match on D:, first match
  wins case-insensitively, non-CD drives skipped without a volume query,
  unreadable volumes skipped, Z: found, wrong label anywhere â€” 7/7 pass,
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

  (âˆ’1 is correct on that machine: no drive carries either label.)
- Live, control modes: with `OW_CD_FINDER=gog` the log shows the stub left
  in place and no hook calls; dropped into the trial install the proxy
  forwards only ("host process is not GOG 1.0 outwars.exe"), so the
  version gate works in both directions.

## 2. `angles_to_matrix` â€” `0x4C5DB0` (with `sin_cos` â€” `0x4C5440`)

**Original:** `EAX` = three i16 angles (x, y, z; 4096 per turn), `EDX` =
out 3Ã—3 i32 matrix (4.12 fixed point, by rows RyÂ·RxÂ·Rz); returns the out
pointer in `EAX`; saves EBX/ECX/ESI/EDI/EBP. It is the marine animation
and hierarchy workhorse (126 callers), so it went early while the parity
machinery is still small.

**Replacement:** `src/hook/angles.c`. `ow_sin_cos` copies the original's
quadrant folds over the loaded quarter-wave table (`0x1329B18`) index for
index â€” including its T[0x3FFâˆ’a] cosine indexing â€” and guards the one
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
  matrices for 9 triples against the double-precision RyÂ·RxÂ·Rz, within
  the 4.12 quantum (sin) and one table step (cos, the off-by-one index).
- Live (copied GOG install): the hook installs cleanly (log line) and the
  game stays healthy at the shell â€” but the shell makes no
  `angles_to_matrix` calls to count (no first-call line in 25 s; skeletal
  posing only happens in 3D screens), so the shadow counter is still
  waiting for a human-driven session to accumulate its verdict. That is
  the known-open part of this entry: play into a mission with the hook
  build and check `owhook.log`'s shadow summary before trusting this one
  in anger.

## 3. The mat3 batch â€” `0x4C6610`â€¦`0x4C68B8`

**Originals:** six small fixed-point helpers, all `__watcall`, all with
whole-instruction prologues past the 5-byte patch (the trampolines steal
6â€“8 bytes accordingly): `mat3_mul_vec` (`0x4C6610`, and its byte-identical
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
- Offline (`test_mat3.exe`): identity and 45Â°-z rotations both ways
  (transposed differs), the i16 variant, normalize of (3,4,0) and of the
  zero vector (stays zero), and distance cases with exact expected
  values â€” all pass.
- Live (copied GOG install): all six hooks install; the shadow check goes
  live (`mat3 shadow checking live (first: mat3_mul_vec_t)`) with no
  mismatch line in 75 s at the shell â€” but the shell calls these so
  rarely (still under the 100-call summary) that, like entry 2, the bulk
  verdict waits for a session that reaches 3D gameplay. The transcriptions
  are short enough to audit line by line, which is the current basis for
  trusting them.

## 5. Motion sampling â€” `0x415134`, `0x415578`, `0x414FE0`

**Originals:** `motion_channel_sample` (EAX channel slot with angles at
+0x04 and frame at +0x0C, EDX channel record, EBX time, ECX loop flag),
`motion_root_sample` (EAX motion record, EDX root out, EBX time, ECX
loop period), and their shared `angles_blend_toward` (EAX current, EDX
target, EBX out, float factor on the stack, `ret 4`) for the blend-in at
negative time. Semantics are the ones Phase 1 documented; the only trap
was rounding: the game's `float_round` helper sets the x87 RC field to
chop, so every interpolation truncates â€” visible in the blend, where a
1000-step at factor 0.35f moves 349, not 350.

**Replacement:** `src/hook/motion.c`, structured as one sampling core
(channel and root differ in documented spots: the root lerps plainly,
always wraps, averages at negative time, and divides by the remaining
loop tail across the wrap). The channel's rare ticks-per-frame-0
stepping branch is transcribed from the disassembly, including that its
"next" register is read uninitialised when time exactly equals the
scaled ticks â€” the replacement reads its own stored frame there, the one
known divergence, in a regime (speed divisor above 16) the shipped game
may never enter.

**Tested:** offline (`test_motion.exe`) â€” frame/halfway/wrap/clamp
sampling on a synthetic 3-frame channel, shortest-arc midpoints, both
blend paths including the 349-not-350 truncation, and the root's plain
lerp, negative-time averaging and wrap fraction â€” all pass. Live: all
three hooks install and the game stays healthy, but like entries 2â€“4 the
shell produces no motion calls to count in 20 s, so the shadow verdict
is still to collect in a session that reaches gameplay.

## 4. The vec batch â€” `0x4C52BC`â€¦`0x4C63DC`

**Originals:** ten more helpers from the same math cluster:
`atan2_fixed` (`0x4C52BC`, octant switch over the i16 table at
`0x52D7A4`), `mat3_mul_global` (`0x4C5AA0`, premultiply by the global
matrix at `0xF8D2E0`), the float vertex transforms `vec3_xform_f16`
(`0x4C5FF8`), `vec3_xform_f_off` (`0x4C6084`) and `vec3_xform_f`
(`0x4C6110`) over the view globals at `0xF8D310`, `vec3_project`
(`0x4C623C`, perspective divide into +0x14/+0x18/+0x30 of its vertex
struct), and the four angle wraps (`0x4C6290`/`0x4C6324`/`0x4C63A4`/
`0x4C63DC`, by Â±0xFFF steps into [âˆ’0x7FF, 0x7FE]).

**Replacement:** `src/hook/vec.c`, transcribed from the disassembly
(atan2's cases and exact full-turn behaviour at the origin, the float
transforms' product order, the projection's zero-z guard). The original
`atan2` indexes outside its table for exact negative full turns, which
its i16 inputs cannot produce; the replacement returns the quarter turn
there instead, as its comment says. Trampolines steal 5â€“10 whole
instruction bytes per site; float results are shadow-compared bitwise.

**Tested:** offline (`test_vec.exe`): atan2 over 17 cases against libm
within the table quantum, global premultiply on a diagonal global,
identity transforms, projection including the z==0 guard, and the wrap
boundaries (2047 wraps round to itself, as in the original). Live: all
ten hooks install next to the previous eight, the game stays healthy,
and no shadow mismatch fired at the shell â€” the vec counters, like
entry 2's, await 3D traffic for their bulk verdict.

## 6. The .ff archive batch â€” `0x4CD2D0`â€¦`0x4CD7C0`

**Originals:** the pure half of the archive layer the whole game loads
through: `ff_compare_names` (`0x4CD2D0`, a 4-byte-skip tail into the
Watcom `stricmp` at `0x5000FB`), `ff_init` (`0x4CD2DC`), `ff_close`
(`0x4CD534`), `ff_open_entry` (`0x4CD5E8`, over the Watcom `bsearch`
clone at `0x5057E5`), `ff_read` (`0x4CD760`) and `ff_seek` (`0x4CD7C0`,
handle in EDX, not EAX). The OS half (`ff_open` at `0x4CD344`) is still
original. Layouts are as documented in
[data-files](data-files.md): 44-byte entries `{u32 offset; char
name[40]}` with a sentinel last, 16-byte handle slots, archive fields
at +0x12Câ€¦+0x14C. Mapping this batch also settled what +0x12C is: a
view pin count the direct-pointer accessors at `0x4CD6E8`/`0x4CD720`
increment and decrement â€” `ff_close` is a no-op while it is nonzero.

**Replacement:** `src/hook/ff.c`, transcribing the disassembly detail
for detail: stricmp's unsigned folded-byte difference, bsearch's
hi-on-last-candidate loop (which decides where duplicates land), the
dummy key entry `ff_open_entry` builds on its stack (the comparator
skips 4 bytes on both sides), first-free-slot allocation with no
de-duplication, `ff_read`'s all-or-nothing copy, `ff_seek`'s strict
bounds (whence 0 and 1 cannot land on the end offset; whence 2 with
offset 0 can), and `ff_close`'s exact field clearing with its OS calls
injected â€” the proxy passes the same kernel32 imports the original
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
buffer, compare return value, slot and hash â€” then restore and run
ours once more so the replacement's result is what stands.
`ff_close` is destructive and runs replacement-only, logging its
first call instead of a shadow verdict.

**Tested:** offline (`test_ff.exe`) â€” struct layouts against the
game's offsets, stricmp and bsearch edge cases (including duplicate
landing and the num-0 no-compare path), open/read/seek over a
synthetic 3-entry-plus-sentinel archive, close op order and pin gate
through fake ops â€” all pass, alongside the five earlier suites. Live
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

## 7. The ff neighbours â€” `0x4CD6CC`, `0x4CD6E8`, `0x4CD720`, `0x4CD852`

**Originals:** the rest of the archive layer's pure surface:
`ff_close_entry` (edx handle; frees the slot, returns 1/0), the
direct-pointer pair `ff_get_ptr` / `ff_release_ptr` (return
`view + cursor + offset` and pin/unpin the view through +0x12C; their
bound is `offset + size` against the next entry's absolute offset,
looser than `ff_read`'s by the entry base â€” transcribed as-is), and
`ff_tell` (entry-relative cursor or âˆ’1). A reference scan of the GOG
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
counting, the loose bound pinned as a case) â€” all pass. Live: all
nine ff hooks install, the shared counter again reaches `100 calls,
0 mismatches` with the game healthy; of this batch only
`ff_close_entry` can feature in that count, the other three being
uncalled in the shipped game â€” their evidence is the offline suite
against the disassembly, stated plainly rather than padded.

## 8. `ff_open` and `path_join` â€” `0x4CD344`, `0x4CEC10`

**Originals:** `ff_open` is the archive layer's OS half: it zeroes
the pin count (so its opening `ff_close` really closes), copies the
path into the archive's first 0x12C bytes, `LocalAlloc`s the handle
slots, then tries an RCDATA resource of the path's name first â€” a
resource that exists but locks to NULL fails outright, with no file
fallback â€” and otherwise `CreateFileA` directly and through each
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

**Tested:** offline in `test_ff.exe` â€” join fit/overflow boundaries
and every `ff_open` branch over fake ops (alloc failure, resource
hit and lock-NULL, direct and second-search-directory hits with the
attempt sequence, all-miss, mapping and view failures with their
close sequences, reopen-closes-first). Live: `ff_open` runs
replacement-only (it cannot be shadow-run without opening everything
twice) and logs each call â€”

```
owhook: ff_open("motion.ff", slots 1) -> 1
owhook: ff shadow check: 100 calls, 0 mismatches
```

â€” after which the shell kept loading through the archive our
`ff_open` mapped, with entries shadow-verified by entry 6's checks.
`path_join` shadow-checks against a buffer copy and shares the ff
counter. With this entry the whole `.ff` layer runs on replacement
code; the only original code left in its call graph is kernel32.

## 9. The shell archive wrappers â€” `0x4CE044`, `0x4CE058`, `0x4CE080`

**Originals:** three small functions over the globals `g_ffCurrent`
(`0xFA347C`), an unnamed flag at `0xFA3480`, and `g_shellArchive`
(`0xFA3484`): `ff_set_current` stores its argument and sets the
flag to 1; `ff_open_shell_archive` (23 callers, one per shell
screen) opens into the shell archive and makes it current
**whether the open succeeded or not**; `ff_close_shell_archive`
closes it, clears current, and still sets the flag to 1. The flag
is evidently "current was explicitly set", not a validity bit â€”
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
plus health â€” the `ff_open("motion.ff")` line in the same run came
through a direct `ff_open` caller.

## 10. `spt_keyword_id` â€” `0x4936A0`

**Original:** linear `strcmp` scan of the keyword table at
`0x52A040` (87 entries Ã— 81 bytes: id byte, then name), returning
the id in AL or 0xFF. A reference scan finds **no callers** of the
out-of-line copy â€” Phase 1 established the parsers inline the same
loop â€” so this entry is the standalone API the later tokenizer work
builds on, not live traffic. One transcription note: on the miss
path the original writes only AL, leaving its last `strcmp` result
in the upper bytes; the replacement returns the clean byte value,
and the shadow compare checks AL only.

**Replacement:** `src/hook/spt.c` (new file), table pointer passed
in from the game so both sides read the same entries.

**Tested:** offline over a synthetic copy of the table built from
the real entries read out of the exe (first, duplicate-id `SELECT3D`
â€” the table really repeats id 18 â€” last `END`, prefix/superstring/
case misses). Live: hooks cleanly; no calls in the 25 s shell
window, consistent with zero call sites. The reachable prize is its
sibling `spt_read_token` (399 call sites), next.

## 11. `spt_read_token` â€” `0x493508`

**Original:** the shell scripts' tokenizer (399 call sites), driving
the Watcom `fgetc`/`ungetc` at `0x4CDFEC`/`0x4CE02C` and classifying
bytes through the ctype table at `0x5273FC`, indexed `(c+1)&0xFF`
like Watcom's own macros. Whitespace is bit 2; `;` comments to the
newline and recurses (the return value is then forced to 1,
whatever the recursion found); quotes copy verbatim; words start
alpha/`_` and continue alnum/`_`/`.`; numbers start digit/`-`/`+`/
`#` and continue digits only â€” so `3.14` lexes as `3`, an empty
token for the dot, then `14`, which the parsers are built around.
The terminator is pushed back; any other leading character is
consumed and yields an empty token. It reads only `fgetc`'s low
byte, so EOF and a `0xFF` byte are indistinguishable to it, and an
unterminated comment or quote at EOF never returns.

**Replacement:** `src/hook/spt.c`, stream operations and the ctype
table injected. The proxy binds the game's own `fgetc`/`ungetc` by
address â€” text-mode CR and ^Z handling in their slow path included
â€” and the game's table, so classification cannot drift from the
original's. (`ungetc` here takes a *pointer* to the byte in EAX;
the adapter honours that.)

**Tested:** it cannot be shadow-run (that would need stream
rewind), so parity rests on three legs: offline fake-stream cases
derived branch-by-branch from the disassembly (the float split,
comma-as-empty-token, comment recursion, quoted strings, EOF
forms); a corpus cross-check in which the C core and the
independent Python tokenizer in `tools/spt_tool.py` produced
identical token streams for all 42 shipped `.SPT` scripts (16,286
tokens, no differences); and a live run â€” `spt_read_token live
(first token "JUDD_T1")`, shell healthy, every screen script the
session loaded parsed through the replacement.

## 12. `atoi` â€” `0x4F396B`

**Original:** the Watcom `atoi` the parsers call for every script
integer (397 call sites): skip ctype-bit-2 whitespace, one optional
sign, accumulate bit-0x20 digits, negate on `-`. Overflow wraps
silently in 32 bits; no digits is 0.

**Replacement:** `src/hook/spt.c` beside the tokenizer, same ctype
table injected (verified byte-for-byte against the game's table
when the test fake was built, so classification is the original's
in both). Shadow-checked on the full return value.

**Tested:** offline signs, whitespace forms, early stop, and the
wrap boundaries (`2147483648` â†’ INT_MIN, `9999999999` â†’
1410065407). Live: `atoi shadow check: 100 calls, 0 mismatches`
inside the shell window â€” the second function, after the ff batch,
to reach a three-digit live verdict without leaving the shell.

## 13. The CRT string trio â€” `0x4CEF20`, `0x4CEEFB`, `0x5000D6`

**Originals:** Watcom's `strcmp`, `strrchr` and `strncpy` as linked
into the exe (150, 20 and 40 call sites; the keyword scans in every
parser run through `strcmp`). `strcmp` scans a dword at a time but
its result is exact: âˆ’1, 0 or 1 by the first differing unsigned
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
`crt shadow check: 100 calls, 0 mismatches` â€” mostly the keyword
scans re-verifying entry 10's table reads through the replacement
`strcmp`.

## 14. `tpc_load` â€” `0x4D3BE8`

**Original:** adds a `.tpc` file's textures to `g_textures` (512 Ã—
0x30-byte entries at `0x12888F8`, counters at `0x128E8F8`â€¦`904`).
With EDX 0 it first frees the tracked palette allocations
(`0x4FEE5C`), zeroes the used entries and counters â€” before the
magic/version checks, so a bad file still empties the table â€” and
returns the file timestamp; otherwise it appends and returns the
first slot. Records are walked with no TIM-id or table-bounds
check. Palette sharing is resolved in three passes documented in
the source: the `+0x18` conversion flag (starts `!flag0x20`) moves
from sharers to owners, then own-palette entries convert â€”
through the tracked allocator at `0x4FEE24`, or in place on a 565
display as `((c & 0x7FE0) << 1) | (c & 0x1F)` with pixel mode 9 â€”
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
inside the shipped `.ff` archives â€” 7,167 textures, no
differences. Live: installs cleanly and the shell stays healthy,
but the shell loads no textures, so the first live call awaits a
session that reaches a mission â€” stated plainly, like the other
gameplay-gated batches.

## 15. `world_load_ramps` and `file_read_into` â€” `0x4EC994`, `0x4CE6C8`

**Originals:** `file_read_into` is the game's whole-file reader
(25 call sites): it forwards three flag words to the unified open
at `0x4CE158` (archive-first lookup with search directories and
insert-disc prompts; still original), then reads and closes
through the current `.ff` archive when one is set, else the OS â€”
re-checking `g_ffCurrent` and its flag at both points, since the
open itself rewrites the flag. `world_load_ramps` reads the
`.GPC` then `.RPC` file through it into the shared file buffer
(`0xFA3470`), checks magic/version/limits (200 groups, 1000
ramps, signed compares â€” a negative count slips through), stores
each count *before* its limit check, zeroes the unnamed field at
world+0xB544 on the ramp half, and block-copies the full
fixed-size data areas (0x1900 group bytes at +0x9C40, 0x9C40 ramp
bytes at +0) through `*g_world`, while the counts go through the
EAX world argument. Any failure prints "Error: â€¦ isn't a valid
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

**Tested:** offline over synthetic pairs and fake file ops â€” OS
vs archive branch selection including the flag-clear case, signed
limit edges (200/1000 pass, 201/1001 fatal after the store,
negative counts pass), all six fatal choices, copy regions. By
corpus, the loader's filled counts (and copy regions, where a file
padded to full size makes them comparable) match
`tools/ramp_tool.py` over all 34 shipped pairs (8,005 ramps, 749
groups). Live: `file_read_into live (first "outwars.mlt" -> 0
bytes)` â€” that file ships nowhere in the install, loose or
archived, so 0 is the original's answer too â€” with the game
healthy and all shadow batches at their usual 100/0;
`world_load_ramps` itself loads per-mission, so its first live
call is gameplay-gated like entry 14's.

## 16. `heightfield_point_test` â€” `0x50EE30`

**Original:** the opcode-15 collision grid's point query. Bounds
are inclusive (a point exactly on origin+extent lands in the
would-be next cell); the caller's coordinate shift (BL) adds to
the grid's cell shifts at +0x18/+0x1A, the diagonal test runs at
the sub-shifts +0x19/+0x1B with the x side optionally bit-inverted
(flag byte bit 1), and each 20-byte triangle pair yields a 4Ã—i16
plane per layer (presence in bit 0 of the bytes at +6/+0xE;
constant terms at +0x10/+0x12). Grid flag +0x1C bit 0 stacks a
second layer into the 0x28-byte cell record. Shift counts ride in
CL, so they are taken modulo 32 â€” the transcription masks them
the same way. A missing triangle zeroes the result but leaves
that layer's output untouched, and the second layer is still
tested.

**Replacement:** `src/hook/heightfield.c`, read-only over the
node, so it shadow-checks properly: both runs start from
sentinel-filled output planes, which makes write-vs-untouched
part of the comparison. Its fifth argument rides the stack like
entry 15's.

**Tested:** offline over synthetic grids â€” both diagonal
orientations with and without the flip bit, cell addressing with
and without the caller shift, inclusive edges and just-outside
points, missing triangles on each layer, two-layer stride. Live:
installs cleanly; collision queries are gameplay-only, so no
calls in the shell window â€” the shadow verdict joins the queue
for a mission session.

## 17. The ground-query cluster â€” `0x4EBFEC`, `0x4EC14C`, `0x4EC378`, `0x4EC614`, `0x4EC6B4`, `0x4EC868`

**Originals:** `world_group_at` finds the ramp group containing a
point (rotation by the group's sin/cos words when byte +0x1C is
set; shapes rectangle / end-cut trapezoid / triangle by byte
+0x1E; first containing group whose base height is within 0xA0
below the point wins outright, otherwise the last containing
group â€” or countâˆ’1, âˆ’1 when empty). `world_ground_at` starts from
the group base (32000 lower unless byte +0x1D is set) and tests
its ramps: rectangles/triangles (`0x4EC378` with the bilinear
height at `0x4EC614`) and annular sectors (`0x4EC6B4` with
`0x4EC868`, angle measured through the already-replaced
`atan2_fixed` with axes swapped, radius by the integer
square-root loop). Each test static-checks the point, then
sweeps to the next point (current + current âˆ’ previous), with a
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

**Tested:** offline over a synthetic world â€” group preference and
fallbacks including the empty world, rectangle accept, the
below-ramp rejection, the swept accept via previous height
(query byte +0x25 set), annular accept â€” and by corpus: 326
group queries sampled across all 34 shipped worlds match an
oracle built on `tools/ramp_tool.py`'s parse. Live both hooks
install and the game stays healthy; the shadow verdicts await
gameplay like the other collision code.

## 18. `file_open` and `path_split_dir_name` â€” `0x4CE158`, `0x4CE0A4`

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

**Tested:** offline over a scripted file system â€” direct hits,
search order with type-5 skipping on and off, the prompt
sequence (0x13, 0x13, 0x14/0x15 answered 2), silent vs disc-dialog
failure incl. the size values left behind, archive hits and the
flag clearing on a miss, path splits. Live: startup file loads
run through the replacement (`file_read_into live (first
"outwars.mlt" -> 0 bytes)`, the correct answer for a file that
ships nowhere), game healthy, shadow batches at their usual
100/0.

## 19. `hierarchy_walk_named` â€” `0x4DFCE4`

**Original:** the generic hierarchy walker over the explicit
stack globals (`0x12D6C74` frames of 0x18 bytes, depth at
`0x12D6C78`, 0x30-byte matrix entries at `0x12D6C7C`). It
dispatches on opcode through the table at `0x4DFCAC`: mesh fixup
(opcode 0, through `0x4E59C8`), group / LOD records / animation /
translate / rotate / switch / pair / rescale child pushes,
leaf arms for 6/7/10 and everything above 13 â€” opcode 15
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

**Tested:** offline over synthetic trees â€” callback order across
nested groups (root, inner group, its last child first, then
back), group context propagation, mesh fixup order, translate and
rescale position math (including the doubling direction of the
rescale), an identity rotate with its global-matrix side effect,
and the null-stack early return. Live: installs; unit/environment
setup walks are gameplay-gated like the rest of the collision
code.

## 20. `dpc_fixup` and `mesh_relocate_textures` â€” `0x4DD470`, `0x4DD9C0`

**Originals:** the post-load pointer fixup for a `.dpc`
hierarchy. It works an explicit queue (the array at `0x12B2840`)
depth-first â€” children are written over the slot being processed
and counted up from it â€” relocating each pointer field as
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
functions are hooked and run replacement-only â€” a shadow run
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
died during testing â€” in the test harness, which ran the
relocator over an unfixed mesh. Live: installs cleanly; model
setup is gameplay-gated.

## 21. `model_dpc_setup` and `render_set_shift` â€” `0x422170`, `0x4DF84C`

**Originals:** `render_set_shift` stores the shift to
`0x52D218` and notifies `0x4EB5DC`, `0x505608`, `0x50EDBC` in
order. `model_dpc_setup` checks the DCPM magic and version â€” a
bad file only raises the `0x4D9980` dialog and the setup ploughs
on regardless â€” publishes the header shift, then per root:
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
notify order aâ†’bâ†’c with the store first), and by corpus: the
recorded decision log matches an oracle built on
`tools/dpc_tool.py`'s parse for all 96 shipped model files
(37 loose + 59 in `units.ff`), including which roots took the
part path. Live: installs; unit setup is gameplay-gated.

## 22. `environment_dpc_setup` â€” `0x4209A0`

**Original:** the environment counterpart of entry 21. Four
subsystem resets (`0x431DEC`/`0x431C58`/`0x416E70`/`0x41D6E0`),
the loaded environment from `0x4DD428` into the globals at
`0x64752C`/`0x647530`, the header shift published, then â€” only
when the EAX argument passes a signed comparison against
`0x33847421` and header field +0x1C is nonzero â€” that field
relocated and handed to `0x4DFA10`. Roots then follow entry
21's pattern with three differences: the texture slot is
always 0, parts also get field +0xF4 = `0xFFF06000`, and the
walk keeps the shared `0x420B00` callback (the per-id dispatch,
still original).

**Replacement:** `src/hook/model.c`; the resets, loader and
extra setup are ops bound to the originals, everything else
reuses entries 19â€“21.

**Tested:** offline op-sequence records for both argument
classes (extra pointer null vs relocated, zero-field), the
stored globals and the part field. The per-root decisions are
the same code path the entry-21 corpus covered over all 96
shipped model files. Live: installs; environment load is
gameplay-gated.

## 23. The environment walk callback â€” `0x420B00`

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
word-conditional spawn at `0x421805`) in its first pass â€” an
offline test caught it against the disassembly and the
extractor was fixed for shared-compare double branches;
fallthrough arms were then spot-checked by hand.

**Tested:** offline over a recording call op â€” the gate, the
id-1 one-shot, part chains with their field writes, trampoline
families, the `0x431DA0` byte write, plain and sound-fed spawns
including the sign-extended lookup result, the `0xFA1`
word-conditional spawn, and no-op ids. Live: installs, and the
entry-19/21/22 walks now end in replacement code at every
level; actual environment callbacks remain gameplay-gated.

## 24. The structure-part pool â€” `0x4CC988`, `0x4CC850`, `0x4CC83C`, `0x4CC9D0`, `0x4CCA30`, `0x435970`, `0x4843DC`

**Originals:** the pool entries 21â€“23 allocate through. 196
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

**Tested:** offline over a fake pool â€” stride and the 196 cap,
the init field map including which template words the zero
list overwrites (two early test expectations died against the
disassembly here, in the harness), head linking order, the
byte-only field-C setter, high-word unit counting, and the
32-entry table cap. Live: all seven hooks install and the
game stays healthy; allocations themselves are unit-setup
traffic and remain gameplay-gated.

## 25. The mission file plumbing â€” `0x482810`, `0x48288C`, `0x48289C`, `0x48B378`, `0x48B3D8`â€¦

**Originals:** `mission_alloc_buffer`/`mission_free_buffer`
(malloc/free of the 0x5DC0-byte .mis buffer through
`g_missionFile`; the free leaves the slot dangling),
`mission_read_file` (builds `MISN\`/`NETMISN\` + name + ".mis"
in a stack buffer, reads it whole with entry 15's reader at
flags 1/1/1, stores the size at `0x9FF61C`, returns the size
with its low byte replaced by `size >= 1` â€” a `setge al`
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

## 26. `mission_load` â€” `0x482C30`

**Original:** the header + environment half of the .mis parser
(the body half is `mission_load_entities`). After
`mission_reset_state` it reads the version string â€”
"Mission Builder v1.8" or v1.9, anything else loads string
0x6E8C, shows it with MessageBoxExA and returns 0 â€” then the
Builder's Multi-Player, Unit Stats and General pages and the
Atmosphere/Map pages into their globals (`0xA01988`â€¦), with the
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
struct read â€” only the byte is stored here), and the file is
read with the same none-of-it-bounds-checked trust as the
original. The string load and message box are ops.

**Tested:** offline over synthetic v1.8/v1.9 and bad-version
files, and by corpus: every header/environment field the dump
prints matches `tools/mis_tool.py`'s independent decode on all
76 shipped `.mis` files. Live: installs; the load itself is
gameplay/menu-gated. `mission_load_entities` (triggers,
actions, nav points, objects, units, pickups) is the remaining
parser half.

## 27. `mission_load_entities` â€” `0x483258`, `unit_orders_parse` â€” `0x4829C8`

**Original:** the body half of the .mis parser. It re-reads the
header and environment `mission_load` already consumed (the
climate lands in its own global at `0x9FF758` instead of the ECX
output), then: five text lines at `0xA015DC` (0x81 apart); flag
and counter values (labels dropped); triggers as 0x14 records
(kind byte + 4 ints) and actions as 0x18 records (trigger index,
kind byte, 4 ints) with a running kind-6 tally; nav points scaled
by 32; objects â€” name stripped at the last dot into `0x9FF764`,
positions scaled by 32 at `0xA01864`, then per type: `0xAF1`
player_start is only recorded (position to `0xA03808`, flag byte
`0xA03875` = 1), `0xAFA`/`0xAFB` go to `ctf_flag_create` (index
0/1), `0xAF2` to `cyball_create`, everything else to
`object_create` â€” all with a zero angle-word triple (the game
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
them in the scratch block â€” a deliberate divergence.

**Replacement:** `src/hook/mission.c` (`ow_mission_load_entities`,
`ow_unit_orders_parse`), globals in `ow_entities_globals`, the six
game calls (`unit_get`, `unit_create`, side-ops, the three object
spawns, `pickup_create`, finalize) as ops; orders also hooked
standalone at `0x4829C8`. One deliberate divergence: the name copy
into the unit is capped at 31 chars exactly as the game's forced
NUL does, but through an explicit `name[31] = 0`.

**Tested:** offline synthetic bodies covering solo and player-
spawn units, a player_start object, order kinds 0 and 3, and the
pickup ranges; and by corpus: the dump's counts, creates,
pickups, kind-6 tally and first records of every table match
`tools/mis_tool.py`'s independent decode on all shipped `.mis`
files (876 units, 1252 orders). Live: installs and the game stays
up at the shell; an actual mission load is gameplay-gated. The
parser is now fully replaced; `mission_start` (`0x48B728`) is the
next mission-side function.

## 28. `mission_start` â€” `0x48B728`

**Original:** the launch sequence, a pure orchestrator of about
fifty calls (ends `0x48BA40`, no direct in-binary callers). Seven
reset calls and a startup-callback store (`0x4CCAF8` â†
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
name remapped oasis05â†’oasis04 / oasis04â†’oasis07 for the sound
calls (state at `[0xA045A4]`, words from world+0x3BD4/6, the byte
at world+0x30B4 copied to `0xF8C2D0`); `mission_load_text`'s
return byte to `setup+0x5D`; then a second display pass
(`ddraw_init` with ECX 0x10, `display_set_mode` 640Ã—480Ã—16) and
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
paths, the oasis05â†’oasis04 remap reaching the sound load, and
the setup/world byte stores. Live: installs; the function runs
only on an actual mission launch, which is gameplay-gated.

## 29. `trigger_match` â€” `0x485B98`, `trigger_fire` â€” `0x485B20`, `action_run` â€” `0x484F30`

**Original:** the mission script engine's consuming half.
`trigger_match` compares a stored trigger against an event
packet of the same layout: kinds must match (kind > 6 always
matches), then per kind â€” ranged event tests on the b/c fields
(event codes 1â€“3 return 2 for strict-less, 1 for equal; other
codes compare equal), the counter test selected by the trigger's
own b (8 ==, 9 event < trigger, 10 event > trigger), time
triggers (d == 1 means spent, c == 1 is the countdown equality,
otherwise `b + 60a` reached in the same minute), and the
percentage kind (`event a <= trigger a`). `trigger_fire` runs
every action pointing at the trigger, starts its queued orders
(`orders_on_trigger`), and marks time triggers spent.
`action_run` dispatches on the stored kind byte: multi-media
(voice clips, the 19-entry effects table â€” nuke/bombs latches,
sound events, lightning and force-field state writes, take-mines
and jet field clears on player 0's record, positional sounds
through the `0xFA265C` id slot â€” or text, from the mission text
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
`hud_show_text`'s EDX is forwarded as observed at each call site
(0x25 on the text paths, where the original passes the strrchr
argument through; 0 where the original passes CRT-clobbered
register state).

**Tested:** offline: the match matrix across kinds (ranged
2/1/0, counter tests, spent/reached time, percentage), a
flagâ†’counter cascade and a counterâ†’voice cascade through
`trigger_fire`, countdown arithmetic, the nuke-flag and
sound-event effects, `%` substitution, the switch write, bonus
self-disable, and the solo completed-mission sequence. Live:
installs; firing is gameplay-gated. `triggers_update`
(`0x4843FC`), the per-frame evaluator that feeds this engine, is
next.

## 30. `triggers_update` â€” `0x4843FC`

**Original:** the per-frame mission update. While the objective
block's running byte (`0xA031A4`, set by the loader tail) is
nonzero it only refreshes the last-timestamp and returns.
Otherwise it advances the objective clock (`0x4CC318` deltas
clamped at zero into `0xA0319C`, elapsed seconds in `+0xC`), then
runs the timed effects that `action_run`'s effects arm: the nuke
(`0xA03910` â€” creates its handle through `0x4E7020`, tracks the
player through `0x4E71DC`/`0x4E723C` with a piecewise level,
damages via the player vtable slot +8 past 0x78 and queues
mission-failed between 0x78 and 0xF0, spark particles and sounds
from the CRT rand stream), bombs (`0xA039AC`, up to three
rand-scattered explosions, disarming past 0xB4), lightning and
force fields over four shared slots (timers at `0xA03BC0`, bolt
geometry at `0xA03BD0` stride 0x44, live flags at `0xA03CE0`
stride 0xEC, slot cycle at `0xA04090`; respawns pick point pairs
from the const tables at `0x5299FC` / `0x529A74` â€” force fields
gated on the first `0x529A9C` height within 100 above the
player's z/32 whose counter is below 2, with the 0x99 positional
sound while any slot is live), and comets (`0x486F60` at 1-in-16
per frame). It finishes with the mission countdown (display
through `0x437420`, expiry clearing the flag and broadcasting
the `{5,0,0,1,0}` packet) and, on each elapsed-second change, a
`{5, minutes, seconds}` broadcast â€” both through the same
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

## 31. Unit order/flag helpers â€” `0x4117F0`, `0x41427C`, `0x414620`, `0x4146A0`, `0x4146F4`, `0x414774`

**Original:** the helpers the action engine drives.
`unit_get` is `0x530014 + index*0xE8` over the live unit array
(count at `0x530010`; `.mis` index byte at +0x20, squad size as
the byte at +0x39 and first member as the word at +0x3C, orders
at +0xA8 in the loader's packed form). `orders_on_trigger`
scans each unit's orders from the last for the fired trigger;
the first match â€” unless it is already the current order
(byte +0xA7) â€” zeroes the order timers (+0x98/+0xA0), becomes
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
in this cluster â€” `unit_activate`, `unit_kill`,
`unit_give_item` â€” are deferred to the next batch.

**Tested:** offline over a fake live array: stride and bounds,
last-match-wins order start with squad wake bytes, the
already-current no-op, last-index-match squad scoping for the
flag bytes, the wounded thirding on both words, and the join
flag. Live: installs; unit actions are gameplay-gated.

## 32. `unit_activate` â€” `0x4143E0`, `unit_kill` â€” `0x414364`, `unit_give_item` â€” `0x474830`, `unit_release_link` â€” `0x453490`, `unit_spawn_pos` â€” `0x413E50`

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
`unit_spawn_pos` (distance by parent model id â€” 0x3C0, or 0x640
for models 0x410/0x424, 0x1900 for 0x4B0/0x514/0x1394/0x13A4 â€”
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

## 33. `player_give_item` â€” `0x473B9C`

**Original:** the inventory grant behind `unit_give_item`
(which, as noted in entry 32, ignores its unit argument and
grants to every active player). Item ids compare as unsigned
16-bit: `0xA28` health â€” refused at full, otherwise current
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

## 34. `units_load` â€” `0x48C6A8`

**Original:** the asset load `mission_start` runs after the
entity parse. The environment model's `.tpc` (name from the
world struct, or the EDX argument when AL is set, extension
swapped in place; `STRUCTS\` prefix unless AL) is read at the
`0xB8472C` cursor and fed to `tpc_load` (append 0), its `.dpc`
read at `0xA0472C`, then `0x47ADC0`, `0x4F31E8`, the five-stack
`0x4E1444` setup call, `0x4E13A0` and
`environment_dpc_setup` on the texture result. Every model
file (world +0x13C/+0x144) then every unit file (+0x140/+0xAA4,
after `units.ff` opens on a stack archive and becomes current)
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

## 35. Fog setters â€” `0x4E7DB4`, `0x4E7DF0`, `0x4E7E84`, `0x4E7EA0`, `0x4E7EA8`, `0x4E7F2C`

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
display device (`0x4F0CE8`, `0x4F0D0C`, `0x4F0CB4`) â€” with the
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

## 36. Settings â€” `0x46D580`, `0x46D6B8`, `0x46D7A8`, `0x46D844`, `0x46D8D8`

**Original:** `settings_load` opens the registry key (returning
1 when it will not open), reads Delta Side, Detail Level,
Resolution Index (default mode-countâˆ’1) and Fog Enabled
(default 1) into `0x7207E4`.., clamps the resolution against a
fresh mode count, selects it (`0x4EED0C`), runs `0x4E11B0` with
the delta side, dispatches the stored detail value (2 â†’
level 0, 1 â†’ level 1, 0 â†’ level 2), and gates fog on the world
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

## 37. `pickup_create` â€” `0x46DDA8`, `countdown_display` â€” `0x437420`, `mission_reset_state` â€” `0x482B54`

**Original:** three small state writers. Pickups append
148-byte records at `0x721158` under the word count at
`0x7210D0` (capped at 64): the scaled position, |visible| << 5
with the range's sign kept as the hidden byte at +0x91,
|collision| << 5, the item id, a category pointer
(`0x7210D6 + category*8`, categories 0â€“5 for items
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

## 38. `heightfield_cell_ray_test` â€” `0x4CB48C`

**Original:** the per-cell half of `hierarchy_raycast`,
working entirely in the ray scratch block at `0xF8FF94` (cell
pointer, integer u/v bounds, eight floats, grid pointer, with
t and the hit triangle written back at +0x18/+0x1C). Each
present triangle forms A = (f0+f1+f2) + hÂ·4096 and
B = hÂ·4096 + Î£ dir_iÂ·f_iÂ·w_i in the x87's exact accumulation
order (coefficients from the record words, constants at
+0x10/+0x12); A < 0 or B â‰¥ 0 misses. t = A/(Aâˆ’B) maps to
cell-local u/v through fistp, then bounds and the shifted
diagonal test (opposite inequalities per triangle, grid
shifts at +0x19/+0x1B, flag bit 1 flips the u side) decide.
Hits record the triangle base and t. The second layer (grid
+0x1C bit 0, cell +0x14) runs only when the first produced no
hit or its first triangle is absent â€” a bounds or diagonal
miss in its first triangle exits outright â€” and replaces the
recorded hit when nearer or equal.

**Replacement:** `src/hook/heightfield.c`
(`ow_heightfield_cell_ray_test`), hooked with shadow-checking
like the point test: ours runs on a copy of the scratch block,
the original on the real one, and the return value plus the
three outputs compare (ours are restored after). The plane
sums are evaluated in double in the x87's order and rounded
once to float where the original stores; u/v use
round-to-nearest-even.

**Tested:** offline over synthetic records: first- and
second-triangle hits (exact t bits and recorded cell), the
plane miss on B â‰¥ 0, and a nearer second-layer replacement.
Live: installs shadow-checking; verdict counts accumulate in
the log during play (collision queries are gameplay-gated from
the shell). `hierarchy_raycast` itself, which fills the scratch
block and DDAs the grid, remains.

## 39. `hierarchy_raycast` â€” `0x4C8FD0`

**Original:** casts the fixed-point segment (origin in ECX,
end in EBX, node on the stack, ret 0xC) through the model
hierarchy and returns the result block at `0xF8D360`. Unless
the node is the current one (`0xF90018`), both points are
transformed by the node matrix at +0xB4 after subtracting its
origin dwords; the direction is normalized to 4.12 by the
rounded integer length (kept at `0xF8F948`). A 0x30-stride
queue at result+0x34 (depth at `0xF8F944`, push `0x4C6990`)
walks child records by type byte (jump table `0x4C8F90`):
sphere-tested children enqueues (types 1â€“5, 9, 11, 12, with
the scale-rescale against the queue entry's +0x28), the box
slab test (type 8: planes from both matrices, crossing axes,
minimum t, face checks, normal back-transformed through the
`0xF8F958` chain and negated into the result), and the
heightfield grid DDA (type 15) driving
`heightfield_cell_ray_test` with neighbor probes; box and grid
hits share the children-enqueue tail. A sibling walk through
`0xF90014` with the `0x4C85DC` sphere test covers the
no-queue path.

**Replacement:** `src/hook/heightfield.c`
(`ow_hierarchy_raycast`), slot-transcribed: the local frame
mirrors the original esp layout dword-for-dword so the many
cross-referenced locals stay exact; mat3/sphere/clip calls go
by VA, the queue push and the three dword getters
(`0x4CC82C`/`0x4CC834`/`0x4DF86C`) fold into globals. Two
documented divergences: local +0x170 (read by types 3/9 as a
vector base) is never written in the original before those
reads â€” the replacement zero-initializes the frame and falls
back to the queue entry there; and the force-field sound
height in the DDA keeps its slot value as written.

**Tested:** offline smoke only (identity transform path:
result block cleared, rounded length stored). The queue,
handler and DDA paths are transcribed but not yet exercised
offline â€” this is the largest single replacement so far and
the honest next step is a shadow-check harness like the cell
test's once a mission can be driven headlessly. Live:
installs; collision casts are gameplay-gated from the shell.

## 40. Object spawning â€” `0x42244C`, `0x422754`, `0x422CFC`

**Original:** `object_create` appends to the 12-byte record
table at `0x647578` under the count at `0x6476F8` (full at
0x20 returns -1): `part_alloc`, `part_link_head`, the type
dword, node +0xC zeroed, the scaled position at node +0xEC,
angle words at +0xE4 through `angles_to_matrix`, the record's
third dword cleared, and the old count returned. The three
phases re-read the node pointer from the record each time.
`ctf_flag_create` stashes position and angles per team
(`0x6476FC`, `0x647714`), spawns 0xAFA/0xAFB the same way
(blue writes its index â€” zero â€” to node +0xC through ECX, red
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

## 41. `blow_tower` â€” `0x427B88`, `destroy_all_structures` â€” `0x427FF8`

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

## 42. `unit_create` â€” `0x412CC0`

**Original:** fills the next live unit record (0x530014,
stride 0xE8; -1 at 0x40 live units): type dword, mission index
and slot bytes, the class byte at +0x38 from a 36-entry
type-id table in the entry compare chain, squad size clamped
to 1..5, side/formation bytes, a rand word at +0xE0, the
position duplicated at +0x24/+0x48 and angle words at +0x60
through `angles_to_matrix`. Types â‰¤ 0 skip to the epilogue and
fail there. Each squad member then runs: on the player path a
sub-dispatch (jump table `0x412C98` on
`(entry[1]&1) + 2*(i8)entry[2]`) reseeds the working type from
the walking type-table cursor (0xA04634 + 0x1C stride, health
seeds 0x64..0x190); `unit_spawn_pos`, `0x452CAC` (its return
is the member's live-table index; member 0's low word lands at
unit +0x3C), the vtable +0x14 call, `0x412B84` on the player
path, and the per-type weapon setup â€” `0x453608` pairs from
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
the create ops.

**Tested:** offline: a generic two-member squad (record
fields, first-member word, wake bytes, generic weapon pair
log), the full-table refusal, and a marine through the player
path (class 20 stays after the health reseed). Live:
installs; spawning is gameplay-gated.

## 43. `motion_load_system` â€” `0x415E59` (newly mapped)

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

## 44. `motion_read_named` â€” `0x415CD8`, skeleton binders â€” `0x414C20`, `0x414D1E`, `0x414D68`

**Original:** the named-motion reader opens the entry
(`ff_open_entry`), reads the count dword and, if
`19*count + cursor` (cursor at `0x64325C`) stays under
0x21340, reads 76*count bytes at `0x53985C + cursor*8`,
closes the slot, biases each record's key word by the double
1.013 at `0x520690` through the rounding helper, then stamps
shape-template records over the data at stride 8 (â€”which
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
    actor_set_skeleton copies the 18 skeleton-table pointers
    into an actor's 0x10-stride channel slots, zeroing each
    slot's +0xC first. `skeleton_bind_b` now calls the core
    directly instead of the game entry. Covered by the
    skeleton cases in `test_motion.c`; verified live: the
    game boots to the shell with all three hooks installed
    (they fire during motion setup past the shell).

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

49. **`vec3_xform_f16` (0x4C5FF8) - errata and fix for
    the vec batch (#4).** The #4 batch hooked this entry
    but its adapter converted the i16 input to float and
    called `ow_vec3_xform_f_off` - the TRANSPOSE
    transform. Re-reading the x87 fan-out now (and
    confirming it with a mechanical stack simulation
    over the disassembly, not the hand trace) shows the
    original is a plain row-major multiply over the
    offset-added input:
    `out[r] = (X*m[3r] + Y*m[3r+1]) + Z*m[3r+2]` with
    `X = (float)in[0] + view[9]` etc. The mistake
    survived because the #4 offline test only ever used
    an identity matrix, where transpose and plain
    agree, and the renderer path that calls it (7 sites
    in the mesh code) is gated past the shell, so the
    shadow check never fired on it either. New core
    `ow_vec3_xform_f16` in `vec.c`; the adapter now
    calls it directly on the i16 input; shadow-checking
    against the trampoline is unchanged.

    **Tested:** `test_vec.c` now runs f16 over a
    non-symmetric matrix (rows 1,2,3 / 4,5,6 / 7,8,10,
    offsets 10/20/30, input -2048/1024/511): plain
    gives 1673 / 314 / -504, where the old transpose
    path would give 5925 for the first component, so
    the fixture discriminates. Live: hook installs
    (shadow-checking) and the game stays at the shell
    for 25s; shadow traffic is still pending real
    rendering.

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