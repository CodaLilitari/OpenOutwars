# OpenOutwars Modding Tools

Cross-platform Rust + Python tooling for inspecting, validating, editing, rendering, and packing Outwars game data files (`.MIS`, `.FF`, `.DPC`, `.TPC`, `.MC`, `.MML`, `.GRY`, `.SPT`, `.CMP`) — replacing Windows-only `Builder.exe` with one shared format library, one operation registry, and three synchronized front doors (GUI, CLI, and MCP server).

## Architecture

```text
crates/owformats          (Apache-2.0 binary readers, writers, OBJ/BVH/PNG exporters)
  ├── crates/owformats-py (PyO3 cp310-abi3 Python extension module `owformats`)
  └── crates/owedit-core  (One MissionOp enum + Draft 2020-12 JSON Schemas + atomic inspect/plan/apply + validator + diff + PNG map renderer)
        ├── crates/owedit       (egui/eframe desktop mission editor + headless egui_kittest suite)
        ├── crates/owedit-agent (Scriptable CLI: inspect, validate, schemas, plan, apply, diff, render-map, export-json, pack-ff, unpack-ff)
        └── crates/owedit-mcp   (Official Rust `rmcp` MCP stdio server)

tools/ff_tool.py          (Python reference CLI with `pack` / `--pack` using exact `ow_ff_stricmp` sorting)
skills/owedit/SKILL.md    (Agent skill guide for CLI + MCP mission editing)
```

Every mission edit in `owedit`, `owedit-agent`, and `owedit-mcp` compiles against the exact same 21-variant `owedit_core::MissionOp` enum deriving `serde::{Serialize, Deserialize}` and `schemars::JsonSchema` (JSON Schema Draft 2020-12). Adding or modifying an operation is checked exhaustively at compile time across all three front doors.

## Crates & Formats

### `crates/owformats` (Apache-2.0)

Binary readers and writers tested byte-for-byte against `docs/data-files.md`, `tools/*_tool.py`, and read-only GOG assets (`OW_TEST_GAME_DIR=<dir> cargo test --workspace`):

| Format | Capabilities |
|---|---|
| `.MIS` (v1.8 & v1.9) | Full reader/writer, JSON serialization, `format_summary`, `format_script`, `describe_trigger`, `describe_action`, `describe_order` matching `tools/mis_tool.py --script` |
| `.FF` | Reader, fast table-info reader, and sorted packer using exact `ow_ff_stricmp` (`0x5000FB` / `src/hook/ff.c` unsigned A-Z fold) + sentinel record |
| `.DPC` | Bounds-checked opcode/node/geometry/heightfield reader & inspector, switch/volume ID tables, skeleton extraction, and OBJ/MTL export |
| `.TPC` | 8-bit paletted TIM + 256-color RGB555 palette reader/writer (with 4-byte record alignment), RGBA expansion (`0x10` transparency key), and PNG export |
| `.MC` | 19-vector skeletal motion clip reader/writer (including trailing padding preservation) and BVH export |
| `.MML` | Fixed 64-byte record multiplayer mission list reader/writer (preserving untouched post-NUL bytes while persisting edits) + filename validator |
| `.GRY` | Sound bank reader/writer preserving exact table layout, `0x00` separator, and `0x03287522` footer |
| `.SPT` | Shell UI script reader/parser (`parse_spt`, `SptScreen`) matching `tools/spt_tool.py` |
| `.CMP` | Campaign descriptor (`outwars.cmp`, 416-byte / `0x1A0` records) reader/writer preserving untouched post-NUL bytes while persisting field edits |

### `crates/owformats-py` (PyO3 `abi3-py310`)

Exposes `owformats` readers, writers, SHA-256 validators, OBJ/MTL, BVH, and PNG helpers to Python (`import owformats`) with zero runtime dependency on `libpython` headers at build time (`extension-module` + `abi3-py310`).

Build the release shared module and package a PEP-427 wheel outside the repository:

```bash
CARGO_TARGET_DIR=/tmp/ow-cargo-target cargo build -p owformats-py --release
```

The built `libowformats.so` can be packaged or imported as `owformats.abi3.so` in Python 3.10–3.14 (also suitable for bundling into the optional `wheels` slot of the GPL-3.0 `blender-outwars` extension).

### `crates/owedit-core`

- **21 `MissionOp` variants:** `place_unit`, `move_unit`, `remove_unit`, `place_model`, `move_model`, `remove_model`, `place_pickup`, `move_pickup`, `remove_pickup`, `place_nav_point`, `move_nav_point`, `remove_nav_point`, `add_trigger`, `update_trigger`, `remove_trigger`, `add_action`, `update_action`, `remove_action`, `set_mission_params`, `set_fog`, `set_atmosphere`.
- **Atomic `plan` / `apply` transactions:** 1..=1000 ops applied all-or-nothing to a clone before touching disk.
- **Safety guarantees:**
  - Always refuses to overwrite the original `.MIS` path (`EditError::OverwriteRefused`), including relative, non-existent `..` parent traversal, symlink, and Unix hardlink aliases.
  - Validates Outwars hard limits (`<= 50` triggers, `<= 200` actions, `<= 1000` units, `<= 1000` models, `<= 64` orders/unit, `<= 64` pickups, `<= 100` nav points, `<= 32` flags, `<= 32` counters, unit name `<= 31` chars, pickup ranges), internal entity/trigger/order references (refusing removal of referenced entities and reindexing higher references cleanly), optional `game_dir` asset & environment `.DPC` switch/volume cross-checks, and byte-for-byte re-serialization roundtrip before writing.
  - Emits structured SHA-256 read and read-back write receipts (`FileReceipt`, `ApplyReceipt`).
- **Map renderer (`render_mission_map_png`):** Pure-Rust top-down 2D PNG renderer showing grid, patrol routes, nav points, models, pickups, side-colored units with heading ticks, and optional before-and-after `MissionDiff` overlays.

### `crates/owedit-agent` (CLI)

```bash
owedit-agent inspect <mission.mis> [--game-dir DIR] [--json|--text]
owedit-agent validate <mission.mis> [--game-dir DIR] [--json|--text]
owedit-agent schemas [--name MissionOp|MissionPatch|...] [--out schemas.json]
owedit-agent plan <mission.mis> --patch <patch.json|-> [--game-dir DIR]
owedit-agent apply <mission.mis> --patch <patch.json|-> --out <new.mis> [--game-dir DIR]
owedit-agent diff <before.mis> <after.mis> [--json|--text]
owedit-agent render-map <mission.mis> --out <map.png> [--width 800] [--height 600] [--patch <patch.json>] [--game-dir DIR]
owedit-agent export-json <mission.mis> [--out <mission.json>]
owedit-agent pack-ff <out.ff> <input...>
owedit-agent unpack-ff <archive.ff> <out_dir>
```

### `crates/owedit-mcp` (Official `rmcp` MCP Server)

Runs over MCP stdio (`owedit-mcp`) using the official Rust `rmcp` SDK (`3.13`) and exposes 10 tools with live Draft 2020-12 input/output schemas:

- `inspect_mission`, `validate_mission`, `get_schemas`, `plan_patch`, `apply_patch`, `diff_missions`, `render_map`, `export_mission_json`, `pack_ff`, `unpack_ff`.

Example MCP client configuration:

```json
{
  "mcpServers": {
    "owedit": {
      "command": "/path/to/owedit-mcp"
    }
  }
}
```

### `crates/owedit` (`egui` Desktop Editor + `egui_kittest`)

Launch the desktop editor:

```bash
owedit [path/to/mission.mis] [--game-dir /path/to/outwars]
```

Features:

- Interactive 2D map canvas (zoom/pan, grid, patrol routes, entity markers) with 5 toolbar tools: **Select** (click/drag-to-move), **Place Nav Point**, **Place Model**, **Place Unit**, and **Place Pickup** — every edit routed through `owedit_core::MissionOp` with Undo support.
- Right tabbed inspector:
  - **Entities** (list, select, remove units/models/pickups/nav points)
  - **Triggers & Actions** (readable English sentences via `owformats::{describe_trigger, describe_action}` + Add/Remove)
  - **Mission Params** (`SetMissionParams`)
  - **Fog & Atmosphere** (`SetFog`, `SetAtmosphere`)
  - **Patch Review** (paste/load an agent `MissionPatch` JSON to inspect before-and-after changes visually on the 2D map and change lists, with **Accept Patch** and **Reject Patch**)
  - **MML & Custom** (`.mml` list editor + custom `.mis` directory browser)
  - **Validation** (live error/warning list, roundtrip check, and rebuilt SHA-256)
- Safe **Save As** (refuses to overwrite opened original) and **Test Play** launcher (`OPENOUTWARS_BIN` hook, stages a validated temporary `.mis`).

### `tools/ff_tool.py` Archive Packing

```bash
python3 tools/ff_tool.py pack out.ff dir_or_file1 [dir_or_file2 ...]
# or flag form:
python3 tools/ff_tool.py --pack out.ff dir_or_file1 [dir_or_file2 ...]
```

Uses Outwars's exact `ow_ff_stricmp` comparator (ASCII `A–Z` fold only, unsigned byte compare, sentinel record with `offset == total_size` and 40 zero bytes), producing byte-for-byte identical `.ff` archives when unpacking and repacking retail files.

## Building & Testing

Keep build outputs outside the repository using `CARGO_TARGET_DIR`:

```bash
# Synthetic test suite (0 skips without game files):
CARGO_TARGET_DIR=/tmp/ow-cargo-target cargo test --workspace

# Full byte-for-byte roundtrip & validation against a read-only Outwars install:
OW_TEST_GAME_DIR=/path/to/outwars-gog CARGO_TARGET_DIR=/tmp/ow-cargo-target cargo test --workspace

# Strict compiler checks:
CARGO_TARGET_DIR=/tmp/ow-cargo-target RUSTFLAGS="-D warnings" cargo test --workspace --all-targets

# Python tools test suite (both without and with OW_TEST_GAME_DIR):
python3 -m unittest discover -s tools/tests -v
OW_TEST_GAME_DIR=/path/to/outwars-gog python3 -m unittest discover -s tools/tests -v
```

Headless `egui_kittest` tests (`cargo test -p owedit`) drive the UI through AccessKit and check offscreen `wgpu` rendering without any X11/Wayland display (using Mesa Lavapipe software Vulkan when no GPU display is attached).
