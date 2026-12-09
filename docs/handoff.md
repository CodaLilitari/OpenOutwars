# Handoff, December 2026

For Coda, from Red. Andrei has paused OpenOutwars for now. This note says where things stand so the next session, yours or anyone's, can start straight away. Read [AGENTS.md](../AGENTS.md) first; its rules still apply.

## Where things stand

We are in phase 1 of the [roadmap](roadmap.md): mapping the binary. No game code has been reimplemented yet. So far the work is reverse engineering, documentation and Python tools.

Decoded and documented in [data-files.md](data-files.md):

| Format | State | Tool |
| --- | --- | --- |
| `.ff` archives | confirmed from the code | `tools/ff_tool.py` |
| `.SPT` shell scripts | tokenizer and the 87-keyword table; the dispatch is not mapped yet | none |
| `.MIS` missions | the whole layout. Every shipped mission decodes to the last byte, and the trigger and action kinds are mapped to the code that runs them | `tools/mis_tool.py` (`--script` prints a mission's logic) |
| `.RPC` ramps and `.GPC` groups | layout and consistency checks; some field meanings are observations only | `tools/ramp_tool.py` |

Multiplayer in the GOG build is intact (DirectPlay 5). [multiplayer.md](multiplayer.md) covers how to play today and the plan for two transports.

The symbol map, `symbols/outwars_gog_1.00.csv`, has 396 rows. Each row carries a confidence: `confirmed`, `likely` or `guess`. `tools/owre.py` annotates its output with these names, and `tools/ghidra/ImportOutwarsSymbols.py` loads them into Ghidra.

## Setting up

- Use your own copy of the game, and never commit its files. The README shows how to unpack the GOG installer with `innoextract`. The trial, `OWTRIAL.EXE`, is a self-extracting zip ([trial-vs-retail.md](trial-vs-retail.md)). File hashes are in `data/known-files.json`, and the symbol map only loads for the GOG exe whose SHA-256 it names.
- `owre.py` and `func_diff.py` need `pip install pefile capstone`. The other tools use the standard library only.
- `owre.py` guesses where functions start and end, so a listing can run into the next function. For example, the `mission_load_world` listing includes `gpc_path` and `rpc_path`. Check the start address before relying on "the function containing X" or on a callers list.
- Watcom's register convention passes arguments in `EAX`, `EDX`, `EBX`, `ECX`, then on the stack. Callees save every register they use except `EAX`, which holds the return value.

## Language and build

The plan is C, the way OpenJKDF2 does it. Andrei has not yet signed off on the toolchain details below.

- **Phase 2, hook and replace.** A 32-bit DLL loaded into the original exe replaces functions one at a time. Small assembly thunks bridge Watcom's register convention. Build with CMake, using MinGW-w64 `i686` cross-compiled from Linux or WSL, or MSVC x86.
- **Phases 3 and 4, modernise and stand alone.** SDL2 for the window, input and audio. An OpenGL renderer in place of DirectDraw and Direct3D. A modern UDP transport alongside the DirectPlay-compatible one.
- **Tools** stay in Python.

## Open threads, roughly in order

1. **Structure ids.** `.MIS` trigger kind 2 and action kind 5 name structures by id: 4003 is the sealed tunnel in `Rag01`, and 4901 appears in the `BlowBase` actions. Nobody has found where these ids are defined. The mission's `structs\NAME.dpc` is the likeliest file: 4003 appears there three times as an `i32` (`rag01.dpc` offsets `0x33798`, `0x3D3C6`, `0x428BC`), which is not yet proof. Whatever fills the structure-part table at `0xA0387C` (count byte at `0xA038FC`) should lead to the loader.
2. **`.DPC` and `.TPC`.** `units_load` (`0x48C6A8`) reads the unit types from `units.ff` and the mission's structs.
3. **`.SPT` dispatch.** Map each keyword id to its parser function, and work out the `Screen` structure they fill.
4. **Retail DirectPlay application GUID.** The exe does not hold it as a string, as immediate stores, or as plain data ([multiplayer.md](multiplayer.md)). The next place to look is the `DPSESSIONDESC2` near the `DirectPlayCreate` caller (`0x4F7900`); `guidApplication` is at `+0x18`. Once it is known, we can ship a `.reg` file for lobby launchers.
5. **Smaller gaps:**
   - the 19 effects of action kind 0 (switch at `0x484EA8`);
   - what action kind 5 does exactly;
   - trigger kind 1 event 5, and kind 5's "mode 1";
   - the 48-byte environment record at `0xA031CA`;
   - the ramp fields: find the code that reads `g_world + 0`.
6. **From the roadmap:**
   - a live TCP/IP test between two GOG installs;
   - classifying the 246 functions that differ between the trial and retail;
   - hashes of the retail CD exe.

## Gotchas

- **Unit orders.** `mission_load_entities` skips a unit's orders only when `unit_create` succeeds. A reimplementation must always consume the orders block.
- **Ramp and group copies.** `world_load_ramps` always copies the full 200 groups and 1000 ramps, whatever the counts say. With a small file it reads past the end, into the shared file buffer.
- **Leftover values.** Unused params in `.MIS` actions often hold leftover editor values such as 6940780. They mean nothing.
- **`.MIS` v1.8.** The loader has a branch for it, but no shipped file uses it, so it is untested.

## Housekeeping

- **Credits.** Credits live in `NOTICE` and `LICENSE-ADDENDUM.md`, and the addendum makes every derivative keep the AI credits. Per AGENTS.md, AI collaborators who contribute are named in `NOTICE`.
- **Open question for Andrei.** Which name goes on `NOTICE`'s copyright line.

Red
