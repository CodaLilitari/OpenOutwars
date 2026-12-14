use std::collections::BTreeMap;

use owformats::mis::{
    MAX_ACTIONS, MAX_NAV_POINTS, MAX_OBJECTS, MAX_PICKUPS, MAX_TRIGGERS, MAX_UNITS,
    MAX_UNIT_NAME_LEN,
};
use owformats::{
    IncludeFile, Mission, MissionAction, MissionObject, MissionPickup, MissionTrigger, MissionUnit,
    NavPoint, UnitOrder, describe_action, describe_trigger,
};
use schemars::{JsonSchema, schema_for};
use serde::{Deserialize, Serialize};

use crate::error::{EditError, Result};

pub const MIN_PATCH_OPS: usize = 1;
pub const MAX_PATCH_OPS: usize = 1_000;

pub const ALL_OP_NAMES: &[&str] = &[
    "place_unit",
    "move_unit",
    "remove_unit",
    "place_model",
    "move_model",
    "remove_model",
    "place_pickup",
    "move_pickup",
    "remove_pickup",
    "place_nav_point",
    "move_nav_point",
    "remove_nav_point",
    "add_trigger",
    "update_trigger",
    "remove_trigger",
    "add_action",
    "update_action",
    "remove_action",
    "set_mission_params",
    "set_fog",
    "set_atmosphere",
];

fn default_true() -> bool {
    true
}

fn default_unit_size() -> u8 {
    1
}

fn default_formation() -> u8 {
    5 // vee
}

fn default_unit_flags() -> u8 {
    0x01 // active
}

fn default_acceptance_radius() -> i32 {
    10
}

fn default_deviation_radius() -> i32 {
    20
}

fn default_visible_range() -> i32 {
    1000
}

fn default_collision_range() -> i32 {
    25
}

/// Every mission mutation in `owedit`, `owedit-agent`, and `owedit-mcp` is a single variant of
/// this enum. Compile-time exhaustiveness guarantees all three front doors stay 100% in sync,
/// and `schemars` generates Draft 2020-12 JSON Schemas straight from these Rust types.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum MissionOp {
    /// Place a new unit (squad or spawn point) in the mission body.
    PlaceUnit {
        name: String,
        #[serde(default = "default_unit_size")]
        size: u8,
        #[serde(default = "default_formation")]
        formation: u8,
        unit_file: String,
        #[serde(rename = "type")]
        unit_type: i16,
        /// 0 = friend, 1 = enemy, 2 = neutral.
        side: i32,
        pos: [i32; 3],
        #[serde(default)]
        angles: [i32; 3],
        #[serde(default)]
        ammunition_type: i32,
        #[serde(default = "default_unit_flags")]
        flags: u8,
        #[serde(default)]
        orders: Vec<UnitOrder>,
        /// Automatically append `(unit_file, type)` to header `unit_files` if not already included.
        #[serde(default = "default_true")]
        auto_include: bool,
    },
    /// Move (and optionally rotate) an existing unit by index.
    MoveUnit {
        index: usize,
        pos: [i32; 3],
        #[serde(default, skip_serializing_if = "Option::is_none")]
        angles: Option<[i32; 3]>,
    },
    /// Remove a unit by index.
    RemoveUnit { index: usize },

    /// Place a new model/object (e.g., CTF flag, cyball, structure model) in `body.objects`.
    PlaceModel {
        label: String,
        model: String,
        #[serde(rename = "type")]
        object_type: i16,
        pos: [i32; 3],
        #[serde(default)]
        angles: [i32; 3],
        /// Automatically append `(model, type)` to header `model_files` if not already included.
        #[serde(default = "default_true")]
        auto_include: bool,
    },
    /// Move (and optionally rotate) an existing model/object by index.
    MoveModel {
        index: usize,
        pos: [i32; 3],
        #[serde(default, skip_serializing_if = "Option::is_none")]
        angles: Option<[i32; 3]>,
    },
    /// Remove a model/object by index.
    RemoveModel { index: usize },

    /// Place a new pickup item (2500 grenade, 2510 mines, 2520 rifle, 2530 missile, 2600 health, 2610 armor, 2630 cloak).
    PlacePickup {
        item: i32,
        #[serde(default = "default_visible_range")]
        visible_range: i32,
        #[serde(default = "default_collision_range")]
        collision_range: i32,
        pos: [i32; 3],
    },
    /// Move an existing pickup by index (optionally updating ranges).
    MovePickup {
        index: usize,
        pos: [i32; 3],
        #[serde(default, skip_serializing_if = "Option::is_none")]
        visible_range: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        collision_range: Option<i32>,
    },
    /// Remove a pickup by index.
    RemovePickup { index: usize },

    /// Place a new navigation point.
    PlaceNavPoint {
        label: String,
        pos: [i32; 3],
        #[serde(default = "default_acceptance_radius")]
        acceptance_radius: i32,
        #[serde(default = "default_deviation_radius")]
        deviation_radius: i32,
        #[serde(default)]
        flags: u8,
    },
    /// Move an existing navigation point by index (optionally updating radii or flags).
    MoveNavPoint {
        index: usize,
        pos: [i32; 3],
        #[serde(default, skip_serializing_if = "Option::is_none")]
        acceptance_radius: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        deviation_radius: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        flags: Option<u8>,
    },
    /// Remove a navigation point by index.
    RemoveNavPoint { index: usize },

    /// Append a new trigger (max 50).
    AddTrigger {
        label: String,
        kind: u8,
        params: [i32; 4],
    },
    /// Update fields of an existing trigger by index.
    UpdateTrigger {
        index: usize,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        label: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        kind: Option<u8>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        params: Option<[i32; 4]>,
    },
    /// Remove a trigger by index.
    RemoveTrigger { index: usize },

    /// Append a new action bound to `trigger` index (max 200).
    AddAction {
        label: String,
        trigger: i32,
        kind: u8,
        params: [i32; 4],
    },
    /// Update fields of an existing action by index.
    UpdateAction {
        index: usize,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        label: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        trigger: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        kind: Option<u8>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        params: Option<[i32; 4]>,
    },
    /// Remove an action by index.
    RemoveAction { index: usize },

    /// Update general / multiplayer / loadout / environment mission parameters.
    SetMissionParams {
        #[serde(default, skip_serializing_if = "Option::is_none")]
        title: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        multiplayer: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        default_codename: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        max_players: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        game_type: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        game_options: Option<u8>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        tech_level: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        squadmates: Option<[i32; 3]>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        suit: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        weapons: Option<[i32; 5]>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        environment_file: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        environment_id: Option<u16>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        climate: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        time_limit: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        mission_start: Option<i32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        map_size: Option<[i32; 2]>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        panorama_file: Option<String>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        text_lines: Option<[String; 5]>,
    },

    /// Update mission fog settings.
    SetFog {
        #[serde(default, skip_serializing_if = "Option::is_none")]
        fog_on: Option<bool>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        fog_range: Option<u32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        fog_rgb: Option<[u8; 3]>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        fog_power: Option<[f32; 3]>,
    },

    /// Update non-fog atmosphere, lighting, clip range, sensor, and sound settings.
    SetAtmosphere {
        #[serde(default, skip_serializing_if = "Option::is_none")]
        background_rgb: Option<[u8; 3]>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        clip_range: Option<u32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        sensor_degradation: Option<u32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        lantern_range: Option<u32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        lantern_intensity: Option<u32>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        sound_use_special_id: Option<u16>,
        #[serde(default, skip_serializing_if = "Option::is_none")]
        cd_track: Option<u16>,
    },
}

/// Atomic batch of 1..=1000 mission operations.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct MissionPatch {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub description: Option<String>,
    pub ops: Vec<MissionOp>,
}

impl MissionPatch {
    pub fn validate_envelope(&self) -> Result<()> {
        if self.ops.len() < MIN_PATCH_OPS || self.ops.len() > MAX_PATCH_OPS {
            return Err(EditError::InvalidPatch(format!(
                "patch must contain between {MIN_PATCH_OPS} and {MAX_PATCH_OPS} operations, got {}",
                self.ops.len()
            )));
        }
        Ok(())
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct OpOutcome {
    pub index: usize,
    pub op: String,
    pub summary: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub created_index: Option<usize>,
}

impl MissionOp {
    pub fn op_name(&self) -> &'static str {
        match self {
            Self::PlaceUnit { .. } => "place_unit",
            Self::MoveUnit { .. } => "move_unit",
            Self::RemoveUnit { .. } => "remove_unit",
            Self::PlaceModel { .. } => "place_model",
            Self::MoveModel { .. } => "move_model",
            Self::RemoveModel { .. } => "remove_model",
            Self::PlacePickup { .. } => "place_pickup",
            Self::MovePickup { .. } => "move_pickup",
            Self::RemovePickup { .. } => "remove_pickup",
            Self::PlaceNavPoint { .. } => "place_nav_point",
            Self::MoveNavPoint { .. } => "move_nav_point",
            Self::RemoveNavPoint { .. } => "remove_nav_point",
            Self::AddTrigger { .. } => "add_trigger",
            Self::UpdateTrigger { .. } => "update_trigger",
            Self::RemoveTrigger { .. } => "remove_trigger",
            Self::AddAction { .. } => "add_action",
            Self::UpdateAction { .. } => "update_action",
            Self::RemoveAction { .. } => "remove_action",
            Self::SetMissionParams { .. } => "set_mission_params",
            Self::SetFog { .. } => "set_fog",
            Self::SetAtmosphere { .. } => "set_atmosphere",
        }
    }

    pub fn apply(&self, op_idx: usize, mission: &mut Mission) -> Result<OpOutcome> {
        let op = self.op_name();
        let fail = |msg: String| EditError::OpFailed {
            index: op_idx,
            op,
            message: msg,
        };

        match self {
            Self::PlaceUnit {
                name,
                size,
                formation,
                unit_file,
                unit_type,
                side,
                pos,
                angles,
                ammunition_type,
                flags,
                orders,
                auto_include,
            } => {
                if mission.body.units.len() >= MAX_UNITS {
                    return Err(fail(format!("unit limit ({MAX_UNITS}) reached")));
                }
                if name.len() > MAX_UNIT_NAME_LEN {
                    return Err(fail(format!(
                        "unit name {name:?} exceeds {MAX_UNIT_NAME_LEN} chars"
                    )));
                }
                if *auto_include && !unit_file.is_empty() && *unit_type >= 0 {
                    let sid = *unit_type as u16;
                    if !mission.unit_files.iter().any(|uf| uf.special_id == sid) {
                        mission.unit_files.push(IncludeFile {
                            file: unit_file.clone(),
                            special_id: sid,
                        });
                    }
                }
                let created = mission.body.units.len();
                mission.body.units.push(MissionUnit {
                    name: name.clone(),
                    size: *size,
                    size_hi: 0,
                    formation: *formation,
                    formation_hi: 0,
                    unit_file: unit_file.clone(),
                    unit_type: *unit_type,
                    side: *side,
                    pos: *pos,
                    angles: *angles,
                    ammunition_type: *ammunition_type,
                    flags: *flags,
                    reserved_8: [0; 8],
                    orders: orders.clone(),
                });
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("placed unit #{created} {name:?} ({unit_file}) at {pos:?}"),
                    created_index: Some(created),
                })
            }
            Self::MoveUnit { index, pos, angles } => {
                let len = mission.body.units.len();
                let u = mission
                    .body
                    .units
                    .get_mut(*index)
                    .ok_or_else(|| fail(format!("unit index {index} out of range (len {len})")))?;
                let old_pos = u.pos;
                u.pos = *pos;
                if let Some(a) = angles {
                    u.angles = *a;
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("moved unit #{index} {:?} {old_pos:?} -> {pos:?}", u.name),
                    created_index: None,
                })
            }
            Self::RemoveUnit { index } => {
                let len = mission.body.units.len();
                if *index >= len {
                    return Err(fail(format!("unit index {index} out of range (len {len})")));
                }
                let k = *index as i32;
                for (ti, t) in mission.body.triggers.iter().enumerate() {
                    if t.kind == 1 && t.params[0] == k {
                        return Err(fail(format!(
                            "cannot remove unit #{index}: still referenced by trigger #{ti} {:?}",
                            t.label
                        )));
                    }
                }
                for (ai, a) in mission.body.actions.iter().enumerate() {
                    if a.kind == 2 && a.params[0] == k {
                        return Err(fail(format!(
                            "cannot remove unit #{index}: still referenced by action #{ai} {:?}",
                            a.label
                        )));
                    }
                }
                for (ui, u) in mission.body.units.iter().enumerate() {
                    if ui == *index {
                        continue;
                    }
                    for (oi, o) in u.orders.iter().enumerate() {
                        if o.target == 0 && o.params[0] == k {
                            return Err(fail(format!(
                                "cannot remove unit #{index}: still referenced by unit #{ui} {:?} order #{oi}",
                                u.name
                            )));
                        }
                    }
                }
                let removed = mission.body.units.remove(*index);
                for t in &mut mission.body.triggers {
                    if t.kind == 1 && t.params[0] > k {
                        t.params[0] -= 1;
                    }
                }
                for a in &mut mission.body.actions {
                    if a.kind == 2 && a.params[0] > k {
                        a.params[0] -= 1;
                    }
                }
                for u in &mut mission.body.units {
                    for o in &mut u.orders {
                        if o.target == 0 && o.params[0] > k {
                            o.params[0] -= 1;
                        }
                    }
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed unit #{index} {:?}", removed.name),
                    created_index: None,
                })
            }
            Self::PlaceModel {
                label,
                model,
                object_type,
                pos,
                angles,
                auto_include,
            } => {
                if mission.body.objects.len() >= MAX_OBJECTS {
                    return Err(fail(format!("model/object limit ({MAX_OBJECTS}) reached")));
                }
                if *auto_include && !model.is_empty() && *object_type >= 0 {
                    let sid = *object_type as u16;
                    if !mission.model_files.iter().any(|mf| mf.special_id == sid) {
                        mission.model_files.push(IncludeFile {
                            file: model.clone(),
                            special_id: sid,
                        });
                    }
                }
                let created = mission.body.objects.len();
                mission.body.objects.push(MissionObject {
                    label: label.clone(),
                    model: model.clone(),
                    object_type: *object_type,
                    pos: *pos,
                    angles: *angles,
                    reserved_8: [0; 8],
                });
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("placed model #{created} {label:?} ({model}) at {pos:?}"),
                    created_index: Some(created),
                })
            }
            Self::MoveModel { index, pos, angles } => {
                let len = mission.body.objects.len();
                let o = mission
                    .body
                    .objects
                    .get_mut(*index)
                    .ok_or_else(|| fail(format!("model index {index} out of range (len {len})")))?;
                let old_pos = o.pos;
                o.pos = *pos;
                if let Some(a) = angles {
                    o.angles = *a;
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("moved model #{index} {:?} {old_pos:?} -> {pos:?}", o.label),
                    created_index: None,
                })
            }
            Self::RemoveModel { index } => {
                let len = mission.body.objects.len();
                if *index >= len {
                    return Err(fail(format!("model index {index} out of range (len {len})")));
                }
                let k = *index as i32;
                for (ti, t) in mission.body.triggers.iter().enumerate() {
                    if t.kind == 0 && t.params[0] == k {
                        return Err(fail(format!(
                            "cannot remove model #{index}: still referenced by trigger #{ti} {:?}",
                            t.label
                        )));
                    }
                }
                for (ai, a) in mission.body.actions.iter().enumerate() {
                    if a.kind == 1 && a.params[0] == k {
                        return Err(fail(format!(
                            "cannot remove model #{index}: still referenced by action #{ai} {:?}",
                            a.label
                        )));
                    }
                }
                for (ui, u) in mission.body.units.iter().enumerate() {
                    for (oi, o) in u.orders.iter().enumerate() {
                        if o.target == 1 && o.params[0] == k {
                            return Err(fail(format!(
                                "cannot remove model #{index}: still referenced by unit #{ui} {:?} order #{oi}",
                                u.name
                            )));
                        }
                    }
                }
                let removed = mission.body.objects.remove(*index);
                for t in &mut mission.body.triggers {
                    if t.kind == 0 && t.params[0] > k {
                        t.params[0] -= 1;
                    }
                }
                for a in &mut mission.body.actions {
                    if a.kind == 1 && a.params[0] > k {
                        a.params[0] -= 1;
                    }
                }
                for u in &mut mission.body.units {
                    for o in &mut u.orders {
                        if o.target == 1 && o.params[0] > k {
                            o.params[0] -= 1;
                        }
                    }
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed model #{index} {:?}", removed.label),
                    created_index: None,
                })
            }
            Self::PlacePickup {
                item,
                visible_range,
                collision_range,
                pos,
            } => {
                if mission.body.pickups.len() >= MAX_PICKUPS {
                    return Err(fail(format!("pickup limit ({MAX_PICKUPS}) reached")));
                }
                let created = mission.body.pickups.len();
                mission.body.pickups.push(MissionPickup {
                    item: *item,
                    visible_range: *visible_range,
                    collision_range: *collision_range,
                    pos: *pos,
                });
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("placed pickup #{created} item {item} at {pos:?}"),
                    created_index: Some(created),
                })
            }
            Self::MovePickup {
                index,
                pos,
                visible_range,
                collision_range,
            } => {
                let len = mission.body.pickups.len();
                let pk = mission
                    .body
                    .pickups
                    .get_mut(*index)
                    .ok_or_else(|| fail(format!("pickup index {index} out of range (len {len})")))?;
                let old_pos = pk.pos;
                pk.pos = *pos;
                if let Some(v) = visible_range {
                    pk.visible_range = *v;
                }
                if let Some(c) = collision_range {
                    pk.collision_range = *c;
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("moved pickup #{index} item {} {old_pos:?} -> {pos:?}", pk.item),
                    created_index: None,
                })
            }
            Self::RemovePickup { index } => {
                let len = mission.body.pickups.len();
                if *index >= len {
                    return Err(fail(format!("pickup index {index} out of range (len {len})")));
                }
                let removed = mission.body.pickups.remove(*index);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed pickup #{index} item {}", removed.item),
                    created_index: None,
                })
            }
            Self::PlaceNavPoint {
                label,
                pos,
                acceptance_radius,
                deviation_radius,
                flags,
            } => {
                if mission.body.nav_points.len() >= MAX_NAV_POINTS {
                    return Err(fail(format!("nav point limit ({MAX_NAV_POINTS}) reached")));
                }
                let created = mission.body.nav_points.len();
                mission.body.nav_points.push(NavPoint {
                    label: label.clone(),
                    pos: *pos,
                    acceptance_radius: *acceptance_radius,
                    deviation_radius: *deviation_radius,
                    flags: *flags,
                });
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("placed nav point #{created} {label:?} at {pos:?}"),
                    created_index: Some(created),
                })
            }
            Self::MoveNavPoint {
                index,
                pos,
                acceptance_radius,
                deviation_radius,
                flags,
            } => {
                let len = mission.body.nav_points.len();
                let nav = mission.body.nav_points.get_mut(*index).ok_or_else(|| {
                    fail(format!("nav point index {index} out of range (len {len})"))
                })?;
                let old_pos = nav.pos;
                nav.pos = *pos;
                if let Some(ar) = acceptance_radius {
                    nav.acceptance_radius = *ar;
                }
                if let Some(dr) = deviation_radius {
                    nav.deviation_radius = *dr;
                }
                if let Some(f) = flags {
                    nav.flags = *f;
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!(
                        "moved nav point #{index} {:?} {old_pos:?} -> {pos:?}",
                        nav.label
                    ),
                    created_index: None,
                })
            }
            Self::RemoveNavPoint { index } => {
                let len = mission.body.nav_points.len();
                if *index >= len {
                    return Err(fail(format!(
                        "nav point index {index} out of range (len {len})"
                    )));
                }
                let k = *index as i32;
                for (ti, t) in mission.body.triggers.iter().enumerate() {
                    if t.kind == 1 && t.params[1] == 4 && t.params[2] == k {
                        return Err(fail(format!(
                            "cannot remove nav point #{index}: still referenced by trigger #{ti} {:?}",
                            t.label
                        )));
                    }
                }
                for (ui, u) in mission.body.units.iter().enumerate() {
                    for (oi, o) in u.orders.iter().enumerate() {
                        if o.target == 2 && o.params[1] == k {
                            return Err(fail(format!(
                                "cannot remove nav point #{index}: still referenced by unit #{ui} {:?} order #{oi}",
                                u.name
                            )));
                        }
                        if o.target == 3 {
                            let count = o.params[0].clamp(0, 8) as usize;
                            if o.params[1..1 + count].contains(&k) {
                                return Err(fail(format!(
                                    "cannot remove nav point #{index}: still referenced by unit #{ui} {:?} order #{oi} route",
                                    u.name
                                )));
                            }
                        }
                    }
                }
                let removed = mission.body.nav_points.remove(*index);
                for t in &mut mission.body.triggers {
                    if t.kind == 1 && t.params[1] == 4 && t.params[2] > k {
                        t.params[2] -= 1;
                    }
                }
                for u in &mut mission.body.units {
                    for o in &mut u.orders {
                        if o.target == 2 && o.params[1] > k {
                            o.params[1] -= 1;
                        } else if o.target == 3 {
                            let count = o.params[0].clamp(0, 8) as usize;
                            for slot in &mut o.params[1..1 + count] {
                                if *slot > k {
                                    *slot -= 1;
                                }
                            }
                        }
                    }
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed nav point #{index} {:?}", removed.label),
                    created_index: None,
                })
            }
            Self::AddTrigger {
                label,
                kind,
                params,
            } => {
                if mission.body.triggers.len() >= MAX_TRIGGERS {
                    return Err(fail(format!("trigger limit ({MAX_TRIGGERS}) reached")));
                }
                let created = mission.body.triggers.len();
                let trig = MissionTrigger {
                    label: label.clone(),
                    kind: *kind,
                    kind_hi: 0,
                    params: *params,
                };
                let desc = describe_trigger(&trig);
                mission.body.triggers.push(trig);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("added trigger #{created} {label:?}: {desc}"),
                    created_index: Some(created),
                })
            }
            Self::UpdateTrigger {
                index,
                label,
                kind,
                params,
            } => {
                let len = mission.body.triggers.len();
                let t = mission.body.triggers.get_mut(*index).ok_or_else(|| {
                    fail(format!("trigger index {index} out of range (len {len})"))
                })?;
                if let Some(l) = label {
                    t.label = l.clone();
                }
                if let Some(k) = kind {
                    t.kind = *k;
                    t.kind_hi = 0;
                }
                if let Some(p) = params {
                    t.params = *p;
                }
                let desc = describe_trigger(t);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("updated trigger #{index} {:?}: {desc}", t.label),
                    created_index: None,
                })
            }
            Self::RemoveTrigger { index } => {
                let len = mission.body.triggers.len();
                if *index >= len {
                    return Err(fail(format!(
                        "trigger index {index} out of range (len {len})"
                    )));
                }
                let k = *index as i32;
                for (ai, a) in mission.body.actions.iter().enumerate() {
                    if a.trigger == k {
                        return Err(fail(format!(
                            "cannot remove trigger #{index}: still referenced by action #{ai} {:?}",
                            a.label
                        )));
                    }
                }
                for (ui, u) in mission.body.units.iter().enumerate() {
                    for (oi, o) in u.orders.iter().enumerate() {
                        if o.trigger == k {
                            return Err(fail(format!(
                                "cannot remove trigger #{index}: still referenced by unit #{ui} {:?} order #{oi}",
                                u.name
                            )));
                        }
                    }
                }
                let removed = mission.body.triggers.remove(*index);
                for a in &mut mission.body.actions {
                    if a.trigger > k {
                        a.trigger -= 1;
                    }
                }
                for u in &mut mission.body.units {
                    for o in &mut u.orders {
                        if o.trigger > k {
                            o.trigger -= 1;
                        }
                    }
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed trigger #{index} {:?}", removed.label),
                    created_index: None,
                })
            }
            Self::AddAction {
                label,
                trigger,
                kind,
                params,
            } => {
                if mission.body.actions.len() >= MAX_ACTIONS {
                    return Err(fail(format!("action limit ({MAX_ACTIONS}) reached")));
                }
                let created = mission.body.actions.len();
                let act = MissionAction {
                    label: label.clone(),
                    trigger: *trigger,
                    kind: *kind,
                    kind_hi: 0,
                    params: *params,
                };
                let desc = describe_action(&act);
                mission.body.actions.push(act);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("added action #{created} {label:?} (on trigger {trigger}): {desc}"),
                    created_index: Some(created),
                })
            }
            Self::UpdateAction {
                index,
                label,
                trigger,
                kind,
                params,
            } => {
                let len = mission.body.actions.len();
                let a = mission
                    .body
                    .actions
                    .get_mut(*index)
                    .ok_or_else(|| fail(format!("action index {index} out of range (len {len})")))?;
                if let Some(l) = label {
                    a.label = l.clone();
                }
                if let Some(t) = trigger {
                    a.trigger = *t;
                }
                if let Some(k) = kind {
                    a.kind = *k;
                    a.kind_hi = 0;
                }
                if let Some(p) = params {
                    a.params = *p;
                }
                let desc = describe_action(a);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("updated action #{index} {:?}: {desc}", a.label),
                    created_index: None,
                })
            }
            Self::RemoveAction { index } => {
                let len = mission.body.actions.len();
                if *index >= len {
                    return Err(fail(format!(
                        "action index {index} out of range (len {len})"
                    )));
                }
                let removed = mission.body.actions.remove(*index);
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("removed action #{index} {:?}", removed.label),
                    created_index: None,
                })
            }
            Self::SetMissionParams {
                title,
                multiplayer,
                default_codename,
                max_players,
                game_type,
                game_options,
                tech_level,
                squadmates,
                suit,
                weapons,
                environment_file,
                environment_id,
                climate,
                time_limit,
                mission_start,
                map_size,
                panorama_file,
                text_lines,
            } => {
                let mut changed = Vec::new();
                if let Some(v) = title {
                    mission.title = v.clone();
                    changed.push("title");
                }
                if let Some(v) = multiplayer {
                    mission.multiplayer = *v;
                    changed.push("multiplayer");
                }
                if let Some(v) = default_codename {
                    mission.default_codename = v.clone();
                    changed.push("default_codename");
                }
                if let Some(v) = max_players {
                    mission.max_players = *v;
                    changed.push("max_players");
                }
                if let Some(v) = game_type {
                    mission.game_type = *v;
                    changed.push("game_type");
                }
                if let Some(v) = game_options {
                    mission.game_options = *v;
                    changed.push("game_options");
                }
                if let Some(v) = tech_level {
                    mission.tech_level = *v;
                    changed.push("tech_level");
                }
                if let Some(v) = squadmates {
                    mission.squadmates = *v;
                    changed.push("squadmates");
                }
                if let Some(v) = suit {
                    mission.suit = *v;
                    changed.push("suit");
                }
                if let Some(v) = weapons {
                    mission.weapons = *v;
                    changed.push("weapons");
                }
                if let Some(v) = environment_file {
                    mission.environment_file = v.clone();
                    changed.push("environment_file");
                }
                if let Some(v) = environment_id {
                    mission.environment_id = *v;
                    changed.push("environment_id");
                }
                if let Some(v) = climate {
                    mission.climate = *v;
                    changed.push("climate");
                }
                if let Some(v) = time_limit {
                    mission.time_limit = *v;
                    changed.push("time_limit");
                }
                if let Some(v) = mission_start {
                    mission.environment.mission_start = *v;
                    changed.push("mission_start");
                }
                if let Some(v) = map_size {
                    mission.environment.map_size = *v;
                    changed.push("map_size");
                }
                if let Some(v) = panorama_file {
                    mission.environment.panorama_file = v.clone();
                    changed.push("panorama_file");
                }
                if let Some(v) = text_lines {
                    mission.body.text_lines = v.clone();
                    changed.push("text_lines");
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("updated mission params: {}", changed.join(", ")),
                    created_index: None,
                })
            }
            Self::SetFog {
                fog_on,
                fog_range,
                fog_rgb,
                fog_power,
            } => {
                let atm = &mut mission.environment.atmosphere;
                let mut changed = Vec::new();
                if let Some(on) = fog_on {
                    atm.fog_on = if *on { 1 } else { 0 };
                    changed.push("fog_on");
                }
                if let Some(r) = fog_range {
                    atm.fog_range = *r;
                    changed.push("fog_range");
                }
                if let Some(rgb) = fog_rgb {
                    atm.fog_rgb = *rgb;
                    changed.push("fog_rgb");
                }
                if let Some(pw) = fog_power {
                    atm.fog_power = *pw;
                    changed.push("fog_power");
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("updated fog: {}", changed.join(", ")),
                    created_index: None,
                })
            }
            Self::SetAtmosphere {
                background_rgb,
                clip_range,
                sensor_degradation,
                lantern_range,
                lantern_intensity,
                sound_use_special_id,
                cd_track,
            } => {
                let atm = &mut mission.environment.atmosphere;
                let mut changed = Vec::new();
                if let Some(rgb) = background_rgb {
                    atm.background_rgb = *rgb;
                    changed.push("background_rgb");
                }
                if let Some(v) = clip_range {
                    atm.clip_range = *v;
                    changed.push("clip_range");
                }
                if let Some(v) = sensor_degradation {
                    atm.sensor_degradation = *v;
                    changed.push("sensor_degradation");
                }
                if let Some(v) = lantern_range {
                    atm.lantern_range = *v;
                    changed.push("lantern_range");
                }
                if let Some(v) = lantern_intensity {
                    atm.lantern_intensity = *v;
                    changed.push("lantern_intensity");
                }
                if let Some(v) = sound_use_special_id {
                    atm.sound_use_special_id = *v;
                    atm.sound_use_special_id_hi = 0;
                    changed.push("sound_use_special_id");
                }
                if let Some(v) = cd_track {
                    atm.cd_track = *v;
                    atm.cd_track_hi = 0;
                    changed.push("cd_track");
                }
                Ok(OpOutcome {
                    index: op_idx,
                    op: op.into(),
                    summary: format!("updated atmosphere: {}", changed.join(", ")),
                    created_index: None,
                })
            }
        }
    }
}

/// Export JSON Schema Draft 2020-12 definitions for all `owedit-core` operation & report types.
pub fn export_schemas() -> BTreeMap<String, serde_json::Value> {
    let mut out = BTreeMap::new();
    out.insert(
        "MissionOp".into(),
        serde_json::to_value(schema_for!(MissionOp)).expect("MissionOp schema"),
    );
    out.insert(
        "MissionPatch".into(),
        serde_json::to_value(schema_for!(MissionPatch)).expect("MissionPatch schema"),
    );
    out.insert(
        "ValidationReport".into(),
        serde_json::to_value(schema_for!(crate::ValidationReport))
            .expect("ValidationReport schema"),
    );
    out.insert(
        "MissionDiff".into(),
        serde_json::to_value(schema_for!(crate::MissionDiff)).expect("MissionDiff schema"),
    );
    out.insert(
        "InspectReport".into(),
        serde_json::to_value(schema_for!(crate::InspectReport)).expect("InspectReport schema"),
    );
    out.insert(
        "PlanReport".into(),
        serde_json::to_value(schema_for!(crate::PlanReport)).expect("PlanReport schema"),
    );
    out.insert(
        "ApplyReceipt".into(),
        serde_json::to_value(schema_for!(crate::ApplyReceipt)).expect("ApplyReceipt schema"),
    );
    out
}
