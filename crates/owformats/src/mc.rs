use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

use crate::error::{BinReader, BinWriter, FormatError, Result};

pub const MC_VECTORS: usize = 19;
pub const MC_ROOT_Y_OFFSET: f64 = -578.56;
pub const MC_DEFAULT_PAD: [u8; 2] = [0xF7, 0xBF];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct McVector {
    pub xyz: [i16; 3],
    pub pad: [u8; 2],
}

impl McVector {
    pub fn new(x: i16, y: i16, z: i16) -> Self {
        Self {
            xyz: [x, y, z],
            pad: MC_DEFAULT_PAD,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MotionFile {
    pub frames: Vec<[McVector; MC_VECTORS]>,
    /// Preserves uncounted trailing bytes (e.g. `fstand2.mc` carries one extra frame).
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub trailing_bytes: Vec<u8>,
}

/// Posed skeleton state for a single animation frame (matching `dpc_tool.instances` / `motion_apply`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct MotionPose {
    pub angles: BTreeMap<u16, [f64; 3]>,
    pub root: [f64; 3],
}

/// One bone in a marine `.dpc` skeleton hierarchy (matching `mc_tool.skeleton`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct SkeletonBone {
    pub bone: u16,
    pub parent: u16,
    pub offset: [f64; 3],
}

impl MotionFile {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let mut r = BinReader::new(data);
        let frame_count = r.u32()? as usize;
        let expected = 4usize
            .checked_add(frame_count.saturating_mul(MC_VECTORS * 8))
            .ok_or_else(|| FormatError::InvalidData("frame count overflow in .mc".into()))?;
        if data.len() < expected {
            return Err(FormatError::InvalidData(format!(
                "{frame_count} frames need {expected} bytes, file has {}",
                data.len()
            )));
        }

        let mut frames = Vec::with_capacity(frame_count);
        for _ in 0..frame_count {
            let mut vecs = [McVector::new(0, 0, 0); MC_VECTORS];
            for slot in &mut vecs {
                let x = r.i16()?;
                let y = r.i16()?;
                let z = r.i16()?;
                let pad_slice = r.take(2)?;
                slot.xyz = [x, y, z];
                slot.pad = [pad_slice[0], pad_slice[1]];
            }
            frames.push(vecs);
        }
        let trailing_bytes = data[r.pos()..].to_vec();
        Ok(Self {
            frames,
            trailing_bytes,
        })
    }

    pub fn to_bytes(&self) -> Vec<u8> {
        let mut w = BinWriter::with_capacity(
            4 + self.frames.len() * MC_VECTORS * 8 + self.trailing_bytes.len(),
        );
        w.u32(self.frames.len() as u32);
        for frame in &self.frames {
            for vec in frame {
                w.i16(vec.xyz[0]);
                w.i16(vec.xyz[1]);
                w.i16(vec.xyz[2]);
                w.raw(&vec.pad);
            }
        }
        w.raw(&self.trailing_bytes);
        w.into_bytes()
    }

    pub fn frame_count(&self) -> usize {
        self.frames.len()
    }

    /// The root position of frame `f` after applying the game's load-time Y offset (`-578.56`, truncating toward zero).
    pub fn root(&self, frame: usize) -> Result<[i32; 3]> {
        let f = self.frames.get(frame).ok_or_else(|| {
            FormatError::InvalidData(format!("motion frame {frame} out of range"))
        })?;
        let [x, y, z] = f[0].xyz;
        Ok([x as i32, (y as f64 + MC_ROOT_Y_OFFSET) as i32, z as i32])
    }

    /// Rotation channel `1..=18` of frame `f`, in degrees.
    pub fn degrees(&self, frame: usize, channel: usize) -> Result<[f64; 3]> {
        let f = self.frames.get(frame).ok_or_else(|| {
            FormatError::InvalidData(format!("motion frame {frame} out of range"))
        })?;
        if channel == 0 || channel >= MC_VECTORS {
            return Err(FormatError::InvalidData(format!(
                "motion channel {channel} out of range (expected 1..18)"
            )));
        }
        let [x, y, z] = f[channel].xyz;
        Ok([
            (x as f64) * 360.0 / 4096.0,
            (y as f64) * 360.0 / 4096.0,
            (z as f64) * 360.0 / 4096.0,
        ])
    }

    /// Build a `MotionPose` for posing a `.dpc` model at frame `frame`.
    pub fn pose(&self, frame: usize) -> Result<MotionPose> {
        let f = self.frames.get(frame).ok_or_else(|| {
            FormatError::InvalidData(format!("motion frame {frame} out of range"))
        })?;
        let r = self.root(frame)?;
        let mut angles = BTreeMap::new();
        for (c, v) in f.iter().enumerate().skip(1) {
            angles.insert(
                c as u16,
                [v.xyz[0] as f64, v.xyz[1] as f64, v.xyz[2] as f64],
            );
        }
        Ok(MotionPose {
            angles,
            root: [r[0] as f64, r[1] as f64, r[2] as f64],
        })
    }

    /// Export this motion on `bones` as a BioVision `.bvh` string,
    /// reproducing `tools/mc_tool.py::write_bvh` exact channel order and shortest-arc unwrapping.
    pub fn export_bvh(&self, bones: &[SkeletonBone], frame_time: f64) -> Result<String> {
        if bones.is_empty() {
            return Err(FormatError::InvalidData(
                "cannot export BVH with empty skeleton".into(),
            ));
        }
        let mut by_parent: BTreeMap<u16, Vec<(u16, [f64; 3])>> = BTreeMap::new();
        for b in bones {
            by_parent.entry(b.parent).or_default().push((b.bone, b.offset));
        }

        let mut lines = vec!["HIERARCHY".to_string()];
        let mut channel_order: Vec<u16> = Vec::new();

        fn emit(
            bone: u16,
            offset: [f64; 3],
            depth: usize,
            by_parent: &BTreeMap<u16, Vec<(u16, [f64; 3])>>,
            lines: &mut Vec<String>,
            channel_order: &mut Vec<u16>,
        ) {
            channel_order.push(bone);
            let pad = "\t".repeat(depth);
            let kind = if depth == 0 { "ROOT" } else { "JOINT" };
            lines.push(format!("{pad}{kind} bone{bone}"));
            lines.push(format!("{pad}{{"));
            lines.push(format!(
                "{pad}\tOFFSET {:.4} {:.4} {:.4}",
                offset[0], offset[1], offset[2]
            ));
            let ch = if depth == 0 {
                "Xposition Yposition Zposition "
            } else {
                ""
            };
            let nch = if depth == 0 { 6 } else { 3 };
            lines.push(format!(
                "{pad}\tCHANNELS {nch} {ch}Zrotation Xrotation Yrotation"
            ));
            let kids = by_parent.get(&bone).map(|v| v.as_slice()).unwrap_or(&[]);
            for &(cb, coff) in kids {
                emit(cb, coff, depth + 1, by_parent, lines, channel_order);
            }
            if kids.is_empty() {
                let end = if offset[0] != 0.0 || offset[1] != 0.0 || offset[2] != 0.0 {
                    offset
                } else {
                    [0.0, 100.0, 0.0]
                };
                lines.push(format!("{pad}\tEnd Site"));
                lines.push(format!("{pad}\t{{"));
                lines.push(format!(
                    "{pad}\t\tOFFSET {:.4} {:.4} {:.4}",
                    end[0], end[1], end[2]
                ));
                lines.push(format!("{pad}\t}}"));
            }
            lines.push(format!("{pad}}}"));
        }

        emit(
            bones[0].bone,
            [0.0, 0.0, 0.0],
            0,
            &by_parent,
            &mut lines,
            &mut channel_order,
        );

        lines.push("MOTION".to_string());
        lines.push(format!("Frames: {}", self.frames.len()));
        lines.push(format!("Frame Time: {frame_time:.6}"));

        let mut previous: BTreeMap<u16, [i32; 3]> = BTreeMap::new();
        for f in 0..self.frames.len() {
            let [rx, ry, rz] = self.root(f)?;
            let mut cells = vec![
                format!("{:.4}", rx as f64),
                format!("{:.4}", ry as f64),
                format!("{:.4}", rz as f64),
            ];
            for &bone in &channel_order {
                let raw_v = self.frames[f]
                    .get(bone as usize)
                    .ok_or_else(|| {
                        FormatError::InvalidData(format!("bone channel {bone} out of range"))
                    })?
                    .xyz;
                let mut angles = [raw_v[0] as i32, raw_v[1] as i32, raw_v[2] as i32];
                if f > 0
                    && let Some(&last) = previous.get(&bone)
                {
                    for axis in 0..3 {
                        let delta = (angles[axis] - last[axis] + 2048).rem_euclid(4096) - 2048;
                        angles[axis] = last[axis] + delta;
                    }
                }
                previous.insert(bone, angles);
                let [x, y, z] = angles;
                for a in [z, x, y] {
                    cells.push(format!("{:.4}", -(a as f64) * 360.0 / 4096.0));
                }
            }
            lines.push(cells.join(" "));
        }
        lines.push(String::new());
        Ok(lines.join("\n"))
    }
}
