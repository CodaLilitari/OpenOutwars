# Reverse-engineering setup

## Symbol map

`symbols/outwars_gog_1.00.csv` is the project's shared, tool-neutral record of what we know about the GOG exe. The first line names the exe's SHA-256: `owre.py` applies the map only to a matching exe, and the Ghidra script warns on a mismatch.

```
address,name,kind,confidence,comment
004CD344,ff_open,func,confirmed,"eax=Archive*, edx=path, ebx=entry-handle slots; ..."
```

| Column | Meaning |
| --- | --- |
| `address` | hex VA in the GOG exe |
| `kind` | `func`, `data`, `thunk` (import thunk), `patch` (GOG patch site) or `comment` (annotation only) |
| `confidence` | `confirmed` (read from the code), `likely` (strong evidence, not every path checked) or `guess` |
| `comment` | register arguments use Watcom's order: `eax`, `edx`, `ebx`, `ecx`, then the stack |

When you learn something, change the CSV in the same commit as the docs that explain it.

## Command-line tools

`tools/owre.py` needs `pip install pefile capstone`. It annotates output with names from the symbol map.

```
python tools/owre.py strings outwars.exe "\.ff$"      # strings and the functions that use them
python tools/owre.py xrefs   outwars.exe 0x52A040      # who references an address
python tools/owre.py disasm  outwars.exe 0x4CD344      # disassemble a function
python tools/owre.py callers outwars.exe 0x49BA44      # call sites of a function
```

Cross-references come from the base-relocation table (every absolute address in this exe is relocated) plus direct `E8` calls, which makes them dependable for strings, globals, tables and function pointers.

Other tools:

- `tools/ff_tool.py` lists or extracts `.ff` archives.
- `tools/func_diff.py` compares two builds function by function.
- `tools/ow_inspect.py` identifies an install.

## Ghidra

1. Import `outwars.exe` with the defaults (PE, x86 LE 32-bit, image base `0x400000`), then run auto-analysis.
2. Run `tools/ghidra/ImportOutwarsSymbols.py` from the Script Manager and pick the CSV. It names functions, labels data, and adds plate and end-of-line comments.
3. Calling convention: Ghidra's stock Windows x86 spec has no Watcom register convention, so parameter recovery will be wrong for most game functions. Until we add a custom convention, use custom storage on the functions you work on (`EAX`, `EDX`, `EBX`, `ECX`, then stack).

The same CSV can feed IDA, Binary Ninja or rizin importers later. Keep the CSV as the source of truth, not any one tool's database.

## What is labelled so far

| Area | Functions |
| --- | --- |
| `.ff` archives | `ff_init`, `ff_open`, `ff_close`, `ff_open_entry`, `ff_read`, `ff_compare_names`, `ff_set_current`, `ff_open_shell_archive`, `ff_close_shell_archive` |
| Shell scripts | `shell_screen_load`, `spt_parse_file`, `spt_read_token`, `spt_keyword_id`, `g_sptKeywords`, `main_menu_event_handler` |
| CD and drives | `drive_is_cdrom`, `cd_next_cdrom_drive`, `cd_find_drive_by_label` (GOG-patched), `cd_detect_discs`, `cd_get_drive`, `cd_require_disc` |
| GOG patches | `gog_help_shellexecute`, `gog_patch_cd_finder`, the 17 redirected help call sites |
| Missions | `mission_reset_state`, `mission_alloc_buffer`, `mission_read_file`, `mission_free_buffer`, `mission_load`, `mission_load_entities` (the whole `.MIS` walk, see data-files.md), `unit_orders_parse`, `mission_load_world`, `mission_load_text`, `units_load`, `net_game_active`, plus the tables they fill (`g_triggers`, `g_actions`, `g_navPoints`, spawn lists) |
| World files | `world_load_ramps` (`.RPC` ramps and `.GPC` groups), `g_world` |
| Mission scripting | `triggers_update`, `trigger_match`, `action_run`, `voice_play`, `hud_show_text` |
| Units and objects (guesses) | `unit_create`, `unit_get`, `unit_activate`, `unit_kill`, `unit_set_invulnerable`, `unit_set_dormant`, `unit_join_player`, `unit_give_item`, `object_create`, `ctf_flag_create`, `cyball_create`, `pickup_create` |
| Runtime | `start`, `fopen`, `strcmp`, `strncpy`, `strrchr`, `sprintf`, `path_join`, and 268 import thunks |

## Names from the developers' logs

`units.ff` holds two debug logs that the developers left in the archive, `Brad.txt` and `Kirk.txt` (`tools/ff_tool.py list units.ff` shows them). The release exe prints none of these strings, so the logs are the only record we have of some original source names. Use them when naming the matching code, and record the source in the CSV's comment field.

| From | Names |
| --- | --- |
| `Brad.txt` | source file `winddraw.cpp`; `WinDDraw::initialize`, `WinDDraw::terminate`; `WinGame::OnActivateApp`; DirectDraw calls wrapped as `removeClipper` and `setCooperativeLevel`; "graphics update method" 0 and 4; "Sorted Display Modes" |
| `Kirk.txt` | game modes `GAME_MODE_REALTIME` and `GAME_MODE_SHELL`; keyboard mode `KEY_MODE_REALTIME`; `tweekInit`; `INPUTFIO` (input settings read from the registry); "MPC loading file" (what loads `.TPC` and `.DPC` files, and `sintab.dat` and `VGA8X8.FNT`, into RAM); `EnterMenuLoop`, `ExitMenuLoop`, `OnSysKeyDown` |

The developers' build sent this log to a monochrome monitor as well as to a file.

## Next

- The `.SPT` dispatch: which parser function handles which keyword, and the `Screen` structure it fills.
- `mission_load_world`: what `.GPC`/`.RPC` hold.
- The 19 effects of action kind 0 (the switch at `0x484EA8`), and action kind 5's structure table at `0xA0387C`.
- The renderer entry points: `DirectDrawCreate` callers, then the Direct3D interfaces reached through `QueryInterface`.
