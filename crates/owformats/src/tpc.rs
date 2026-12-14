use serde::{Deserialize, Serialize};

use crate::error::{BinReader, BinWriter, FormatError, Result};

pub const TPC_MAGIC: &[u8; 4] = b"TCPM";
pub const TPC_VERSION: u32 = 0x43;
pub const TIM_ID: u32 = 0x10;

pub const TPC_FLAG_HAS_PALETTE: u32 = 0x08;
pub const TPC_FLAG_SEE_THROUGH: u32 = 0x10;
pub const TPC_FLAG_INPLACE_PALETTE: u32 = 0x20;
pub const TPC_FLAG_FULL_SIZE: u32 = 0x40;
pub const TPC_FLAG_NO_FILTER: u32 = 0x80;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum TpcPalette {
    Own {
        x: u16,
        y: u16,
        colors_per_row: u16,
        rows: u16,
        /// 15-bit colors: R bits 10..14, G bits 5..9, B bits 0..4.
        colors: Vec<u16>,
        #[serde(default, skip_serializing_if = "Vec::is_empty")]
        extra_tail: Vec<u8>,
    },
    Shared {
        owner_index: u32,
    },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TpcTexture {
    pub index: usize,
    pub flags: u32,
    pub palette: TpcPalette,
    pub image_x: u16,
    pub image_y: u16,
    /// Pixel width (`stored_u16_width * 2` for 8-bit paletted TIM).
    pub width: u16,
    pub height: u16,
    pub pixels: Vec<u8>,
    /// Preserves low 2 bits of record `size` field if non-zero.
    #[serde(default)]
    pub size_low_bits: u8,
    /// Preserves any padding bytes between end of image block and `(size & !3)`.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub record_padding: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TpcFile {
    pub version: u32,
    pub timestamp: u32,
    pub textures: Vec<TpcTexture>,
}

impl TpcFile {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let mut r = BinReader::new(data);
        let magic = r.take(4)?;
        if magic != TPC_MAGIC {
            return Err(FormatError::InvalidMagic {
                expected: "TCPM",
                got: String::from_utf8_lossy(magic).into_owned(),
            });
        }
        let version = r.u32()?;
        if version != TPC_VERSION {
            return Err(FormatError::InvalidData(format!(
                "unknown .tpc version {version:#x}"
            )));
        }
        let timestamp = r.u32()?;
        let count = r.u32()? as usize;

        let mut textures = Vec::with_capacity(count);
        for i in 0..count {
            let rec_start = r.pos();
            let declared_size = r.u32()?;
            let aligned_size = (declared_size & !3) as usize;
            let next_rec = rec_start + 4 + aligned_size;
            if next_rec > data.len() {
                return Err(FormatError::UnexpectedEof {
                    offset: rec_start,
                    wanted: 4 + aligned_size,
                    remaining: data.len().saturating_sub(rec_start),
                });
            }

            let tim_id = r.u32()?;
            if tim_id != TIM_ID {
                return Err(FormatError::InvalidData(format!(
                    "texture {i} at {rec_start:#x}: TIM id {tim_id:#x}, expected 0x10"
                )));
            }
            let flags = r.u32()?;
            if (flags & 3) != 1 {
                return Err(FormatError::InvalidData(format!(
                    "texture {i} at {rec_start:#x}: pixel mode {} is not 8-bit (1)",
                    flags & 3
                )));
            }

            let palette = if (flags & TPC_FLAG_HAS_PALETTE) != 0 {
                let block_len = r.u32()? as usize;
                let x = r.u16()?;
                let y = r.u16()?;
                let colors_per_row = r.u16()?;
                let rows = r.u16()?;
                let num_colors = (colors_per_row as usize) * (rows as usize);
                if num_colors < 256 || block_len < 12 + num_colors * 2 {
                    return Err(FormatError::InvalidData(format!(
                        "texture {i} at {rec_start:#x}: invalid palette block ({num_colors} colors, len {block_len})"
                    )));
                }
                let mut colors = Vec::with_capacity(num_colors);
                for _ in 0..num_colors {
                    colors.push(r.u16()?);
                }
                let extra_len = block_len - (12 + num_colors * 2);
                let extra_tail = r.take(extra_len)?.to_vec();
                TpcPalette::Own {
                    x,
                    y,
                    colors_per_row,
                    rows,
                    colors,
                    extra_tail,
                }
            } else {
                let owner_index = r.u32()?;
                TpcPalette::Shared { owner_index }
            };

            let img_len = r.u32()? as usize;
            let image_x = r.u16()?;
            let image_y = r.u16()?;
            let width_u16 = r.u16()?;
            let height = r.u16()?;
            let pixel_bytes = (width_u16 as usize) * 2 * (height as usize);
            if img_len != 12 + pixel_bytes {
                return Err(FormatError::InvalidData(format!(
                    "texture {i} at {rec_start:#x}: image block len {img_len} != {}",
                    12 + pixel_bytes
                )));
            }
            let pixels = r.take(pixel_bytes)?.to_vec();

            if r.pos() > next_rec {
                return Err(FormatError::InvalidData(format!(
                    "texture {i} at {rec_start:#x}: record body overruns declared aligned size {aligned_size}"
                )));
            }
            let record_padding = r.take(next_rec - r.pos())?.to_vec();

            let width = width_u16.checked_mul(2).ok_or_else(|| {
                FormatError::InvalidData(format!(
                    "texture {i} at {rec_start:#x}: stored width {width_u16} exceeds u16 pixel limit"
                ))
            })?;
            textures.push(TpcTexture {
                index: i,
                flags,
                palette,
                image_x,
                image_y,
                width,
                height,
                pixels,
                size_low_bits: (declared_size & 3) as u8,
                record_padding,
            });
        }

        if r.pos() != data.len() {
            return Err(FormatError::InvalidData(format!(
                ".tpc records end at {:#x}, file ends at {:#x}",
                r.pos(),
                data.len()
            )));
        }

        for t in &textures {
            if let TpcPalette::Shared { owner_index } = t.palette {
                let owner = textures.get(owner_index as usize);
                if !matches!(owner, Some(o) if matches!(o.palette, TpcPalette::Own { .. })) {
                    return Err(FormatError::InvalidData(format!(
                        "texture {}: shared palette owner {owner_index} has no palette",
                        t.index
                    )));
                }
            }
        }

        Ok(Self {
            version,
            timestamp,
            textures,
        })
    }

    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let mut w = BinWriter::new();
        w.raw(TPC_MAGIC);
        w.u32(self.version);
        w.u32(self.timestamp);
        w.u32(self.textures.len() as u32);

        for t in &self.textures {
            if !t.width.is_multiple_of(2) {
                return Err(FormatError::InvalidData(format!(
                    "texture {} width {} must be even for 8-bit TIM",
                    t.index, t.width
                )));
            }
            let expected_pixels = (t.width as usize) * (t.height as usize);
            if t.pixels.len() != expected_pixels {
                return Err(FormatError::InvalidData(format!(
                    "texture {} pixel buffer len {} != {}x{}",
                    t.index,
                    t.pixels.len(),
                    t.width,
                    t.height
                )));
            }

            let mut body = BinWriter::new();
            body.u32(TIM_ID);
            body.u32(t.flags);
            match &t.palette {
                TpcPalette::Own {
                    x,
                    y,
                    colors_per_row,
                    rows,
                    colors,
                    extra_tail,
                } => {
                    let pal_len = 12 + colors.len() * 2 + extra_tail.len();
                    body.u32(pal_len as u32);
                    body.u16(*x);
                    body.u16(*y);
                    body.u16(*colors_per_row);
                    body.u16(*rows);
                    for &c in colors {
                        body.u16(c);
                    }
                    body.raw(extra_tail);
                }
                TpcPalette::Shared { owner_index } => {
                    body.u32(*owner_index);
                }
            }
            let img_len = 12 + t.pixels.len();
            body.u32(img_len as u32);
            body.u16(t.image_x);
            body.u16(t.image_y);
            body.u16(t.width / 2);
            body.u16(t.height);
            body.raw(&t.pixels);
            body.raw(&t.record_padding);

            let mut body_bytes = body.into_bytes();
            while !body_bytes.len().is_multiple_of(4) {
                body_bytes.push(0);
            }
            let size_field = (body_bytes.len() as u32) | ((t.size_low_bits & 3) as u32);
            w.u32(size_field);
            w.raw(&body_bytes);
        }

        Ok(w.into_bytes())
    }

    pub fn palette_of(&self, index: usize) -> Result<&[u16]> {
        let tex = self.textures.get(index).ok_or_else(|| {
            FormatError::InvalidData(format!("texture index {index} out of range"))
        })?;
        match &tex.palette {
            TpcPalette::Own { colors, .. } => Ok(colors.as_slice()),
            TpcPalette::Shared { owner_index } => {
                let owner = self.textures.get(*owner_index as usize).ok_or_else(|| {
                    FormatError::InvalidData(format!("palette owner {owner_index} out of range"))
                })?;
                match &owner.palette {
                    TpcPalette::Own { colors, .. } => Ok(colors.as_slice()),
                    TpcPalette::Shared { .. } => Err(FormatError::InvalidData(format!(
                        "palette owner {owner_index} does not own a palette"
                    ))),
                }
            }
        }
    }

    /// Decode texture `index` into tightly-packed RGBA8 bytes (top row first).
    pub fn rgba(&self, index: usize) -> Result<Vec<u8>> {
        let tex = self.textures.get(index).ok_or_else(|| {
            FormatError::InvalidData(format!("texture index {index} out of range"))
        })?;
        let pal = self.palette_of(index)?;
        let clear = (tex.flags & TPC_FLAG_SEE_THROUGH) != 0;
        let mut lut = [[0u8; 4]; 256];
        for (i, &c) in pal.iter().take(256).enumerate() {
            let r = ((c >> 10) & 31) as u32;
            let g = ((c >> 5) & 31) as u32;
            let b = (c & 31) as u32;
            let a = if clear && c == 0 { 0u8 } else { 255u8 };
            lut[i] = [
                (r * 255 / 31) as u8,
                (g * 255 / 31) as u8,
                (b * 255 / 31) as u8,
                a,
            ];
        }
        let mut out = Vec::with_capacity(tex.pixels.len() * 4);
        for &px in &tex.pixels {
            out.extend_from_slice(&lut[px as usize]);
        }
        Ok(out)
    }

    /// Encode texture `index` as an RGBA8 PNG in memory.
    pub fn encode_png(&self, index: usize) -> Result<Vec<u8>> {
        let tex = self.textures.get(index).ok_or_else(|| {
            FormatError::InvalidData(format!("texture index {index} out of range"))
        })?;
        let rgba = self.rgba(index)?;
        encode_rgba_png(tex.width as u32, tex.height as u32, &rgba)
    }
}

/// Encode raw RGBA8 pixels as a PNG byte vector.
pub fn encode_rgba_png(width: u32, height: u32, rgba: &[u8]) -> Result<Vec<u8>> {
    let mut out = Vec::new();
    {
        let mut encoder = png::Encoder::new(&mut out, width, height);
        encoder.set_color(png::ColorType::Rgba);
        encoder.set_depth(png::BitDepth::Eight);
        let mut writer = encoder
            .write_header()
            .map_err(|e| FormatError::Encoding(format!("PNG header error: {e}")))?;
        writer
            .write_image_data(rgba)
            .map_err(|e| FormatError::Encoding(format!("PNG write error: {e}")))?;
    }
    Ok(out)
}
