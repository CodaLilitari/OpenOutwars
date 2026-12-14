//! Exact binary readers, writers, and exporters for Outwars (1998) game data formats.
//!
//! Supported formats:
//! - `.MIS` (v1.8 & v1.9 missions, triggers, actions, orders, atmosphere/fog, English script formatter)
//! - `.FF` (sorted archives with exact `ow_ff_stricmp` ordering & packer)
//! - `.DPC` (3D model/level hierarchies, heightfields, meshes, OBJ+MTL & skeleton export)
//! - `.TPC` (8-bit paletted TIM textures + RGBA/PNG export)
//! - `.MC` (marine animation frames + BioVision `.bvh` export)
//! - `.MML` (network mission lists + validator)
//! - `.GRY` (sound banks: SFX sub-layers + PCM/MS-ADPCM waves + footer)
//! - `.SPT` (shell UI script tokenizer & parser)
//! - `.CMP` (campaign mission list)

pub mod cmp;
pub mod dpc;
pub mod error;
pub mod ff;
pub mod gry;
pub mod mc;
pub mod mis;
pub mod mml;
pub mod spt;
pub mod tpc;

pub use cmp::{CMP_RECORD_SIZE, CmpEntry, CmpFile, CmpMovieSlot};
pub use dpc::{
    DPC_MAGIC, DPC_OPCODE_HEIGHTFIELD, DPC_OPCODE_MESH, DPC_OPCODE_SWITCH, DPC_OPCODE_VOLUME,
    DpcFile, DpcMesh, DpcPolygon, Heightfield, LodBand, MeshInstance, ObjExport,
};
pub use error::{FormatError, Result, sha256_hex};
pub use ff::{FfArchive, FfEntry, FfEntryInfo, ff_lower_byte, ow_ff_stricmp, ow_ff_stricmp_bytes};
pub use gry::{
    GRY_FOOTER, GRY_MAGIC, GryAdpcmExtra, GryBank, GrySfx, GrySubLayer, GryWave, GryWaveFormat,
};
pub use mc::{MC_ROOT_Y_OFFSET, MC_VECTORS, McVector, MotionFile, MotionPose, SkeletonBone};
pub use mis::{
    IncludeFile, MIS_VERSION_18, MIS_VERSION_19, Mission, MissionAction, MissionAtmosphere,
    MissionBody, MissionBound, MissionCounter, MissionEnvironment, MissionFlag, MissionObject,
    MissionPickup, MissionTrigger, MissionUnit, NavPoint, UnitOrder, describe_action,
    describe_order, describe_trigger, format_script, format_summary, item_name, object_type_name,
};
pub use mml::{MML_MAX_ENTRIES, MML_RECORD_SIZE, MmlEntry, MmlFile};
pub use spt::{SptAction, SptControl, SptPicture, SptScreen, parse_spt};
pub use tpc::{
    TPC_FLAG_FULL_SIZE, TPC_FLAG_HAS_PALETTE, TPC_FLAG_INPLACE_PALETTE, TPC_FLAG_NO_FILTER,
    TPC_FLAG_SEE_THROUGH, TPC_MAGIC, TpcFile, TpcPalette, TpcTexture, encode_rgba_png,
};
