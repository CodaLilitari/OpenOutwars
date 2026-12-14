use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use clap::{Parser, Subcommand};
use owedit_core::{
    FileReceipt, MissionPatch, WorldBounds2D, apply_mission_patch_file, diff_missions,
    export_schemas, inspect_mission_file, load_mission_with_receipt, mission_world_bounds,
    paths_refer_to_same_file, plan_mission_patch_file, render_mission_map_png, validate_mission,
};
use owformats::{FfArchive, FfEntry, sha256_hex};
use serde::Serialize;

#[derive(Parser, Debug)]
#[command(
    name = "owedit-agent",
    version,
    about = "Headless OpenOutwars mission editor, validator, map renderer, and .FF archiver"
)]
struct Cli {
    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand, Debug)]
enum Commands {
    /// Inspect a .MIS mission file (summary, script, entity counts, bounds, validation, SHA-256).
    Inspect {
        /// Path to the .MIS file.
        mission: PathBuf,
        /// Optional Outwars install directory for asset/DPC cross-checks.
        #[arg(long)]
        game_dir: Option<PathBuf>,
        /// Emit structured JSON (default).
        #[arg(long)]
        json: bool,
        /// Emit human-readable text instead of JSON.
        #[arg(long, conflicts_with = "json")]
        text: bool,
    },
    /// Validate a .MIS file (limits, references, install assets, byte-for-byte rebuildability).
    Validate {
        mission: PathBuf,
        #[arg(long)]
        game_dir: Option<PathBuf>,
        #[arg(long)]
        json: bool,
        #[arg(long, conflicts_with = "json")]
        text: bool,
    },
    /// Emit Draft 2020-12 JSON Schemas for MissionOp, MissionPatch, and report types.
    Schemas {
        /// Optional single schema name (e.g. MissionOp, MissionPatch, PlanReport, ApplyReceipt).
        #[arg(long, alias = "op")]
        name: Option<String>,
        /// Optional output file path (writes to stdout if omitted).
        #[arg(long)]
        out: Option<PathBuf>,
    },
    /// Dry-run a MissionPatch JSON against a .MIS file without writing anything.
    Plan {
        mission: PathBuf,
        /// Path to MissionPatch JSON file (or '-' to read from stdin).
        #[arg(long)]
        patch: PathBuf,
        #[arg(long)]
        game_dir: Option<PathBuf>,
    },
    /// Atomically apply a MissionPatch JSON to a .MIS file and write to a NEW output path.
    Apply {
        mission: PathBuf,
        /// Path to MissionPatch JSON file (or '-' to read from stdin).
        #[arg(long)]
        patch: PathBuf,
        /// New output .MIS path (refuses to overwrite input).
        #[arg(long)]
        out: PathBuf,
        #[arg(long)]
        game_dir: Option<PathBuf>,
    },
    /// Diff two .MIS files (spatial, logic, and field changes + SHA-256 receipts).
    Diff {
        before: PathBuf,
        after: PathBuf,
        #[arg(long)]
        json: bool,
        #[arg(long, conflicts_with = "json")]
        text: bool,
    },
    /// Render a top-down 2D mission map PNG (optionally overlaying a proposed MissionPatch).
    RenderMap {
        mission: PathBuf,
        #[arg(long)]
        out: PathBuf,
        #[arg(long, default_value_t = 800)]
        width: u32,
        #[arg(long, default_value_t = 600)]
        height: u32,
        /// Optional MissionPatch JSON to preview as a before-and-after overlay on the map.
        #[arg(long)]
        patch: Option<PathBuf>,
        #[arg(long)]
        game_dir: Option<PathBuf>,
    },
    /// Export a .MIS file to structured JSON.
    ExportJson {
        mission: PathBuf,
        #[arg(long)]
        out: Option<PathBuf>,
    },
    /// Pack files or directories into a sorted Outwars .FF archive (exact ow_ff_stricmp order).
    PackFf {
        /// Output .FF archive path.
        out: PathBuf,
        /// Input files and/or directories to pack.
        #[arg(required = true)]
        inputs: Vec<PathBuf>,
    },
    /// Unpack an Outwars .FF archive into an output directory.
    UnpackFf {
        /// Input .FF archive path.
        archive: PathBuf,
        /// Output directory to extract files into.
        out_dir: PathBuf,
    },
}

#[derive(Serialize)]
struct DiffOutput {
    before: FileReceipt,
    after: FileReceipt,
    diff: owedit_core::MissionDiff,
}

#[derive(Serialize)]
struct RenderMapReceipt {
    input: FileReceipt,
    output: FileReceipt,
    width: u32,
    height: u32,
    world_bounds: WorldBounds2D,
    patch_overlay: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    patch_can_apply: Option<bool>,
}

#[derive(Serialize)]
struct ExportJsonReceipt {
    input: FileReceipt,
    output: FileReceipt,
}

#[derive(Serialize)]
struct PackFfReceipt {
    output: FileReceipt,
    entry_count: usize,
    entries: Vec<String>,
}

#[derive(Serialize)]
struct UnpackFfReceipt {
    input: FileReceipt,
    out_dir: String,
    file_count: usize,
    files: Vec<FileReceipt>,
}

fn read_patch(path: &Path) -> Result<MissionPatch, String> {
    let raw = if path == Path::new("-") {
        let mut s = String::new();
        std::io::stdin()
            .read_to_string(&mut s)
            .map_err(|e| format!("failed to read patch from stdin: {e}"))?;
        s
    } else {
        std::fs::read_to_string(path)
            .map_err(|e| format!("failed to read patch {}: {e}", path.display()))?
    };
    serde_json::from_str(&raw).map_err(|e| format!("invalid MissionPatch JSON: {e}"))
}

fn print_json<T: Serialize>(value: &T) -> Result<(), String> {
    let text = serde_json::to_string_pretty(value).map_err(|e| e.to_string())?;
    println!("{text}");
    Ok(())
}

fn collect_ff_inputs(inputs: &[PathBuf], out_path: &Path) -> Result<Vec<FfEntry>, String> {
    let mut entries = Vec::new();
    for path in inputs {
        if paths_refer_to_same_file(path, out_path) {
            return Err(format!(
                "refusing to overwrite input path {} with packed archive {}",
                path.display(),
                out_path.display()
            ));
        }
        if path.is_dir() {
            let mut children: Vec<PathBuf> = std::fs::read_dir(path)
                .map_err(|e| format!("failed to read dir {}: {e}", path.display()))?
                .filter_map(|e| e.ok().map(|de| de.path()))
                .filter(|p| p.is_file())
                .collect();
            children.sort();
            for child in children {
                if paths_refer_to_same_file(&child, out_path) {
                    return Err(format!(
                        "refusing to overwrite input file {} with packed archive {}",
                        child.display(),
                        out_path.display()
                    ));
                }
                let name = child
                    .file_name()
                    .and_then(|n| n.to_str())
                    .ok_or_else(|| format!("non-UTF-8 filename: {}", child.display()))?
                    .to_string();
                let data = std::fs::read(&child)
                    .map_err(|e| format!("failed to read {}: {e}", child.display()))?;
                entries.push(FfEntry { name, data });
            }
        } else if path.is_file() {
            let name = path
                .file_name()
                .and_then(|n| n.to_str())
                .ok_or_else(|| format!("non-UTF-8 filename: {}", path.display()))?
                .to_string();
            let data = std::fs::read(path)
                .map_err(|e| format!("failed to read {}: {e}", path.display()))?;
            entries.push(FfEntry { name, data });
        } else {
            return Err(format!("input path not found: {}", path.display()));
        }
    }
    Ok(entries)
}

fn sanitize_flat_entry_name(name: &str) -> Result<&str, String> {
    if name.is_empty()
        || name == "."
        || name == ".."
        || name.contains('/')
        || name.contains('\\')
        || name.contains('\0')
    {
        return Err(format!("unsafe archive entry name: {name:?}"));
    }
    Ok(name)
}

fn run(cli: Cli) -> Result<bool, String> {
    match cli.command {
        Commands::Inspect {
            mission,
            game_dir,
            text,
            ..
        } => {
            let report = inspect_mission_file(&mission, game_dir.as_deref())
                .map_err(|e| e.to_string())?;
            if text {
                println!("=== {} ({} bytes, sha256={}) ===", report.input.path, report.input.bytes, report.input.sha256);
                for line in &report.summary {
                    println!("{line}");
                }
                if !report.script.is_empty() {
                    println!("--- script ---");
                    for line in &report.script {
                        println!("{line}");
                    }
                }
                println!(
                    "validation: ok={} errors={} warnings={} roundtrip={}",
                    report.validation.ok,
                    report.validation.error_count,
                    report.validation.warning_count,
                    report.validation.roundtrip_verified
                );
            } else {
                print_json(&report)?;
            }
            Ok(true)
        }
        Commands::Validate {
            mission,
            game_dir,
            text,
            ..
        } => {
            let (m, receipt) = load_mission_with_receipt(&mission).map_err(|e| e.to_string())?;
            let report = validate_mission(&m, game_dir.as_deref());
            if text {
                println!(
                    "{}: ok={} errors={} warnings={} roundtrip={} sha256={}",
                    receipt.path,
                    report.ok,
                    report.error_count,
                    report.warning_count,
                    report.roundtrip_verified,
                    report.rebuilt_sha256
                );
                for issue in &report.issues {
                    println!(
                        "  [{:?}] {} ({}): {}",
                        issue.severity, issue.code, issue.path, issue.message
                    );
                }
            } else {
                print_json(&report)?;
            }
            Ok(report.ok)
        }
        Commands::Schemas { name, out } => {
            let schemas = export_schemas();
            let value = if let Some(n) = name {
                schemas.get(&n).cloned().ok_or_else(|| {
                    let avail: Vec<&str> = schemas.keys().map(String::as_str).collect();
                    format!("unknown schema {n:?}; available: {}", avail.join(", "))
                })?
            } else {
                serde_json::to_value(&schemas).map_err(|e| e.to_string())?
            };
            let text = serde_json::to_string_pretty(&value).map_err(|e| e.to_string())?;
            if let Some(out_path) = out {
                if let Some(parent) = out_path.parent()
                    && !parent.as_os_str().is_empty()
                {
                    std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
                }
                std::fs::write(&out_path, format!("{text}\n")).map_err(|e| e.to_string())?;
            } else {
                println!("{text}");
            }
            Ok(true)
        }
        Commands::Plan {
            mission,
            patch,
            game_dir,
        } => {
            let patch_doc = read_patch(&patch)?;
            let (_patched, report) =
                plan_mission_patch_file(&mission, &patch_doc, game_dir.as_deref())
                    .map_err(|e| e.to_string())?;
            print_json(&report)?;
            Ok(report.can_apply)
        }
        Commands::Apply {
            mission,
            patch,
            out,
            game_dir,
        } => {
            let patch_doc = read_patch(&patch)?;
            let receipt =
                apply_mission_patch_file(&mission, &out, &patch_doc, game_dir.as_deref())
                    .map_err(|e| e.to_string())?;
            print_json(&receipt)?;
            Ok(true)
        }
        Commands::Diff {
            before,
            after,
            text,
            ..
        } => {
            let (m_before, r_before) =
                load_mission_with_receipt(&before).map_err(|e| e.to_string())?;
            let (m_after, r_after) =
                load_mission_with_receipt(&after).map_err(|e| e.to_string())?;
            let diff = diff_missions(&m_before, &m_after);
            if text {
                println!(
                    "diff {} -> {}: {} spatial, {} logic, {} field changes",
                    r_before.path,
                    r_after.path,
                    diff.spatial_changes.len(),
                    diff.logic_changes.len(),
                    diff.field_changes.len()
                );
                for fc in &diff.field_changes {
                    println!("  [field] {}: {} -> {}", fc.field, fc.before, fc.after);
                }
                for sc in &diff.spatial_changes {
                    println!(
                        "  [{:?}] {} #{}: {} ({:?} -> {:?})",
                        sc.change, sc.entity_kind, sc.index, sc.label, sc.before_pos, sc.after_pos
                    );
                }
                for lc in &diff.logic_changes {
                    println!(
                        "  [{:?}] {} #{}: {:?} -> {:?}",
                        lc.change, lc.entity_kind, lc.index, lc.before, lc.after
                    );
                }
            } else {
                print_json(&DiffOutput {
                    before: r_before,
                    after: r_after,
                    diff,
                })?;
            }
            Ok(true)
        }
        Commands::RenderMap {
            mission,
            out,
            width,
            height,
            patch,
            game_dir,
        } => {
            if paths_refer_to_same_file(&mission, &out) {
                return Err(format!(
                    "refusing to overwrite input mission {} with map PNG",
                    mission.display()
                ));
            }
            let (base_mission, input_receipt) =
                load_mission_with_receipt(&mission).map_err(|e| e.to_string())?;
            let (png_bytes, bounds, patch_overlay, patch_can_apply) = if let Some(patch_path) =
                patch
            {
                let patch_doc = read_patch(&patch_path)?;
                let (patched, plan) = owedit_core::plan_mission_patch(
                    &base_mission,
                    &patch_doc,
                    game_dir.as_deref(),
                )
                .map_err(|e| e.to_string())?;
                let bounds = mission_world_bounds(&patched, Some(&plan.diff));
                let png = render_mission_map_png(&patched, Some(&plan.diff), width, height)
                    .map_err(|e| e.to_string())?;
                (png, bounds, true, Some(plan.can_apply))
            } else {
                let bounds = mission_world_bounds(&base_mission, None);
                let png = render_mission_map_png(&base_mission, None, width, height)
                    .map_err(|e| e.to_string())?;
                (png, bounds, false, None)
            };
            if let Some(parent) = out.parent()
                && !parent.as_os_str().is_empty()
            {
                std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
            }
            std::fs::write(&out, &png_bytes).map_err(|e| e.to_string())?;
            let disk = std::fs::read(&out).map_err(|e| e.to_string())?;
            let receipt = RenderMapReceipt {
                input: input_receipt,
                output: FileReceipt {
                    path: out.display().to_string(),
                    bytes: disk.len(),
                    sha256: sha256_hex(&disk),
                },
                width: width.max(64),
                height: height.max(64),
                world_bounds: bounds,
                patch_overlay,
                patch_can_apply,
            };
            print_json(&receipt)?;
            Ok(true)
        }
        Commands::ExportJson { mission, out } => {
            if let Some(ref out_path) = out
                && paths_refer_to_same_file(&mission, out_path)
            {
                return Err(format!(
                    "refusing to overwrite input mission {} with JSON export",
                    mission.display()
                ));
            }
            let (m, input_receipt) =
                load_mission_with_receipt(&mission).map_err(|e| e.to_string())?;
            let json = serde_json::to_string_pretty(&m).map_err(|e| e.to_string())?;
            if let Some(out_path) = out {
                if let Some(parent) = out_path.parent()
                    && !parent.as_os_str().is_empty()
                {
                    std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
                }
                let bytes = format!("{json}\n").into_bytes();
                std::fs::write(&out_path, &bytes).map_err(|e| e.to_string())?;
                let disk = std::fs::read(&out_path).map_err(|e| e.to_string())?;
                print_json(&ExportJsonReceipt {
                    input: input_receipt,
                    output: FileReceipt {
                        path: out_path.display().to_string(),
                        bytes: disk.len(),
                        sha256: sha256_hex(&disk),
                    },
                })?;
            } else {
                println!("{json}");
            }
            Ok(true)
        }
        Commands::PackFf { out, inputs } => {
            let mut entries = collect_ff_inputs(&inputs, &out)?;
            entries.sort_by(|a, b| owformats::ow_ff_stricmp(&a.name, &b.name));
            let archive = FfArchive { entries };
            let bytes = archive.to_bytes().map_err(|e| e.to_string())?;
            if let Some(parent) = out.parent()
                && !parent.as_os_str().is_empty()
            {
                std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
            }
            std::fs::write(&out, &bytes).map_err(|e| e.to_string())?;
            let disk = std::fs::read(&out).map_err(|e| e.to_string())?;
            let receipt = PackFfReceipt {
                output: FileReceipt {
                    path: out.display().to_string(),
                    bytes: disk.len(),
                    sha256: sha256_hex(&disk),
                },
                entry_count: archive.entries.len(),
                entries: archive.entries.iter().map(|e| e.name.clone()).collect(),
            };
            print_json(&receipt)?;
            Ok(true)
        }
        Commands::UnpackFf { archive, out_dir } => {
            let raw = std::fs::read(&archive)
                .map_err(|e| format!("failed to read {}: {e}", archive.display()))?;
            let input_receipt = FileReceipt {
                path: archive.display().to_string(),
                bytes: raw.len(),
                sha256: sha256_hex(&raw),
            };
            let parsed = FfArchive::from_bytes(&raw).map_err(|e| e.to_string())?;
            std::fs::create_dir_all(&out_dir).map_err(|e| e.to_string())?;
            let mut files = Vec::with_capacity(parsed.entries.len());
            for entry in &parsed.entries {
                let safe_name = sanitize_flat_entry_name(&entry.name)?;
                let dst = out_dir.join(safe_name);
                std::fs::write(&dst, &entry.data).map_err(|e| e.to_string())?;
                files.push(FileReceipt {
                    path: dst.display().to_string(),
                    bytes: entry.data.len(),
                    sha256: sha256_hex(&entry.data),
                });
            }
            let receipt = UnpackFfReceipt {
                input: input_receipt,
                out_dir: out_dir.display().to_string(),
                file_count: files.len(),
                files,
            };
            print_json(&receipt)?;
            Ok(true)
        }
    }
}

fn main() -> ExitCode {
    let cli = Cli::parse();
    match run(cli) {
        Ok(true) => ExitCode::SUCCESS,
        Ok(false) => ExitCode::from(1),
        Err(msg) => {
            eprintln!("error: {msg}");
            ExitCode::from(2)
        }
    }
}
