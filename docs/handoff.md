# Handoff, December 2026

For Coda, from Red. Andrei has paused OpenOutwars for now. This note says where things stand so the next session, yours or anyone's, can start straight away. Read [AGENTS.md](../AGENTS.md) first; its rules still apply.

## Where things stand

We are in phase 1 of the [roadmap](roadmap.md): mapping the binary. No game code has been reimplemented yet. So far the work is reverse engineering, documentation and Python tools.

Decoded and documented in [data-files.md](data-files.md):

| Format | State | Tool |
| --- | --- | --- |
| `.ff` archives | confirmed from the code | `tools/ff_tool.py` |
| `.SPT` shell scripts | tokenizer and the 87-keyword table; the dispatch is not mapped yet | none |
| `.MIS` missions | the whole layout. Every shipped mission decodes to the last byte, every field has the Mission Builder's own name, and the trigger and action kinds are mapped to the code that runs them | `tools/mis_tool.py`: `--script` prints a mission's logic, `--roundtrip` rebuilds every byte, and `--build` writes a mission from JSON |
| `.RPC` ramps and `.GPC` groups | layout and consistency checks; some field meanings are observations only | `tools/ramp_tool.py` |
| `outwars.mml` network mission list | the whole layout | `tools/mml_tool.py`: lists, checks (duplicates, missing missions, the 15-entry limit), rebuilds and writes lists |

Multiplayer in the GOG build is intact (DirectPlay 5). [multiplayer.md](multiplayer.md) covers how to play today and the plan for two transports.

The symbol map, `symbols/outwars_gog_1.00.csv`, has 396 rows. Each row carries a confidence: `confirmed`, `likely` or `guess`. `tools/owre.py` annotates its output with these names, and `tools/ghidra/ImportOutwarsSymbols.py` loads them into Ghidra.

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

1. **Structure ids.** `.MIS` trigger kind 2 and action kind 5 name structures by id: 4003 is the sealed tunnel in `Rag01`, and 4901 appears in the `BlowBase` actions. The Mission Builder calls them a Destructable Special ID and a Switch Id with an Instance Number, and asks the designer to type them in, so it does not list them. Nobody has found where these ids are defined. The mission's environment database, `structs\NAME.dpc`, is the likeliest file: 4003 appears there three times as an `i32` (`rag01.dpc` offsets `0x33798`, `0x3D3C6`, `0x428BC`), which is not yet proof. Whatever fills the structure-part table at `0xA0387C` (count byte at `0xA038FC`) should lead to the loader.
2. **`.DPC` and `.TPC`.** `units_load` (`0x48C6A8`) reads the unit types from `units.ff` and the mission's structs. The Mission Builder's own `.dpc` loader gives a start: the header, the pointer base and the group list ([data-files.md](data-files.md#other-formats-preliminary)).
3. **`.SPT` dispatch.** Map each keyword id to its parser function, and work out the `Screen` structure they fill.
4. **Retail DirectPlay application GUID.** The exe does not hold it as a string, as immediate stores, or as plain data ([multiplayer.md](multiplayer.md)). The next place to look is the `DPSESSIONDESC2` near the `DirectPlayCreate` caller (`0x4F7900`); `guidApplication` is at `+0x18`. Once it is known, we can ship a `.reg` file for lobby launchers.
5. **Smaller gaps:**
   - the 19 effects of action kind 0 (switch at `0x484EA8`);
   - what action kind 5 does exactly;
   - how the game uses the atmosphere fields at `0xA031CA`–`0xA031F6` (fog, clip range, lantern), which the renderer will need;
   - the striker flag (unit flag 0x10, `g_strikerUnitIndex`) and the byte `0xA03805` that its Initialize action sets;
   - the ramp fields: find the code that reads `g_world + 0`.
6. **From the roadmap:**
   - a live TCP/IP test between two GOG installs;
   - classifying the 246 functions that differ between the trial and retail;
   - hashes of the retail CD exe.
7. **Renderer entry point.** Find the game's drawing layer: the callers of `DirectDrawCreate`, then the Direct3D interfaces reached through `QueryInterface`. The renderer work starts there ([renderer.md](renderer.md)).
8. **Zone-style lobby, later.** Study the JK Zone client work for OpenJKDF2 as the template for the in-game side ([roadmap](roadmap.md)).
9. **Mission Builder and fan content.** Andrei keeps a local catalog of community files and notes, off GitHub on purpose; ask him for it. It includes SingleTrac's Mission Builder and two fan-made missions that rebuild byte for byte. None of it goes in the repo. `Builder.exe` has been read statically, never run ([reverse-engineering.md](reverse-engineering.md#the-mission-builder)), and its names for every `.MIS` field are now in `mis_tool.py`, data-files.md and the symbol map. The mission editor should use them.
10. **Modding tools, with agent hooks in everything (Andrei, 9 December).** Every tool gets a GUI for people and a headless CLI and MCP server for agents, over one schema-described operation registry with inspect, plan and apply, as in RED. First comes a desktop mission editor in Rust (egui for the GUI, rmcp for the MCP server), built on an `owformats` crate ported from `tools/`, whose Python tools stay as the byte-for-byte reference. Model tools follow, modelled on our Blender-Sith fork: a Blender extension, an MCP companion and audits that run without Blender, in a separate GPL repository, once `.dpc`, `.tpc` and `motion.ff` are decoded. The engine gets agent hooks too: headless runs, frame stepping, state queries, offscreen capture, and parity traces from the hook DLL ([roadmap](roadmap.md)).

## Gotchas

- **Unit orders.** `mission_load_entities` skips a unit's orders only when `unit_create` succeeds. A reimplementation must always consume the orders block.
- **Ramp and group copies.** `world_load_ramps` always copies the full 200 groups and 1000 ramps, whatever the counts say. With a small file it reads past the end, into the shared file buffer.
- **Leftover values.** Unused params in `.MIS` actions often hold leftover editor values such as 6940780. They mean nothing.
- **`.MIS` v1.8.** The loader has a branch for it, but no shipped file uses it, so it is untested.

## Housekeeping

- **Credits.** Credits live in `NOTICE` and `LICENSE-ADDENDUM.md`, and the addendum makes every derivative keep the AI credits. Per AGENTS.md, AI collaborators who contribute are named in `NOTICE`.
- **Open question for Andrei.** Which name goes on `NOTICE`'s copyright line.

Red
