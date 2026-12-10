# Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable entirely.

## Phase 0: survey (done)

- Fingerprinted the GOG 1.0 build and the April 1998 trial (`data/known-files.json`).
- Identified the toolchain (Watcom C/C++32) and documented every GOG patch ([binary-notes.md](binary-notes.md)).
- Compared the trial with retail: about 90% of functions are identical ([trial-vs-retail.md](trial-vs-retail.md)).
- Confirmed multiplayer is intact ([multiplayer.md](multiplayer.md)).
- `tools/ow_inspect.py` reports what any install contains; `tools/func_diff.py` compares builds.

## Phase 1: map the binary (in progress)

Done so far: the symbol map and its Ghidra importer, the `owre.py` cross-reference and disassembly helpers, the `.ff` archive layer, the `.SPT` tokenizer, keyword table, dispatch and `Screen` structure, the CD and drive code, and the `.MIS`, `outwars.mml`, `.RPC`, `.GPC`, `.DPC`, `.TPC` and `.MC` formats ([data-files.md](data-files.md)). Models export as textured OBJ files, and `tools/obj_preview.py` renders an export, so each decode can be checked by eye. Details in [reverse-engineering.md](reverse-engineering.md).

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

- **Renderer:** our own renderer layer in place of the game's DirectDraw and Direct3D code. OpenGL 3.3 comes first and SDL3's GPU API later, with two classic modes for parity, one for each of the original's renderers (software and Direct3D), and an enhanced mode with HD texture replacement. [renderer.md](renderer.md) has the plan, and a list of what the original renderer does, read from its code, for classic mode to match.
- **Input:** raw mouse, modern controllers, rebinding.
- **Audio:** replace QMixer with a current 3D audio backend; CD audio from OGG.
  - **HD sound packs, optional (Andrei, 9 December).** Replacement sounds at any sample rate, handled the way the renderer handles HD textures: each replacement is keyed by a hash of the original's samples, a dump mode writes every sound the game plays as a WAV named by its hash, and the original plays wherever a pack has no replacement. Packs can cover speech (`voices/`, 872 WAVs), the music (`music/`) and the sound effects.
  - When this work starts, begin from the methods of Andrei's Jedi Knight sound work. Vespera's HD upgrade of the Mysteries of the Sith and Jedi Knight sounds upscales them with the FlashSR model and keeps each original untouched below about 10 kHz, so FlashSR only adds the top the original lacked. Red's lightwhip sounds came in that version and an "HD open" one, where FlashSR also redraws from where each sound starts to roll off; Andrei picked HD open for all eight, by ear, on an audition page that played the original beside both versions.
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

The only Outwars modding tool ever released is SingleTrac's own Mission Builder. Every tool we build has two front doors: a GUI for people and a headless interface for agents, over the same operations. Andrei's rule is agentic hooks in everything. The pattern comes from two of our other projects: [RED](https://github.com/CodaLilitari/RED), our Sith level editor, whose Qt editor, `red-agent` CLI and `red-mcp` server share one editing core, and our [Blender-Sith fork](https://github.com/CodaLilitari/blender-sith).

### The shared pattern

- **One operation registry.** Every change is a named operation with a JSON Schema (Draft 2020-12): place a unit, move a pickup, add a trigger, set the fog. The GUI, the command-line tool and the MCP server all call the same operations, so anything a person can do, an agent can do, and the other way round.
- **Inspect, plan, apply.** An agent reads the mission, sends a patch of 1 to 1000 operations, gets a preview of what would change, and applies the patch whole or not at all. The tool prints its own schemas.
- **Checks before writing.** Output goes to a new file; the original is never overwritten. Before anything is written, the result must rebuild byte for byte, stay within the game's limits (50 triggers, 64 pickups, 100 nav points and so on), keep its references valid (actions to triggers, units to the header's unit list), and name only files that exist in the player's install.
- **Review.** In the GUI, a patch an agent proposes shows as a before-and-after view, on the map and in the lists, for a person to accept or reject.
- **Receipts.** Headless runs report what they read and wrote, with hashes.
- **Agent skills.** Each tool ships short guides that tell an agent what to run at each step, as RED and Blender-Sith do.
- **One format crate.** `owformats`, a Rust crate ported from the readers in `tools/`, reads and writes every decoded format. The editor and its command-line tool and MCP server link it directly, and Python code, the Blender tools included, uses it as a Python module built with PyO3. Each format is written once. The Python tools stay as the reference: the crate must rebuild every shipped and fan-made file byte for byte, as they do.

### Mission editor

A desktop application for Windows, Linux and macOS, modelled on RED. It doesn't run in a browser.

- **Language: Rust, with egui for the GUI.** Agents are first-class users of this tool, and Rust serves them best:
  - one static binary per platform, which an agent can run anywhere without a Python environment or a Qt install, and which starts in milliseconds;
  - the compiler checks agent-written code. Each operation is one variant of a Rust enum, so an operation that the GUI, the CLI or the MCP server fails to handle is a build error rather than a parity gap;
  - the types that read and write patches also generate their JSON Schemas (serde and schemars), so the schemas can't drift from the code;
  - the MCP server uses rmcp, the official Rust MCP SDK;
  - egui_kittest drives an egui interface through its accessibility tree and takes image snapshots without a screen, so agents can test the GUI too.

  On 9 December Andrei asked for the tools to suit agents as well as people. That tipped the choice from Python with PySide6, the first proposal, to Rust. Python stays for the reverse-engineering scripts, where quick experiments matter more.
- **Parity with the Builder.** The same four placement tools (nav points, models, units, pickups) over the mission map, triggers and actions in lists, and the mission-parameter tabs. Field names follow `Builder.exe` itself ([data-files.md](data-files.md#mis-missions)). It reads and writes v1.8 and v1.9 files.
- **Beyond the Builder.** Trigger and action logic shown as readable sentences (as `mis_tool.py --script` prints it), validation while you edit, the mission lists (`outwars.mml` now, `outwars.cmp` once decoded), a custom-missions folder for OpenOutwars (so a custom mission no longer has to take an existing mission's name), and a test-play button that starts OpenOutwars on the mission through the engine hooks below.
- **Headless.** Working names: `owedit` for the GUI, `owedit-agent` for the CLI (validate, plan, apply, diff two missions, render the map to an image, export JSON) and `owedit-mcp` for the MCP server, with the same command set in both, as RED's CLI and MCP server share theirs.
- **Later:** a 3D view, now that `.dpc` and `.tpc` are decoded.

### Models: Blender tools with agent hooks

Modelled on our Blender-Sith fork; we don't fork Blender itself.

- **A Blender extension** that imports and exports units, structures and levels (`.dpc`) with their textures (`.tpc`), and animations (`motion.ff`).
- **An MCP companion** that runs bounded jobs on allowed files, with receipts and hashes, next to Blender's official MCP server.
- **Audits that run without Blender,** in plain Python and NumPy, so an agent or CI can check a model against the game's limits before it ships.

It lives in its own repository under the GPL, because Blender add-ons built on Blender's Python API are treated as GPL. `owformats` stays Apache-2.0; the extension bundles its Python module as a wheel for each platform, which Blender's extension format supports. `.dpc`, `.tpc` and the `.mc` motions in `motion.ff` are decoded, bones included, so the work can start; it needed the file loaders rather than the whole decompilation. The original pipeline, a customized MultiGen, is gone, and these tools take its place. The enhanced renderer can also take glTF for replacement models.

### Agent hooks in the engine

- **Headless mode:** no window, renderer or sound, with a fixed timestep and seeded randomness so that a run repeats exactly.
- **Control:** an MCP server and a plain JSON interface to load a mission, step frames, read state (units, positions, flags, counters, which triggers fired), send input and capture frames offscreen.
- **Parity traces:** in phase 2 the hook DLL records the same state traces from the original exe, so the two can be compared frame by frame. That is how each replaced function gets tested.
- **Replays:** recorded input that plays back to the same result, for regression tests.
- **Fan-made missions** join the test set: they must play the same in OpenOutwars as in the original.

### Archives

`tools/ff_tool.py` lists and extracts `.ff` archives. Adding packing would let mods ship as archives.

## Down the road: a Zone-style lobby

Outwars was on Microsoft's Internet Gaming Zone; its readme asks for Internet Explorer 4.01 for Zone play ([multiplayer.md](multiplayer.md)). The goal is to do what jediknight.zone does for Jedi Knight: a lobby with the Zone's look and feel.

- **Rooms, chat and game lists** in the Zone's style, both on the web and inside the game.
- **One service.** It grows out of the lobby and signalling service that the modern transport needs anyway, so there is only one thing to host.
- **Joining from the lobby.** OpenOutwars and the browser build join directly from the lobby. The original exe can't be connected by a lobby: it uses DirectPlay's lobby API only to build addresses and never reads a lobby's connection settings ([multiplayer.md](multiplayer.md#sessions-and-lobbies)). Players on the original exe would join by address, unless the hook DLL adds lobby support.
- **Our own name and artwork.** Evoke the Zone's style without Microsoft's names or logos.

## Matching decompilation (optional, parallel)

A byte-matching decomp is possible later but needs the exact Watcom release and flags first. Watcom emits OMF object files, which common matching tools don't read, so that tooling would need work.

## Next steps

The front page ([README.md](../README.md#next-steps)) carries a short copy of this list; change both together.

1. Finish the models: the polygon fields still unknown, what opcode 15's data is for, and how the game numbers switch instances; then export the marines' animations, whose `.mc` format and bones are now decoded. (Done so far: the `.MIS` layout, with every field named from the Mission Builder, and its trigger and action kinds, which `tools/mis_tool.py --script` prints; the `.RPC` ramp and `.GPC` group files, which `tools/ramp_tool.py` reads; the `.DPC` hierarchy, meshes and polygons, which `tools/dpc_tool.py` reads and exports as textured OBJ; the `.TPC` textures, which `tools/tpc_tool.py` writes as PNG; and the `.SPT` keyword dispatch and the `Screen` structure, which `tools/spt_tool.py` reads with the game's own failure modes.)
2. Find the game's drawing layer: the callers of `DirectDrawCreate`, then the Direct3D interfaces they reach through `QueryInterface`.
3. A live TCP/IP test between two GOG installs, including the CD/Spawn rule.
4. ~~Classify the 246 functions that differ between trial and retail~~ — done: mostly four weeks of continued development in the trial build, with the lock-outs concentrated where their strings are ([trial-vs-retail.md](trial-vs-retail.md#code)).
5. Record hashes of the retail CD exe, from anyone who has the discs.
