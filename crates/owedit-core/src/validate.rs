use std::collections::HashSet;
use std::path::{Path, PathBuf};

use owformats::mis::{
    MAX_ACTIONS, MAX_COUNTERS, MAX_FLAGS, MAX_NAV_POINTS, MAX_OBJECTS, MAX_ORDERS_PER_UNIT,
    MAX_PICKUPS, MAX_TRIGGERS, MAX_UNITS, MAX_UNIT_NAME_LEN,
};
use owformats::{
    DPC_OPCODE_SWITCH, DPC_OPCODE_VOLUME, DpcFile, FfArchive, MIS_VERSION_18, MIS_VERSION_19,
    Mission, sha256_hex,
};
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
#[serde(rename_all = "snake_case")]
pub enum Severity {
    Error,
    Warning,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct ValidationIssue {
    pub severity: Severity,
    pub code: String,
    pub path: String,
    pub message: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct ValidationReport {
    pub ok: bool,
    pub roundtrip_verified: bool,
    pub rebuilt_bytes: usize,
    pub rebuilt_sha256: String,
    pub error_count: usize,
    pub warning_count: usize,
    pub issues: Vec<ValidationIssue>,
}

fn find_child_ci(dir: &Path, name: &str) -> Option<PathBuf> {
    let rd = std::fs::read_dir(dir).ok()?;
    for entry in rd.flatten() {
        if entry
            .file_name()
            .to_str()
            .is_some_and(|n| n.eq_ignore_ascii_case(name))
        {
            return Some(entry.path());
        }
    }
    None
}

fn collect_names_ci(dir: &Path) -> HashSet<String> {
    let mut set = HashSet::new();
    if let Ok(rd) = std::fs::read_dir(dir) {
        for entry in rd.flatten() {
            if entry.path().is_file()
                && let Some(n) = entry.file_name().to_str()
            {
                set.insert(n.to_ascii_lowercase());
            }
        }
    }
    set
}

struct IssueCollector {
    issues: Vec<ValidationIssue>,
}

impl IssueCollector {
    fn new() -> Self {
        Self { issues: Vec::new() }
    }

    fn err(&mut self, code: &str, path: String, message: String) {
        self.issues.push(ValidationIssue {
            severity: Severity::Error,
            code: code.into(),
            path,
            message,
        });
    }

    fn warn(&mut self, code: &str, path: String, message: String) {
        self.issues.push(ValidationIssue {
            severity: Severity::Warning,
            code: code.into(),
            path,
            message,
        });
    }
}

/// Validate a mission for byte-for-byte rebuildability, Outwars game limits, internal
/// reference integrity, and optional install-directory file/DPC ID existence.
pub fn validate_mission(mission: &Mission, game_dir: Option<&Path>) -> ValidationReport {
    let mut c = IssueCollector::new();

    // 1. Version & map count check
    if mission.version != MIS_VERSION_18 && mission.version != MIS_VERSION_19 {
        c.err(
            "invalid_version",
            "version".into(),
            format!("unsupported mission version {:?}", mission.version),
        );
    }
    let expected_maps = if mission.is_v19() { 4 } else { 1 };
    if mission.environment.map_files.len() != expected_maps {
        c.err(
            "invalid_map_files",
            "environment.map_files".into(),
            format!(
                "expected {expected_maps} map_files for {}, found {}",
                mission.version,
                mission.environment.map_files.len()
            ),
        );
    }

    // 2. Hard game limits
    let b = &mission.body;
    if b.flags.len() > MAX_FLAGS {
        c.err(
            "limit_flags",
            "body.flags".into(),
            format!("{} flags exceeds limit {MAX_FLAGS}", b.flags.len()),
        );
    }
    if b.counters.len() > MAX_COUNTERS {
        c.err(
            "limit_counters",
            "body.counters".into(),
            format!("{} counters exceeds limit {MAX_COUNTERS}", b.counters.len()),
        );
    }
    if b.triggers.len() > MAX_TRIGGERS {
        c.err(
            "limit_triggers",
            "body.triggers".into(),
            format!("{} triggers exceeds limit {MAX_TRIGGERS}", b.triggers.len()),
        );
    }
    if b.actions.len() > MAX_ACTIONS {
        c.err(
            "limit_actions",
            "body.actions".into(),
            format!("{} actions exceeds limit {MAX_ACTIONS}", b.actions.len()),
        );
    }
    if b.nav_points.len() > MAX_NAV_POINTS {
        c.err(
            "limit_nav_points",
            "body.nav_points".into(),
            format!(
                "{} nav points exceeds limit {MAX_NAV_POINTS}",
                b.nav_points.len()
            ),
        );
    }
    if b.objects.len() > MAX_OBJECTS {
        c.err(
            "limit_objects",
            "body.objects".into(),
            format!("{} models exceeds limit {MAX_OBJECTS}", b.objects.len()),
        );
    }
    if b.units.len() > MAX_UNITS {
        c.err(
            "limit_units",
            "body.units".into(),
            format!("{} units exceeds limit {MAX_UNITS}", b.units.len()),
        );
    }
    if b.pickups.len() > MAX_PICKUPS {
        c.err(
            "limit_pickups",
            "body.pickups".into(),
            format!("{} pickups exceeds limit {MAX_PICKUPS}", b.pickups.len()),
        );
    }

    if mission.environment.atmosphere.cd_track > 127 {
        c.warn(
            "cd_track_range",
            "environment.atmosphere.cd_track".into(),
            format!(
                "cd_track {} exceeds Builder range 0..=127",
                mission.environment.atmosphere.cd_track
            ),
        );
    }

    // 3. Include lists & entity-to-include checks
    let unit_include_ids: HashSet<u16> = mission.unit_files.iter().map(|u| u.special_id).collect();
    let model_include_ids: HashSet<u16> =
        mission.model_files.iter().map(|m| m.special_id).collect();

    for (i, o) in b.objects.iter().enumerate() {
        if !o.model.is_empty()
            && (o.object_type < 0 || !model_include_ids.contains(&(o.object_type as u16)))
        {
            c.err(
                "missing_model_include",
                format!("body.objects[{i}]"),
                format!(
                    "model {:?} (type {}) is not listed in header model_files",
                    o.model, o.object_type
                ),
            );
        }
    }

    for (i, u) in b.units.iter().enumerate() {
        if u.name.len() > MAX_UNIT_NAME_LEN {
            c.err(
                "unit_name_too_long",
                format!("body.units[{i}].name"),
                format!(
                    "unit name {:?} is {} chars (max {MAX_UNIT_NAME_LEN})",
                    u.name,
                    u.name.len()
                ),
            );
        }
        if !u.unit_file.is_empty()
            && (u.unit_type < 0 || !unit_include_ids.contains(&(u.unit_type as u16)))
        {
            c.err(
                "missing_unit_include",
                format!("body.units[{i}]"),
                format!(
                    "unit {:?} ({:?}, type {}) is not listed in header unit_files",
                    u.name, u.unit_file, u.unit_type
                ),
            );
        }
        if u.orders.len() > MAX_ORDERS_PER_UNIT {
            c.err(
                "limit_orders",
                format!("body.units[{i}].orders"),
                format!(
                    "unit {:?} has {} orders (max {MAX_ORDERS_PER_UNIT})",
                    u.name,
                    u.orders.len()
                ),
            );
        }
        for (j, o) in u.orders.iter().enumerate() {
            if o.trigger >= 0 && (o.trigger as usize) >= b.triggers.len() {
                c.err(
                    "order_bad_trigger",
                    format!("body.units[{i}].orders[{j}].trigger"),
                    format!(
                        "order references trigger {} out of range (0..{})",
                        o.trigger,
                        b.triggers.len()
                    ),
                );
            }
            match o.target {
                0 => {
                    if o.params[0] < 0 || (o.params[0] as usize) >= b.units.len() {
                        c.err(
                            "order_bad_unit_target",
                            format!("body.units[{i}].orders[{j}].params[0]"),
                            format!("order targets missing unit {}", o.params[0]),
                        );
                    }
                }
                1 => {
                    if o.params[0] < 0 || (o.params[0] as usize) >= b.objects.len() {
                        c.err(
                            "order_bad_model_target",
                            format!("body.units[{i}].orders[{j}].params[0]"),
                            format!("order targets missing model {}", o.params[0]),
                        );
                    }
                }
                2 => {
                    if o.params[1] == -1 {
                        c.warn(
                            "order_unset_nav_target",
                            format!("body.units[{i}].orders[{j}].params[1]"),
                            "order has unset nav point target (-1)".into(),
                        );
                    } else if o.params[1] < 0 || (o.params[1] as usize) >= b.nav_points.len() {
                        c.err(
                            "order_bad_nav_target",
                            format!("body.units[{i}].orders[{j}].params[1]"),
                            format!("order targets missing nav point {}", o.params[1]),
                        );
                    }
                }
                3 => {
                    if let Some(route) = o.route() {
                        for (k, &np) in route.iter().enumerate() {
                            if np < 0 || (np as usize) >= b.nav_points.len() {
                                c.err(
                                    "order_bad_route_nav",
                                    format!("body.units[{i}].orders[{j}].params[{}]", k + 1),
                                    format!("order route references missing nav point {np}"),
                                );
                            }
                        }
                    }
                }
                _ => {}
            }
        }
    }

    for (i, pk) in b.pickups.iter().enumerate() {
        if !(-4000..=4000).contains(&pk.visible_range) {
            c.err(
                "pickup_visible_range",
                format!("body.pickups[{i}].visible_range"),
                format!(
                    "pickup visible_range {} outside -4000..=4000",
                    pk.visible_range
                ),
            );
        }
        if !(0..=50).contains(&pk.collision_range) {
            c.err(
                "pickup_collision_range",
                format!("body.pickups[{i}].collision_range"),
                format!(
                    "pickup collision_range {} outside 0..=50",
                    pk.collision_range
                ),
            );
        }
    }

    // 4. Trigger & Action internal reference integrity
    for (i, t) in b.triggers.iter().enumerate() {
        let [p0, p1, p2, _] = t.params;
        match t.kind {
            0 => {
                if p0 < 0 || (p0 as usize) >= b.objects.len() {
                    c.err(
                        "trigger_bad_model",
                        format!("body.triggers[{i}]"),
                        format!("trigger {:?} references missing model {p0}", t.label),
                    );
                }
            }
            1 => {
                if p0 < 0 || (p0 as usize) >= b.units.len() {
                    c.err(
                        "trigger_bad_unit",
                        format!("body.triggers[{i}]"),
                        format!("trigger {:?} references missing unit {p0}", t.label),
                    );
                }
                if p1 == 4 && (p2 < 0 || (p2 as usize) >= b.nav_points.len()) {
                    c.err(
                        "trigger_bad_nav",
                        format!("body.triggers[{i}]"),
                        format!("trigger {:?} references missing nav point {p2}", t.label),
                    );
                }
            }
            3 => {
                if p0 < 0 || (p0 as usize) >= b.flags.len() {
                    c.err(
                        "trigger_bad_flag",
                        format!("body.triggers[{i}]"),
                        format!("trigger {:?} references missing flag {p0}", t.label),
                    );
                }
            }
            4 => {
                if p0 < 0 || (p0 as usize) >= b.counters.len() {
                    c.err(
                        "trigger_bad_counter",
                        format!("body.triggers[{i}]"),
                        format!("trigger {:?} references missing counter {p0}", t.label),
                    );
                }
            }
            _ => {}
        }
    }

    for (i, a) in b.actions.iter().enumerate() {
        if a.trigger < 0 || (a.trigger as usize) >= b.triggers.len() {
            c.err(
                "action_bad_trigger",
                format!("body.actions[{i}].trigger"),
                format!(
                    "action {:?} points to missing trigger {} (count {})",
                    a.label,
                    a.trigger,
                    b.triggers.len()
                ),
            );
        }
        let [p0, _, _, _] = a.params;
        match a.kind {
            1 => {
                if p0 < 0 || (p0 as usize) >= b.objects.len() {
                    c.warn(
                        "action_bad_model",
                        format!("body.actions[{i}]"),
                        format!("model action {:?} references missing model {p0}", a.label),
                    );
                }
            }
            2 => {
                if p0 < 0 || (p0 as usize) >= b.units.len() {
                    c.err(
                        "action_bad_unit",
                        format!("body.actions[{i}]"),
                        format!("action {:?} references missing unit {p0}", a.label),
                    );
                }
            }
            3 => {
                if p0 < 0 || (p0 as usize) >= b.flags.len() {
                    c.err(
                        "action_bad_flag",
                        format!("body.actions[{i}]"),
                        format!("action {:?} references missing flag {p0}", a.label),
                    );
                }
            }
            4 => {
                if p0 < 0 || (p0 as usize) >= b.counters.len() {
                    c.err(
                        "action_bad_counter",
                        format!("body.actions[{i}]"),
                        format!("action {:?} references missing counter {p0}", a.label),
                    );
                }
            }
            _ => {}
        }
    }

    // 5. Optional install-directory file & environment DPC switch/volume verification
    if let Some(root) = game_dir {
        let structs_dir = find_child_ci(root, "structs");
        let misn_dir = find_child_ci(root, "misn");
        let netmisn_dir = find_child_ci(root, "netmisn");
        let units_dir = find_child_ci(root, "units");

        let structs_files = structs_dir
            .as_deref()
            .map(collect_names_ci)
            .unwrap_or_default();
        let misn_files = misn_dir
            .as_deref()
            .map(collect_names_ci)
            .unwrap_or_default();
        let netmisn_files = netmisn_dir
            .as_deref()
            .map(collect_names_ci)
            .unwrap_or_default();
        let units_loose = units_dir
            .as_deref()
            .map(collect_names_ci)
            .unwrap_or_default();

        let mut units_ff_names = HashSet::new();
        if let Some(units_ff_path) = find_child_ci(root, "units.ff")
            && let Ok(raw) = std::fs::read(&units_ff_path)
            && let Ok(table) = FfArchive::read_table_info(&raw)
        {
            for entry in table {
                units_ff_names.insert(entry.name.to_ascii_lowercase());
            }
        }

        let has_model_or_unit_asset = |name: &str| -> bool {
            let lower = name.to_ascii_lowercase();
            units_ff_names.contains(&lower)
                || structs_files.contains(&lower)
                || units_loose.contains(&lower)
                || misn_files.contains(&lower)
        };

        if !mission.environment_file.is_empty() {
            let env_path = structs_dir
                .as_deref()
                .and_then(|d| find_child_ci(d, &mission.environment_file));
            if let Some(ep) = env_path {
                if let Ok(raw) = std::fs::read(&ep) {
                    match DpcFile::from_bytes(&raw) {
                        Ok(dpc) => {
                            let switches = dpc.ids(DPC_OPCODE_SWITCH);
                            let volumes = dpc.ids(DPC_OPCODE_VOLUME);
                            for (i, t) in b.triggers.iter().enumerate() {
                                if t.kind == 2 {
                                    let sid = t.params[0] as u16;
                                    if !switches.contains_key(&sid) {
                                        c.warn(
                                            "dpc_missing_switch",
                                            format!("body.triggers[{i}]"),
                                            format!(
                                                "destructible trigger {:?} names switch id {sid} not found in {}",
                                                t.label, mission.environment_file
                                            ),
                                        );
                                    }
                                } else if t.kind == 1 && t.params[1] == 5 {
                                    let vid = t.params[2] as u16;
                                    if !volumes.contains_key(&vid) {
                                        c.warn(
                                            "dpc_missing_volume",
                                            format!("body.triggers[{i}]"),
                                            format!(
                                                "volume trigger {:?} names volume id {vid} not found in {}",
                                                t.label, mission.environment_file
                                            ),
                                        );
                                    }
                                }
                            }
                            for (i, a) in b.actions.iter().enumerate() {
                                if a.kind == 5 {
                                    let sid = a.params[0] as u16;
                                    if !switches.contains_key(&sid) {
                                        c.warn(
                                            "dpc_missing_switch",
                                            format!("body.actions[{i}]"),
                                            format!(
                                                "switch action {:?} names switch id {sid} not found in {}",
                                                a.label, mission.environment_file
                                            ),
                                        );
                                    }
                                }
                            }
                        }
                        Err(e) => c.err(
                            "invalid_environment_dpc",
                            "environment_file".into(),
                            format!("failed to parse {}: {e}", mission.environment_file),
                        ),
                    }
                }
            } else {
                c.err(
                    "missing_environment_file",
                    "environment_file".into(),
                    format!(
                        "environment file {:?} not found under {}/structs",
                        mission.environment_file,
                        root.display()
                    ),
                );
            }
        }

        for (i, mf) in mission.model_files.iter().enumerate() {
            if !mf.file.is_empty() && !has_model_or_unit_asset(&mf.file) {
                c.err(
                    "missing_model_file",
                    format!("model_files[{i}]"),
                    format!(
                        "model file {:?} not found in units.ff or structs/units/misn",
                        mf.file
                    ),
                );
            }
        }

        for (i, uf) in mission.unit_files.iter().enumerate() {
            if !uf.file.is_empty() && !has_model_or_unit_asset(&uf.file) {
                c.err(
                    "missing_unit_file",
                    format!("unit_files[{i}]"),
                    format!(
                        "unit file {:?} not found in units.ff or structs/units/misn",
                        uf.file
                    ),
                );
            }
        }

        for (i, map_file) in mission.environment.map_files.iter().enumerate() {
            if !map_file.is_empty() {
                let lower = map_file.to_ascii_lowercase();
                if !misn_files.contains(&lower)
                    && !netmisn_files.contains(&lower)
                    && !structs_files.contains(&lower)
                {
                    c.err(
                        "missing_map_file",
                        format!("environment.map_files[{i}]"),
                        format!(
                            "map file {:?} not found in misn/netmisn/structs",
                            map_file
                        ),
                    );
                }
            }
        }
    }

    // 6. Byte-for-byte rebuildability verification
    let (roundtrip_verified, rebuilt_bytes, rebuilt_sha256) = match mission.to_bytes() {
        Ok(bytes1) => {
            let sha1 = sha256_hex(&bytes1);
            match Mission::from_bytes(&bytes1).and_then(|reparsed| reparsed.to_bytes()) {
                Ok(bytes2) if bytes1 == bytes2 => (true, bytes1.len(), sha1),
                Ok(bytes2) => {
                    c.err(
                        "roundtrip_mismatch",
                        "$".into(),
                        format!(
                            "re-serialized mission differs on second pass ({} vs {} bytes)",
                            bytes1.len(),
                            bytes2.len()
                        ),
                    );
                    (false, bytes1.len(), sha1)
                }
                Err(e) => {
                    c.err(
                        "roundtrip_reparse_failed",
                        "$".into(),
                        format!("serialized mission failed re-parse: {e}"),
                    );
                    (false, bytes1.len(), sha1)
                }
            }
        }
        Err(e) => {
            c.err(
                "serialize_failed",
                "$".into(),
                format!("mission failed serialization: {e}"),
            );
            (false, 0, String::new())
        }
    };

    let issues = c.issues;
    let error_count = issues
        .iter()
        .filter(|i| i.severity == Severity::Error)
        .count();
    let warning_count = issues
        .iter()
        .filter(|i| i.severity == Severity::Warning)
        .count();

    ValidationReport {
        ok: error_count == 0 && roundtrip_verified,
        roundtrip_verified,
        rebuilt_bytes,
        rebuilt_sha256,
        error_count,
        warning_count,
        issues,
    }
}
