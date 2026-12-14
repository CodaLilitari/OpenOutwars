---
name: owedit
description: Edit, inspect, validate, diff, render, and package OpenOutwars .MIS missions and .FF archives safely via owedit-agent CLI or owedit-mcp MCP server with atomic patches, Draft 2020-12 JSON Schemas, and SHA-256 receipts.
---

# `owedit` — OpenOutwars Mission Editing Skill

Use `owedit-agent` (CLI) or `owedit-mcp` (official `rmcp` MCP stdio server) whenever reading, auditing, or modifying Outwars `.MIS` mission files or `.FF` archives. Both front doors — plus the `owedit` desktop GUI — share one Rust enum (`owedit_core::MissionOp`), guaranteeing 100% schema, validation, and transaction parity.

## Mandatory Safety Rules

1. **Never overwrite an original `.MIS` file.** Both `owedit-agent apply` and `owedit-mcp apply_patch` refuse when `output_path` resolves to `input_path`. Always write to a new path (e.g. `my_arena_v2.mis`).
2. **Always run `inspect` -> `schemas` -> `plan` -> `apply`.** Never hand-edit raw `.MIS` binaries or guess field names.
3. **Pass `--game-dir` (`game_dir`) whenever an Outwars install is available.** That cross-checks `environment_file`, `unit_files`, `model_files`, `map_files`, and environment `.DPC` switch/volume IDs against real game assets.
4. **Verify SHA-256 receipts.** Confirm `apply`'s `input.sha256` matches the file you inspected and `output.sha256` matches `plan`'s `preview_output_sha256`.
5. **Respect Outwars hard engine limits (`docs/data-files.md` / `owformats::mis`):**
   - Units `<= 1000` (name `<= 31` chars, `<= 64` orders/unit), Models/objects `<= 1000`, Pickups `<= 64` (`visible_range` in `-4000..=4000`, `collision_range` in `0..=50`), Nav points `<= 100`, Triggers `<= 50`, Actions `<= 200`, Flags `<= 32`, Counters `<= 32`.
   - Removing a referenced unit, model, nav point, or trigger is refused atomically; removing an unreferenced item cleanly reindexes all higher references.
   - Every placed unit/model needs its `(file, type)` entry in header `unit_files`/`model_files` (`auto_include: true` handles this automatically).

## Standard Agent Workflow

### Via `owedit-agent` CLI

```bash
# 1. Inspect mission summary, readable English script, bounds, and SHA-256
owedit-agent inspect path/to/mission.mis --game-dir /path/to/outwars

# 2. Fetch Draft 2020-12 JSON Schemas for MissionOp / MissionPatch
owedit-agent schemas --name MissionPatch

# 3. Dry-run a patch JSON (1..=1000 ops) — checks limits, refs, roundtrip, and diff
owedit-agent plan path/to/mission.mis --patch patch.json --game-dir /path/to/outwars

# 4. Preview before-and-after spatial overlay as a top-down PNG
owedit-agent render-map path/to/mission.mis --patch patch.json --out preview.png

# 5. Apply atomically to a NEW output path and read SHA-256 receipts
owedit-agent apply path/to/mission.mis --patch patch.json --out new_mission.mis --game-dir /path/to/outwars

# 6. Diff original vs new mission
owedit-agent diff path/to/mission.mis new_mission.mis
```

### Via `owedit-mcp` (MCP stdio)

| MCP Tool | Purpose |
|---|---|
| `inspect_mission` | Summary, English trigger/action/order script, bounds, validation, input SHA-256 |
| `validate_mission` | Hard limits, internal refs, optional `game_dir` asset/DPC checks, byte-for-byte rebuildability |
| `get_schemas` | Draft 2020-12 JSON Schemas for `MissionOp`, `MissionPatch`, and all report types |
| `plan_patch` | Atomic dry-run of 1..=1000 ops; returns `MissionDiff`, `ValidationReport`, `preview_output_sha256` |
| `apply_patch` | Atomic write to a NEW `output_path` (refuses overwrite); returns input & output SHA-256 receipts |
| `diff_missions` | Structured counts, field changes, spatial changes, and logic changes between two `.MIS` files |
| `render_map` | Top-down 2D mission map PNG (optional before-and-after `patch` overlay; file receipt and/or base64) |
| `export_mission_json` | Full structured JSON representation of a `.MIS` file |
| `pack_ff` / `unpack_ff` | Exact `ow_ff_stricmp`-sorted `.FF` archive packing and flat-filename unpacking with SHA-256 receipts |

## `MissionPatch` JSON Format (`owedit_core::MissionOp`)

A `MissionPatch` contains an optional `description` and `ops` (1 to 1000 operations). All 21 variants:

- **Units:** `place_unit`, `move_unit`, `remove_unit`
- **Models:** `place_model`, `move_model`, `remove_model`
- **Pickups:** `place_pickup`, `move_pickup`, `remove_pickup` (items: `2500` grenade, `2510` mines, `2520` rifle, `2530` missile, `2600` health, `2610` armor, `2630` cloak)
- **Nav points:** `place_nav_point`, `move_nav_point`, `remove_nav_point`
- **Triggers:** `add_trigger`, `update_trigger`, `remove_trigger`
- **Actions:** `add_action`, `update_action`, `remove_action`
- **Parameters & Environment:** `set_mission_params`, `set_fog`, `set_atmosphere`

Example `patch.json`:

```json
{
  "description": "Add health pickup and enable light blue fog",
  "ops": [
    {
      "op": "place_pickup",
      "item": 2600,
      "visible_range": 1200,
      "collision_range": 25,
      "pos": [250, -140, 0]
    },
    {
      "op": "set_fog",
      "fog_on": true,
      "fog_range": 1800,
      "fog_rgb": [32, 48, 72]
    }
  ]
}
```

## Handing Patches to Human Reviewers (`owedit` GUI)

To let a human review an agent-generated patch visually before accepting it, pass the same `patch.json` into `owedit`'s **Patch Review** tab (`Preview Patch JSON`). The editor renders a before-and-after overlay on the 2D map (green = added, red X = removed, amber-to-green vector = moved) with **Accept Patch** and **Reject Patch** controls.
