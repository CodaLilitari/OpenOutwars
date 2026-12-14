use std::path::{Path, PathBuf};

use owformats::{Mission, format_script, format_summary, sha256_hex};
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};

use crate::diff::{EntityCounts, MissionDiff, diff_missions};
use crate::error::{EditError, Result};
use crate::ops::{MissionPatch, OpOutcome};
use crate::render_map::{WorldBounds2D, mission_world_bounds};
use crate::validate::{ValidationReport, validate_mission};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct FileReceipt {
    pub path: String,
    pub bytes: usize,
    pub sha256: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct InspectReport {
    pub input: FileReceipt,
    pub version: String,
    pub title: String,
    pub environment_file: String,
    pub multiplayer: bool,
    pub counts: EntityCounts,
    pub world_bounds: WorldBounds2D,
    pub summary: Vec<String>,
    pub script: Vec<String>,
    pub validation: ValidationReport,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct PlanReport {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub input: Option<FileReceipt>,
    pub description: Option<String>,
    pub ops_applied: usize,
    pub op_outcomes: Vec<OpOutcome>,
    pub diff: MissionDiff,
    pub validation: ValidationReport,
    pub can_apply: bool,
    pub preview_output_bytes: usize,
    pub preview_output_sha256: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct ApplyReceipt {
    pub input: FileReceipt,
    pub output: FileReceipt,
    pub description: Option<String>,
    pub ops_applied: usize,
    pub op_outcomes: Vec<OpOutcome>,
    pub diff: MissionDiff,
    pub validation: ValidationReport,
}

pub fn load_mission_with_receipt(path: &Path) -> Result<(Mission, FileReceipt)> {
    let raw = std::fs::read(path)?;
    let receipt = FileReceipt {
        path: path.display().to_string(),
        bytes: raw.len(),
        sha256: sha256_hex(&raw),
    };
    let mission = Mission::from_bytes(&raw)?;
    Ok((mission, receipt))
}

pub fn inspect_mission_file(path: &Path, game_dir: Option<&Path>) -> Result<InspectReport> {
    let (mission, input) = load_mission_with_receipt(path)?;
    let validation = validate_mission(&mission, game_dir);
    Ok(InspectReport {
        input,
        version: mission.version.clone(),
        title: mission.title.clone(),
        environment_file: mission.environment_file.clone(),
        multiplayer: mission.multiplayer != 0,
        counts: EntityCounts::from_mission(&mission),
        world_bounds: mission_world_bounds(&mission, None),
        summary: format_summary(&mission),
        script: format_script(&mission),
        validation,
    })
}

/// Apply `patch` atomically to a cloned copy of `mission` without mutating the original.
/// Returns `(patched_mission, PlanReport)` so both headless tools and the GUI review overlay
/// can inspect the exact resulting mission before accepting or writing it.
pub fn plan_mission_patch(
    mission: &Mission,
    patch: &MissionPatch,
    game_dir: Option<&Path>,
) -> Result<(Mission, PlanReport)> {
    patch.validate_envelope()?;
    let mut working = mission.clone();
    let mut op_outcomes = Vec::with_capacity(patch.ops.len());
    for (idx, op) in patch.ops.iter().enumerate() {
        let outcome = op.apply(idx, &mut working)?;
        op_outcomes.push(outcome);
    }
    let diff = diff_missions(mission, &working);
    let validation = validate_mission(&working, game_dir);
    let can_apply = validation.ok;
    let preview_output_bytes = validation.rebuilt_bytes;
    let preview_output_sha256 = validation.rebuilt_sha256.clone();

    let report = PlanReport {
        input: None,
        description: patch.description.clone(),
        ops_applied: op_outcomes.len(),
        op_outcomes,
        diff,
        validation,
        can_apply,
        preview_output_bytes,
        preview_output_sha256,
    };
    Ok((working, report))
}

pub fn plan_mission_patch_file(
    input_path: &Path,
    patch: &MissionPatch,
    game_dir: Option<&Path>,
) -> Result<(Mission, PlanReport)> {
    let (mission, input_receipt) = load_mission_with_receipt(input_path)?;
    let (patched, mut report) = plan_mission_patch(&mission, patch, game_dir)?;
    report.input = Some(input_receipt);
    Ok((patched, report))
}

fn normalized_path(p: &Path) -> PathBuf {
    use std::path::Component;

    let mut cur = if p.is_absolute() {
        PathBuf::new()
    } else {
        std::env::current_dir().unwrap_or_else(|_| PathBuf::from("."))
    };
    if cur.exists()
        && let Ok(c) = std::fs::canonicalize(&cur)
    {
        cur = c;
    }

    for comp in p.components() {
        match comp {
            Component::Prefix(pref) => cur.push(pref.as_os_str()),
            Component::RootDir => cur.push(Component::RootDir.as_os_str()),
            Component::CurDir => {}
            Component::ParentDir => {
                if cur.exists()
                    && let Ok(c) = std::fs::canonicalize(&cur)
                {
                    cur = c;
                }
                cur.pop();
            }
            Component::Normal(seg) => {
                cur.push(seg);
                if cur.exists()
                    && let Ok(c) = std::fs::canonicalize(&cur)
                {
                    cur = c;
                }
            }
        }
    }
    cur
}

#[cfg(unix)]
fn same_inode(a: &Path, b: &Path) -> bool {
    use std::os::unix::fs::MetadataExt;
    match (std::fs::metadata(a), std::fs::metadata(b)) {
        (Ok(ma), Ok(mb)) => ma.dev() == mb.dev() && ma.ino() == mb.ino(),
        _ => false,
    }
}

#[cfg(not(unix))]
fn same_inode(_a: &Path, _b: &Path) -> bool {
    false
}

pub fn paths_refer_to_same_file(a: &Path, b: &Path) -> bool {
    let na = normalized_path(a);
    let nb = normalized_path(b);
    if na == nb {
        return true;
    }
    same_inode(a, b) || same_inode(&na, &nb)
}

/// Apply `patch` atomically to `input_path` and write the validated mission to a NEW `output_path`.
/// Refuses to overwrite `input_path`, refuses if any validation error occurs, and emits SHA-256 receipts.
pub fn apply_mission_patch_file(
    input_path: &Path,
    output_path: &Path,
    patch: &MissionPatch,
    game_dir: Option<&Path>,
) -> Result<ApplyReceipt> {
    if paths_refer_to_same_file(input_path, output_path) {
        return Err(EditError::OverwriteRefused(format!(
            "output path {} matches input path {}",
            output_path.display(),
            input_path.display()
        )));
    }

    let (mission, input_receipt) = load_mission_with_receipt(input_path)?;
    let (patched, plan) = plan_mission_patch(&mission, patch, game_dir)?;
    if !plan.can_apply {
        let summary = plan
            .validation
            .issues
            .iter()
            .filter(|i| i.severity == crate::Severity::Error)
            .map(|i| format!("[{}] {}: {}", i.code, i.path, i.message))
            .collect::<Vec<_>>()
            .join("; ");
        return Err(EditError::ValidationFailed {
            errors: plan.validation.error_count,
            summary,
        });
    }

    let out_bytes = patched.to_bytes()?;
    let expected_sha = sha256_hex(&out_bytes);
    if expected_sha != plan.preview_output_sha256 {
        return Err(EditError::ValidationFailed {
            errors: 1,
            summary: "serialized bytes changed between validation and write".into(),
        });
    }

    if let Some(parent) = output_path.parent()
        && !parent.as_os_str().is_empty()
    {
        std::fs::create_dir_all(parent)?;
    }
    if paths_refer_to_same_file(input_path, output_path) {
        return Err(EditError::OverwriteRefused(format!(
            "output path {} matches input path {}",
            output_path.display(),
            input_path.display()
        )));
    }
    std::fs::write(output_path, &out_bytes)?;

    // Read back from disk to guarantee durable receipt integrity.
    let disk_bytes = std::fs::read(output_path)?;
    let disk_sha = sha256_hex(&disk_bytes);
    if disk_sha != expected_sha {
        return Err(EditError::ValidationFailed {
            errors: 1,
            summary: format!("read-back SHA-256 mismatch ({disk_sha} != {expected_sha})"),
        });
    }

    Ok(ApplyReceipt {
        input: input_receipt,
        output: FileReceipt {
            path: output_path.display().to_string(),
            bytes: disk_bytes.len(),
            sha256: disk_sha,
        },
        description: plan.description,
        ops_applied: plan.ops_applied,
        op_outcomes: plan.op_outcomes,
        diff: plan.diff,
        validation: plan.validation,
    })
}
