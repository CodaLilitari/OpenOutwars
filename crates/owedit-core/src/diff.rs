use owformats::{Mission, describe_action, describe_trigger};
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct EntityCounts {
    pub flags: usize,
    pub counters: usize,
    pub triggers: usize,
    pub actions: usize,
    pub nav_points: usize,
    pub objects: usize,
    pub units: usize,
    pub pickups: usize,
}

impl EntityCounts {
    pub fn from_mission(m: &Mission) -> Self {
        let b = &m.body;
        Self {
            flags: b.flags.len(),
            counters: b.counters.len(),
            triggers: b.triggers.len(),
            actions: b.actions.len(),
            nav_points: b.nav_points.len(),
            objects: b.objects.len(),
            units: b.units.len(),
            pickups: b.pickups.len(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct FieldChange {
    pub field: String,
    pub before: String,
    pub after: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
#[serde(rename_all = "snake_case")]
pub enum SpatialChangeKind {
    Added,
    Removed,
    Moved,
    Modified,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct SpatialChange {
    pub entity_kind: String,
    pub index: usize,
    pub label: String,
    pub change: SpatialChangeKind,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub before_pos: Option<[i32; 3]>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub after_pos: Option<[i32; 3]>,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct LogicChange {
    pub entity_kind: String,
    pub index: usize,
    pub change: SpatialChangeKind,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub before: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub after: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct MissionDiff {
    pub counts_before: EntityCounts,
    pub counts_after: EntityCounts,
    pub field_changes: Vec<FieldChange>,
    pub spatial_changes: Vec<SpatialChange>,
    pub logic_changes: Vec<LogicChange>,
    pub total_changes: usize,
}

pub fn diff_missions(before: &Mission, after: &Mission) -> MissionDiff {
    let mut field_changes = Vec::new();
    let mut push_field = |field: &str, a: String, b: String| {
        if a != b {
            field_changes.push(FieldChange {
                field: field.into(),
                before: a,
                after: b,
            });
        }
    };

    push_field("version", before.version.clone(), after.version.clone());
    push_field("title", before.title.clone(), after.title.clone());
    push_field(
        "multiplayer",
        before.multiplayer.to_string(),
        after.multiplayer.to_string(),
    );
    push_field(
        "default_codename",
        before.default_codename.clone(),
        after.default_codename.clone(),
    );
    push_field(
        "max_players",
        before.max_players.to_string(),
        after.max_players.to_string(),
    );
    push_field(
        "game_type",
        before.game_type.to_string(),
        after.game_type.to_string(),
    );
    push_field(
        "game_options",
        format!("{:#04x}", before.game_options),
        format!("{:#04x}", after.game_options),
    );
    push_field(
        "tech_level",
        before.tech_level.to_string(),
        after.tech_level.to_string(),
    );
    push_field(
        "suit",
        before.suit.to_string(),
        after.suit.to_string(),
    );
    push_field(
        "environment_file",
        before.environment_file.clone(),
        after.environment_file.clone(),
    );
    push_field(
        "climate",
        before.climate.to_string(),
        after.climate.to_string(),
    );
    push_field(
        "time_limit",
        before.time_limit.to_string(),
        after.time_limit.to_string(),
    );
    push_field(
        "environment.mission_start",
        before.environment.mission_start.to_string(),
        after.environment.mission_start.to_string(),
    );
    push_field(
        "environment.map_size",
        format!("{:?}", before.environment.map_size),
        format!("{:?}", after.environment.map_size),
    );
    push_field(
        "environment.panorama_file",
        before.environment.panorama_file.clone(),
        after.environment.panorama_file.clone(),
    );

    let ab = &before.environment.atmosphere;
    let aa = &after.environment.atmosphere;
    push_field(
        "atmosphere.fog_on",
        ab.fog_on.to_string(),
        aa.fog_on.to_string(),
    );
    push_field(
        "atmosphere.fog_range",
        ab.fog_range.to_string(),
        aa.fog_range.to_string(),
    );
    push_field(
        "atmosphere.fog_rgb",
        format!("{:?}", ab.fog_rgb),
        format!("{:?}", aa.fog_rgb),
    );
    push_field(
        "atmosphere.fog_power",
        format!("{:?}", ab.fog_power),
        format!("{:?}", aa.fog_power),
    );
    push_field(
        "atmosphere.background_rgb",
        format!("{:?}", ab.background_rgb),
        format!("{:?}", aa.background_rgb),
    );
    push_field(
        "atmosphere.clip_range",
        ab.clip_range.to_string(),
        aa.clip_range.to_string(),
    );
    push_field(
        "atmosphere.sensor_degradation",
        ab.sensor_degradation.to_string(),
        aa.sensor_degradation.to_string(),
    );
    push_field(
        "atmosphere.lantern_range",
        ab.lantern_range.to_string(),
        aa.lantern_range.to_string(),
    );
    push_field(
        "atmosphere.lantern_intensity",
        ab.lantern_intensity.to_string(),
        aa.lantern_intensity.to_string(),
    );
    push_field(
        "atmosphere.sound_use_special_id",
        ab.sound_use_special_id.to_string(),
        aa.sound_use_special_id.to_string(),
    );
    push_field(
        "atmosphere.cd_track",
        ab.cd_track.to_string(),
        aa.cd_track.to_string(),
    );

    let mut spatial_changes = Vec::new();

    // Units
    let max_u = before.body.units.len().max(after.body.units.len());
    for i in 0..max_u {
        match (before.body.units.get(i), after.body.units.get(i)) {
            (None, Some(u)) => spatial_changes.push(SpatialChange {
                entity_kind: "unit".into(),
                index: i,
                label: u.name.clone(),
                change: SpatialChangeKind::Added,
                before_pos: None,
                after_pos: Some(u.pos),
                detail: format!("added unit {:?} ({}) at {:?}", u.name, u.unit_file, u.pos),
            }),
            (Some(u), None) => spatial_changes.push(SpatialChange {
                entity_kind: "unit".into(),
                index: i,
                label: u.name.clone(),
                change: SpatialChangeKind::Removed,
                before_pos: Some(u.pos),
                after_pos: None,
                detail: format!("removed unit {:?} from {:?}", u.name, u.pos),
            }),
            (Some(bu), Some(au)) if bu != au => {
                let change = if bu.pos != au.pos {
                    SpatialChangeKind::Moved
                } else {
                    SpatialChangeKind::Modified
                };
                spatial_changes.push(SpatialChange {
                    entity_kind: "unit".into(),
                    index: i,
                    label: au.name.clone(),
                    change,
                    before_pos: Some(bu.pos),
                    after_pos: Some(au.pos),
                    detail: format!("unit {:?}: {:?} -> {:?}", au.name, bu.pos, au.pos),
                });
            }
            _ => {}
        }
    }

    // Models / Objects
    let max_o = before.body.objects.len().max(after.body.objects.len());
    for i in 0..max_o {
        match (before.body.objects.get(i), after.body.objects.get(i)) {
            (None, Some(o)) => spatial_changes.push(SpatialChange {
                entity_kind: "model".into(),
                index: i,
                label: o.label.clone(),
                change: SpatialChangeKind::Added,
                before_pos: None,
                after_pos: Some(o.pos),
                detail: format!("added model {:?} ({}) at {:?}", o.label, o.model, o.pos),
            }),
            (Some(o), None) => spatial_changes.push(SpatialChange {
                entity_kind: "model".into(),
                index: i,
                label: o.label.clone(),
                change: SpatialChangeKind::Removed,
                before_pos: Some(o.pos),
                after_pos: None,
                detail: format!("removed model {:?} from {:?}", o.label, o.pos),
            }),
            (Some(bo), Some(ao)) if bo != ao => {
                let change = if bo.pos != ao.pos {
                    SpatialChangeKind::Moved
                } else {
                    SpatialChangeKind::Modified
                };
                spatial_changes.push(SpatialChange {
                    entity_kind: "model".into(),
                    index: i,
                    label: ao.label.clone(),
                    change,
                    before_pos: Some(bo.pos),
                    after_pos: Some(ao.pos),
                    detail: format!("model {:?}: {:?} -> {:?}", ao.label, bo.pos, ao.pos),
                });
            }
            _ => {}
        }
    }

    // Pickups
    let max_p = before.body.pickups.len().max(after.body.pickups.len());
    for i in 0..max_p {
        match (before.body.pickups.get(i), after.body.pickups.get(i)) {
            (None, Some(pk)) => spatial_changes.push(SpatialChange {
                entity_kind: "pickup".into(),
                index: i,
                label: format!("item {}", pk.item),
                change: SpatialChangeKind::Added,
                before_pos: None,
                after_pos: Some(pk.pos),
                detail: format!("added pickup item {} at {:?}", pk.item, pk.pos),
            }),
            (Some(pk), None) => spatial_changes.push(SpatialChange {
                entity_kind: "pickup".into(),
                index: i,
                label: format!("item {}", pk.item),
                change: SpatialChangeKind::Removed,
                before_pos: Some(pk.pos),
                after_pos: None,
                detail: format!("removed pickup item {} from {:?}", pk.item, pk.pos),
            }),
            (Some(bp), Some(ap)) if bp != ap => {
                let change = if bp.pos != ap.pos {
                    SpatialChangeKind::Moved
                } else {
                    SpatialChangeKind::Modified
                };
                spatial_changes.push(SpatialChange {
                    entity_kind: "pickup".into(),
                    index: i,
                    label: format!("item {}", ap.item),
                    change,
                    before_pos: Some(bp.pos),
                    after_pos: Some(ap.pos),
                    detail: format!("pickup item {}: {:?} -> {:?}", ap.item, bp.pos, ap.pos),
                });
            }
            _ => {}
        }
    }

    // Nav points
    let max_n = before.body.nav_points.len().max(after.body.nav_points.len());
    for i in 0..max_n {
        match (before.body.nav_points.get(i), after.body.nav_points.get(i)) {
            (None, Some(n)) => spatial_changes.push(SpatialChange {
                entity_kind: "nav_point".into(),
                index: i,
                label: n.label.clone(),
                change: SpatialChangeKind::Added,
                before_pos: None,
                after_pos: Some(n.pos),
                detail: format!("added nav point {:?} at {:?}", n.label, n.pos),
            }),
            (Some(n), None) => spatial_changes.push(SpatialChange {
                entity_kind: "nav_point".into(),
                index: i,
                label: n.label.clone(),
                change: SpatialChangeKind::Removed,
                before_pos: Some(n.pos),
                after_pos: None,
                detail: format!("removed nav point {:?} from {:?}", n.label, n.pos),
            }),
            (Some(bn), Some(an)) if bn != an => {
                let change = if bn.pos != an.pos {
                    SpatialChangeKind::Moved
                } else {
                    SpatialChangeKind::Modified
                };
                spatial_changes.push(SpatialChange {
                    entity_kind: "nav_point".into(),
                    index: i,
                    label: an.label.clone(),
                    change,
                    before_pos: Some(bn.pos),
                    after_pos: Some(an.pos),
                    detail: format!("nav point {:?}: {:?} -> {:?}", an.label, bn.pos, an.pos),
                });
            }
            _ => {}
        }
    }

    // Triggers & Actions
    let mut logic_changes = Vec::new();
    let max_t = before.body.triggers.len().max(after.body.triggers.len());
    for i in 0..max_t {
        match (before.body.triggers.get(i), after.body.triggers.get(i)) {
            (None, Some(t)) => logic_changes.push(LogicChange {
                entity_kind: "trigger".into(),
                index: i,
                change: SpatialChangeKind::Added,
                before: None,
                after: Some(format!("{:?}: {}", t.label, describe_trigger(t))),
            }),
            (Some(t), None) => logic_changes.push(LogicChange {
                entity_kind: "trigger".into(),
                index: i,
                change: SpatialChangeKind::Removed,
                before: Some(format!("{:?}: {}", t.label, describe_trigger(t))),
                after: None,
            }),
            (Some(bt), Some(at)) if bt != at => logic_changes.push(LogicChange {
                entity_kind: "trigger".into(),
                index: i,
                change: SpatialChangeKind::Modified,
                before: Some(format!("{:?}: {}", bt.label, describe_trigger(bt))),
                after: Some(format!("{:?}: {}", at.label, describe_trigger(at))),
            }),
            _ => {}
        }
    }

    let max_a = before.body.actions.len().max(after.body.actions.len());
    for i in 0..max_a {
        match (before.body.actions.get(i), after.body.actions.get(i)) {
            (None, Some(a)) => logic_changes.push(LogicChange {
                entity_kind: "action".into(),
                index: i,
                change: SpatialChangeKind::Added,
                before: None,
                after: Some(format!(
                    "{:?} (trigger {}): {}",
                    a.label,
                    a.trigger,
                    describe_action(a)
                )),
            }),
            (Some(a), None) => logic_changes.push(LogicChange {
                entity_kind: "action".into(),
                index: i,
                change: SpatialChangeKind::Removed,
                before: Some(format!(
                    "{:?} (trigger {}): {}",
                    a.label,
                    a.trigger,
                    describe_action(a)
                )),
                after: None,
            }),
            (Some(ba), Some(aa)) if ba != aa => logic_changes.push(LogicChange {
                entity_kind: "action".into(),
                index: i,
                change: SpatialChangeKind::Modified,
                before: Some(format!(
                    "{:?} (trigger {}): {}",
                    ba.label,
                    ba.trigger,
                    describe_action(ba)
                )),
                after: Some(format!(
                    "{:?} (trigger {}): {}",
                    aa.label,
                    aa.trigger,
                    describe_action(aa)
                )),
            }),
            _ => {}
        }
    }

    let total_changes = field_changes.len() + spatial_changes.len() + logic_changes.len();

    MissionDiff {
        counts_before: EntityCounts::from_mission(before),
        counts_after: EntityCounts::from_mission(after),
        field_changes,
        spatial_changes,
        logic_changes,
        total_changes,
    }
}
