use serde::{Deserialize, Serialize};

use crate::error::{FormatError, Result, decode_latin1, encode_latin1};

/// Fixed campaign record width observed in retail `outwars.cmp` (26 records * 416 = 10,816 bytes).
pub const CMP_RECORD_SIZE: usize = 0x1A0;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CmpMovieSlot {
    pub filename: String,
    pub code: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CmpEntry {
    /// `+0x00..0x40`: mission stem (e.g. `mik01`, `oasis1`, `dead04`).
    pub mission_name: String,
    /// `+0x40`: CD disc number (1 or 2 in retail campaign).
    pub disc: u32,
    /// `+0x44..0x84`: planet briefing card image (e.g. `tso.pcx`), empty when continuing on the same planet.
    pub planet_image: String,
    /// `+0x84..0xC4`: mission card image (e.g. `tsm1.pcx`).
    pub mission_image: String,
    /// `+0xC4..0xDC`: six u32 mission campaign flags/parameters (index 4 = tech level, index 5 = wingman slots).
    pub params: [u32; 6],
    /// `+0xDC`, `+0x11D`, `+0x15E`: three 65-byte movie slots (`char[64]` + `u8` trigger/slot code).
    pub movies: [CmpMovieSlot; 3],
    /// `+0x19F`: final struct alignment padding byte.
    pub tail_pad: u8,
    /// Exact original 416-byte record preserved when non-zero leftover buffer bytes exist after NUL strings.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub raw_record: Option<Vec<u8>>,
}

#[derive(Debug, Clone, PartialEq, Eq, Default, Serialize, Deserialize)]
pub struct CmpFile {
    pub entries: Vec<CmpEntry>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub trailing_bytes: Vec<u8>,
}

fn read_cstr(slice: &[u8]) -> (String, bool) {
    let nul = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    let s = decode_latin1(&slice[..nul]);
    let has_dirty_pad = nul < slice.len() && slice[nul + 1..].iter().any(|&b| b != 0);
    (s, has_dirty_pad)
}

fn patch_cstr(dst: &mut [u8], s: &str) -> Result<()> {
    let bytes = encode_latin1(s)?;
    if bytes.len() >= dst.len() {
        return Err(FormatError::LimitExceeded(format!(
            "CMP string {:?} exceeds {} bytes",
            s,
            dst.len() - 1
        )));
    }
    let cur_nul = dst.iter().position(|&b| b == 0).unwrap_or(dst.len());
    if cur_nul != bytes.len() || &dst[..cur_nul] != bytes.as_slice() {
        dst.fill(0);
    }
    dst[..bytes.len()].copy_from_slice(&bytes);
    dst[bytes.len()] = 0;
    Ok(())
}

impl CmpFile {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let count = data.len() / CMP_RECORD_SIZE;
        let mut entries = Vec::with_capacity(count);
        for i in 0..count {
            let rec = &data[i * CMP_RECORD_SIZE..(i + 1) * CMP_RECORD_SIZE];
            let (mission_name, d0) = read_cstr(&rec[0x00..0x40]);
            let disc = u32::from_le_bytes([rec[0x40], rec[0x41], rec[0x42], rec[0x43]]);
            let (planet_image, d1) = read_cstr(&rec[0x44..0x84]);
            let (mission_image, d2) = read_cstr(&rec[0x84..0xC4]);
            let mut params = [0u32; 6];
            for (k, slot) in params.iter_mut().enumerate() {
                let off = 0xC4 + k * 4;
                *slot = u32::from_le_bytes([rec[off], rec[off + 1], rec[off + 2], rec[off + 3]]);
            }
            let (m0, dm0) = read_cstr(&rec[0xDC..0x11C]);
            let c0 = rec[0x11C];
            let (m1, dm1) = read_cstr(&rec[0x11D..0x15D]);
            let c1 = rec[0x15D];
            let (m2, dm2) = read_cstr(&rec[0x15E..0x19E]);
            let c2 = rec[0x19E];
            let tail_pad = rec[0x19F];

            let dirty = d0 || d1 || d2 || dm0 || dm1 || dm2;
            entries.push(CmpEntry {
                mission_name,
                disc,
                planet_image,
                mission_image,
                params,
                movies: [
                    CmpMovieSlot {
                        filename: m0,
                        code: c0,
                    },
                    CmpMovieSlot {
                        filename: m1,
                        code: c1,
                    },
                    CmpMovieSlot {
                        filename: m2,
                        code: c2,
                    },
                ],
                tail_pad,
                raw_record: if dirty { Some(rec.to_vec()) } else { None },
            });
        }
        let trailing_bytes = data[count * CMP_RECORD_SIZE..].to_vec();
        Ok(Self {
            entries,
            trailing_bytes,
        })
    }

    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let mut out =
            Vec::with_capacity(self.entries.len() * CMP_RECORD_SIZE + self.trailing_bytes.len());
        for entry in &self.entries {
            let mut rec = [0u8; CMP_RECORD_SIZE];
            if let Some(raw) = &entry.raw_record {
                if raw.len() != CMP_RECORD_SIZE {
                    return Err(FormatError::InvalidData(format!(
                        "CMP raw_record must be {} bytes, got {}",
                        CMP_RECORD_SIZE,
                        raw.len()
                    )));
                }
                rec.copy_from_slice(raw);
            }
            patch_cstr(&mut rec[0x00..0x40], &entry.mission_name)?;
            rec[0x40..0x44].copy_from_slice(&entry.disc.to_le_bytes());
            patch_cstr(&mut rec[0x44..0x84], &entry.planet_image)?;
            patch_cstr(&mut rec[0x84..0xC4], &entry.mission_image)?;
            for (k, &val) in entry.params.iter().enumerate() {
                let off = 0xC4 + k * 4;
                rec[off..off + 4].copy_from_slice(&val.to_le_bytes());
            }
            patch_cstr(&mut rec[0xDC..0x11C], &entry.movies[0].filename)?;
            rec[0x11C] = entry.movies[0].code;
            patch_cstr(&mut rec[0x11D..0x15D], &entry.movies[1].filename)?;
            rec[0x15D] = entry.movies[1].code;
            patch_cstr(&mut rec[0x15E..0x19E], &entry.movies[2].filename)?;
            rec[0x19E] = entry.movies[2].code;
            rec[0x19F] = entry.tail_pad;
            out.extend_from_slice(&rec);
        }
        out.extend_from_slice(&self.trailing_bytes);
        Ok(out)
    }
}
