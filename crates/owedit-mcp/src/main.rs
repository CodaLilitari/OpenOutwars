use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64_STANDARD;
use owedit_core::{
    ALL_OP_NAMES, ApplyReceipt, FileReceipt, InspectReport, MissionDiff, MissionPatch, PlanReport,
    ValidationReport, WorldBounds2D, apply_mission_patch_file, diff_missions, export_schemas,
    inspect_mission_file, load_mission_with_receipt, mission_world_bounds,
    paths_refer_to_same_file, plan_mission_patch, plan_mission_patch_file, render_mission_map_png,
    validate_mission,
};
use owformats::{FfArchive, FfEntry, ow_ff_stricmp, sha256_hex};
use rmcp::handler::server::wrapper::{Json, Parameters};
use rmcp::model::{Implementation, ServerCapabilities, ServerConfig};
use rmcp::transport::stdio;
use rmcp::{ErrorData as McpError, ServerHandler, ServiceExt, tool, tool_handler, tool_router};
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};

#[derive(Debug, Deserialize, JsonSchema)]
struct InspectMissionParams {
    /// Path to the .MIS mission file.
    mission_path: String,
    /// Optional Outwars install directory for asset/DPC cross-checks.
    #[serde(default)]
    game_dir: Option<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct ValidateMissionParams {
    /// Path to the .MIS mission file.
    mission_path: String,
    /// Optional Outwars install directory for asset/DPC cross-checks.
    #[serde(default)]
    game_dir: Option<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct GetSchemasParams {
    /// Optional single schema name (e.g. "MissionOp", "MissionPatch", "PlanReport", "ApplyReceipt").
    #[serde(default)]
    name: Option<String>,
}

#[derive(Debug, Serialize, JsonSchema)]
struct SchemasOutput {
    all_op_names: Vec<String>,
    schemas: BTreeMap<String, serde_json::Value>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct PlanPatchParams {
    /// Path to the source .MIS mission file (read-only).
    input_path: String,
    /// Atomic batch of 1..=1000 MissionOp operations.
    patch: MissionPatch,
    /// Optional Outwars install directory for asset/DPC cross-checks.
    #[serde(default)]
    game_dir: Option<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct ApplyPatchParams {
    /// Path to the source .MIS mission file (never overwritten).
    input_path: String,
    /// Path to the NEW output .MIS file (refuses if same as input_path).
    output_path: String,
    /// Atomic batch of 1..=1000 MissionOp operations.
    patch: MissionPatch,
    /// Optional Outwars install directory for asset/DPC cross-checks.
    #[serde(default)]
    game_dir: Option<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct DiffMissionsParams {
    /// Path to the original/before .MIS mission file.
    before_path: String,
    /// Path to the modified/after .MIS mission file.
    after_path: String,
}

#[derive(Debug, Serialize, JsonSchema)]
struct DiffMissionsOutput {
    before: FileReceipt,
    after: FileReceipt,
    diff: MissionDiff,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct RenderMapParams {
    /// Path to the source .MIS mission file.
    mission_path: String,
    /// Optional output PNG file path (never overwrites mission_path).
    #[serde(default)]
    output_path: Option<String>,
    /// Image width in pixels (default 800, min 64, max 4096).
    #[serde(default)]
    width: Option<u32>,
    /// Image height in pixels (default 600, min 64, max 4096).
    #[serde(default)]
    height: Option<u32>,
    /// Optional MissionPatch to preview as a before-and-after diff overlay on the map.
    #[serde(default)]
    patch: Option<MissionPatch>,
    /// Optional Outwars install directory for patch validation.
    #[serde(default)]
    game_dir: Option<String>,
    /// Include base64-encoded PNG data in response (defaults to true when output_path is omitted).
    #[serde(default)]
    include_base64: Option<bool>,
}

#[derive(Debug, Serialize, JsonSchema)]
struct RenderMapOutput {
    input: FileReceipt,
    #[serde(skip_serializing_if = "Option::is_none")]
    output: Option<FileReceipt>,
    png_bytes: usize,
    png_sha256: String,
    width: u32,
    height: u32,
    world_bounds: WorldBounds2D,
    patch_overlay: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    patch_can_apply: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    png_base64: Option<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct ExportMissionJsonParams {
    /// Path to the source .MIS mission file.
    mission_path: String,
    /// Optional output JSON path (if omitted, mission JSON is embedded in the response).
    #[serde(default)]
    output_path: Option<String>,
}

#[derive(Debug, Serialize, JsonSchema)]
struct ExportMissionJsonOutput {
    input: FileReceipt,
    #[serde(skip_serializing_if = "Option::is_none")]
    output: Option<FileReceipt>,
    #[serde(skip_serializing_if = "Option::is_none")]
    mission: Option<serde_json::Value>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct PackFfParams {
    /// Output .FF archive path.
    output_path: String,
    /// Input file and/or directory paths to pack in exact ow_ff_stricmp sort order.
    input_paths: Vec<String>,
}

#[derive(Debug, Serialize, JsonSchema)]
struct PackFfOutput {
    output: FileReceipt,
    entry_count: usize,
    entries: Vec<String>,
}

#[derive(Debug, Deserialize, JsonSchema)]
struct UnpackFfParams {
    /// Input .FF archive path.
    archive_path: String,
    /// Destination directory for extracted flat files.
    output_dir: String,
}

#[derive(Debug, Serialize, JsonSchema)]
struct UnpackFfOutput {
    input: FileReceipt,
    output_dir: String,
    file_count: usize,
    files: Vec<FileReceipt>,
}

fn to_mcp_err(err: impl std::fmt::Display) -> McpError {
    McpError::invalid_params(err.to_string(), None)
}

fn collect_ff_inputs(inputs: &[String], out_path: &Path) -> Result<Vec<FfEntry>, McpError> {
    if inputs.is_empty() {
        return Err(McpError::invalid_params(
            "input_paths must contain at least one file or directory",
            None,
        ));
    }
    let mut entries = Vec::new();
    for raw_path in inputs {
        let path = Path::new(raw_path);
        if paths_refer_to_same_file(path, out_path) {
            return Err(to_mcp_err(format!(
                "refusing to overwrite input path {raw_path} with packed archive {}",
                out_path.display()
            )));
        }
        if path.is_dir() {
            let mut children: Vec<PathBuf> = std::fs::read_dir(path)
                .map_err(|e| to_mcp_err(format!("failed to read dir {raw_path}: {e}")))?
                .filter_map(|e| e.ok().map(|de| de.path()))
                .filter(|p| p.is_file())
                .collect();
            children.sort();
            for child in children {
                if paths_refer_to_same_file(&child, out_path) {
                    return Err(to_mcp_err(format!(
                        "refusing to overwrite input file {} with packed archive {}",
                        child.display(),
                        out_path.display()
                    )));
                }
                let name = child
                    .file_name()
                    .and_then(|n| n.to_str())
                    .ok_or_else(|| to_mcp_err(format!("non-UTF-8 filename: {}", child.display())))?
                    .to_string();
                let data = std::fs::read(&child)
                    .map_err(|e| to_mcp_err(format!("failed to read {}: {e}", child.display())))?;
                entries.push(FfEntry { name, data });
            }
        } else if path.is_file() {
            let name = path
                .file_name()
                .and_then(|n| n.to_str())
                .ok_or_else(|| to_mcp_err(format!("non-UTF-8 filename: {raw_path}")))?
                .to_string();
            let data = std::fs::read(path)
                .map_err(|e| to_mcp_err(format!("failed to read {raw_path}: {e}")))?;
            entries.push(FfEntry { name, data });
        } else {
            return Err(to_mcp_err(format!("input path not found: {raw_path}")));
        }
    }
    entries.sort_by(|a, b| ow_ff_stricmp(&a.name, &b.name));
    Ok(entries)
}

fn sanitize_flat_entry_name(name: &str) -> Result<&str, McpError> {
    if name.is_empty()
        || name == "."
        || name == ".."
        || name.contains('/')
        || name.contains('\\')
        || name.contains('\0')
    {
        return Err(to_mcp_err(format!("unsafe archive entry name: {name:?}")));
    }
    Ok(name)
}

#[derive(Clone, Default)]
struct OwEditMcpServer;

#[tool_router]
impl OwEditMcpServer {
    /// Inspect an Outwars .MIS mission file (summary, English script, counts, bounds, validation, SHA-256).
    #[tool(annotations(read_only_hint = true, idempotent_hint = true))]
    async fn inspect_mission(
        &self,
        Parameters(p): Parameters<InspectMissionParams>,
    ) -> Result<Json<InspectReport>, McpError> {
        let game_dir = p.game_dir.as_deref().map(Path::new);
        let report = inspect_mission_file(Path::new(&p.mission_path), game_dir).map_err(to_mcp_err)?;
        Ok(Json(report))
    }

    /// Validate an Outwars .MIS mission file for game limits, reference integrity, install assets, and byte-for-byte rebuildability.
    #[tool(annotations(read_only_hint = true, idempotent_hint = true))]
    async fn validate_mission(
        &self,
        Parameters(p): Parameters<ValidateMissionParams>,
    ) -> Result<Json<ValidationReport>, McpError> {
        let (mission, _receipt) =
            load_mission_with_receipt(Path::new(&p.mission_path)).map_err(to_mcp_err)?;
        let game_dir = p.game_dir.as_deref().map(Path::new);
        Ok(Json(validate_mission(&mission, game_dir)))
    }

    /// Return Draft 2020-12 JSON Schemas for MissionOp, MissionPatch, and all owedit-core report types.
    #[tool(annotations(read_only_hint = true, idempotent_hint = true))]
    async fn get_schemas(
        &self,
        Parameters(p): Parameters<GetSchemasParams>,
    ) -> Result<Json<SchemasOutput>, McpError> {
        let all = export_schemas();
        let schemas = if let Some(name) = p.name {
            let val = all.get(&name).cloned().ok_or_else(|| {
                let avail: Vec<&str> = all.keys().map(String::as_str).collect();
                to_mcp_err(format!(
                    "unknown schema {name:?}; available: {}",
                    avail.join(", ")
                ))
            })?;
            let mut single = BTreeMap::new();
            single.insert(name, val);
            single
        } else {
            all
        };
        Ok(Json(SchemasOutput {
            all_op_names: ALL_OP_NAMES.iter().map(|s| (*s).to_string()).collect(),
            schemas,
        }))
    }

    /// Dry-run an atomic 1..=1000 op MissionPatch against a .MIS file without writing anything; returns diff, validation, and preview SHA-256.
    #[tool(annotations(read_only_hint = true, idempotent_hint = true))]
    async fn plan_patch(
        &self,
        Parameters(p): Parameters<PlanPatchParams>,
    ) -> Result<Json<PlanReport>, McpError> {
        let game_dir = p.game_dir.as_deref().map(Path::new);
        let (_patched, report) =
            plan_mission_patch_file(Path::new(&p.input_path), &p.patch, game_dir)
                .map_err(to_mcp_err)?;
        Ok(Json(report))
    }

    /// Atomically apply a validated MissionPatch to a .MIS file and write to a NEW output_path (refuses to overwrite input_path) with SHA-256 read/write receipts.
    #[tool(annotations(destructive_hint = false))]
    async fn apply_patch(
        &self,
        Parameters(p): Parameters<ApplyPatchParams>,
    ) -> Result<Json<ApplyReceipt>, McpError> {
        let game_dir = p.game_dir.as_deref().map(Path::new);
        let receipt = apply_mission_patch_file(
            Path::new(&p.input_path),
            Path::new(&p.output_path),
            &p.patch,
            game_dir,
        )
        .map_err(to_mcp_err)?;
        Ok(Json(receipt))
    }

    /// Diff two .MIS mission files (entity counts, spatial changes, logic changes, field changes, and SHA-256 receipts).
    #[tool(annotations(read_only_hint = true, idempotent_hint = true))]
    async fn diff_missions(
        &self,
        Parameters(p): Parameters<DiffMissionsParams>,
    ) -> Result<Json<DiffMissionsOutput>, McpError> {
        let (m_before, before) =
            load_mission_with_receipt(Path::new(&p.before_path)).map_err(to_mcp_err)?;
        let (m_after, after) =
            load_mission_with_receipt(Path::new(&p.after_path)).map_err(to_mcp_err)?;
        let diff = diff_missions(&m_before, &m_after);
        Ok(Json(DiffMissionsOutput {
            before,
            after,
            diff,
        }))
    }

    /// Render a top-down 2D mission map PNG (optionally overlaying a proposed MissionPatch before-and-after diff).
    #[tool(annotations(destructive_hint = false))]
    async fn render_map(
        &self,
        Parameters(p): Parameters<RenderMapParams>,
    ) -> Result<Json<RenderMapOutput>, McpError> {
        let width = p.width.unwrap_or(800).clamp(64, 4096);
        let height = p.height.unwrap_or(600).clamp(64, 4096);
        let mission_path = Path::new(&p.mission_path);
        if let Some(ref out) = p.output_path {
            let out_p = Path::new(out);
            if paths_refer_to_same_file(mission_path, out_p) {
                return Err(to_mcp_err(format!(
                    "refusing to overwrite input mission {} with map PNG",
                    p.mission_path
                )));
            }
        }
        let (base_mission, input) = load_mission_with_receipt(mission_path).map_err(to_mcp_err)?;
        let game_dir = p.game_dir.as_deref().map(Path::new);
        let (png_bytes, world_bounds, patch_overlay, patch_can_apply) =
            if let Some(patch) = p.patch {
                let (patched, plan) =
                    plan_mission_patch(&base_mission, &patch, game_dir).map_err(to_mcp_err)?;
                let bounds = mission_world_bounds(&patched, Some(&plan.diff));
                let png = render_mission_map_png(&patched, Some(&plan.diff), width, height)
                    .map_err(to_mcp_err)?;
                (png, bounds, true, Some(plan.can_apply))
            } else {
                let bounds = mission_world_bounds(&base_mission, None);
                let png =
                    render_mission_map_png(&base_mission, None, width, height).map_err(to_mcp_err)?;
                (png, bounds, false, None)
            };

        let png_sha256 = sha256_hex(&png_bytes);
        let output = if let Some(ref out_str) = p.output_path {
            let out_path = Path::new(out_str);
            if let Some(parent) = out_path.parent()
                && !parent.as_os_str().is_empty()
            {
                std::fs::create_dir_all(parent).map_err(to_mcp_err)?;
            }
            std::fs::write(out_path, &png_bytes).map_err(to_mcp_err)?;
            let disk = std::fs::read(out_path).map_err(to_mcp_err)?;
            Some(FileReceipt {
                path: out_str.clone(),
                bytes: disk.len(),
                sha256: sha256_hex(&disk),
            })
        } else {
            None
        };

        let include_b64 = p.include_base64.unwrap_or(output.is_none());
        let png_base64 = if include_b64 {
            Some(BASE64_STANDARD.encode(&png_bytes))
        } else {
            None
        };

        Ok(Json(RenderMapOutput {
            input,
            output,
            png_bytes: png_bytes.len(),
            png_sha256,
            width,
            height,
            world_bounds,
            patch_overlay,
            patch_can_apply,
            png_base64,
        }))
    }

    /// Export a parsed .MIS mission file to structured JSON (written to output_path or returned inline).
    #[tool(annotations(destructive_hint = false))]
    async fn export_mission_json(
        &self,
        Parameters(p): Parameters<ExportMissionJsonParams>,
    ) -> Result<Json<ExportMissionJsonOutput>, McpError> {
        let mission_path = Path::new(&p.mission_path);
        if let Some(ref out_str) = p.output_path
            && paths_refer_to_same_file(mission_path, Path::new(out_str))
        {
            return Err(to_mcp_err(format!(
                "refusing to overwrite input mission {} with JSON export",
                p.mission_path
            )));
        }
        let (mission, input) =
            load_mission_with_receipt(mission_path).map_err(to_mcp_err)?;
        if let Some(out_str) = p.output_path {
            let out_path = Path::new(&out_str);
            if let Some(parent) = out_path.parent()
                && !parent.as_os_str().is_empty()
            {
                std::fs::create_dir_all(parent).map_err(to_mcp_err)?;
            }
            let text = serde_json::to_string_pretty(&mission).map_err(to_mcp_err)?;
            std::fs::write(out_path, format!("{text}\n")).map_err(to_mcp_err)?;
            let disk = std::fs::read(out_path).map_err(to_mcp_err)?;
            Ok(Json(ExportMissionJsonOutput {
                input,
                output: Some(FileReceipt {
                    path: out_str,
                    bytes: disk.len(),
                    sha256: sha256_hex(&disk),
                }),
                mission: None,
            }))
        } else {
            let val = serde_json::to_value(&mission).map_err(to_mcp_err)?;
            Ok(Json(ExportMissionJsonOutput {
                input,
                output: None,
                mission: Some(val),
            }))
        }
    }

    /// Pack files or directories into a sorted Outwars .FF archive (exact ow_ff_stricmp order).
    #[tool(annotations(destructive_hint = false))]
    async fn pack_ff(
        &self,
        Parameters(p): Parameters<PackFfParams>,
    ) -> Result<Json<PackFfOutput>, McpError> {
        let out_path = Path::new(&p.output_path);
        let entries = collect_ff_inputs(&p.input_paths, out_path)?;
        let archive = FfArchive { entries };
        let bytes = archive.to_bytes().map_err(to_mcp_err)?;
        if let Some(parent) = out_path.parent()
            && !parent.as_os_str().is_empty()
        {
            std::fs::create_dir_all(parent).map_err(to_mcp_err)?;
        }
        std::fs::write(out_path, &bytes).map_err(to_mcp_err)?;
        let disk = std::fs::read(out_path).map_err(to_mcp_err)?;
        Ok(Json(PackFfOutput {
            output: FileReceipt {
                path: p.output_path,
                bytes: disk.len(),
                sha256: sha256_hex(&disk),
            },
            entry_count: archive.entries.len(),
            entries: archive.entries.iter().map(|e| e.name.clone()).collect(),
        }))
    }

    /// Unpack an Outwars .FF archive into an output directory with SHA-256 receipts.
    #[tool(annotations(destructive_hint = false))]
    async fn unpack_ff(
        &self,
        Parameters(p): Parameters<UnpackFfParams>,
    ) -> Result<Json<UnpackFfOutput>, McpError> {
        let raw = std::fs::read(&p.archive_path)
            .map_err(|e| to_mcp_err(format!("failed to read {}: {e}", p.archive_path)))?;
        let input = FileReceipt {
            path: p.archive_path,
            bytes: raw.len(),
            sha256: sha256_hex(&raw),
        };
        let archive = FfArchive::from_bytes(&raw).map_err(to_mcp_err)?;
        let out_dir = Path::new(&p.output_dir);
        std::fs::create_dir_all(out_dir).map_err(to_mcp_err)?;
        let mut files = Vec::with_capacity(archive.entries.len());
        for entry in &archive.entries {
            let safe = sanitize_flat_entry_name(&entry.name)?;
            let dst = out_dir.join(safe);
            std::fs::write(&dst, &entry.data).map_err(to_mcp_err)?;
            files.push(FileReceipt {
                path: dst.display().to_string(),
                bytes: entry.data.len(),
                sha256: sha256_hex(&entry.data),
            });
        }
        Ok(Json(UnpackFfOutput {
            input,
            output_dir: p.output_dir,
            file_count: files.len(),
            files,
        }))
    }
}

#[tool_handler]
impl ServerHandler for OwEditMcpServer {
    fn get_info(&self) -> ServerConfig {
        let mut config = ServerConfig::new(ServerCapabilities::builder().enable_tools().build())
            .with_instructions(
                "OpenOutwars mission editing MCP server backed by owedit-core. \
                 Workflow: inspect_mission -> get_schemas -> plan_patch -> apply_patch (always writes to a new output_path with SHA-256 receipts) -> render_map / diff_missions.",
            );
        config.server_info = Implementation::new("owedit-mcp", env!("CARGO_PKG_VERSION"));
        config
    }
}

#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    let service = OwEditMcpServer.serve(stdio()).await?;
    service.waiting().await?;
    Ok(())
}
