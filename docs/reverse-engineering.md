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
- `tools/dpc_tool.py` reads `.dpc` model databases: the header, the node hierarchy and its special ids.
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
| Units and objects (guesses) | `unit_create`, `unit_get`, `unit_activate`, `unit_kill`, `unit_set_invulnerable`, `unit_set_unarmed`, `unit_set_wounded`, `unit_join_player`, `unit_give_item`, `object_create`, `ctf_flag_create`, `cyball_create`, `pickup_create` |
| Runtime | `start`, `fopen`, `strcmp`, `strncpy`, `strrchr`, `sprintf`, `path_join`, and 268 import thunks |

## The Mission Builder

SingleTrac's Mission Builder came to players in the editor package `owedit.zip`: `Builder.exe`, SHA-256 `d057557c14a70b7fe1e118c4edc846ad595a475063fa30c240cdb2a61586dc0e`, 250,368 bytes, linked on 12 January 1998. It is not in the repo; Andrei's local catalog has it. Addresses in it are written `builder:0x…` (image base `0x400000`).

It is an MFC 4.0 program built with Microsoft's compiler, so it reads far more easily than the game. Its document class saves the mission through MFC's `CArchive`, and each dialog page moves its controls to and from the document through MFC's data exchange. It was read statically and never run: `pefile` for the dialog and string resources, `capstone` for the code. These are the places that name the `.MIS` fields; [data-files.md](data-files.md#mis-missions) uses the names.

| Address | What it is |
| --- | --- |
| `builder:0x412DD0` | the document's `Serialize`: writes the fields in file order; reads headers v1.4 to v1.9 |
| `builder:0x405BB0` | a text export with a label for each field. Per-record helpers: `0x401D50` trigger events, `0x401EA0` triggers, `0x402060` events (our actions), `0x402510` nav points, `0x4026C0` models (our objects), `0x402830` unit commands, `0x402D00` units |
| `builder:0x41AA40`, `0x41B7D0` | copy the mission into the dialog pages, and back |
| `builder:0x416B70`, `0x417310`, `0x417800`, `0x41A800`, `0x40AAC0`, `0x40F7E0`, `0x41D130` | data exchange of the General, Atmosphere, Map, Multi-Player, unit, pickup and time-trigger pages |
| `builder:0x401680`, `0x4018B0`, `0x401900`, `0x401C70` | names of formations, order targets, commands and unit flags |
| `builder:0x42E3E8`–`0x42E458` | names of suits, heavy weapons, mines, rifle attachments and squadmates |
| `builder:0x4030F0`, `0x4028C0`, `0x402730`, `0x402410` | defaults for a new mission, unit, order and nav point |
| `builder:0x40A230`, `0x409E30` | the `.dpc` loader, and the walker that fixes up the pointers in its node hierarchy |

The dialog templates give each control's label and position, which settles which of two boxes is which: minZ or maxZ, dimensions or offset.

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
