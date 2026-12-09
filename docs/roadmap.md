# Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable entirely.

## Phase 0: survey (done)

- Fingerprinted the GOG 1.0 build and the April 1998 trial (`data/known-files.json`).
- Identified the toolchain (Watcom C/C++32) and documented every GOG patch ([binary-notes.md](binary-notes.md)).
- Compared the trial with retail: about 90% of functions are identical ([trial-vs-retail.md](trial-vs-retail.md)).
- Confirmed multiplayer is intact ([multiplayer.md](multiplayer.md)).
- `tools/ow_inspect.py` reports what any install contains; `tools/func_diff.py` compares builds.

## Phase 1: map the binary (in progress)

Done so far: the symbol map and its Ghidra importer, the `owre.py` cross-reference and disassembly helpers, the `.ff` archive layer, the `.SPT` tokenizer and keyword table, and the CD and drive code. Details in [reverse-engineering.md](reverse-engineering.md).


- Set up a disassembler project for the GOG exe and the trial with Watcom's register calling convention applied, and label the import thunks.
- Keep a plain-text symbol map in the repo, keyed to the GOG exe hash, and carry labels to the trial through function hashing.
- Find the subsystems: `.SPT` shell-script interpreter, `.ff` archive loader, `.MIS` mission loader, unit data (`.dpc`/`.tpc`), renderer (software and Direct3D), input, QMixer audio, MCI CD audio and movies, DirectPlay networking.
- Pin the Watcom version by compiling known C-library routines with candidate releases (10.0, 10.5, 10.6, 11.0) and comparing them against the linked copies.

## Phase 2: hook-and-replace runtime

- Load our own DLL into the original process, through a proxy DLL or a small launcher. GOG already occupies `ddraw.dll` and `_inmm.dll`, so pick a slot that doesn't fight its wrappers.
- Replace functions one at a time with C reimplementations. Small assembly thunks bridge Watcom's register convention (`EAX`, `EDX`, `EBX`, `ECX`) and the C calling conventions.
- Write that C 64-bit-clean from the start. The hook DLL must be 32-bit because the original exe is, but the same source builds the 64-bit standalone later ([handoff.md](handoff.md) lists the rules).
- Document each replaced function with its address and how it was tested.

## Phase 3: modernise subsystems

Each subsystem moves behind a platform layer (SDL2 by default), so nothing above it calls Windows directly. This is what keeps phase 4 cheap.

- **Renderer:** our own renderer layer in place of the game's DirectDraw and Direct3D code. OpenGL 3.3 comes first and SDL3's GPU API later, with a classic mode for parity and an enhanced mode with HD texture replacement ([renderer.md](renderer.md)).
- **Input:** raw mouse, modern controllers, rebinding.
- **Audio:** replace QMixer with a current 3D audio backend; CD audio from OGG.
- **Networking:** two transports. One is DirectPlay-compatible; the other is modern, needs no port forwarding and lets browser and desktop players meet ([multiplayer.md](multiplayer.md)). The modern transport uses libdatachannel (WebRTC).
- **Files:** case-insensitive lookup and path-separator translation. The shipped data mixes case (`Rag01.MIS`, `ANUB03.MIS`, `rag02.MIS`), and the code builds paths with backslashes, which only Windows forgives.

## Phase 4: standalone, on every platform

Once everything is replaced, build a 64-bit executable that needs only the original game data, as OpenJKDF2 does. Supporting several platforms is a goal from the start, not a late port:

- **Targets:** Windows, Linux and macOS, on x64 and arm64, Apple Silicon included. All of them are little-endian, like the file formats, so the readers need no byte swapping.
- **CI:** once the standalone build exists, build every target on every push so that no platform rots.
- **Browser play, similar to jkweb:**
  - **Build:** a WebAssembly build of the same code, drawing through WebGL 2.
  - **Game data:** read from the player's own copy, which stays on their machine. We never host or bundle game data.
  - **Main loop:** it has to hand control back to the browser every frame, so reimplemented code avoids blocking loops from the start.
  - **Multiplayer:** the modern transport only.
- **Later, if wanted:** further targets, the way OpenJKDF2 has added them over time.

## Modding tools

The only Outwars modding tool ever released is SingleTrac's own Mission Builder. Ours:

- **Mission editor.** The groundwork is done: `tools/mis_tool.py` decodes every shipped mission and rebuilds it byte for byte, and `--build` writes a mission from JSON, so missions can already be edited as text. Next:
  - check that missions saved by the original Mission Builder round-trip too, once the community shares a copy;
  - build a visual editor modelled on the Builder: nav points, models, units and pickups over the mission map, with triggers and actions in a list. It runs in the browser, next to browser play;
  - let OpenOutwars load custom missions from a folder of their own. That lifts the old rule that a custom mission had to reuse an existing mission's name.
- **Models: a Blender add-on, not a fork.** It will import and export the unit and structure files (`.dpc`), terrain (`.tpc`) and animations (`motion.ff`), and it gets written once those formats are decoded, which needs the file loaders rather than the whole decompilation. A fork would mean maintaining all of Blender's C and C++ against upstream for nothing an add-on can't do. The original pipeline, a customized MultiGen, is gone, and the add-on takes its place. The enhanced renderer can also take modern formats such as glTF for replacement models.
- **Archives.** `tools/ff_tool.py` lists and extracts `.ff` archives. Adding packing would let mods ship as archives.

## Down the road: a Zone-style lobby

Outwars was on Microsoft's Internet Gaming Zone; its readme asks for Internet Explorer 4.01 for Zone play ([multiplayer.md](multiplayer.md)). The goal is to do what jediknight.zone does for Jedi Knight: a lobby with the Zone's look and feel.

- **Rooms, chat and game lists** in the Zone's style, both on the web and inside the game.
- **One service.** It grows out of the lobby and signalling service that the modern transport needs anyway, so there is only one thing to host.
- **Joining from the lobby.** OpenOutwars and the browser build join directly from the lobby. The original exe could join too: it imports DirectPlay's lobby API, which is how the Zone launched games, but that needs the retail application GUID (an open thread).
- **Our own name and artwork.** Evoke the Zone's style without Microsoft's names or logos.

## Matching decompilation (optional, parallel)

A byte-matching decomp is possible later but needs the exact Watcom release and flags first. Watcom emits OMF object files, which common matching tools don't read, so that tooling would need work.

## Next steps

1. Map the `.SPT` keyword dispatch onto its parser functions and the `Screen` structure.
2. Find where the structure ids that `.MIS` triggers and actions use (4003, 4901) are defined; the mission's `structs\NAME.dpc` is the likeliest place. Then decode `.DPC` and `.TPC`. (Done so far: the `.MIS` layout and its trigger and action kinds, which `tools/mis_tool.py --script` prints, and the `.RPC` ramp and `.GPC` group files, which `tools/ramp_tool.py` reads.)
3. Recover the retail DirectPlay application GUID and ship a `.reg` file for lobby launchers.
4. A live TCP/IP test between two GOG installs, including the CD/Spawn rule.
5. Classify the 246 functions that differ between trial and retail: trial gating or fixes?
6. Record hashes of the retail CD exe, from anyone who has the discs.
