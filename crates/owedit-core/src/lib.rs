//! Unified editing core shared by `owedit` (egui GUI), `owedit-agent` (CLI), and `owedit-mcp` (MCP server).
//!
//! Every mission mutation is a single variant of [`MissionOp`], deriving both `serde` and
//! `schemars::JsonSchema` (JSON Schema Draft 2020-12).

pub mod diff;
pub mod engine;
pub mod error;
pub mod ops;
pub mod render_map;
pub mod validate;

pub use diff::{EntityCounts, FieldChange, LogicChange, MissionDiff, SpatialChange, SpatialChangeKind, diff_missions};
pub use engine::{
    ApplyReceipt, FileReceipt, InspectReport, PlanReport, apply_mission_patch_file,
    inspect_mission_file, load_mission_with_receipt, paths_refer_to_same_file, plan_mission_patch,
    plan_mission_patch_file,
};
pub use error::{EditError, Result};
pub use ops::{
    ALL_OP_NAMES, MAX_PATCH_OPS, MIN_PATCH_OPS, MissionOp, MissionPatch, OpOutcome, export_schemas,
};
pub use render_map::{WorldBounds2D, mission_world_bounds, render_mission_map_png};
pub use validate::{Severity, ValidationIssue, ValidationReport, validate_mission};
