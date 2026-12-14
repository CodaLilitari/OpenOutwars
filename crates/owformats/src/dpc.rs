use std::collections::{BTreeMap, BTreeSet};

use serde::{Deserialize, Serialize};

use crate::error::{FormatError, Result};
use crate::mc::{MotionPose, SkeletonBone};
use crate::tpc::TpcFile;

pub const DPC_MAGIC: &[u8; 4] = b"DCPM";
pub const DPC_VERSION: u32 = 0x43;
pub const DPC_OPCODE_MESH: u8 = 0;
pub const DPC_OPCODE_GROUP: u8 = 1;
pub const DPC_OPCODE_LOD: u8 = 2;
pub const DPC_OPCODE_ANIM: u8 = 3;
pub const DPC_OPCODE_TRANSLATE: u8 = 4;
pub const DPC_OPCODE_TRANSFORM: u8 = 5;
pub const DPC_OPCODE_SWITCH: u8 = 9;
pub const DPC_OPCODE_ZONE: u8 = 11;
pub const DPC_OPCODE_SCALE: u8 = 12;
pub const DPC_OPCODE_VOLUME: u8 = 13;
pub const DPC_OPCODE_HEIGHTFIELD: u8 = 15;

pub const POLY_SPRITE: u8 = 0;
pub const POLY_BEAM: u8 = 1;
pub const POLY_TRIANGLE: u8 = 3;
pub const POLY_QUAD: u8 = 4;

pub const GPU_CMD_SMOOTH: u8 = 0x10;
pub const GPU_CMD_QUAD: u8 = 0x08;
pub const GPU_CMD_TEXTURED: u8 = 0x04;
pub const GPU_CMD_SEMI_TRANSPARENT: u8 = 0x02;

pub type Mat3 = [[f64; 3]; 3];

pub const IDENTITY: Mat3 = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]];

#[inline]
pub fn mat_mul(a: Mat3, b: Mat3) -> Mat3 {
    let mut out = [[0.0; 3]; 3];
    for i in 0..3 {
        for j in 0..3 {
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
    out
}

#[inline]
pub fn mat_vec(a: Mat3, v: [f64; 3]) -> [f64; 3] {
    [
        a[0][0] * v[0] + a[0][1] * v[1] + a[0][2] * v[2],
        a[1][0] * v[0] + a[1][1] * v[1] + a[1][2] * v[2],
        a[2][0] * v[0] + a[2][1] * v[1] + a[2][2] * v[2],
    ]
}

#[inline]
pub fn mat_transpose(m: Mat3) -> Mat3 {
    [
        [m[0][0], m[1][0], m[2][0]],
        [m[0][1], m[1][1], m[2][1]],
        [m[0][2], m[1][2], m[2][2]],
    ]
}

/// Exact replica of `angles_to_matrix` (`0x4C5DB0`) / `dpc_tool.py::angles_matrix`.
pub fn angles_matrix(ax: f64, ay: f64, az: f64) -> [f64; 9] {
    let turn = 2.0 * std::f64::consts::PI / 4096.0;
    let (sx, cx) = (ax * turn).sin_cos();
    let (sy, cy) = (ay * turn).sin_cos();
    let (sz, cz) = (az * turn).sin_cos();
    [
        cy * cz + sy * sx * sz,
        sy * sx * cz - cy * sz,
        sy * cx,
        cx * sz,
        cx * cz,
        -sx,
        cy * sx * sz - sy * cz,
        cy * sx * cz + sy * sz,
        cy * cx,
    ]
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct LodBand {
    pub near: u32,
    pub far: u32,
    pub child_offset: usize,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Heightfield {
    pub node_offset: usize,
    pub data_offset: usize,
    pub extent: [i32; 2],
    pub origin: [i32; 3],
    pub cell_shift: [u8; 2],
    pub sub_shift: [u8; 2],
    pub cells_x: usize,
    pub cells_y: usize,
    pub two_layers: bool,
    pub cells: Vec<Vec<[i16; 10]>>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DpcPolygon {
    pub poly_type: u8,
    pub slots: [u16; 4],
    pub normal: [i16; 3],
    pub command: u8,
    pub colour: u32,
    pub lighting: u8,
    pub fog: u8,
    pub sort_bias: i32,
    pub uvs: Vec<[u16; 2]>,
    pub texture: Option<u16>,
    pub blend: u8,
    pub repeats: bool,
    pub corner_normals: Option<Vec<u16>>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DpcMesh {
    pub offset: usize,
    pub special_id: u16,
    pub sphere: [i32; 4],
    pub vertices: Vec<[i16; 3]>,
    pub normal_table_offset: Option<usize>,
    pub polygons: Vec<DpcPolygon>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct MeshInstance {
    pub mesh_offset: usize,
    pub rotation: Mat3,
    pub translation: [f64; 3],
    pub scale: f64,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ObjExport {
    pub obj: String,
    pub mtl: Option<String>,
    pub textures: BTreeMap<usize, Vec<u8>>,
    pub mesh_count: usize,
    pub face_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DpcFile {
    pub version: u32,
    pub timestamp: u32,
    pub base: u32,
    pub root_shift: u32,
    pub roots: Vec<usize>,
    /// Reachable hierarchy nodes in file order: offset -> opcode.
    pub nodes: BTreeMap<usize, u8>,
    raw: Vec<u8>,
}

impl DpcFile {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        if data.len() < 0x18 {
            return Err(FormatError::UnexpectedEof {
                offset: 0,
                wanted: 0x18,
                remaining: data.len(),
            });
        }
        if &data[0..4] != DPC_MAGIC {
            return Err(FormatError::InvalidMagic {
                expected: "DCPM",
                got: String::from_utf8_lossy(&data[0..4]).into_owned(),
            });
        }
        let version = rd_u32(data, 4)?;
        let timestamp = rd_u32(data, 8)?;
        let base = rd_u32(data, 0x0C)?;
        let root_shift = rd_u32(data, 0x10)?;
        let roots_ptr = rd_u32(data, 0x14)?;

        let mut dpc = Self {
            version,
            timestamp,
            base,
            root_shift,
            roots: Vec::new(),
            nodes: BTreeMap::new(),
            raw: data.to_vec(),
        };

        let roots_off = dpc.at(roots_ptr)?;
        let root_count = dpc.u32_at(roots_off)? as usize;
        let mut roots = Vec::with_capacity(root_count);
        for i in 0..root_count {
            let ptr = dpc.u32_at(roots_off + 4 + i * 4)?;
            roots.push(dpc.at(ptr)?);
        }
        dpc.roots = roots;
        dpc.nodes = dpc.walk()?;
        Ok(dpc)
    }

    pub fn raw_bytes(&self) -> &[u8] {
        &self.raw
    }

    pub fn u8_at(&self, offset: usize) -> Result<u8> {
        self.raw
            .get(offset)
            .copied()
            .ok_or(FormatError::UnexpectedEof {
                offset,
                wanted: 1,
                remaining: 0,
            })
    }

    pub fn u16_at(&self, offset: usize) -> Result<u16> {
        rd_u16(&self.raw, offset)
    }

    pub fn i16_at(&self, offset: usize) -> Result<i16> {
        Ok(rd_u16(&self.raw, offset)? as i16)
    }

    pub fn u32_at(&self, offset: usize) -> Result<u32> {
        rd_u32(&self.raw, offset)
    }

    pub fn i32_at(&self, offset: usize) -> Result<i32> {
        Ok(rd_u32(&self.raw, offset)? as i32)
    }

    pub fn at(&self, pointer: u32) -> Result<usize> {
        let o = (pointer.wrapping_sub(self.base) & !3) as usize;
        if o >= self.raw.len() {
            return Err(FormatError::InvalidData(format!(
                "DPC pointer {pointer:#x} resolves outside file (offset {o:#x}, len {:#x})",
                self.raw.len()
            )));
        }
        Ok(o)
    }

    pub fn special_id(&self, offset: usize) -> Result<u16> {
        self.u16_at(offset + 2)
    }

    /// Special ID of the first root node (the file's own ID: 1 for environments, 1020 for laborer.dpc, etc.).
    pub fn file_special_id(&self) -> Option<u16> {
        self.roots.first().and_then(|&o| self.special_id(o).ok())
    }

    pub fn children(&self, o: usize) -> Result<Vec<usize>> {
        let op = *self.raw.get(o).ok_or(FormatError::UnexpectedEof {
            offset: o,
            wanted: 1,
            remaining: 0,
        })?;
        match op {
            0 | 6 | 7 | 8 | 13 => Ok(Vec::new()),
            11 => Ok(vec![
                self.at(self.u32_at(o + 8)?)?,
                self.at(self.u32_at(o + 0x0C)?)?,
            ]),
            1 | 2 | 3 | 4 | 5 | 9 | 12 | 15 => {
                let (count_at, count_size, first, is_records) = match op {
                    1 => (0x14usize, 1usize, 0x18usize, false),
                    2 => (0x10, 4, 0x14, true),
                    3 => (0x0B, 1, 0x20, false),
                    4 => (0x12, 1, 0x14, false),
                    5 => (0x36, 1, 0x38, false),
                    9 => (0x06, 1, 0x10, false),
                    12 => (0x06, 2, 0x08, false),
                    15 => (0x0A, 1, 0x0C, false),
                    _ => unreachable!(),
                };
                let count = match count_size {
                    1 => *self.raw.get(o + count_at).ok_or(FormatError::UnexpectedEof {
                        offset: o + count_at,
                        wanted: 1,
                        remaining: 0,
                    })? as usize,
                    2 => self.u16_at(o + count_at)? as usize,
                    4 => self.u32_at(o + count_at)? as usize,
                    _ => unreachable!(),
                };
                let mut out = Vec::with_capacity(count);
                for i in 0..count {
                    let p = self.u32_at(o + first + i * 4)?;
                    if is_records {
                        let rec = self.at(p)?;
                        out.push(self.at(self.u32_at(rec + 8)?)?);
                    } else {
                        out.push(self.at(p)?);
                    }
                }
                Ok(out)
            }
            _ => Err(FormatError::InvalidData(format!(
                "bad hierarchy opcode {op} at {o:#x}"
            ))),
        }
    }

    pub fn lod_bands(&self, o: usize) -> Result<Vec<LodBand>> {
        let count = self.u32_at(o + 0x10)? as usize;
        let mut bands = Vec::with_capacity(count);
        for i in 0..count {
            let p = self.u32_at(o + 0x14 + i * 4)?;
            let r = self.at(p)?;
            let far = self.u32_at(r)?;
            let near = self.u32_at(r + 4)?;
            let child_offset = self.at(self.u32_at(r + 8)?)?;
            bands.push(LodBand {
                near,
                far,
                child_offset,
            });
        }
        Ok(bands)
    }

    fn walk(&self) -> Result<BTreeMap<usize, u8>> {
        let mut seen = BTreeMap::new();
        let mut stack: Vec<usize> = self.roots.iter().rev().copied().collect();
        while let Some(o) = stack.pop() {
            if seen.contains_key(&o) {
                continue;
            }
            let op = *self.raw.get(o).ok_or(FormatError::UnexpectedEof {
                offset: o,
                wanted: 1,
                remaining: 0,
            })?;
            let kids = self.children(o)?;
            seen.insert(o, op);
            for k in kids.into_iter().rev() {
                stack.push(k);
            }
        }
        Ok(seen)
    }

    pub fn node_shifts(&self) -> Result<BTreeMap<usize, u32>> {
        let mut shifts = BTreeMap::new();
        let mut stack: Vec<(usize, u32)> = self
            .roots
            .iter()
            .rev()
            .map(|&r| (r, self.root_shift))
            .collect();
        while let Some((o, mut sh)) = stack.pop() {
            if shifts.contains_key(&o) {
                continue;
            }
            shifts.insert(o, sh);
            if self.u8_at(o)? == DPC_OPCODE_SCALE {
                sh = self.u16_at(o + 4)? as u32;
            }
            for k in self.children(o)?.into_iter().rev() {
                stack.push((k, sh));
            }
        }
        Ok(shifts)
    }

    pub fn ids(&self, opcode: u8) -> BTreeMap<u16, Vec<usize>> {
        let mut out: BTreeMap<u16, Vec<usize>> = BTreeMap::new();
        for (&o, &op) in &self.nodes {
            if op == opcode
                && let Ok(sid) = self.special_id(o)
            {
                out.entry(sid).or_default().push(o);
            }
        }
        out
    }

    /// Decode all opcode-15 collision heightfields and validate their size headers.
    pub fn heightfields(&self) -> Result<Vec<Heightfield>> {
        let shifts = self.node_shifts()?;
        let mut out = Vec::new();
        for (&o, &op) in &self.nodes {
            if op != DPC_OPCODE_HEIGHTFIELD {
                continue;
            }
            let t = self.at(self.u32_at(o + 4)?)?;
            let total = self.i32_at(t)?;
            let w = self.i32_at(t + 4)?;
            let h = self.i32_at(t + 8)?;
            let ox = self.i32_at(t + 12)?;
            let oy = self.i32_at(t + 16)?;
            let oz = self.i32_at(t + 20)?;
            if t + 0x20 > self.raw.len() {
                return Err(FormatError::UnexpectedEof {
                    offset: t,
                    wanted: 0x20,
                    remaining: self.raw.len().saturating_sub(t),
                });
            }
            let sx = self.u8_at(t + 0x18)?;
            let subx = self.u8_at(t + 0x19)?;
            let sy = self.u8_at(t + 0x1A)?;
            let suby = self.u8_at(t + 0x1B)?;
            let two = (self.u8_at(t + 0x1C)? & 1) != 0;
            let node_shift = shifts.get(&o).copied().unwrap_or(self.root_shift);
            let sh_x = (sx as u32).saturating_add(node_shift);
            let sh_y = (sy as u32).saturating_add(node_shift);
            if w < 0 || h < 0 || sh_x >= 31 || sh_y >= 31 {
                return Err(FormatError::InvalidData(format!(
                    "heightfield at {o:#x}: invalid extent ({w}, {h}) or shifts ({sh_x}, {sh_y})"
                )));
            }
            let cx = (w >> sh_x) as usize;
            let cy = (h >> sh_y) as usize;
            let expected_total = 0x20 + ((cx + 1) * (cy + 1) * 20) as i32;
            if total != expected_total {
                return Err(FormatError::InvalidData(format!(
                    "heightfield at {o:#x}: size field {total} != {expected_total}"
                )));
            }
            let entry_bytes = if two { 40 } else { 20 };
            let layers_count = if two { 2 } else { 1 };
            let mut cells = Vec::with_capacity(cx * cy);
            for i in 0..(cx * cy) {
                let base = t + 0x20 + i * entry_bytes;
                let mut layers = Vec::with_capacity(layers_count);
                for k in 0..layers_count {
                    let mut tri = [0i16; 10];
                    for (m, slot) in tri.iter_mut().enumerate() {
                        *slot = self.i16_at(base + 20 * k + m * 2)?;
                    }
                    layers.push(tri);
                }
                cells.push(layers);
            }
            out.push(Heightfield {
                node_offset: o,
                data_offset: t,
                extent: [w, h],
                origin: [ox, oy, oz],
                cell_shift: [sx, sy],
                sub_shift: [subx, suby],
                cells_x: cx,
                cells_y: cy,
                two_layers: two,
                cells,
            });
        }
        Ok(out)
    }

    pub fn mesh(&self, o: usize) -> Result<DpcMesh> {
        let b = &self.raw;
        let special_id = self.special_id(o)?;
        let vertex_base = self.at(self.u32_at(o + 4)?)?;
        let normals_off = (self.u32_at(o + 8)?.wrapping_sub(self.base) & !3) as usize;
        let normal_table_offset = (normals_off < b.len()).then_some(normals_off);
        let sphere = [
            self.i32_at(o + 0x1C)?,
            self.i32_at(o + 0x20)?,
            self.i32_at(o + 0x24)?,
            self.i32_at(o + 0x28)?,
        ];
        let poly_count = self.u32_at(o + 0x10)? as usize;
        let mut p = self.at(self.u32_at(o + 0x0C)?)?;
        let mut polygons = Vec::with_capacity(poly_count);
        let mut max_vertex: Option<usize> = None;

        for _ in 0..poly_count {
            if p + 0x1C > b.len() {
                return Err(FormatError::UnexpectedEof {
                    offset: p,
                    wanted: 0x1C,
                    remaining: b.len().saturating_sub(p),
                });
            }
            let length = self.u8_at(p + 2)? as usize;
            if length == 0 {
                return Err(FormatError::InvalidData(format!(
                    "empty polygon record at {p:#x}"
                )));
            }
            let slots = [
                self.u16_at(p + 4)?,
                self.u16_at(p + 6)?,
                self.u16_at(p + 8)?,
                self.u16_at(p + 10)?,
            ];
            let normal = [
                self.i16_at(p + 0x0C)?,
                self.i16_at(p + 0x0E)?,
                self.i16_at(p + 0x10)?,
            ];
            let b_p12 = self.u8_at(p + 0x12)?;
            let b_p13 = self.u8_at(p + 0x13)?;
            let b_p0 = self.u8_at(p)?;
            let b_p1 = self.u8_at(p + 1)?;
            let poly_type = b_p12 & 7;
            let lighting = (b_p12 >> 3) & 7;
            let packed = self.u32_at(p + 0x14)?;
            let fog = ((packed & 0x7F) >> 1) as u8;
            let sort_bias = ((packed.wrapping_shl(19)) as i32) >> 26;
            let color_word = self.u32_at(p + 0x18)?;
            let command = self.u8_at(p + 0x1B)?;
            let colour = color_word & 0x00FF_FFFF;
            let repeats = (b_p0 & 0x80) != 0;

            let uv_count = (b_p0 & 0x7F) as usize;
            let mut uvs = Vec::new();
            let mut texture = None;
            let mut blend = 0u8;
            if uv_count > 0 {
                let uv_at = p + 0x18 + 4 * (((b_p13 >> 4) & 7) as usize);
                uvs.reserve(uv_count);
                for i in 0..uv_count {
                    uvs.push([
                        self.u16_at(uv_at + 4 * i)?,
                        self.u16_at(uv_at + 4 * i + 2)?,
                    ]);
                }
                let word = self.u16_at(uv_at + 4 * uv_count)?;
                texture = Some(word & 0x1FF);
                blend = ((word >> 12) & 3) as u8;
            }

            let corner_normals = if (command & GPU_CMD_SMOOTH) != 0
                && b_p1 == 1
                && normal_table_offset.is_some()
            {
                let at = p + 0x18 + 4 * ((b_p13 & 0x0F) as usize);
                let n = if (command & GPU_CMD_QUAD) != 0 { 4 } else { 3 };
                let mut cn = Vec::with_capacity(n);
                for i in 0..n {
                    cn.push(self.u16_at(at + i * 2)?);
                }
                Some(cn)
            } else {
                None
            };

            let used_slice: &[u16] = match poly_type {
                POLY_TRIANGLE => &slots[..3],
                POLY_QUAD => &slots[..4],
                _ => &slots[..1],
            };
            for &idx in used_slice {
                let idx_u = idx as usize;
                max_vertex = Some(max_vertex.map_or(idx_u, |m| m.max(idx_u)));
            }

            polygons.push(DpcPolygon {
                poly_type,
                slots,
                normal,
                command,
                colour,
                lighting,
                fog,
                sort_bias,
                uvs,
                texture,
                blend,
                repeats,
                corner_normals,
            });
            p += length * 4;
        }

        let vert_count = max_vertex.map_or(0, |m| m + 1);
        let mut vertices = Vec::with_capacity(vert_count);
        for i in 0..vert_count {
            vertices.push([
                self.i16_at(vertex_base + 8 * i)?,
                self.i16_at(vertex_base + 8 * i + 2)?,
                self.i16_at(vertex_base + 8 * i + 4)?,
            ]);
        }

        Ok(DpcMesh {
            offset: o,
            special_id,
            sphere,
            vertices,
            normal_table_offset,
            polygons,
        })
    }

    pub fn vertex_normal(&self, table_offset: usize, index: u16) -> Result<[f64; 3]> {
        let base = table_offset + 8 * (index as usize);
        Ok([
            self.i16_at(base)? as f64 / 4096.0,
            self.i16_at(base + 2)? as f64 / 4096.0,
            self.i16_at(base + 4)? as f64 / 4096.0,
        ])
    }

    pub fn instances(&self, inside: bool, pose: Option<&MotionPose>) -> Result<Vec<MeshInstance>> {
        let mut out = Vec::new();
        let mut stack: Vec<(usize, Mat3, [f64; 3], f64, u32)> = self
            .roots
            .iter()
            .rev()
            .map(|&r| (r, IDENTITY, [0.0, 0.0, 0.0], 1.0, self.root_shift))
            .collect();

        let mut steps = 0usize;
        while let Some((o, mut rot, mut mv, mut scale, mut shift)) = stack.pop() {
            steps += 1;
            if steps > 262_144 {
                return Err(FormatError::InvalidData(
                    "DPC instance traversal exceeded 262144 steps (cyclic graph?)".into(),
                ));
            }
            let op = self.u8_at(o)?;
            let hidden_off = match op {
                1 => Some(0x15usize),
                4 => Some(0x13),
                5 => Some(0x37),
                11 => Some(0x04),
                _ => None,
            };
            if let Some(ho) = hidden_off
                && (self.u8_at(o + ho)? & 2) != 0
            {
                continue;
            }
            if op == DPC_OPCODE_MESH {
                out.push(MeshInstance {
                    mesh_offset: o,
                    rotation: rot,
                    translation: mv,
                    scale,
                });
                continue;
            }

            let mut kids = self.children(o)?;
            match op {
                DPC_OPCODE_LOD => {
                    let bands = self.lod_bands(o)?;
                    if let Some(best) = bands
                        .into_iter()
                        .min_by_key(|b| (b.near, b.far, b.child_offset))
                    {
                        kids = vec![best.child_offset];
                    } else {
                        kids.clear();
                    }
                }
                DPC_OPCODE_ANIM => {
                    let idx = self.u8_at(o + 0x0C)? as usize;
                    kids = kids.get(idx).copied().into_iter().collect();
                }
                DPC_OPCODE_SWITCH => {
                    let idx = self.u8_at(o + 0x07)? as usize;
                    kids = kids.get(idx).copied().into_iter().collect();
                }
                DPC_OPCODE_ZONE => {
                    if inside {
                        kids = kids.into_iter().skip(1).collect();
                    } else {
                        kids.truncate(1);
                    }
                }
                DPC_OPCODE_SCALE => {
                    let child_shift = self.u16_at(o + 4)? as u32;
                    scale *= 2.0_f64.powi(shift as i32 - child_shift as i32);
                    shift = child_shift;
                }
                DPC_OPCODE_TRANSLATE => {
                    let t = [
                        self.i32_at(o + 4)? as f64,
                        self.i32_at(o + 8)? as f64,
                        self.i32_at(o + 12)? as f64,
                    ];
                    let r = mat_vec(rot, t);
                    mv = [
                        mv[0] + scale * r[0],
                        mv[1] + scale * r[1],
                        mv[2] + scale * r[2],
                    ];
                }
                DPC_OPCODE_TRANSFORM => {
                    let mut m = [0.0f64; 9];
                    for (idx, slot) in m.iter_mut().enumerate() {
                        *slot = self.i32_at(o + 4 + idx * 4)? as f64 / 4096.0;
                    }
                    let mut t = [
                        self.i32_at(o + 0x28)? as f64,
                        self.i32_at(o + 0x2C)? as f64,
                        self.i32_at(o + 0x30)? as f64,
                    ];
                    let bone = self.u16_at(o + 0x34)?;
                    if let Some(p) = pose
                        && let Some(&ang) = p.angles.get(&bone)
                    {
                        m = angles_matrix(ang[0], ang[1], ang[2]);
                        if bone == 1 {
                            t = p.root;
                        }
                    }
                    let local = [
                        [m[0], m[3], m[6]],
                        [m[1], m[4], m[7]],
                        [m[2], m[5], m[8]],
                    ];
                    let r = mat_vec(rot, t);
                    mv = [
                        mv[0] + scale * r[0],
                        mv[1] + scale * r[1],
                        mv[2] + scale * r[2],
                    ];
                    rot = mat_mul(rot, local);
                }
                _ => {}
            }

            for k in kids.into_iter().rev() {
                stack.push((k, rot, mv, scale, shift));
            }
        }
        Ok(out)
    }

    /// Extract marine bone hierarchy below the bone-0 fixer node (matching `tools/mc_tool.py::skeleton`).
    pub fn skeleton(&self) -> Result<Vec<SkeletonBone>> {
        let fixers: Vec<usize> = self
            .nodes
            .iter()
            .filter(|&(&o, &op)| op == DPC_OPCODE_TRANSFORM && self.u16_at(o + 0x34).ok() == Some(0))
            .map(|(&o, _)| o)
            .collect();
        for fixer in fixers {
            let bones = self.skeleton_from_fixer(fixer)?;
            if !bones.is_empty() {
                return Ok(bones);
            }
        }
        Ok(Vec::new())
    }

    fn skeleton_from_fixer(&self, fixer: usize) -> Result<Vec<SkeletonBone>> {

        let mut stack: Vec<(usize, Mat3, [f64; 3], f64, u32, u16)> = self
            .children(fixer)?
            .into_iter()
            .rev()
            .map(|c| (c, IDENTITY, [0.0, 0.0, 0.0], 1.0, self.root_shift, 0))
            .collect();

        let mut bones: BTreeMap<u16, (u16, Mat3, [f64; 3], f64)> = BTreeMap::new();
        let mut order: Vec<u16> = Vec::new();

        let mut steps = 0usize;
        while let Some((o, mut rot, mut mv, mut scale, mut shift, mut parent_bone)) = stack.pop() {
            steps += 1;
            if steps > 262_144 {
                return Err(FormatError::InvalidData(
                    "DPC skeleton traversal exceeded 262144 steps (cyclic graph?)".into(),
                ));
            }
            let op = self.u8_at(o)?;
            let bone = if op == DPC_OPCODE_TRANSFORM {
                Some(self.u16_at(o + 0x34)?)
            } else {
                None
            };
            let mut kids = if op == DPC_OPCODE_MESH {
                Vec::new()
            } else {
                self.children(o)?
            };
            match op {
                DPC_OPCODE_LOD => {
                    let bands = self.lod_bands(o)?;
                    kids = bands
                        .into_iter()
                        .min_by_key(|b| (b.near, b.far, b.child_offset))
                        .map(|b| vec![b.child_offset])
                        .unwrap_or_default();
                }
                DPC_OPCODE_ANIM => {
                    let idx = self.u8_at(o + 0x0C)? as usize;
                    kids = kids.get(idx).copied().into_iter().collect();
                }
                DPC_OPCODE_SWITCH => {
                    let idx = self.u8_at(o + 0x07)? as usize;
                    kids = kids.get(idx).copied().into_iter().collect();
                }
                DPC_OPCODE_ZONE => {
                    kids = kids.into_iter().skip(1).collect();
                }
                DPC_OPCODE_SCALE => {
                    let child_shift = self.u16_at(o + 4)? as u32;
                    scale *= 2.0_f64.powi(shift as i32 - child_shift as i32);
                    shift = child_shift;
                }
                DPC_OPCODE_TRANSLATE => {
                    let t = [
                        self.i32_at(o + 4)? as f64,
                        self.i32_at(o + 8)? as f64,
                        self.i32_at(o + 12)? as f64,
                    ];
                    let r = mat_vec(rot, t);
                    mv = [
                        mv[0] + scale * r[0],
                        mv[1] + scale * r[1],
                        mv[2] + scale * r[2],
                    ];
                }
                DPC_OPCODE_TRANSFORM => {
                    let mut m = [0.0f64; 9];
                    for (idx, slot) in m.iter_mut().enumerate() {
                        *slot = self.i32_at(o + 4 + idx * 4)? as f64 / 4096.0;
                    }
                    let local = [
                        [m[0], m[3], m[6]],
                        [m[1], m[4], m[7]],
                        [m[2], m[5], m[8]],
                    ];
                    let t = [
                        self.i32_at(o + 0x28)? as f64,
                        self.i32_at(o + 0x2C)? as f64,
                        self.i32_at(o + 0x30)? as f64,
                    ];
                    let r = mat_vec(rot, t);
                    mv = [
                        mv[0] + scale * r[0],
                        mv[1] + scale * r[1],
                        mv[2] + scale * r[2],
                    ];
                    rot = mat_mul(rot, local);
                }
                _ => {}
            }
            if let Some(b_id) = bone
                && b_id != 0
            {
                bones.insert(b_id, (parent_bone, rot, mv, scale));
                order.push(b_id);
                parent_bone = b_id;
            }
            for k in kids.into_iter().rev() {
                stack.push((k, rot, mv, scale, shift, parent_bone));
            }
        }

        let mut out = Vec::with_capacity(order.len());
        for bone in order {
            let &(parent, _rot, mv, _scale) = &bones[&bone];
            let offset = if parent == 0 {
                mv
            } else {
                let &(_, prot, pmove, pscale) = &bones[&parent];
                let delta = [
                    (mv[0] - pmove[0]) / pscale,
                    (mv[1] - pmove[1]) / pscale,
                    (mv[2] - pmove[2]) / pscale,
                ];
                mat_vec(mat_transpose(prot), delta)
            };
            out.push(SkeletonBone {
                bone,
                parent,
                offset,
            });
        }
        Ok(out)
    }

    /// Export all visible mesh instances as Wavefront OBJ (plus optional MTL and PNG textures).
    pub fn export_obj(
        &self,
        name: &str,
        stem: &str,
        tpc: Option<&TpcFile>,
        pose: Option<&MotionPose>,
    ) -> Result<ObjExport> {
        let mut lines = vec![format!(
            "# {name}: exported by owformats; file units, +z up"
        )];
        if tpc.is_some() {
            lines.push(format!("mtllib {stem}.mtl"));
        }

        let mut base_v = 1usize;
        let mut base_vt = 1usize;
        let mut base_n = 1usize;
        let mut face_count = 0usize;
        let mut materials: BTreeMap<String, Vec<String>> = BTreeMap::new();
        let mut used_tex: BTreeSet<usize> = BTreeSet::new();
        let mut current_mat: Option<String> = None;
        let mut mesh_cache: BTreeMap<usize, DpcMesh> = BTreeMap::new();

        let found = self.instances(true, pose)?;
        for inst in &found {
            if !mesh_cache.contains_key(&inst.mesh_offset) {
                mesh_cache.insert(inst.mesh_offset, self.mesh(inst.mesh_offset)?);
            }
            let mesh = &mesh_cache[&inst.mesh_offset];
            let obj_name = if mesh.special_id != 0 {
                format!("o mesh_{:06x}_id{}", inst.mesh_offset, mesh.special_id)
            } else {
                format!("o mesh_{:06x}", inst.mesh_offset)
            };
            lines.push(obj_name);

            for poly in &mesh.polygons {
                let (order, corners): (Vec<usize>, Vec<[f64; 3]>) = match poly.poly_type {
                    POLY_QUAD => {
                        let ord = vec![0, 3, 2, 1];
                        let cs = ord
                            .iter()
                            .map(|&i| {
                                let v = mesh.vertices[poly.slots[i] as usize];
                                [v[0] as f64, v[1] as f64, v[2] as f64]
                            })
                            .collect();
                        (ord, cs)
                    }
                    POLY_TRIANGLE => {
                        let ord = vec![0, 2, 1];
                        let cs = ord
                            .iter()
                            .map(|&i| {
                                let v = mesh.vertices[poly.slots[i] as usize];
                                [v[0] as f64, v[1] as f64, v[2] as f64]
                            })
                            .collect();
                        (ord, cs)
                    }
                    POLY_SPRITE | POLY_BEAM => {
                        let ord = vec![3, 2, 1, 0];
                        let n = [
                            poly.normal[0] as f64 / 4096.0,
                            poly.normal[1] as f64 / 4096.0,
                            poly.normal[2] as f64 / 4096.0,
                        ];
                        let raw_right = if n[2].abs() < 0.99 {
                            [n[1], -n[0], 0.0]
                        } else {
                            [1.0, 0.0, 0.0]
                        };
                        let len = (raw_right[0] * raw_right[0]
                            + raw_right[1] * raw_right[1]
                            + raw_right[2] * raw_right[2])
                            .sqrt()
                            .max(1e-9);
                        let right = [raw_right[0] / len, raw_right[1] / len, raw_right[2] / len];
                        let (up, w, h) = if poly.poly_type == POLY_SPRITE {
                            (
                                [
                                    n[1] * right[2] - n[2] * right[1],
                                    n[2] * right[0] - n[0] * right[2],
                                    n[0] * right[1] - n[1] * right[0],
                                ],
                                poly.slots[1] as f64,
                                poly.slots[2] as f64,
                            )
                        } else {
                            (
                                [0.0, 0.0, 1.0],
                                (poly.slots[1] as i16) as f64,
                                (poly.slots[2] as i16) as f64,
                            )
                        };
                        let c = mesh.vertices[poly.slots[0] as usize];
                        let cs = [(-1.0, -1.0), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0)]
                            .into_iter()
                            .map(|(a, e)| {
                                [
                                    c[0] as f64 + a * w * right[0] + e * h * up[0],
                                    c[1] as f64 + a * w * right[1] + e * h * up[1],
                                    c[2] as f64 + a * w * right[2] + e * h * up[2],
                                ]
                            })
                            .collect();
                        (ord, cs)
                    }
                    _ => continue,
                };

                let max_ord = order.iter().copied().max().unwrap_or(0);
                let uvs = if poly.uvs.len() > max_ord {
                    Some(order.iter().map(|&i| poly.uvs[i]).collect::<Vec<_>>())
                } else {
                    None
                };
                let normals = if let (Some(cn), Some(nt)) =
                    (&poly.corner_normals, mesh.normal_table_offset)
                    && cn.len() > max_ord
                {
                    let mut ns = Vec::with_capacity(order.len());
                    for &i in &order {
                        ns.push(self.vertex_normal(nt, cn[i])?);
                    }
                    ns
                } else {
                    vec![[
                        poly.normal[0] as f64 / 4096.0,
                        poly.normal[1] as f64 / 4096.0,
                        poly.normal[2] as f64 / 4096.0,
                    ]]
                };

                for corner in &corners {
                    let r = mat_vec(inst.rotation, *corner);
                    lines.push(format!(
                        "v {:.1} {:.1} {:.1}",
                        inst.scale * r[0] + inst.translation[0],
                        inst.scale * r[1] + inst.translation[1],
                        inst.scale * r[2] + inst.translation[2]
                    ));
                }
                for n in &normals {
                    let rn = mat_vec(inst.rotation, *n);
                    lines.push(format!("vn {:.4} {:.4} {:.4}", rn[0], rn[1], rn[2]));
                }

                let textured = tpc.is_some() && poly.texture.is_some() && uvs.is_some();
                if let Some(tpc_file) = tpc {
                    let semi = (poly.command & GPU_CMD_SEMI_TRANSPARENT) != 0;
                    let mat_name = if textured {
                        let ti = poly.texture.unwrap() as usize;
                        used_tex.insert(ti);
                        let mname = if semi {
                            format!("t{ti:03}_blend{}", poly.blend)
                        } else {
                            format!("t{ti:03}")
                        };
                        materials.entry(mname.clone()).or_insert_with(|| {
                            let png_name = format!("{stem}_t{ti:03}.png");
                            let mut body = vec!["Kd 1 1 1".into(), format!("map_Kd {png_name}")];
                            if tpc_file
                                .textures
                                .get(ti)
                                .is_some_and(|tx| (tx.flags & 0x10) != 0)
                            {
                                body.push(format!("map_d {png_name}"));
                            }
                            if semi {
                                body.insert(
                                    0,
                                    if poly.blend == 0 {
                                        "d 0.5".into()
                                    } else {
                                        "d 0.5  # blend mode 1, probably additive".into()
                                    },
                                );
                            }
                            body
                        });
                        mname
                    } else {
                        let c = poly.colour;
                        let mname = if semi {
                            format!("c{c:06x}_semi")
                        } else {
                            format!("c{c:06x}")
                        };
                        materials.entry(mname.clone()).or_insert_with(|| {
                            let r = ((c >> 16) & 0xFF) as f64 / 255.0;
                            let g = ((c >> 8) & 0xFF) as f64 / 255.0;
                            let b = (c & 0xFF) as f64 / 255.0;
                            let mut body = vec![format!("Kd {r:.3} {g:.3} {b:.3}")];
                            if semi {
                                body.push("d 0.5".into());
                            }
                            body
                        });
                        mname
                    };
                    if current_mat.as_deref() != Some(mat_name.as_str()) {
                        lines.push(format!("usemtl {mat_name}"));
                        current_mat = Some(mat_name);
                    }
                }

                if textured
                    && let (Some(tpc_file), Some(ti), Some(uv_list)) = (tpc, poly.texture, &uvs)
                    && let Some(tex) = tpc_file.textures.get(ti as usize)
                {
                    let tw = tex.width as f64;
                    let th = tex.height as f64;
                    for &[u, v] in uv_list {
                        lines.push(format!(
                            "vt {:.5} {:.5}",
                            (u as f64 + 0.5) / tw,
                            1.0 - (v as f64 + 0.5) / th
                        ));
                    }
                }

                let mut refs = Vec::with_capacity(corners.len());
                for i in 0..corners.len() {
                    let vt = if textured {
                        (base_vt + i).to_string()
                    } else {
                        String::new()
                    };
                    let vn = base_n + if normals.len() > 1 { i } else { 0 };
                    refs.push(format!("{}/{vt}/{vn}", base_v + i));
                }
                lines.push(format!("f {}", refs.join(" ")));
                base_v += corners.len();
                if textured {
                    base_vt += corners.len();
                }
                base_n += normals.len();
                face_count += 1;
            }
        }
        lines.push(String::new());

        let mut mtl = None;
        let mut textures = BTreeMap::new();
        if let Some(tpc_file) = tpc {
            let mut mtl_lines = vec![format!("# {name}: materials from its .tpc")];
            for (mat, body) in &materials {
                mtl_lines.push(format!("newmtl {mat}"));
                mtl_lines.extend(body.iter().cloned());
                mtl_lines.push(String::new());
            }
            mtl = Some(mtl_lines.join("\n"));
            for &ti in &used_tex {
                if ti < tpc_file.textures.len() {
                    textures.insert(ti, tpc_file.encode_png(ti)?);
                }
            }
        }

        Ok(ObjExport {
            obj: lines.join("\n"),
            mtl,
            textures,
            mesh_count: found.len(),
            face_count,
        })
    }
}

fn rd_u16(data: &[u8], offset: usize) -> Result<u16> {
    if offset.checked_add(2).is_none_or(|e| e > data.len()) {
        return Err(FormatError::UnexpectedEof {
            offset,
            wanted: 2,
            remaining: data.len().saturating_sub(offset),
        });
    }
    Ok(u16::from_le_bytes([data[offset], data[offset + 1]]))
}

fn rd_u32(data: &[u8], offset: usize) -> Result<u32> {
    if offset.checked_add(4).is_none_or(|e| e > data.len()) {
        return Err(FormatError::UnexpectedEof {
            offset,
            wanted: 4,
            remaining: data.len().saturating_sub(offset),
        });
    }
    Ok(u32::from_le_bytes([
        data[offset],
        data[offset + 1],
        data[offset + 2],
        data[offset + 3],
    ]))
}
