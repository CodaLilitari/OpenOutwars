# The 1998 trial vs. the GOG (retail 1.00) build

## The trial

`OWTRIAL.EXE` is a self-extracting zip that appeared on many April–May 1998 magazine cover discs. Its readme is titled "OUTWARS TRIAL VERSION" and dated 9 April 1998. The copy examined here came from the *Secret Service 57a* cover disc, found through [discmaster.textfiles.com](https://discmaster.textfiles.com/search?q=owtrial.exe), which indexes dozens of identical copies.

| | Trial | GOG 1.0 |
| --- | --- | --- |
| Package | `OWTRIAL.EXE`, 21,755,904 bytes, SHA-256 `89b6b3e5…edcaf` | `setup_outwars_1.0_(39823).exe`, 531,538,976 bytes |
| Game exe | `owtrial.exe`, 1,250,304 bytes | `outwars.exe`, 1,251,328 bytes |
| Exe SHA-256 | `d41c6d18647db75aa321e6c0b2acdc108b143cdaf10f3fe15d7f8de2fd9b497c` | `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3` |
| PE timestamp | **1998-04-09 14:35:28 UTC** | 1998-03-12 17:30:44 UTC |
| Toolchain | Watcom, linker 2.18 | same |
| Version strings | `1.00.00` | `1.00.00` |
| PE checksum | 0 (not set) | `0x132CA7`, stale after GOG's edits |
| WinMM import | `WINMM.dll` | `_INMM.dll` (GOG) |
| Manifest | none | per-monitor DPI (GOG) |

The trial exe is **four weeks newer** than the retail exe and carries none of GOG's changes.

## Code

Functions were compared using every direct call target in the code section as a function start, and hashing each body with relocated addresses and relative call/jump operands masked out, so code that merely moved still matches. Reproduce it with `python tools/func_diff.py outwars.exe owtrial.exe` (needs `pefile`).

| | |
| --- | --- |
| Functions found (each build) | 2,586 |
| Byte-identical after masking | 2,340 (about 90%) |
| Different | 246 in each build (about 286 KB of retail code, 283 KB of trial code) |

Functions reached only through pointers aren't counted, so these numbers are a lower bound.

Data-section strings unique to each build show much of what the differences are about.

**Only in the trial:**
- trial gating text: "Outwars Trial Version", "This function is not available in the trial version.", "The Solo Campaign is only available in the retail version of Outwars.", and a set of "The full version allows…" upsell lines covering battlesuits, weapons, teammates, male/female characters and the library;
- multiplayer mode descriptions (Assassin, Smear the Cyborg, Team War);
- its own registry key `Software\Microsoft\Games\Outwars Trial\1.0.0`;
- **self-registration as a DirectPlay lobby application**: `Software\Microsoft\DirectPlay\Applications\Outwars Trial 1.0.0` with `CommandLine`, `CurrentDirectory` and application GUID `{B413D940-C963-11D1-BA1D-00104B2C6C78}`.

**Only in retail/GOG:**
- movie paths `movies\msopen.avi` and `movies\title.avi` (the trial has no movies);
- the other ten network missions' names;
- `outwars.chm`, GOG's renamed help file (the trial still says `Outwars.hlp`).

Retail also imports `lstrcmpiA`, which the trial doesn't. The retail exe contains no DirectPlay lobby registration code; that was presumably the retail installer's job. GOG's installer doesn't do it either (see [multiplayer.md](multiplayer.md)).

Because the trial is the *later* build, some of the 246 differing functions may be bug fixes rather than trial gating. They were classified on 9 December 2026 by pairing counterparts through the identical anchors around them and sorting each retail-side body by what is provable from the function itself:

| Bucket | Count | How recognised |
| --- | --- | --- |
| GOG patch | 13 | contains a known GOG site (the symbol CSV's `GOG:` rows) or the help signature: the trial body references `Outwars.hlp` where the retail body references `outwars.chm`. These are the 17 redirected `WinHelpA` calls, in 11 functions, plus `cd_find_drive_by_label` (26 bytes against the trial's intact 212) and `gog_help_shellexecute`, which has no trial counterpart |
| Trial gating (string-provable) | 5 | the trial body references trial-only text ("This function is not available in the trial version", the upsell lines, its registry path) or the retail body references omitted content (the movies in `mission_loading_screen`, the five extra network missions, the retail registry key in a function reduced to a stub in the trial) |
| Layout only | 5 | same byte size and an identical instruction stream once absolute addresses are normalised (the trial's `.bss` sits 0x100000 higher and its data strings sit slightly earlier, so unrelocated absolute operands differ everywhere) |
| Changed code | 223 | everything else |

The last bucket is the answer to "gating, or fixes?": sampled at instruction level, the largest pairs are the same function with small local edits between the 12 March and 9 April builds — a 512-byte larger stack buffer and an early-out removed in `0x463A08`, resource ids renumbered by 16 throughout `0x4B0480`, a few dozen instructions' difference at function tails (`hierarchy_collide`). Some of the 223 will be trial restrictions with no tell-tale string to find (a locked menu branch looks like any other edit), so 5 is a floor for gating rather than a count, but the samples rule out the bulk being a lock-out sweep: the trial is four more weeks of ordinary development on the same code, with the lock-outs concentrated where the strings say they are.

## Data

The trial extracts to 390 files. 387 of them also exist in the GOG install, and **381 of those are byte-identical**, including `owres.dll`, `QMIXER.DLL`, `sintab.dat`, `vga8x8.fnt`, `outwars.cmp` and `outwars.mml`.

- Different: `motion.ff` and `units.ff` (the trial ships subsets), `shelldb/main.ff` and `shelldb/outlogo.pcx` (trial branding), `readme.txt`, `voices/taunts/taunts.txt`.
- Trial only: `OUTWARS.HLP` and `Outwars.CNT` (the original WinHelp manual, which GOG replaced with a CHM), `owtrial.exe`.
- Content: one single-mission exercise (`ia01`, "Exercise 1"), one campaign mission (`anub02`, the silos east of Hobb's Colony), one network mission (`anub1m`), and the full multiplayer shell (`shelldb/net*.ff`).

## Why the trial matters to this project

1. It is an **unmodified** build of the same codebase, so it shows exactly what GOG patched. For example, the original CD-drive finder is intact at `trial:0x4CDBAC`.
2. A second build with about 90% identical code lets labels found in one exe carry over to the other through function hashing, and cross-checks guesses about compiler output.
3. It is newer than retail 1.00, so it may contain fixes worth knowing about.
