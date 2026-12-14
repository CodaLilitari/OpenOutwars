use std::path::{Path, PathBuf};
use std::process::Command;

use owedit_core::{
    FileReceipt, MissionOp, MissionPatch, PlanReport, ValidationReport, paths_refer_to_same_file,
    plan_mission_patch, validate_mission,
};
use owformats::{Mission, MmlFile, sha256_hex};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum EditorTool {
    Select,
    PlaceNavPoint,
    PlaceModel,
    PlaceUnit,
    PlacePickup,
}

impl EditorTool {
    pub fn label(self) -> &'static str {
        match self {
            Self::Select => "Select",
            Self::PlaceNavPoint => "Place Nav Point",
            Self::PlaceModel => "Place Model",
            Self::PlaceUnit => "Place Unit",
            Self::PlacePickup => "Place Pickup",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RightTab {
    Entities,
    TriggersActions,
    MissionParams,
    FogAtmosphere,
    PatchReview,
    MmlCustom,
    Validation,
}

impl RightTab {
    pub fn label(self) -> &'static str {
        match self {
            Self::Entities => "Entities",
            Self::TriggersActions => "Triggers & Actions",
            Self::MissionParams => "Mission Params",
            Self::FogAtmosphere => "Fog & Atmosphere",
            Self::PatchReview => "Patch Review",
            Self::MmlCustom => "MML & Custom",
            Self::Validation => "Validation",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SelectedEntity {
    Unit(usize),
    Model(usize),
    Pickup(usize),
    NavPoint(usize),
}

#[derive(Debug, Clone)]
pub struct PendingPatchReview {
    pub patch: MissionPatch,
    pub preview_mission: Mission,
    pub report: PlanReport,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TestPlayRecord {
    pub engine_bin: String,
    pub staged_mission_path: PathBuf,
    pub staged_sha256: String,
    pub spawned: bool,
}

#[derive(Debug, Clone)]
pub struct NewUnitDraft {
    pub name: String,
    pub unit_file: String,
    pub unit_type: i16,
    pub side: i32,
}

impl Default for NewUnitDraft {
    fn default() -> Self {
        Self {
            name: "Squad".into(),
            unit_file: "Laborer.dpc".into(),
            unit_type: 1020,
            side: 0,
        }
    }
}

#[derive(Debug, Clone)]
pub struct NewModelDraft {
    pub label: String,
    pub model: String,
    pub object_type: i16,
}

impl Default for NewModelDraft {
    fn default() -> Self {
        Self {
            label: "Flag".into(),
            model: "flag_b.dpc".into(),
            object_type: 0x0AFA,
        }
    }
}

#[derive(Debug, Clone)]
pub struct NewTriggerDraft {
    pub label: String,
    pub kind: u8,
    pub params: [i32; 4],
}

impl Default for NewTriggerDraft {
    fn default() -> Self {
        Self {
            label: "trig_new".into(),
            kind: 5, // mission time
            params: [0, 10, 0, 0],
        }
    }
}

#[derive(Debug, Clone)]
pub struct NewActionDraft {
    pub label: String,
    pub trigger: i32,
    pub kind: u8,
    pub params: [i32; 4],
}

impl Default for NewActionDraft {
    fn default() -> Self {
        Self {
            label: "act_new".into(),
            trigger: 0,
            kind: 6, // mission completed
            params: [0, 0, 0, 0],
        }
    }
}

/// Complete application state for the `owedit` desktop mission editor.
///
/// Every mission edit is routed through `owedit_core::MissionOp` so the GUI,
/// `owedit-agent` CLI, and `owedit-mcp` server stay 100% in sync.
pub struct OwEditApp {
    pub mission: Mission,
    pub source_path: Option<PathBuf>,
    pub source_receipt: Option<FileReceipt>,
    pub save_as_path: String,
    pub last_save_receipt: Option<FileReceipt>,
    pub game_dir: Option<PathBuf>,
    pub game_dir_input: String,
    pub validation: ValidationReport,
    pub undo_stack: Vec<Mission>,
    pub op_log: Vec<String>,

    // Tooling & selection
    pub tool: EditorTool,
    pub active_tab: RightTab,
    pub selected: Option<SelectedEntity>,
    pub dragging_entity: Option<SelectedEntity>,

    // 2D map camera (world units & zoom multiplier)
    pub pan_world: [f32; 2],
    pub zoom: f32,
    pub last_map_rect: Option<egui::Rect>,

    // Draft palettes for 4 placement tools + logic forms
    pub nav_draft_label: String,
    pub unit_draft: NewUnitDraft,
    pub model_draft: NewModelDraft,
    pub pickup_draft_item: i32,
    pub trigger_draft: NewTriggerDraft,
    pub action_draft: NewActionDraft,

    // Before-and-after agent patch review overlay
    pub patch_json_input: String,
    pub pending_patch: Option<PendingPatchReview>,

    // .MML & custom missions management
    pub mml_path_input: String,
    pub mml: MmlFile,
    pub mml_new_entry: String,
    pub custom_missions_dir_input: String,
    pub custom_mission_files: Vec<PathBuf>,

    // Test-play launcher hook
    pub engine_bin_input: String,
    pub dry_run_test_play: bool,
    pub last_test_play: Option<TestPlayRecord>,

    // Status message
    pub status_message: String,
    pub status_is_error: bool,
}

impl Default for OwEditApp {
    fn default() -> Self {
        Self::new(Mission::empty_v19("New OpenOutwars Mission", "mik01.dpc"))
    }
}

impl OwEditApp {
    pub fn new(mission: Mission) -> Self {
        let validation = validate_mission(&mission, None);
        let engine_bin = std::env::var("OPENOUTWARS_BIN").unwrap_or_else(|_| "openoutwars".into());
        let mut app = Self {
            mission,
            source_path: None,
            source_receipt: None,
            save_as_path: String::new(),
            last_save_receipt: None,
            game_dir: None,
            game_dir_input: String::new(),
            validation,
            undo_stack: Vec::new(),
            op_log: Vec::new(),
            tool: EditorTool::Select,
            active_tab: RightTab::Entities,
            selected: None,
            dragging_entity: None,
            pan_world: [0.0, 0.0],
            zoom: 1.0,
            last_map_rect: None,
            nav_draft_label: "Nav".into(),
            unit_draft: NewUnitDraft::default(),
            model_draft: NewModelDraft::default(),
            pickup_draft_item: 2600,
            trigger_draft: NewTriggerDraft::default(),
            action_draft: NewActionDraft::default(),
            patch_json_input: String::new(),
            pending_patch: None,
            mml_path_input: String::new(),
            mml: MmlFile::default(),
            mml_new_entry: String::new(),
            custom_missions_dir_input: String::new(),
            custom_mission_files: Vec::new(),
            engine_bin_input: engine_bin,
            dry_run_test_play: false,
            last_test_play: None,
            status_message: "Ready — all edits routed through owedit-core MissionOp".into(),
            status_is_error: false,
        };
        app.reset_camera();
        app
    }

    pub fn set_status(&mut self, msg: impl Into<String>, is_error: bool) {
        self.status_message = msg.into();
        self.status_is_error = is_error;
    }

    pub fn revalidate(&mut self) {
        self.validation = validate_mission(&self.mission, self.game_dir.as_deref());
    }

    pub fn set_game_dir(&mut self, dir: Option<PathBuf>) {
        self.game_dir_input = dir
            .as_ref()
            .map(|p| p.display().to_string())
            .unwrap_or_default();
        self.game_dir = dir;
        self.revalidate();
        if let Some(gd) = self.game_dir.clone() {
            let mml_candidate = gd.join("netmisn").join("outwars.mml");
            if mml_candidate.is_file() {
                self.mml_path_input = mml_candidate.display().to_string();
                let _ = self.load_mml_file(&mml_candidate);
            }
            let netmisn = gd.join("netmisn");
            if netmisn.is_dir() {
                self.custom_missions_dir_input = netmisn.display().to_string();
                self.refresh_custom_missions();
            }
        }
    }

    pub fn reset_camera(&mut self) {
        let diff_ref = self.pending_patch.as_ref().map(|p| &p.report.diff);
        let b = owedit_core::mission_world_bounds(&self.mission, diff_ref);
        self.pan_world = [
            (b.min_x as f32 + b.max_x as f32) * 0.5,
            (b.min_y as f32 + b.max_y as f32) * 0.5,
        ];
        self.zoom = 1.0;
    }

    /// Execute a single `MissionOp` atomically through `owedit-core`.
    pub fn apply_op(&mut self, op: MissionOp) -> Result<(), String> {
        let patch = MissionPatch {
            description: Some(format!("GUI op: {}", op.op_name())),
            ops: vec![op],
        };
        let (next_mission, report) =
            plan_mission_patch(&self.mission, &patch, self.game_dir.as_deref())
                .map_err(|e| e.to_string())?;
        self.undo_stack.push(self.mission.clone());
        self.mission = next_mission;
        self.validation = report.validation;
        if let Some(outcome) = report.op_outcomes.first() {
            self.op_log.push(outcome.summary.clone());
            self.set_status(outcome.summary.clone(), false);
        }
        // Recompute any active patch review against the updated base mission
        if let Some(pending) = self.pending_patch.take() {
            let _ = self.propose_patch(pending.patch);
        }
        Ok(())
    }

    pub fn undo(&mut self) -> bool {
        if let Some(prev) = self.undo_stack.pop() {
            self.mission = prev;
            self.selected = None;
            self.revalidate();
            self.set_status("Undid last operation", false);
            true
        } else {
            self.set_status("Nothing to undo", false);
            false
        }
    }

    /// Load a proposed `MissionPatch` into the before-and-after review overlay without modifying `self.mission`.
    pub fn propose_patch(&mut self, patch: MissionPatch) -> Result<(), String> {
        let (preview_mission, report) =
            plan_mission_patch(&self.mission, &patch, self.game_dir.as_deref())
                .map_err(|e| e.to_string())?;
        let summary = format!(
            "Patch preview ready: {} ops, {} changes, can_apply={}",
            report.ops_applied, report.diff.total_changes, report.can_apply
        );
        self.pending_patch = Some(PendingPatchReview {
            patch,
            preview_mission,
            report,
        });
        self.active_tab = RightTab::PatchReview;
        self.set_status(summary, false);
        Ok(())
    }

    pub fn propose_patch_json(&mut self, json_str: &str) -> Result<(), String> {
        let patch: MissionPatch =
            serde_json::from_str(json_str).map_err(|e| format!("Invalid patch JSON: {e}"))?;
        self.propose_patch(patch)
    }

    /// Accept the currently previewed agent patch (requires `can_apply == true`).
    pub fn accept_pending_patch(&mut self) -> Result<(), String> {
        let pending = self
            .pending_patch
            .take()
            .ok_or_else(|| "No pending patch to accept".to_string())?;
        if !pending.report.can_apply {
            let errs = pending.report.validation.error_count;
            self.pending_patch = Some(pending);
            let msg = format!("Cannot accept patch with {errs} validation error(s)");
            self.set_status(&msg, true);
            return Err(msg);
        }
        self.undo_stack.push(self.mission.clone());
        self.mission = pending.preview_mission;
        self.validation = pending.report.validation;
        for o in &pending.report.op_outcomes {
            self.op_log.push(o.summary.clone());
        }
        self.set_status(
            format!(
                "Accepted patch ({} ops, sha256={})",
                pending.report.ops_applied,
                &pending.report.preview_output_sha256[..12.min(pending.report.preview_output_sha256.len())]
            ),
            false,
        );
        Ok(())
    }

    /// Reject and clear the currently previewed agent patch without modifying `self.mission`.
    pub fn reject_pending_patch(&mut self) {
        if self.pending_patch.take().is_some() {
            self.set_status("Rejected proposed patch", false);
        }
    }

    pub fn load_mission_file(&mut self, path: &Path) -> Result<(), String> {
        let (mission, receipt) =
            owedit_core::load_mission_with_receipt(path).map_err(|e| e.to_string())?;
        self.mission = mission;
        self.source_path = Some(path.to_path_buf());
        self.source_receipt = Some(receipt.clone());
        self.undo_stack.clear();
        self.selected = None;
        self.pending_patch = None;
        let default_out = path.with_extension("edited.mis");
        self.save_as_path = default_out.display().to_string();
        self.revalidate();
        self.reset_camera();
        self.set_status(
            format!(
                "Loaded {} ({} B, sha256={}...)",
                path.display(),
                receipt.bytes,
                &receipt.sha256[..12]
            ),
            false,
        );
        Ok(())
    }

    /// Save the current mission to a NEW file path (refuses to overwrite `source_path` and refuses if validation fails).
    pub fn save_mission_as(&mut self, output_path: &Path) -> Result<FileReceipt, String> {
        if let Some(ref src) = self.source_path
            && paths_refer_to_same_file(src, output_path)
        {
            let msg = format!(
                "Refusing to overwrite original mission {}; pick a new output path",
                src.display()
            );
            self.set_status(&msg, true);
            return Err(msg);
        }
        self.revalidate();
        if !self.validation.ok {
            let msg = format!(
                "Refusing to save: {} validation error(s)",
                self.validation.error_count
            );
            self.set_status(&msg, true);
            return Err(msg);
        }
        let bytes = self.mission.to_bytes().map_err(|e| e.to_string())?;
        if let Some(parent) = output_path.parent()
            && !parent.as_os_str().is_empty()
        {
            std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        std::fs::write(output_path, &bytes).map_err(|e| e.to_string())?;
        let disk = std::fs::read(output_path).map_err(|e| e.to_string())?;
        let receipt = FileReceipt {
            path: output_path.display().to_string(),
            bytes: disk.len(),
            sha256: sha256_hex(&disk),
        };
        self.last_save_receipt = Some(receipt.clone());
        self.set_status(
            format!(
                "Saved {} ({} B, sha256={}...)",
                receipt.path,
                receipt.bytes,
                &receipt.sha256[..12]
            ),
            false,
        );
        Ok(receipt)
    }

    pub fn load_mml_file(&mut self, path: &Path) -> Result<(), String> {
        let raw = std::fs::read(path).map_err(|e| e.to_string())?;
        let mml = MmlFile::from_bytes(&raw).map_err(|e| e.to_string())?;
        self.mml_path_input = path.display().to_string();
        self.set_status(
            format!("Loaded MML {} ({} entries)", path.display(), mml.entries.len()),
            false,
        );
        self.mml = mml;
        Ok(())
    }

    pub fn save_mml_file(&mut self, path: &Path) -> Result<FileReceipt, String> {
        let bytes = self.mml.to_bytes().map_err(|e| e.to_string())?;
        if let Some(parent) = path.parent()
            && !parent.as_os_str().is_empty()
        {
            std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        std::fs::write(path, &bytes).map_err(|e| e.to_string())?;
        let disk = std::fs::read(path).map_err(|e| e.to_string())?;
        let receipt = FileReceipt {
            path: path.display().to_string(),
            bytes: disk.len(),
            sha256: sha256_hex(&disk),
        };
        self.set_status(
            format!(
                "Saved MML {} ({} entries, sha256={}...)",
                receipt.path,
                self.mml.entries.len(),
                &receipt.sha256[..12]
            ),
            false,
        );
        Ok(receipt)
    }

    pub fn refresh_custom_missions(&mut self) {
        self.custom_mission_files.clear();
        let dir = PathBuf::from(self.custom_missions_dir_input.trim());
        if !dir.is_dir() {
            return;
        }
        if let Ok(rd) = std::fs::read_dir(&dir) {
            let mut found: Vec<PathBuf> = rd
                .flatten()
                .map(|e| e.path())
                .filter(|p| {
                    p.is_file()
                        && p.extension()
                            .and_then(|e| e.to_str())
                            .is_some_and(|e| e.eq_ignore_ascii_case("mis"))
                })
                .collect();
            found.sort();
            self.custom_mission_files = found;
        }
    }

    /// Stage the current mission into a temporary `.mis` file and launch the configured OpenOutwars engine binary.
    pub fn trigger_test_play(&mut self) -> Result<TestPlayRecord, String> {
        self.revalidate();
        if !self.validation.ok {
            let msg = format!(
                "Cannot test-play: {} validation error(s)",
                self.validation.error_count
            );
            self.set_status(&msg, true);
            return Err(msg);
        }
        let bytes = self.mission.to_bytes().map_err(|e| e.to_string())?;
        let sha = sha256_hex(&bytes);
        let stage_dir = std::env::temp_dir().join("owedit-testplay");
        std::fs::create_dir_all(&stage_dir).map_err(|e| e.to_string())?;
        let staged_path = stage_dir.join(format!("playtest_{}.mis", &sha[..12]));
        std::fs::write(&staged_path, &bytes).map_err(|e| e.to_string())?;

        let engine_bin = self.engine_bin_input.trim().to_string();
        let spawned = if self.dry_run_test_play {
            false
        } else {
            let mut cmd = Command::new(&engine_bin);
            cmd.arg("--mission").arg(&staged_path);
            if let Some(gd) = self.game_dir.clone() {
                cmd.arg("--game-dir").arg(gd);
            }
            match cmd.spawn() {
                Ok(_) => true,
                Err(e) => {
                    let record = TestPlayRecord {
                        engine_bin: engine_bin.clone(),
                        staged_mission_path: staged_path.clone(),
                        staged_sha256: sha,
                        spawned: false,
                    };
                    self.last_test_play = Some(record);
                    let msg = format!(
                        "Staged {} (could not spawn {engine_bin:?}: {e})",
                        staged_path.display()
                    );
                    self.set_status(&msg, true);
                    return Err(msg);
                }
            }
        };

        let record = TestPlayRecord {
            engine_bin: engine_bin.clone(),
            staged_mission_path: staged_path.clone(),
            staged_sha256: sha.clone(),
            spawned,
        };
        self.last_test_play = Some(record.clone());
        self.set_status(
            format!(
                "Test-play staged {} (sha256={}..., bin={})",
                staged_path.display(),
                &sha[..12],
                engine_bin
            ),
            false,
        );
        Ok(record)
    }
}
