use serde::{Deserialize, Serialize};

use crate::error::{BinReader, BinWriter, FormatError, Result};

pub const MIS_VERSION_18: &str = "Mission Builder v1.8";
pub const MIS_VERSION_19: &str = "Mission Builder v1.9";

pub const MAX_INCLUDE_FILES: usize = 10_000;
pub const MAX_FLAGS: usize = 32;
pub const MAX_COUNTERS: usize = 32;
pub const MAX_TRIGGERS: usize = 50;
pub const MAX_ACTIONS: usize = 200;
pub const MAX_NAV_POINTS: usize = 100;
pub const MAX_OBJECTS: usize = 1_000;
pub const MAX_UNITS: usize = 1_000;
pub const MAX_ORDERS_PER_UNIT: usize = 64;
pub const MAX_PICKUPS: usize = 64;
pub const MAX_UNIT_NAME_LEN: usize = 31;

pub const GAME_TYPES: &[&str] = &[
    "Free For All",
    "Assassin",
    "Smear The Cyborg",
    "Team War",
    "Capture The Flag",
    "Battlesuit Rugby",
];

pub const GAME_OPTIONS: &[(u8, &str)] = &[
    (0x01, "open game"),
    (0x02, "player regeneration"),
    (0x04, "pickup regeneration"),
    (0x08, "allow radar"),
    (0x10, "allow target IDs"),
];

pub const SQUADMATES: &[&str] = &[
    "Wallace J., GSGT",
    "Wendigo M.",
    "Williams N.",
    "Elkington H.",
    "Ramirez A.",
    "Kalinsky R.",
    "Deiter H.",
    "Menunzo J.",
    "Miller T.",
];

pub const SUITS: &[&str] = &[
    "IA-4 Infantry",
    "PA-9 Scout",
    "PA-11 Combat",
    "PAX-15 Assault",
    "PAX-21 Dreadnaut",
];

pub const HEAVY_WEAPONS: &[&str] = &[
    "Rocket Pod",
    "Frag Grenade",
    "Guided Missile",
    "Napalm Grenade",
    "ECM Grenade",
    "Swarm Missile",
    "Anti-Jump Missile",
];

pub const MINES: &[&str] = &["Timed", "Proximity", "Remote"];

pub const RIFLE_ATTACHMENTS: &[&str] = &[
    "AutoRifle",
    "Flame Thrower",
    "Flechette Cannon",
    "Plasma Cannon",
];

pub const CLIMATES: &[&str] = &["jungle", "desert", "arctic"];
pub const MISSION_STARTS: &[&str] = &["on surface", "mid-drop", "glider wing"];
pub const BOUND_TYPES: &[&str] = &["soft", "hard", "death"];
pub const SIDES: &[&str] = &["friend", "enemy", "neutral"];

pub const FORMATIONS: &[&str] = &[
    "line abreast left",
    "line abreast right",
    "line astern",
    "wedge left",
    "wedge right",
    "vee",
    "star",
    "cross",
];

pub const COMMANDS: &[&str] = &[
    "Patrol & Evade",
    "Patrol & Defend",
    "Search & Destroy",
    "Attack",
    "Defend",
    "Hold",
    "Freeze",
    "Exit Db",
    "Hide Behind",
    "Escort",
    "Fire On",
    "Hunt",
    "Flee",
];

pub const TARGETS: &[&str] = &[
    "unit",
    "model",
    "point",
    "point list",
    "area",
    "current location",
];

pub const UNIT_FLAGS: &[(u8, &str)] = &[
    (0x01, "active"),
    (0x02, "invulnerable"),
    (0x04, "unarmed"),
    (0x08, "wounded"),
    (0x10, "striker"),
    (0x20, "player"),
];

pub const TRIGGER_KINDS: &[&str] = &[
    "model",
    "unit",
    "destructible",
    "flag",
    "counter",
    "time",
    "random",
];

pub const TRIGGER_EVENTS: &[&str] = &[
    "becomes active",
    "is attacked",
    "receives damage",
    "is destroyed",
    "reaches nav point",
    "touches volume",
    "is set",
    "is cleared",
    "==",
    "<",
    ">",
];

pub const ACTION_KINDS: &[&str] = &[
    "multi-media",
    "model",
    "unit",
    "flag",
    "counter",
    "switch",
    "end mission",
    "start countdown",
];

pub fn object_type_name(t: i16) -> &'static str {
    match t {
        0x0AF1 => "player_start",
        0x0AF2 => "cyball",
        0x0AFA => "flag_blue",
        0x0AFB => "flag_red",
        _ => "",
    }
}

pub fn item_name(id: i32) -> &'static str {
    match id {
        2500 => "grenade",
        2510 => "mines",
        2520 => "rifle",
        2530 => "missile",
        2600 => "health",
        2610 => "armor",
        2630 => "cloak",
        _ => "",
    }
}

pub fn effect_name(id: i32) -> Option<&'static str> {
    match id {
        0 => Some("set nuke flag"),
        1 => Some("destroy all structures"),
        2 => Some("sound event 4"),
        3 => Some("sound event 6"),
        4 => Some("sound event 1"),
        5 => Some("blow tower"),
        6 => Some("set bombs flag"),
        7 => Some("lightning on"),
        8 => Some("force fields on"),
        9 => Some("sound event 2"),
        10 => Some("take mines"),
        11 => Some("comets on"),
        12 => Some("turn off jets"),
        13 => Some("sound event 7"),
        14 => Some("positional sound 0x9E"),
        15 => Some("sound event 3"),
        16 => Some("sound event 5"),
        17 => Some("IDU pickup sounds"),
        18 => Some("positional sound 0x8C"),
        _ => None,
    }
}

fn table_name(table: &[&str], idx: i32, prefix: &str) -> String {
    if idx >= 0 && (idx as usize) < table.len() {
        table[idx as usize].to_string()
    } else {
        format!("{prefix}{idx}")
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct IncludeFile {
    pub file: String,
    pub special_id: u16,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionBound {
    pub value: i32,
    #[serde(rename = "type")]
    pub bound_type: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub type_hi: i32,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionAtmosphere {
    pub fog_on: u16,
    pub fog_range: u32,
    pub fog_rgb: [u8; 3],
    pub fog_power: [f32; 3],
    pub background_rgb: [u8; 3],
    pub clip_range: u32,
    pub sensor_degradation: u32,
    pub lantern_range: u32,
    pub lantern_intensity: u32,
    pub sound_use_special_id: u16,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub sound_use_special_id_hi: i32,
    pub cd_track: u16,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub cd_track_hi: i32,
}

impl Default for MissionAtmosphere {
    fn default() -> Self {
        Self {
            fog_on: 0,
            fog_range: 1000,
            fog_rgb: [128, 128, 128],
            fog_power: [0.0, 0.0, 0.0],
            background_rgb: [0, 0, 0],
            clip_range: 1000,
            sensor_degradation: 0,
            lantern_range: 0,
            lantern_intensity: 0,
            sound_use_special_id: 1,
            sound_use_special_id_hi: 0,
            cd_track: 0,
            cd_track_hi: 0,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionEnvironment {
    pub map_size: [i32; 2],
    pub mission_start: i32,
    pub bounds: [MissionBound; 6],
    pub atmosphere: MissionAtmosphere,
    pub map_files: Vec<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub map_z: Option<[[i32; 2]; 4]>,
    pub map_dimensions: [i32; 2],
    pub map_offset: [i32; 2],
    pub panorama_file: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionFlag {
    pub label: String,
    pub value: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub value_hi: i32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionCounter {
    pub label: String,
    pub value: i32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionTrigger {
    pub label: String,
    pub kind: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub kind_hi: i32,
    pub params: [i32; 4],
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionAction {
    pub label: String,
    pub trigger: i32,
    pub kind: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub kind_hi: i32,
    pub params: [i32; 4],
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct NavPoint {
    pub label: String,
    pub pos: [i32; 3],
    pub acceptance_radius: i32,
    pub deviation_radius: i32,
    pub flags: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionObject {
    pub label: String,
    pub model: String,
    #[serde(rename = "type")]
    pub object_type: i16,
    pub pos: [i32; 3],
    pub angles: [i32; 3],
    #[serde(default)]
    pub reserved_8: [u8; 8],
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct UnitOrder {
    pub trigger: i32,
    pub command: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub command_hi: i32,
    pub target: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub target_hi: i32,
    pub params: [i32; 9],
}

impl UnitOrder {
    pub fn route(&self) -> Option<Vec<i32>> {
        if self.target == 3 {
            let count = self.params[0].clamp(0, 8) as usize;
            Some(self.params[1..1 + count].to_vec())
        } else {
            None
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionUnit {
    pub name: String,
    pub size: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub size_hi: i32,
    pub formation: u8,
    #[serde(default, skip_serializing_if = "is_zero_i32")]
    pub formation_hi: i32,
    pub unit_file: String,
    #[serde(rename = "type")]
    pub unit_type: i16,
    pub side: i32,
    pub pos: [i32; 3],
    pub angles: [i32; 3],
    pub ammunition_type: i32,
    pub flags: u8,
    #[serde(default)]
    pub reserved_8: [u8; 8],
    pub orders: Vec<UnitOrder>,
}

impl MissionUnit {
    pub fn flag_names(&self) -> Vec<&'static str> {
        UNIT_FLAGS
            .iter()
            .filter_map(|&(bit, name)| ((self.flags & bit) != 0).then_some(name))
            .collect()
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionPickup {
    pub item: i32,
    pub visible_range: i32,
    pub collision_range: i32,
    pub pos: [i32; 3],
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct MissionBody {
    #[serde(default)]
    pub reserved_12: [u8; 12],
    pub text_lines: [String; 5],
    pub flags: Vec<MissionFlag>,
    pub counters: Vec<MissionCounter>,
    pub triggers: Vec<MissionTrigger>,
    pub actions: Vec<MissionAction>,
    pub nav_points: Vec<NavPoint>,
    pub objects: Vec<MissionObject>,
    pub units: Vec<MissionUnit>,
    pub pickups: Vec<MissionPickup>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[cfg_attr(feature = "schemars", derive(schemars::JsonSchema))]
pub struct Mission {
    pub version: String,
    pub title: String,
    pub multiplayer: i32,
    pub default_codename: String,
    pub max_players: i32,
    pub game_type: i32,
    pub game_options: u8,
    pub tech_level: i32,
    pub squadmates: [i32; 3],
    pub suit: i32,
    pub weapons: [i32; 5],
    pub environment_file: String,
    pub environment_id: u16,
    pub climate: i32,
    #[serde(default)]
    pub reserved_12: [u8; 12],
    pub model_files: Vec<IncludeFile>,
    pub unit_files: Vec<IncludeFile>,
    pub time_limit: i32,
    pub environment: MissionEnvironment,
    pub body: MissionBody,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub trailing_bytes: Vec<u8>,
}

fn is_zero_i32(v: &i32) -> bool {
    *v == 0
}

fn split_low8(raw: i32) -> (u8, i32) {
    ((raw & 0xFF) as u8, raw & !0xFF)
}

fn join_low8(lo: u8, hi: i32) -> i32 {
    hi | (lo as i32)
}

fn split_low16(raw: i32) -> (u16, i32) {
    ((raw & 0xFFFF) as u16, raw & !0xFFFF)
}

fn join_low16(lo: u16, hi: i32) -> i32 {
    hi | (lo as i32)
}

impl Mission {
    pub fn is_v19(&self) -> bool {
        self.version.ends_with("v1.9")
    }

    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let mut r = BinReader::new(data);
        let version = r.pstr()?;
        if version != MIS_VERSION_18 && version != MIS_VERSION_19 {
            return Err(FormatError::InvalidMagic {
                expected: "Mission Builder v1.8 or v1.9",
                got: version,
            });
        }
        let v19 = version == MIS_VERSION_19;

        let title = r.pstr()?;
        let multiplayer = r.i32()?;
        let default_codename = r.pstr()?;
        let max_players = r.i32()?;
        let game_type = r.i32()?;
        let game_options = r.u8()?;
        let tech_level = r.i32()?;
        let squadmates = [r.i32()?, r.i32()?, r.i32()?];
        let suit = r.i32()?;
        let weapons = [r.i32()?, r.i32()?, r.i32()?, r.i32()?, r.i32()?];
        let environment_file = r.pstr()?;
        let environment_id = r.u16()?;
        let climate = r.i32()?;
        let mut reserved_12 = [0u8; 12];
        reserved_12.copy_from_slice(r.take(12)?);

        let n_models = r.count("model file", MAX_INCLUDE_FILES)?;
        let mut model_files = Vec::with_capacity(n_models);
        for _ in 0..n_models {
            model_files.push(IncludeFile {
                file: r.pstr()?,
                special_id: r.u16()?,
            });
        }

        let n_units = r.count("unit file", MAX_INCLUDE_FILES)?;
        let mut unit_files = Vec::with_capacity(n_units);
        for _ in 0..n_units {
            unit_files.push(IncludeFile {
                file: r.pstr()?,
                special_id: r.u16()?,
            });
        }

        let time_limit = r.i32()?;

        // Environment block
        let map_size = [r.i32()?, r.i32()?];
        let mission_start = r.i32()?;
        let mut bounds_vec = Vec::with_capacity(6);
        for _ in 0..6 {
            let value = r.i32()?;
            let (bound_type, type_hi) = split_low8(r.i32()?);
            bounds_vec.push(MissionBound {
                value,
                bound_type,
                type_hi,
            });
        }
        let bounds: [MissionBound; 6] = bounds_vec.try_into().unwrap();

        // 0x30-byte packed atmosphere record
        let rec = r.take(0x30)?;
        let fog_on = u16::from_le_bytes([rec[0x00], rec[0x01]]);
        let fog_range = u32::from_le_bytes([rec[0x02], rec[0x03], rec[0x04], rec[0x05]]);
        let fog_rgb = [rec[0x06], rec[0x07], rec[0x08]];
        let fog_power = [
            f32::from_le_bytes([rec[0x09], rec[0x0A], rec[0x0B], rec[0x0C]]),
            f32::from_le_bytes([rec[0x0D], rec[0x0E], rec[0x0F], rec[0x10]]),
            f32::from_le_bytes([rec[0x11], rec[0x12], rec[0x13], rec[0x14]]),
        ];
        let background_rgb = [rec[0x15], rec[0x16], rec[0x17]];
        let clip_range = u32::from_le_bytes([rec[0x18], rec[0x19], rec[0x1A], rec[0x1B]]);
        let sensor_degradation = u32::from_le_bytes([rec[0x1C], rec[0x1D], rec[0x1E], rec[0x1F]]);
        let lantern_range = u32::from_le_bytes([rec[0x20], rec[0x21], rec[0x22], rec[0x23]]);
        let lantern_intensity = u32::from_le_bytes([rec[0x24], rec[0x25], rec[0x26], rec[0x27]]);
        let (sound_use_special_id, sound_use_special_id_hi) =
            split_low16(i32::from_le_bytes([rec[0x28], rec[0x29], rec[0x2A], rec[0x2B]]));
        let (cd_track, cd_track_hi) =
            split_low16(i32::from_le_bytes([rec[0x2C], rec[0x2D], rec[0x2E], rec[0x2F]]));

        let atmosphere = MissionAtmosphere {
            fog_on,
            fog_range,
            fog_rgb,
            fog_power,
            background_rgb,
            clip_range,
            sensor_degradation,
            lantern_range,
            lantern_intensity,
            sound_use_special_id,
            sound_use_special_id_hi,
            cd_track,
            cd_track_hi,
        };

        let mut map_files = vec![r.pstr()?];
        let map_z = if v19 {
            for _ in 0..3 {
                map_files.push(r.pstr()?);
            }
            Some([
                [r.i32()?, r.i32()?],
                [r.i32()?, r.i32()?],
                [r.i32()?, r.i32()?],
                [r.i32()?, r.i32()?],
            ])
        } else {
            None
        };
        let map_dimensions = [r.i32()?, r.i32()?];
        let map_offset = [r.i32()?, r.i32()?];
        let panorama_file = r.pstr()?;

        let environment = MissionEnvironment {
            map_size,
            mission_start,
            bounds,
            atmosphere,
            map_files,
            map_z,
            map_dimensions,
            map_offset,
            panorama_file,
        };

        // Body
        let mut body_reserved_12 = [0u8; 12];
        body_reserved_12.copy_from_slice(r.take(12)?);
        let text_lines = [r.pstr()?, r.pstr()?, r.pstr()?, r.pstr()?, r.pstr()?];

        let n_flags = r.count("flag", MAX_FLAGS)?;
        let mut flags = Vec::with_capacity(n_flags);
        for _ in 0..n_flags {
            let label = r.pstr()?;
            let (value, value_hi) = split_low8(r.i32()?);
            flags.push(MissionFlag {
                label,
                value,
                value_hi,
            });
        }

        let n_counters = r.count("counter", MAX_COUNTERS)?;
        let mut counters = Vec::with_capacity(n_counters);
        for _ in 0..n_counters {
            counters.push(MissionCounter {
                label: r.pstr()?,
                value: r.i32()?,
            });
        }

        let n_triggers = r.count("trigger", MAX_TRIGGERS)?;
        let mut triggers = Vec::with_capacity(n_triggers);
        for _ in 0..n_triggers {
            let label = r.pstr()?;
            let (kind, kind_hi) = split_low8(r.i32()?);
            let params = [r.i32()?, r.i32()?, r.i32()?, r.i32()?];
            triggers.push(MissionTrigger {
                label,
                kind,
                kind_hi,
                params,
            });
        }

        let n_actions = r.count("action", MAX_ACTIONS)?;
        let mut actions = Vec::with_capacity(n_actions);
        for _ in 0..n_actions {
            let label = r.pstr()?;
            let trigger = r.i32()?;
            let (kind, kind_hi) = split_low8(r.i32()?);
            let params = [r.i32()?, r.i32()?, r.i32()?, r.i32()?];
            actions.push(MissionAction {
                label,
                trigger,
                kind,
                kind_hi,
                params,
            });
        }

        let n_navs = r.count("nav point", MAX_NAV_POINTS)?;
        let mut nav_points = Vec::with_capacity(n_navs);
        for _ in 0..n_navs {
            nav_points.push(NavPoint {
                label: r.pstr()?,
                pos: [r.i32()?, r.i32()?, r.i32()?],
                acceptance_radius: r.i32()?,
                deviation_radius: r.i32()?,
                flags: r.u8()?,
            });
        }

        let n_objects = r.count("object", MAX_OBJECTS)?;
        let mut objects = Vec::with_capacity(n_objects);
        for _ in 0..n_objects {
            let label = r.pstr()?;
            let model = r.pstr()?;
            let object_type = r.i16()?;
            let pos = [r.i32()?, r.i32()?, r.i32()?];
            let angles = [r.i32()?, r.i32()?, r.i32()?];
            let mut reserved_8 = [0u8; 8];
            reserved_8.copy_from_slice(r.take(8)?);
            objects.push(MissionObject {
                label,
                model,
                object_type,
                pos,
                angles,
                reserved_8,
            });
        }

        let n_unit_recs = r.count("unit", MAX_UNITS)?;
        let mut units = Vec::with_capacity(n_unit_recs);
        for _ in 0..n_unit_recs {
            let name = r.pstr()?;
            let (size, size_hi) = split_low8(r.i32()?);
            let (formation, formation_hi) = split_low8(r.i32()?);
            let unit_file = r.pstr()?;
            let unit_type = r.i16()?;
            let side = r.i32()?;
            let pos = [r.i32()?, r.i32()?, r.i32()?];
            let angles = [r.i32()?, r.i32()?, r.i32()?];
            let ammunition_type = r.i32()?;
            let flags = r.u8()?;
            let mut reserved_8 = [0u8; 8];
            reserved_8.copy_from_slice(r.take(8)?);

            let n_orders = r.count("order", MAX_ORDERS_PER_UNIT)?;
            let mut orders = Vec::with_capacity(n_orders);
            for _ in 0..n_orders {
                let trigger = r.i32()?;
                let (command, command_hi) = split_low8(r.i32()?);
                let (target, target_hi) = split_low8(r.i32()?);
                let mut params = [0i32; 9];
                for p in &mut params {
                    *p = r.i32()?;
                }
                orders.push(UnitOrder {
                    trigger,
                    command,
                    command_hi,
                    target,
                    target_hi,
                    params,
                });
            }

            units.push(MissionUnit {
                name,
                size,
                size_hi,
                formation,
                formation_hi,
                unit_file,
                unit_type,
                side,
                pos,
                angles,
                ammunition_type,
                flags,
                reserved_8,
                orders,
            });
        }

        let n_pickups = r.count("pickup", MAX_PICKUPS)?;
        let mut pickups = Vec::with_capacity(n_pickups);
        for _ in 0..n_pickups {
            pickups.push(MissionPickup {
                item: r.i32()?,
                visible_range: r.i32()?,
                collision_range: r.i32()?,
                pos: [r.i32()?, r.i32()?, r.i32()?],
            });
        }

        let trailing_bytes = data[r.pos()..].to_vec();

        Ok(Self {
            version,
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
            reserved_12,
            model_files,
            unit_files,
            time_limit,
            environment,
            body: MissionBody {
                reserved_12: body_reserved_12,
                text_lines,
                flags,
                counters,
                triggers,
                actions,
                nav_points,
                objects,
                units,
                pickups,
            },
            trailing_bytes,
        })
    }

    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        if self.version != MIS_VERSION_18 && self.version != MIS_VERSION_19 {
            return Err(FormatError::InvalidData(format!(
                "unsupported mission version {:?}",
                self.version
            )));
        }
        let v19 = self.is_v19();

        let mut w = BinWriter::new();
        w.pstr(&self.version)?;
        w.pstr(&self.title)?;
        w.i32(self.multiplayer);
        w.pstr(&self.default_codename)?;
        w.i32(self.max_players);
        w.i32(self.game_type);
        w.u8(self.game_options);
        w.i32(self.tech_level);
        for v in self.squadmates {
            w.i32(v);
        }
        w.i32(self.suit);
        for v in self.weapons {
            w.i32(v);
        }
        w.pstr(&self.environment_file)?;
        w.u16(self.environment_id);
        w.i32(self.climate);
        w.raw(&self.reserved_12);

        w.count(self.model_files.len(), MAX_INCLUDE_FILES, "model_files")?;
        for mf in &self.model_files {
            w.pstr(&mf.file)?;
            w.u16(mf.special_id);
        }

        w.count(self.unit_files.len(), MAX_INCLUDE_FILES, "unit_files")?;
        for uf in &self.unit_files {
            w.pstr(&uf.file)?;
            w.u16(uf.special_id);
        }

        w.i32(self.time_limit);

        let env = &self.environment;
        w.i32(env.map_size[0]);
        w.i32(env.map_size[1]);
        w.i32(env.mission_start);
        for b in &env.bounds {
            w.i32(b.value);
            w.i32(join_low8(b.bound_type, b.type_hi));
        }

        let atm = &env.atmosphere;
        w.u16(atm.fog_on);
        w.u32(atm.fog_range);
        w.raw(&atm.fog_rgb);
        for f in atm.fog_power {
            w.f32(f);
        }
        w.raw(&atm.background_rgb);
        w.u32(atm.clip_range);
        w.u32(atm.sensor_degradation);
        w.u32(atm.lantern_range);
        w.u32(atm.lantern_intensity);
        w.i32(join_low16(
            atm.sound_use_special_id,
            atm.sound_use_special_id_hi,
        ));
        w.i32(join_low16(atm.cd_track, atm.cd_track_hi));

        let expected_maps = if v19 { 4 } else { 1 };
        if env.map_files.len() != expected_maps {
            return Err(FormatError::InvalidData(format!(
                "map_files needs {expected_maps} entries for {}, got {}",
                self.version,
                env.map_files.len()
            )));
        }
        for mf in &env.map_files {
            w.pstr(mf)?;
        }
        if v19 {
            let map_z = env.map_z.ok_or_else(|| {
                FormatError::InvalidData("v1.9 mission requires map_z with 4 [minZ, maxZ] pairs".into())
            })?;
            for pair in map_z {
                w.i32(pair[0]);
                w.i32(pair[1]);
            }
        }
        w.i32(env.map_dimensions[0]);
        w.i32(env.map_dimensions[1]);
        w.i32(env.map_offset[0]);
        w.i32(env.map_offset[1]);
        w.pstr(&env.panorama_file)?;

        let body = &self.body;
        w.raw(&body.reserved_12);
        for line in &body.text_lines {
            w.pstr(line)?;
        }

        w.count(body.flags.len(), MAX_FLAGS, "flags")?;
        for f in &body.flags {
            w.pstr(&f.label)?;
            w.i32(join_low8(f.value, f.value_hi));
        }

        w.count(body.counters.len(), MAX_COUNTERS, "counters")?;
        for c in &body.counters {
            w.pstr(&c.label)?;
            w.i32(c.value);
        }

        w.count(body.triggers.len(), MAX_TRIGGERS, "triggers")?;
        for t in &body.triggers {
            w.pstr(&t.label)?;
            w.i32(join_low8(t.kind, t.kind_hi));
            for p in t.params {
                w.i32(p);
            }
        }

        w.count(body.actions.len(), MAX_ACTIONS, "actions")?;
        for a in &body.actions {
            w.pstr(&a.label)?;
            w.i32(a.trigger);
            w.i32(join_low8(a.kind, a.kind_hi));
            for p in a.params {
                w.i32(p);
            }
        }

        w.count(body.nav_points.len(), MAX_NAV_POINTS, "nav points")?;
        for nav in &body.nav_points {
            w.pstr(&nav.label)?;
            for c in nav.pos {
                w.i32(c);
            }
            w.i32(nav.acceptance_radius);
            w.i32(nav.deviation_radius);
            w.u8(nav.flags);
        }

        w.count(body.objects.len(), MAX_OBJECTS, "objects")?;
        for o in &body.objects {
            w.pstr(&o.label)?;
            w.pstr(&o.model)?;
            w.i16(o.object_type);
            for c in o.pos {
                w.i32(c);
            }
            for a in o.angles {
                w.i32(a);
            }
            w.raw(&o.reserved_8);
        }

        w.count(body.units.len(), MAX_UNITS, "units")?;
        for u in &body.units {
            w.pstr(&u.name)?;
            w.i32(join_low8(u.size, u.size_hi));
            w.i32(join_low8(u.formation, u.formation_hi));
            w.pstr(&u.unit_file)?;
            w.i16(u.unit_type);
            w.i32(u.side);
            for c in u.pos {
                w.i32(c);
            }
            for a in u.angles {
                w.i32(a);
            }
            w.i32(u.ammunition_type);
            w.u8(u.flags);
            w.raw(&u.reserved_8);
            w.count(u.orders.len(), MAX_ORDERS_PER_UNIT, "orders")?;
            for o in &u.orders {
                w.i32(o.trigger);
                w.i32(join_low8(o.command, o.command_hi));
                w.i32(join_low8(o.target, o.target_hi));
                for p in o.params {
                    w.i32(p);
                }
            }
        }

        w.count(body.pickups.len(), MAX_PICKUPS, "pickups")?;
        for p in &body.pickups {
            w.i32(p.item);
            w.i32(p.visible_range);
            w.i32(p.collision_range);
            for c in p.pos {
                w.i32(c);
            }
        }

        w.raw(&self.trailing_bytes);
        Ok(w.into_bytes())
    }

    /// Create a clean minimal v1.9 mission fixture with Builder defaults.
    pub fn empty_v19(title: &str, environment_file: &str) -> Self {
        Self {
            version: MIS_VERSION_19.into(),
            title: title.into(),
            multiplayer: 0,
            default_codename: String::new(),
            max_players: 4,
            game_type: 0,
            game_options: 0,
            tech_level: 1,
            squadmates: [-1, -1, -1],
            suit: 0,
            weapons: [0, 0, 0, 0, 0],
            environment_file: environment_file.into(),
            environment_id: 1,
            climate: 0,
            reserved_12: [0u8; 12],
            model_files: Vec::new(),
            unit_files: Vec::new(),
            time_limit: 0,
            environment: MissionEnvironment {
                map_size: [2000, 2000],
                mission_start: 0,
                bounds: [
                    MissionBound { value: 32000, bound_type: 0, type_hi: 0 },
                    MissionBound { value: -32000, bound_type: 0, type_hi: 0 },
                    MissionBound { value: 32000, bound_type: 0, type_hi: 0 },
                    MissionBound { value: -32000, bound_type: 0, type_hi: 0 },
                    MissionBound { value: 32000, bound_type: 0, type_hi: 0 },
                    MissionBound { value: -32000, bound_type: 0, type_hi: 0 },
                ],
                atmosphere: MissionAtmosphere::default(),
                map_files: vec![String::new(); 4],
                map_z: Some([[0, 0]; 4]),
                map_dimensions: [2000, 2000],
                map_offset: [0, 0],
                panorama_file: String::new(),
            },
            body: MissionBody {
                reserved_12: [0u8; 12],
                text_lines: [
                    String::new(),
                    String::new(),
                    String::new(),
                    String::new(),
                    String::new(),
                ],
                flags: Vec::new(),
                counters: Vec::new(),
                triggers: Vec::new(),
                actions: Vec::new(),
                nav_points: Vec::new(),
                objects: Vec::new(),
                units: Vec::new(),
                pickups: Vec::new(),
            },
            trailing_bytes: Vec::new(),
        }
    }
}

/// Human-readable English sentence for a trigger (exact match with `tools/mis_tool.py::describe_trigger`).
pub fn describe_trigger(t: &MissionTrigger) -> String {
    let [p0, p1, p2, p3] = t.params;
    let event = |e: i32, is_unit: bool| -> String {
        if is_unit && e == 1 {
            "is threatened".into()
        } else {
            table_name(TRIGGER_EVENTS, e, "event ")
        }
    };
    match t.kind {
        0 => format!("model {p0} {}", event(p1, false)),
        1 => match p1 {
            4 => format!("unit {p0} reaches nav point {p2}"),
            5 => format!("unit {p0} touches volume {p2} instance {p3}"),
            _ => format!("unit {p0} {}", event(p1, true)),
        },
        2 => format!("destructible {p0} {}", event(p2, false)),
        3 => format!("flag {p0} {}", event(p1, false)),
        4 => {
            let test = match p1 {
                8 => "==".to_string(),
                9 => "<".to_string(),
                10 => ">".to_string(),
                other => format!("test {other}"),
            };
            format!("counter {p0} {test} {p2}")
        }
        5 => {
            let clk = if p2 == 1 { "countdown" } else { "mission time" };
            format!("{clk} {p0}:{p1:02}")
        }
        6 => format!("{p0}% chance"),
        k => format!("kind {k} {:?}", t.params),
    }
}

/// Human-readable English sentence for an action (exact match with `tools/mis_tool.py::describe_action`).
pub fn describe_action(a: &MissionAction) -> String {
    let [p0, p1, p2, _p3] = a.params;
    match a.kind {
        0 => {
            let text = if p0 < 10 {
                format!("text line {p0}")
            } else {
                format!("text string {}", 29990 + p0)
            };
            match p1 {
                1 => format!("audio clip {p0}"),
                2 => match effect_name(p0) {
                    Some(ef) => format!("effect {p0} ({ef})"),
                    None => format!("effect {p0}"),
                },
                0 => format!("movie {p0}, which the game shows as {text}"),
                _ => text,
            }
        }
        1 => {
            let what = match p1 {
                0 => "initialize".to_string(),
                1 => "eliminate".to_string(),
                other => format!("command {other} for"),
            };
            format!("{what} model {p0} (the game ignores model actions)")
        }
        2 => match p1 {
            0 => format!("initialize unit {p0}"),
            1 => format!("eliminate unit {p0}"),
            2 if p2 == 0 => format!("eliminate unit {p0}"),
            2 | 3 => {
                let on = if p1 == 3 { "on" } else { "off" };
                match p2 {
                    1 => format!("unit {p0} invulnerable {on}"),
                    2 => format!("unit {p0} unarmed {on}"),
                    _ => format!("unit {p0} flag {p2} {on} (no effect)"),
                }
            }
            5 => {
                let item = item_name(p2);
                if item.is_empty() {
                    format!("issue item {p2} to unit {p0}")
                } else {
                    format!("issue item {p2} ({item}) to unit {p0}")
                }
            }
            6 => format!("unit {p0} joins the player"),
            _ => format!("unit {p0} command {p1} ({p2})"),
        },
        3 => {
            let op = match p1 {
                3 => "set".to_string(),
                2 => "clear".to_string(),
                other => format!("op {other}"),
            };
            format!("flag {p0} {op}")
        }
        4 => match p1 {
            3 => format!("counter {p0} = {p2}"),
            4 => format!("counter {p0} += {p2}"),
            _ => format!("counter {p0} op {p1} ({p2})"),
        },
        5 => format!("set switch {p0} instance {p1} to {p2}"),
        6 => match p0 {
            0 => "mission completed".into(),
            1 => "mission failed".into(),
            2 => "bonus reached".into(),
            _ => format!("end mission {p0}"),
        },
        7 => format!("start countdown {p0}:{p1:02}"),
        k => format!("kind {k} {:?}", a.params),
    }
}

/// Human-readable English sentence for a unit order (exact match with `tools/mis_tool.py::describe_order`).
pub fn describe_order(o: &UnitOrder) -> String {
    let when = if o.trigger < 0 {
        "now".to_string()
    } else {
        format!("on trigger {}", o.trigger)
    };
    let what = table_name(COMMANDS, o.command as i32, "command ");
    let target = match o.target {
        0 => format!("unit {}", o.params[0]),
        1 => format!("model {}", o.params[0]),
        2 => format!("nav point {}", o.params[1]),
        3 => format!("nav points {:?}", o.route().unwrap_or_default()),
        4 => "area".into(),
        5 => "current location".into(),
        255 => String::new(),
        t => format!("target {t}"),
    };
    if target.is_empty() {
        format!("{when}: {what}")
    } else {
        format!("{when}: {what} {target}")
    }
}

/// Format triggers with their actions and units with their orders (matching `tools/mis_tool.py --script`).
pub fn format_script(m: &Mission) -> Vec<String> {
    let mut out = Vec::new();
    for (i, t) in m.body.triggers.iter().enumerate() {
        out.push(format!(
            "  trigger {i:2} {:?}: {}",
            t.label,
            describe_trigger(t)
        ));
        for a in &m.body.actions {
            if a.trigger == i as i32 {
                out.push(format!("      -> {:?}: {}", a.label, describe_action(a)));
            }
        }
    }
    for (i, u) in m.body.units.iter().enumerate() {
        let orders: Vec<String> = u.orders.iter().map(describe_order).collect();
        let mut about = vec![
            if u.unit_file.is_empty() {
                "no file".to_string()
            } else {
                u.unit_file.clone()
            },
            table_name(SIDES, u.side, "side "),
        ];
        if u.size > 1 {
            about.push(format!(
                "{} in {}",
                u.size,
                table_name(FORMATIONS, u.formation as i32, "formation ")
            ));
        }
        let flag_names = u.flag_names();
        for &fnm in &flag_names {
            if fnm != "active" {
                about.push(fnm.to_string());
            }
        }
        if !flag_names.contains(&"active") {
            about.push("inactive".to_string());
        }
        let suffix = if orders.is_empty() {
            String::new()
        } else {
            format!(": {}", orders.join("; "))
        };
        out.push(format!(
            "  unit {i:2} {:?} ({}){suffix}",
            u.name,
            about.join(", ")
        ));
    }
    out
}

/// Format a mission summary (matching `tools/mis_tool.py` default summary).
pub fn format_summary(m: &Mission) -> Vec<String> {
    let env = &m.environment;
    let body = &m.body;
    let atm = &env.atmosphere;
    let mut out = vec![format!("  {}: {:?}", m.version, m.title)];
    if m.multiplayer != 0 {
        let opts: Vec<&str> = GAME_OPTIONS
            .iter()
            .filter_map(|&(bit, name)| ((m.game_options & bit) != 0).then_some(name))
            .collect();
        let opt_suffix = if opts.is_empty() {
            String::new()
        } else {
            format!(" ({})", opts.join(", "))
        };
        out.push(format!(
            "  network game {:?}: {}, up to {} players, tech level {}{opt_suffix}",
            m.default_codename,
            table_name(GAME_TYPES, m.game_type, "type "),
            m.max_players,
            m.tech_level
        ));
    }
    let mates: Vec<String> = m
        .squadmates
        .iter()
        .copied()
        .filter(|&i| i >= 0)
        .map(|i| table_name(SQUADMATES, i, ""))
        .collect();
    let mate_suffix = if mates.is_empty() {
        String::new()
    } else {
        format!("; squadmates {}", mates.join("; "))
    };
    out.push(format!(
        "  player: {} suit, {} / {}, mines {} / {}, {}{mate_suffix}",
        table_name(SUITS, m.suit, "suit "),
        table_name(HEAVY_WEAPONS, m.weapons[0], ""),
        table_name(HEAVY_WEAPONS, m.weapons[1], ""),
        table_name(MINES, m.weapons[2], ""),
        table_name(MINES, m.weapons[3], ""),
        table_name(RIFLE_ATTACHMENTS, m.weapons[4], "")
    ));
    let time_suffix = if m.time_limit != 0 {
        format!(", time limit {}", m.time_limit)
    } else {
        String::new()
    };
    out.push(format!(
        "  environment {:?}, {}, starts {}, map size {} x {}{time_suffix}",
        m.environment_file,
        table_name(CLIMATES, m.climate, "climate "),
        table_name(MISSION_STARTS, env.mission_start, "mode "),
        env.map_size[0],
        env.map_size[1]
    ));
    let map_files: Vec<&str> = env
        .map_files
        .iter()
        .map(String::as_str)
        .filter(|s| !s.is_empty())
        .collect();
    out.push(format!(
        "  map files {:?}, panorama {:?}, fog {}, CD track {}",
        map_files,
        env.panorama_file,
        if (atm.fog_on & 0xFF) != 0 { "on" } else { "off" },
        atm.cd_track
    ));
    out.push(format!(
        "  include files: {} models, {} units",
        m.model_files.len(),
        m.unit_files.len()
    ));
    out.push(format!("  flags: {}", body.flags.len()));
    out.push(format!("  counters: {}", body.counters.len()));
    out.push(format!("  triggers: {}", body.triggers.len()));
    out.push(format!("  actions: {}", body.actions.len()));
    out.push(format!("  nav_points: {}", body.nav_points.len()));
    out.push(format!("  objects: {}", body.objects.len()));
    out.push(format!("  units: {}", body.units.len()));
    out.push(format!("  pickups: {}", body.pickups.len()));
    let orders: usize = body.units.iter().map(|u| u.orders.len()).sum();
    out.push(format!("  orders: {orders}"));
    out
}
