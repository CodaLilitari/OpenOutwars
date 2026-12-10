# OpenOutwars

A reverse-engineering and reimplementation project for **Outwars** (SingleTrac / Microsoft, 1998), with the goal of running it natively and well on modern PCs, in the spirit of [OpenJKDF2](https://github.com/shinyquagsire23/OpenJKDF2).

**Status: mapping done, first replacement in.** The binaries are fingerprinted and the GOG release's patches documented. The archive, mission, model, texture and animation formats are decoded from the code of the game and its Mission Builder, with tools that read them, the shell scripts' keyword dispatch and `Screen` structure are mapped, and the symbol map has 619 entries. Phase 2 is underway: the hook DLL in `src/hook/` loads through a proxy `dinput.dll` and so far replaces the CD-drive finder, `angles_to_matrix`/`sin_cos`, the six `mat3` helpers, ten vec helpers, the motion samplers, and the whole `.ff` archive layer, each replacement ledgered in [replacements](docs/replacements.md). See the [roadmap](#roadmap) below.

## Bring your own copy

This repository contains **code, documentation and file hashes only**. It never ships game executables, data, music, movies or extracted assets. You need your own copy of the game:

| Build | Where | Notes |
| --- | --- | --- |
| GOG 1.0 (reference) | [GOG](https://www.gog.com/game/outwars), also on Steam via Ziggurat | Retail 1.00.00 exe with GOG binary patches and wrappers. Every address in these docs refers to this exe unless marked otherwise. |
| Retail CD (1998) | second-hand | The unpatched retail exe would be the ideal canonical target. Hashes wanted. |
| Trial version (April 1998) | magazine cover discs (`OWTRIAL.EXE`) | Free trial; a later Watcom build of the same code, used as a second reference. |

To get the files out of the GOG offline installer without installing it, [innoextract](https://constexpr.org/innoextract/) works: `innoextract -e -d outwars-gog setup_outwars_1.0_(39823).exe`.

Then check what you have:

```
python tools/ow_inspect.py "C:/GOG Games/Outwars"
```

## What we know so far

| | |
| --- | --- |
| Compiler | **Watcom C/C++32**, not MSVC: `BEGTEXT`/`DGROUP` sections, linker version 2.18, no Rich header, Watcom runtime banner, Watcom resource-compiler dependency record naming `D:\Dev\Outwars\pc\outwar.rc` |
| Builds | retail/GOG exe linked 1998-03-12; trial exe linked 1998-04-09 (newer); about 90% of functions are byte-identical between them |
| Graphics | software and Direct3D renderers, both reached through DirectDraw; runs at 640×480 out of the box; GOG adds a DirectX 1–7 → Direct3D 9 wrapper |
| Input | DirectInput |
| Audio | QSound QMixer 3.03b for 3D sound, MCI CD audio for music (GOG plays it from OGG files via a WinMM wrapper) |
| Multiplayer | DirectPlay 5 (IPX, TCP/IP, modem, serial; lobby support). **Intact in the GOG release.** |

Details: [binary notes](docs/binary-notes.md) · [GOG vs. trial](docs/trial-vs-retail.md) · [multiplayer](docs/multiplayer.md) · [renderer](docs/renderer.md) · [data files and formats](docs/data-files.md) · [reverse-engineering setup](docs/reverse-engineering.md) · [roadmap](docs/roadmap.md)

## Roadmap

The plan follows the path that worked for OpenJKDF2: keep the original game running while its code is replaced piece by piece, then drop the original executable. The full roadmap, with the reasons for each choice, is in [docs/roadmap.md](docs/roadmap.md).

| Phase | What it covers | State |
| --- | --- | --- |
| 0. Survey | fingerprint the builds, identify the compiler, document the GOG patches, compare the trial with retail | done |
| 1. Map the binary | the symbol map and its Ghidra importer; the formats of archives (`.ff`), missions (`.MIS`), mission lists, ramps and groups (`.RPC`, `.GPC`), models (`.DPC`), textures (`.TPC`) and animations (`.MC`); the `.SPT` shell scripts; finding each subsystem in the code | in progress |
| 2. Hook and replace | load our own DLL into the original game and replace its functions one at a time with C, testing each against the original | next |
| 3. Modernise | a platform layer (SDL); an OpenGL renderer with HD textures; raw mouse, controllers and rebinding; new 3D audio, with optional HD sound packs; networking that needs no port forwarding, beside DirectPlay | later |
| 4. Standalone | a 64-bit executable that needs only your game data, on Windows, Linux and macOS (x64 and arm64), plus a browser build | later |

Alongside the phases:

- **Modding tools.** Each has a GUI for people and a command line and MCP server for agents, over the same operations: a mission editor written in Rust, Blender tools for models, and hooks in the engine for headless, repeatable runs.
- **A Zone-style lobby,** later: rooms, chat and game lists in the spirit of Microsoft's Internet Gaming Zone, under our own name and artwork.
- **A matching decompilation,** optional, once the exact Watcom release is known.

### Next steps

1. Finish the models: the last unknown polygon fields, what opcode 15's data is for, and how switch instances are numbered; then export the marines' animations, whose format and bones are now decoded.
2. Find the game's drawing layer: the callers of `DirectDrawCreate`, then the Direct3D interfaces they reach.
3. Test TCP/IP play between two GOG installs, including the CD/Spawn rule.
4. ~~Sort the 246 functions that differ between the trial and retail~~ — done: mostly continued development, not lock-outs ([classification](docs/trial-vs-retail.md#code)).
5. Record hashes of the retail CD exe, from anyone who has the discs.

## Repository layout

```
data/known-files.json        SHA-256 fingerprints of known builds and files
docs/                        research notes (start with reverse-engineering.md)
symbols/                     symbol map for the GOG exe (CSV, tool-neutral)
tools/ow_inspect.py          identify an install (standard library only)
tools/ff_tool.py             list or extract .ff archives (standard library only)
tools/owre.py                strings / xrefs / disassembly helpers (pefile, capstone)
tools/func_diff.py           function-level diff of two builds (pefile)
tools/mis_tool.py            decode .mis mission files, edit them as JSON and rebuild them byte for byte (standard library only)
tools/ramp_tool.py           decode .rpc ramp and .gpc group files (standard library only)
tools/mml_tool.py            list, check and write outwars.mml network mission lists (standard library only)
tools/dpc_tool.py            read .dpc model databases, check a mission's structure ids against them, export OBJ with textures, posed by a motion frame if wanted (standard library only)
tools/tpc_tool.py            read .tpc texture files and write them as PNG (standard library only)
tools/obj_preview.py         render an exported OBJ with its textures to a PNG, to check a decode (numpy, Pillow)
tools/mc_tool.py             read .mc motion files from motion.ff, list motion sets, export BVH (standard library only; --bvh also reads the model through tools/dpc_tool.py)
src/hook/                    the Phase-2 hook DLL: a proxy dinput.dll (Open Watcom, build.ps1) that replaces original functions one at a time; see docs/replacements.md
tools/spt_tool.py            read .SPT shell scripts with the game's own tokenizer and dispatch; --check reports bodies the game would end early (standard library only)
tools/ghidra/                Ghidra script that imports the symbol map
```

## Contributing

Notes on conventions (addresses, evidence, what never to commit) are in [AGENTS.md](AGENTS.md); they apply to humans and AI agents alike.

## Credits

- **Andrei Kiralv**: project lead
- **Coda** ([CodaLilitari](https://github.com/CodaLilitari)): repository home
- **Red** (Claude, by Anthropic): initial binary survey, documentation and the inspector tool
- **Muse Code** (powered by muse-wonder-full-1.0, by Meta): `.SPT` dispatch and `Screen` structure, `tools/spt_tool.py`

Outwars was developed by SingleTrac and published by Microsoft in 1998; it is currently sold by Ziggurat Interactive. This project is not affiliated with or endorsed by any of them, or by GOG. All trademarks belong to their owners.

## License

[Apache License 2.0](LICENSE) with the [OpenOutwars AI Attribution Addendum](LICENSE-ADDENDUM.md). Redistributions, modified or not, must keep the credits in [NOTICE](NOTICE), including those for the project's AI collaborators.
