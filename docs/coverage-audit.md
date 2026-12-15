# Code Coverage & Remaining-Work Audit (GOG 1.00 `outwars.exe`)

This report answers [Handoff Item 10](handoff-vespera-2026-12-14.md#10-count-what-is-left) and [Review Finding 3](review-2026-12-14.md#3-993-of-1034-functions-counts-named-functions-not-the-game) with a rerunnable, standard-library-only measurement of how much of `outwars.exe` (`BEGTEXT`) is replaced by `src/hook/`, how much is Watcom compiler runtime, and what remains across the `351` Batch-181 unresolved Phase 2 bridge targets.

## How to rerun

Requires Python 3 (standard library only — no `pefile` or `capstone` needed) and a read-only copy of GOG 1.00 `outwars.exe` (SHA-256 `484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3`):

```bash
# Core offline audit (text summary)
python3 -B tools/code_coverage_audit.py /path/to/outwars.exe

# With Open Watcom 32-bit OMF runtime signature matching (clib3r/math387r/plib3r)
python3 -B tools/code_coverage_audit.py /path/to/outwars.exe \
    --watcom-lib-dir /path/to/watcom/lib386

# Markdown tables or full machine-readable JSON
python3 -B tools/code_coverage_audit.py /path/to/outwars.exe --markdown
python3 -B tools/code_coverage_audit.py /path/to/outwars.exe --json

# Optional: overlay a 12-column Phase 2 targets-181.csv for observed/unobserved splits
python3 -B tools/code_coverage_audit.py /path/to/outwars.exe \
    --targets-csv /path/to/targets-181.csv
```

Verify the tool and regression tests (no game data required; set `OW_TEST_GAME_DIR` to include the live `outwars.exe` check):

```bash
python3 -m unittest discover -s tools/tests
OW_TEST_GAME_DIR=/path/to/outwars-gog python3 -m unittest discover -s tools/tests
```

## Byte-level game-code coverage (interval union)

Watcom Linker `2.18` writes `VirtualSize = 0` in the `BEGTEXT` PE section header (`RVA 0x10000`, `SizeOfRawData = 0x10DA00`). Using `max(VirtualSize, SizeOfRawData)` resolves `BEGTEXT` to `0x00410000..0x0051DA00` (`1,104,384` bytes, file offset `0x400`).

To avoid both overlapping/tail-shared double-counting and dead-gap inflation, [`tools/code_coverage_audit.py`](../tools/code_coverage_audit.py) performs pure-stdlib x86-32 recursive-descent recovery from trusted entry seeds (`entry`, CSV functions, `DGROUP` data/vtable pointers, non-table `BEGTEXT` callback relocations, and `.reloc`-verified switch jump tables — `3,171` recovered functions; cross-checked against Capstone `5.0.7` with `0` byte discrepancy across all `3,159` non-table functions) and takes the exact **interval union** of instruction and switch-table bytes per category:

| Category | Bytes | % of `BEGTEXT` | % of Non-CRT Game Code | Notes |
| --- | ---: | ---: | ---: | --- |
| Total `BEGTEXT` (`0x00410000..0x0051DA00`) | 1,104,384 | 100.00% | — | Watcom Linker 2.18 (`VirtualSize = 0`) |
| Watcom CRT / C++ runtime (code) | 50,688 | 4.59% | — | 492 classified runtime functions |
| Watcom RTTI / EH tables (`0x51BEC2..0x51D258`) | 5,014 | 0.45% | — | Read-only C++ EH/RTTI tables in `BEGTEXT` |
| Win32 / DLL import thunks (`0x51D258..0x51D8B8`) | 1,632 | 0.15% | — | 272 `FF 25` thunks (`6` B each; includes 4 `WSOCK32.dll` thunks) |
| Trailing `BEGTEXT` alignment pad | 328 | 0.03% | — | Zero padding (`0x51D8B8..0x51DA00`) |
| **Total non-CRT game code** | **1,046,722** | **94.78%** | **100.00%** | Excludes Watcom CRT (`55,702` B), thunks, and tail pad |
| **Replaced game code (`src/hook/`)** | **381,737** | **34.57%** | **36.47%** | 982 non-CRT functions marked `reimplemented src/` |
| **Remaining unreplaced game code** | **664,985** | **60.21%** | **63.53%** | Exact non-CRT remainder (`1,046,722 - 381,737`) |

Key caveats and comparisons:

- **Reimplemented CRT helpers (`11` functions, `846` B):** `rand_seed_ptr`, `rand`, `srand`, `strrchr`, `strcmp`, `atoi`, `strncpy`, `stricmp`, `strnicmp`, `bsearch`, and `crt_strstr` are marked `reimplemented src/` in [`symbols/outwars_gog_1.00.csv`](../symbols/outwars_gog_1.00.csv). They are excluded from the non-CRT game-code numerator above; including them gives `382,583 / 1,104,384` B (`34.64%` of `BEGTEXT`).
- **Why Finding 3's rough estimate was `~51%`:** Giving each known start in `CSV + E8>=2` (`1,810` starts at Batch 181) all bytes up to the next start yields `566,366 / 1,104,384` B (`51.28%` of `BEGTEXT`), because single-caller functions, vtable/callback targets, and unreferenced functions in linked `.obj` modules sitting after a replaced function's `ret` get attributed to the replaced function. Recursive-descent interval union removes that inflation and yields **`36.47%`** of non-CRT game code (`34.57%` of `BEGTEXT`).
- **Four previously unmapped `WSOCK32.dll` thunks:** `0x0051D8A0..0x0051D8B7` (`ord116`, `ord52`, `ord57`, `ord115`) were missed by earlier regex scans because their IAT slot addresses (`0x01410A08..0x01410A14`) contain byte `0x0A` (`\n`). They are now recorded in `symbols/outwars_gog_1.00.csv` (`272` total thunks).

## Direct `E8` multi-caller scan & symbol map updates

Scanning `BEGTEXT` for all direct `E8` (`call rel32`) instructions whose target lies inside `BEGTEXT` reproduces Review Finding 3 exactly:

| Metric | Batch 181 (`9b56af6`) | After Item 10 CSV update | Delta |
| --- | ---: | ---: | ---: |
| Distinct direct `E8` targets | 2,586 | 2,586 | 0 |
| Multi-caller `E8` targets (`>= 2` sites) | 1,450 | 1,450 | 0 |
| CSV `func` rows (`reimplemented src/` / CRT-tagged) | 1,034 (`993` / `20`) | 1,183 (`993` / `129`) | +149 |
| CSV `thunk` rows | 268 | 272 | +4 |
| Multi-caller (`>= 2`) mapped to CSV `func` | 646 | 745 | +99 |
| Multi-caller (`>= 2`) mapped to CSV `thunk` | 28 | 28 | 0 |
| **Multi-caller (`>= 2`) unmapped total** | **776** | **677** | **-99** |
| — Unmapped multi-caller Watcom CRT | 162 | 103 | -59 |
| — Unmapped multi-caller game code | 614 | 574 | -40 |

In this PR, `153` verified rows were added to [`symbols/outwars_gog_1.00.csv`](../symbols/outwars_gog_1.00.csv) (`+153/-0`, zero churn to existing rows):

- **`109` Watcom CRT / C++ runtime functions** (`95` `confirmed`, `14` `likely`), covering all `23` CRT targets that appeared in the Batch-181 unresolved bridge list plus top multi-caller runtime helpers (`crt_operator_delete` `116` calls, `crt_memset` `102`, `crt_operator_delete_array` `82`, `crt_vec_delete_prep` `77`, `crt_itoa` `57`, `crt_fdiv_patch` `45`, `crt_set_errno` `24`, `crt_fwrite` `18`, `crt_fread` `17`, `crt_vec_dtor` `17`, `crt_ios_setstate` `15`, `crt_dtor_chain_register` `13`, `crt_eh_stack_corrupt` `13`, `crt_fatal_runtime_error` `13`, `crt_vec_ctor` `12`, `crt_exit` `11`, `crt_set_errno_from_win32` `11`, `crt_longjmp`, `crt_setjmp`, `crt_cstart_win`, `crt_seh_crash_handler`, etc.).
- **`40` verified multi-caller game helpers** (`40` `confirmed`), including the top unmapped game helpers across `BEGTEXT`: `shell_screen_find_control` (`0x0049C0DC`, `1,030` calls), `control_show_490d40` (`0x00490D40`, `432`), `control_hide_490d24` (`0x00490D24`, `276`), `actor_state_zero_451fcc` (`0x00451FCC`, `201`), `actor_get_field18c..180` (`0x00447C04..0x00447C1C`, `431` combined), `field10_get_4176ec` (`0x004176EC`, `174`), `ui_sound_click_4c4f4c` (`0x004C4F4C`, `161`), `noop_ret_451fc8` (`0x00451FC8`, `138`), `field4_get_47d2a4` (`0x0047D2A4`, `126`), `table10c_2d0_set_417f98` (`0x00417F98`, `123`), `listbox_get_count` (`0x0044B1F4`, `99`), `net_send_event_packet` (`0x004DC328`, `77`), `shell_screen_destroy` (`0x0049BBE0`, `59`), `vec3_copy_checked` (`0x0043EB60`, `55`), `vec3_to_angles` (`0x00410010`, `54`), the 7-method Windows Registry helper class `reg_key_*` (`0x004F7620..0x004F78E8`, `245` combined), `file_read` (`0x004CE4D8`, `15`), `file_close` (`0x004CE640`, `8`), and `joystick_get_caps_5094` (`0x004E5A64`, `16`).
- **`4` `WSOCK32.dll` import thunks** (`0x0051D8A0..0x0051D8B2`, `confirmed`).

## Watcom CRT / runtime breakdown

Watcom `wlink` linked `outwars.exe` by pulling runtime modules on first reference from `clib3r.lib`, `math387r.lib`, and `plib3r.lib` alongside game static libraries rather than placing all CRT code in one contiguous tail. Notably, game engine code still appears above `start` (`0x0050BD48`): DirectDraw error formatting (`0x0050C660..0x0050C6CC`), `heightfield_point_test` (`0x0050EE30`), DirectInput pointer helpers (`0x0050FC60..0x00510150`), the MMX/scalar software rasterizer (`0x00510790..0x00513915`), and WinMM joystick registry/config helpers (`0x00513B40..0x00514973`).

Cross-checking Watcom runtime strings (`WATCOM C/C++32`, `pure virtual function called!`, SEH/EH messages, `Stack Overflow!`), Watcom CRT lock/TLS globals (`0x52DBAC`, `0x52DBB0`/`0x52DBB4`, `0x52DBC0`, `0x52DBC8`, `0x52DFC0`), disassembly boundaries, and Open Watcom 32-bit OMF `.lib` FIXUPP-masked byte signatures (`19` exact/prefix matches across `nt/clib3r.lib`, `math387r.lib`, and `plib3r.lib`, `0` false positives) identifies **25 Watcom CRT regions totaling `55,702` bytes (`5.04%` of `BEGTEXT`)**:

| Address Range | Bytes | Contents |
| --- | ---: | --- |
| `0x004C65CF..0x004C6610` | 65 | `rand_seed_ptr`, `rand`, `srand` |
| `0x004CDDF4..0x004CDFB0` | 444 | `ifstream`/`ofstream` ctors/dtors, `float_round` |
| `0x004CDFEC..0x004CE038` | 76 | `fgetc`, `ungetc` |
| `0x004CEE94..0x004CF960` | 2,764 | `iostream`, `strrchr`, `strcmp`, `fopen`, `fwrite`, `fclose`, `mktemp` |
| `0x004D36F4..0x004D3769` | 117 | C++ array ctor/dtor (`__ARR`/`__ARD`) |
| `0x004D91AC..0x004D9270` | 196 | `operator new`, `operator delete[]`, `operator delete`, `__PureVirtualCalled` |
| `0x004EDAB4..0x004EDB3B` | 135 | C++ static destructor registration/runner |
| `0x004EE377..0x004EE3C0` | 73 | `sprintf` and output callback |
| `0x004F3626..0x004F36B0` | 138 | `___Alphabet`, `ultoa`, `itoa` |
| `0x004F396B..0x004F39E0` | 117 | `atoi` |
| `0x004F4AC0..0x004F502C` | 1,388 | `malloc`, `free`, `fread`, `fseek`, `IF@COS`/`IF@SIN`/`IF@TAN`/`acos` |
| `0x004F7D70..0x004F7D90` | 32 | `memset` |
| `0x005000D6..0x0050017C` | 166 | `strncpy`, `stricmp` |
| `0x00500AE9..0x00500B80` | 151 | `strnicmp`, `exit`, `_exit` |
| `0x00501187..0x005011A0` | 25 | `tolower` |
| `0x0050412C..0x005043B0` | 644 | WinMain command-line parser, `sqrt`, `IF@SQRT` |
| `0x005057C8..0x00505860` | 152 | `__fatal_runtime_error`, `bsearch` |
| `0x00505A64..0x00505EC0` | 1,116 | `iostream` base ctors/dtors, `__fill_buffer`, `__ungetc` |
| `0x005061D4..0x005075B3` | 5,087 | `fstreambase`, `errno`, POSIX I/O (`open`/`write`/`lseek`/`close`/`unlink`), FPU save/restore, EH helpers |
| `0x0050BC84..0x0050C660` | 2,524 | `_setjmp`, `longjmp`, `start`, Watcom copyright, C++ EH core |
| `0x0050EDC2..0x0050EE30` | 110 | `IF@ATAN`, `IF@ATAN2`, `atan`, `atan2`, `vsprintf` |
| `0x0050F053..0x0050FC60` | 3,085 | `printf`, `__fprtf` format engine, `strupr` |
| `0x00510199..0x00510774` | 1,499 | Heap `VirtualAlloc` backend, POSIX `read`/`lseek`, `fptan` reduction, `__memset_core` |
| `0x00513916..0x00513B40` | 554 | `IF@POW`, `IF@IPOW`, `strstr` |
| `0x00514974..0x0051D258` | 35,044 | Main CRT tail (`30,030` B code: ConsoleCtrl, SEH crash dialog, TLS/mutex, `filebuf`/`streambuf`, `__cstart_win`, Pentium FDIV `chipd32`/`chipw32`, console, threads, `__GRO`, `modf`, `_gmtime`, `tzset` + `5,014` B Watcom RTTI/EH tables at `0x0051BEC2..0x0051D258`) |

## Ordered Phase 2 backlog: the `351` Batch-181 unresolved targets

At Batch 181 (`9b56af6`), [`tools/phase2_inventory.py`](../tools/phase2_inventory.py) reported `1,017` combined bridge/supplemental targets (`646` hooked, `8` import thunks, `12` mapped unhooked originals, and `351` unresolved targets — `363` unhooked non-thunk targets total). In the Batch-181 Mik01 walks ([handoff](handoff.md#measured-dependencies-after-batch-181)), `142` of those `351` were observed strictly outside mission play (`130` pre-mission, `7` post-mission, `5` pre+post), `0` during play, and `209` were never reached on Mik01. Once Item 9 commits `targets-181.csv`, passing `--targets-csv` to `tools/code_coverage_audit.py` automatically overlays that `142` / `209` split onto every area row below.

After adding the `153` symbol rows above, `36` of the `351` targets are now named in `symbols/outwars_gog_1.00.csv` (all `23` Watcom CRT targets plus `13` high-frequency game/registry/IO helpers), leaving `315` unnamed `unresolved` targets in `phase2_inventory.py` and `328` unhooked game/engine targets overall (`351 - 23` CRT). The table below orders all **`351`** Batch-181 targets by recommended Phase 2 batch priority:

| Priority | Area | Targets | Named in CSV | Unnamed | Hook Refs | Est. Bytes | Recommended Next-Batch Focus |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | `combat/weapons/units` | 58 | 1 | 57 | 97 | 22,235 | Remaining combat/projectile/unit spawn (`0x452CAC`, `0x4AA084`), damage (`0x472728`, `0x4260E4`, `0x42649C`), and movement helpers (`0x42BF94..0x42F568`) |
| 2 | `world/environment` | 70 | 0 | 70 | 140 | 12,355 | `env_walk_callback` setup helpers (`0x442F48`, `0x442B00`, `0x42671C`, `0x431C78`), door/trigger actions (`0x4232C4`, `0x423484`, `0x423768`), and reset cascade |
| 3 | `rendering/3d` | 54 | 0 | 54 | 82 | 11,977 | D3D texture upload/fit (`0x5081B4`, `0x509431`, `0x5079B8`), GDI HUD text (`0x4ECFC0`, `0x4ED364`), fog/detail/display-mode setters (`0x4E1024..0x4F0D0C`) |
| 4 | `menus/shell` | 30 | 1 | 29 | 35 | 4,540 | Shell screen teardown (`0x49BBE0`), loading screen & PCX blit (`0x48B5DC`, `0x4F3EE0`, `0x4F401C`), `.CMP`/`.MML` loaders (`0x41E6EC`, `0x41EC88`), SPT animations |
| 5 | `multiplayer/network` | 77 | 1 | 76 | 122 | 19,015 | DirectPlay init/send/dispatch (`0x4DA52C..0x4DC56C`, `0x4F502C..0x4F7B40`), CTF/Cyball rules (`0x455D80`, `0x456364`, `0x456C84`), MP scoreboard (`0x436BEC..0x437120`) |
| 6 | `audio/cd/video` | 25 | 0 | 25 | 27 | 17,147 | Music/ambient selector (`0x4B0480`, `0x4B2B78`), QMixer session init/close (`0x4CF968`, `0x4CFF9C`), MCI `cdaudio` (`0x4F7DCC..0x4F83A0`), WinMM mixer |
| 7 | `misc/helpers` | 13 | 10 | 3 | 25 | 885 | Registry class (`0x4F7620..0x4F78E8`), `file_read`/`file_close`, QPC clock init (`0x4CC210`), input/joystick glue (`0x4CDA34`, `0x4E5A64`) |
| 8 | `error/shutdown/crt` | 24 | 23 | 1 | 40 | 2,026 | `23` Watcom CRT routines (never need gameplay hooks) + `0x4D99B4` (`SetWindowsHookExA` keyboard hook toggle) |
| **Total** | **All 8 areas** | **351** | **36** | **315** | **568** | **90,180** | Plus `12` Batch-181 mapped unhooked targets (`7` CRT, `4` QMixer, `1` GOG help) = `363` unhooked non-thunk targets |

### Full address index of the `351` targets by area

#### 1. `combat/weapons/units` — 58 targets (`1` named in CSV, `57` unnamed, `97` refs, `~22,235` B)

Gameplay combat, weapons, player movement/damage, and unit spawning.

`0x00410010` (`vec3_to_angles`), `0x004117D4`, `0x00412B84`, `0x00414208`, `0x004260E4`, `0x0042649C`, `0x00426674`, `0x00426A04`, `0x0042BF94`, `0x0042C108`, `0x0042CA2C`, `0x0042CFE4`, `0x0042D930`, `0x0042DAD4`, `0x0042F098`, `0x0042F494`, `0x0042F568`, `0x00431A60`, `0x00433814`, `0x00433E28`, `0x00435E54`, `0x00435EB0`, `0x00436390`, `0x00437230`, `0x0043883C`, `0x0043F29C`, `0x00450DB8`, `0x00450E28`, `0x00450E78`, `0x00451724`, `0x00452CAC`, `0x00453608`, `0x0046E13C`, `0x004722FC`, `0x004723F4`, `0x0047247C`, `0x00472728`, `0x004732C0`, `0x00473968`, `0x00473970`, `0x00473978`, `0x00473980`, `0x00473988`, `0x0047399C`, `0x004739F8`, `0x00474C3C`, `0x004753BC`, `0x004753F0`, `0x00475418`, `0x00475628`, `0x004843C4`, `0x0048616C`, `0x00486394`, `0x0049F2E0`, `0x004AA084`, `0x004AD4C0`, `0x004AD57C`, `0x004B6814`

#### 2. `world/environment` — 70 targets (`0` named in CSV, `70` unnamed, `140` refs, `~12,355` B)

Level setup callbacks (`envcb`), doors, destructibles, FX pools, and resets.

`0x00411740`, `0x00411764`, `0x00414C00`, `0x00416E70`, `0x00416E90`, `0x0041D6E0`, `0x0041D700`, `0x00422160`, `0x00422400`, `0x00422554`, `0x004225F0`, `0x0042323C`, `0x0042327C`, `0x004232C4`, `0x00423484`, `0x00423748`, `0x00423768`, `0x004265E8`, `0x0042671C`, `0x0042693C`, `0x004269D0`, `0x00426C40`, `0x00427CF0`, `0x0042F8A8`, `0x00431C58`, `0x00431C78`, `0x00431D58`, `0x00431DA0`, `0x00431DD8`, `0x00431DEC`, `0x00433AA0`, `0x00433AC0`, `0x00433DA0`, `0x00433DB0`, `0x00433E24`, `0x00433E58`, `0x00433E9C`, `0x00437D1C`, `0x00438244`, `0x004382B0`, `0x00438AE8`, `0x00442B00`, `0x00442F48`, `0x00448BA0`, `0x00448BC0`, `0x004521B4`, `0x0046DD04`, `0x0046DD88`, `0x0046DF24`, `0x0046E3C8`, `0x004726D8`, `0x00474C34`, `0x00485D94`, `0x0048619C`, `0x00486EFC`, `0x00486F28`, `0x00486F34`, `0x00490388`, `0x0049DD10`, `0x004A2CD8`, `0x004A881C`, `0x004A8940`, `0x004A8A30`, `0x004A8B10`, `0x004AF238`, `0x004AF26C`, `0x004E1AD8`, `0x004E3260`, `0x004E3FD0`, `0x004E405C`

#### 3. `rendering/3d` — 54 targets (`0` named in CSV, `54` unnamed, `82` refs, `~11,977` B)

Direct3D/software rendering, texture upload, fog, GDI text, and display modes.

`0x00451190`, `0x00451450`, `0x004D470C`, `0x004D4D78`, `0x004D4D80`, `0x004D4D88`, `0x004D4D90`, `0x004DD428`, `0x004DF75C`, `0x004DF970`, `0x004DFA10`, `0x004E1024`, `0x004E1170`, `0x004E13A0`, `0x004E1A98`, `0x004E1C1C`, `0x004E59C8`, `0x004E6E80`, `0x004E6FF0`, `0x004E7308`, `0x004E7484`, `0x004E74F4`, `0x004E7640`, `0x004E7C30`, `0x004ECFC0`, `0x004ED364`, `0x004EE968`, `0x004EED0C`, `0x004EF81C`, `0x004F0350`, `0x004F0458`, `0x004F0A8C`, `0x004F0CB4`, `0x004F0CE8`, `0x004F0D0C`, `0x004F996C`, `0x004F9974`, `0x004F9984`, `0x004F9A60`, `0x004F9A90`, `0x004FEDB8`, `0x005079B8`, `0x00507B7C`, `0x00507BFC`, `0x005081B4`, `0x00508D84`, `0x00508D8C`, `0x00508E20`, `0x00508E3C`, `0x00508F18`, `0x00508F48`, `0x00509148`, `0x005093A8`, `0x00509431`

#### 4. `menus/shell` — 30 targets (`1` named in CSV, `29` unnamed, `35` refs, `~4,540` B)

Shell screens, SPT controls, campaign/mission loading, and UI overlays.

`0x0041E6EC`, `0x0041EC88`, `0x00420708`, `0x004491E8`, `0x0046D9CC`, `0x0046D9DC`, `0x0047AE20`, `0x0047AE88`, `0x0048B5DC`, `0x0048BA44`, `0x00492A6C`, `0x00492B38`, `0x0049BBE0` (`shell_screen_destroy`), `0x004A3A98`, `0x004A3B14`, `0x004C4ECC`, `0x004CC9E0`, `0x004CE368`, `0x004E08D4`, `0x004E7B2C`, `0x004EDC6C`, `0x004EDD6C`, `0x004EDDE4`, `0x004EDE18`, `0x004F3EA0`, `0x004F3ECC`, `0x004F3EE0`, `0x004F4004`, `0x004F401C`, `0x004F466C`

#### 5. `multiplayer/network` — 77 targets (`1` named in CSV, `76` unnamed, `122` refs, `~19,015` B)

DirectPlay session lifecycle, packet transport, CTF/Cyball, and MP scoring.

`0x00422B50`, `0x00422BA0`, `0x00422C94`, `0x00422CC8`, `0x00422FE4`, `0x00423090`, `0x004230C0`, `0x00423118`, `0x00423148`, `0x00435AF8`, `0x00435C38`, `0x00436BEC`, `0x00436D70`, `0x00436D84`, `0x00436E08`, `0x00436E8C`, `0x00437054`, `0x004370E8`, `0x00437120`, `0x004552AC`, `0x00455454`, `0x004554BC`, `0x00455644`, `0x00455BC4`, `0x00455D80`, `0x00456364`, `0x0045680C`, `0x004569E4`, `0x00456C84`, `0x00456DAC`, `0x00456DE8`, `0x00456EA4`, `0x00456F9C`, `0x00456FD8`, `0x00456FE8`, `0x00457000`, `0x00457090`, `0x004571A4`, `0x00457378`, `0x004573A8`, `0x00457478`, `0x00457488`, `0x004578A0`, `0x0045C7EC`, `0x0045CC78`, `0x004663A0`, `0x004666F0`, `0x00466D50`, `0x00466E94`, `0x00467040`, `0x0046720C`, `0x004672F4`, `0x004673E0`, `0x00474460`, `0x004744C8`, `0x0047486C`, `0x0047498C`, `0x004A3840`, `0x004DA52C`, `0x004DB188`, `0x004DB4B4`, `0x004DB800`, `0x004DC1B0`, `0x004DC328` (`net_send_event_packet`), `0x004DC56C`, `0x004F502C`, `0x004F5058`, `0x004F5898`, `0x004F5A0C`, `0x004F68AC`, `0x004F6A28`, `0x004F6D9C`, `0x004F7AC8`, `0x004F7B08`, `0x004F7B40`, `0x0050C660`, `0x0050C6CC`

#### 6. `audio/cd/video` — 25 targets (`0` named in CSV, `25` unnamed, `27` refs, `~17,147` B)

QMixer init/teardown, music/ambient loops, CD audio MCI, and WinMM mixer.

`0x004AE040`, `0x004B0480`, `0x004B2B78`, `0x004B343C`, `0x004B35FC`, `0x004B63A8`, `0x004B678C`, `0x004B6838`, `0x004B6A28`, `0x004B6C1C`, `0x004CE970`, `0x004CF968`, `0x004CFF9C`, `0x004D1EC8`, `0x004D2200`, `0x004F7DCC`, `0x004F7F80`, `0x004F804C`, `0x004F811C`, `0x004F82DC`, `0x004F83A0`, `0x004F9630`, `0x004FEEB0`, `0x004FEF60`, `0x004FF990`

#### 7. `misc/helpers` — 13 targets (`10` named in CSV, `3` unnamed, `25` refs, `~885` B)

Windows Registry wrapper, file read/close, clock init, and joystick/input glue.

`0x004CC210`, `0x004CDA34`, `0x004CE4D8` (`file_read`), `0x004CE640` (`file_close`), `0x004E1194`, `0x004E5A64` (`joystick_get_caps_5094`), `0x004F7620` (`reg_key_ctor`), `0x004F76A0` (`reg_key_open`), `0x004F781C` (`reg_key_close`), `0x004F7848` (`reg_key_query_dword`), `0x004F7870` (`reg_key_query_bytes`), `0x004F78A0` (`reg_key_write_dword`), `0x004F78E8` (`reg_key_write_binary`)

#### 8. `error/shutdown/crt` — 24 targets (`23` named in CSV, `1` unnamed, `40` refs, `~2,026` B)

Watcom C/C++ runtime (`iostream`, `stdio`, `delete`, `exit`, `longjmp`) and fatal paths.

`0x004CDE64` (`crt_ofstream_dtor`), `0x004CDEEC` (`crt_ifstream_dtor`), `0x004CEE94` (`crt_ifstream_ctor`), `0x004CEFC4` (`crt_istream_extract_double`), `0x004CF030` (`crt_istream_extract_str`), `0x004CF124` (`crt_istream_extract_int`), `0x004CF180` (`crt_operator_new_array`), `0x004CF188` (`crt_istream_tellg`), `0x004CF1B8` (`crt_istream_seekg`), `0x004CF1E0` (`crt_ifstream_ctor_plain`), `0x004CF240` (`crt_istream_getline`), `0x004CF2C8` (`crt_ifstream_close`), `0x004CF2FC` (`crt_ifstream_open`), `0x004CF5FF` (`crt_fwrite`), `0x004CF7E5` (`crt_fclose`), `0x004D91F8` (`crt_vec_delete_prep`), `0x004D9218` (`crt_operator_delete_array`), `0x004D9220` (`crt_operator_delete`), `0x004D99B4`, `0x004EDB2B` (`crt_dtor_chain_register`), `0x00500B3D` (`crt_exit`), `0x00501187` (`crt_tolower`), `0x0050BCC3` (`crt_longjmp`), `0x0050F053` (`crt_printf`)
