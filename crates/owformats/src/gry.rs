use serde::{Deserialize, Serialize};

use crate::error::{BinReader, BinWriter, FormatError, Result};

pub const GRY_MAGIC: u32 = 0x0306_7027;
pub const GRY_FOOTER: u32 = 0x0328_7522;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GrySubLayer {
    pub wave_idx: i16,
    pub entry_scale: i16,
    pub reserved_4: i16,
    pub base_note: i16,
    pub min_note: i16,
    pub max_note: i16,
    pub loop_flag: i16,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GrySfx {
    pub base_vol: i16,
    pub flags: u16,
    pub subs: Vec<GrySubLayer>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GryAdpcmExtra {
    pub cb_size: u16,
    pub samples_per_block: u16,
    pub coefs: Vec<[i16; 2]>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub extra_tail: Vec<u8>,
    pub fact_samples: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GryWaveFormat {
    pub format_tag: u16,
    pub channels: u16,
    pub sample_rate: u32,
    pub avg_bytes_per_sec: u32,
    pub block_align: u16,
    pub bits_per_sample: u16,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub adpcm: Option<GryAdpcmExtra>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GryWave {
    pub meta_8: [u8; 8],
    pub format: GryWaveFormat,
    pub data_tag: u32,
    pub raw_data: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GryBank {
    pub bank_id: u16,
    pub hdr_flags: u16,
    pub sfx: Vec<GrySfx>,
    pub separator: u8,
    pub waves: Vec<GryWave>,
    pub footer: Option<u32>,
}

impl GryBank {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let mut r = BinReader::new(data);
        let magic = r.u32()?;
        if magic != GRY_MAGIC {
            return Err(FormatError::InvalidMagic {
                expected: "0x03067027",
                got: format!("{magic:#010x}"),
            });
        }
        let bank_id = r.u16()?;
        let num_sfx_i16 = r.i16()?;
        let hdr_flags = r.u16()?;
        let num_waves_i16 = r.i16()?;
        if !(0..=1024).contains(&num_sfx_i16) || !(0..=1024).contains(&num_waves_i16) {
            return Err(FormatError::InvalidData(format!(
                "implausible .gry counts: sfx={num_sfx_i16}, waves={num_waves_i16}"
            )));
        }

        let num_sfx = num_sfx_i16 as usize;
        let mut sfx = Vec::with_capacity(num_sfx);
        for _ in 0..num_sfx {
            let base_vol = r.i16()?;
            let flags = r.u16()?;
            let nsubs = r.i16()?;
            if !(0..=64).contains(&nsubs) {
                return Err(FormatError::InvalidData(format!(
                    "implausible .gry sub-layer count {nsubs}"
                )));
            }
            let mut subs = Vec::with_capacity(nsubs as usize);
            for _ in 0..nsubs {
                subs.push(GrySubLayer {
                    wave_idx: r.i16()?,
                    entry_scale: r.i16()?,
                    reserved_4: r.i16()?,
                    base_note: r.i16()?,
                    min_note: r.i16()?,
                    max_note: r.i16()?,
                    loop_flag: r.i16()?,
                });
            }
            sfx.push(GrySfx {
                base_vol,
                flags,
                subs,
            });
        }

        let separator = r.u8()?;

        let num_waves = num_waves_i16 as usize;
        let mut waves = Vec::with_capacity(num_waves);
        for _ in 0..num_waves {
            let meta_slice = r.take(8)?;
            let mut meta_8 = [0u8; 8];
            meta_8.copy_from_slice(meta_slice);

            let format_tag = r.u16()?;
            let channels = r.u16()?;
            let sample_rate = r.u32()?;
            let avg_bytes_per_sec = r.u32()?;
            let block_align = r.u16()?;
            let bits_per_sample = r.u16()?;

            let adpcm = if format_tag == 2 {
                let cb_size = r.u16()?;
                if cb_size < 4 {
                    return Err(FormatError::InvalidData(format!(
                        "invalid MS-ADPCM cb_size {cb_size}"
                    )));
                }
                let extra = r.take(cb_size as usize)?;
                let samples_per_block = u16::from_le_bytes([extra[0], extra[1]]);
                let num_coefs = u16::from_le_bytes([extra[2], extra[3]]) as usize;
                let coef_bytes = 4 + num_coefs * 4;
                if num_coefs > 16 || coef_bytes > extra.len() {
                    return Err(FormatError::InvalidData(format!(
                        "invalid MS-ADPCM num_coefs {num_coefs} for cb_size {cb_size}"
                    )));
                }
                let mut coefs = Vec::with_capacity(num_coefs);
                for k in 0..num_coefs {
                    let c0 = i16::from_le_bytes([extra[4 + k * 4], extra[5 + k * 4]]);
                    let c1 = i16::from_le_bytes([extra[6 + k * 4], extra[7 + k * 4]]);
                    coefs.push([c0, c1]);
                }
                let extra_tail = extra[coef_bytes..].to_vec();
                let fact_tag = r.take(4)?;
                let fact_len = r.u32()?;
                if fact_tag != b"fact" || fact_len != 4 {
                    return Err(FormatError::InvalidData(
                        "missing or malformed 'fact' chunk in MS-ADPCM .gry wave".into(),
                    ));
                }
                let fact_samples = r.u32()?;
                Some(GryAdpcmExtra {
                    cb_size,
                    samples_per_block,
                    coefs,
                    extra_tail,
                    fact_samples,
                })
            } else if format_tag == 1 {
                None
            } else {
                return Err(FormatError::InvalidData(format!(
                    "unsupported .gry wave format tag {format_tag}"
                )));
            };

            let data_tag = r.u32()?;
            let data_size = r.u32()? as usize;
            let raw_data = r.take(data_size)?.to_vec();

            waves.push(GryWave {
                meta_8,
                format: GryWaveFormat {
                    format_tag,
                    channels,
                    sample_rate,
                    avg_bytes_per_sec,
                    block_align,
                    bits_per_sample,
                    adpcm,
                },
                data_tag,
                raw_data,
            });
        }

        let footer = match r.remaining() {
            0 => None,
            4 => Some(r.u32()?),
            rem => {
                return Err(FormatError::InvalidData(format!(
                    "unexpected {rem} trailing bytes at end of .gry bank"
                )));
            }
        };

        Ok(Self {
            bank_id,
            hdr_flags,
            sfx,
            separator,
            waves,
            footer,
        })
    }

    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        if self.sfx.len() > 1024 || self.waves.len() > 1024 {
            return Err(FormatError::LimitExceeded(
                ".gry bank exceeds 1024 sfx/waves limit".into(),
            ));
        }
        let mut w = BinWriter::new();
        w.u32(GRY_MAGIC);
        w.u16(self.bank_id);
        w.i16(self.sfx.len() as i16);
        w.u16(self.hdr_flags);
        w.i16(self.waves.len() as i16);

        for s in &self.sfx {
            if s.subs.len() > 64 {
                return Err(FormatError::LimitExceeded(
                    ".gry sfx exceeds 64 sub-layers".into(),
                ));
            }
            w.i16(s.base_vol);
            w.u16(s.flags);
            w.i16(s.subs.len() as i16);
            for sub in &s.subs {
                w.i16(sub.wave_idx);
                w.i16(sub.entry_scale);
                w.i16(sub.reserved_4);
                w.i16(sub.base_note);
                w.i16(sub.min_note);
                w.i16(sub.max_note);
                w.i16(sub.loop_flag);
            }
        }

        w.u8(self.separator);

        for wave in &self.waves {
            w.raw(&wave.meta_8);
            w.u16(wave.format.format_tag);
            w.u16(wave.format.channels);
            w.u32(wave.format.sample_rate);
            w.u32(wave.format.avg_bytes_per_sec);
            w.u16(wave.format.block_align);
            w.u16(wave.format.bits_per_sample);
            if wave.format.format_tag == 2 {
                let adpcm = wave.format.adpcm.as_ref().ok_or_else(|| {
                    FormatError::InvalidData("MS-ADPCM wave missing adpcm extra block".into())
                })?;
                let expected_cb = 4 + adpcm.coefs.len() * 4 + adpcm.extra_tail.len();
                if expected_cb != adpcm.cb_size as usize {
                    return Err(FormatError::InvalidData(format!(
                        "MS-ADPCM cb_size mismatch: {} vs {expected_cb}",
                        adpcm.cb_size
                    )));
                }
                w.u16(adpcm.cb_size);
                w.u16(adpcm.samples_per_block);
                w.u16(adpcm.coefs.len() as u16);
                for c in &adpcm.coefs {
                    w.i16(c[0]);
                    w.i16(c[1]);
                }
                w.raw(&adpcm.extra_tail);
                w.raw(b"fact");
                w.u32(4);
                w.u32(adpcm.fact_samples);
            }
            w.u32(wave.data_tag);
            w.u32(wave.raw_data.len() as u32);
            w.raw(&wave.raw_data);
        }

        if let Some(footer) = self.footer {
            w.u32(footer);
        }

        Ok(w.into_bytes())
    }
}
