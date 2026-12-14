use std::cmp::Ordering;
use std::collections::HashMap;

use serde::{Deserialize, Serialize};

use crate::error::{BinWriter, FormatError, Result, decode_latin1, encode_latin1};

pub const FF_ENTRY_SIZE: usize = 44;
pub const FF_NAME_FIELD_LEN: usize = 40;
pub const FF_MAX_NAME_LEN: usize = 39;

/// Fold ASCII `A..=Z` to `a..=z`, leaving all other bytes unchanged
/// (exact replica of `outwars.exe` `0x5000FB` / `src/hook/ff.c:ow_ff_stricmp`).
#[inline]
pub fn ff_lower_byte(b: u8) -> u8 {
    if b.is_ascii_uppercase() {
        b + 0x20
    } else {
        b
    }
}

/// Exact replica of `outwars.exe` `0x5000FB` / `src/hook/ff.c:ow_ff_stricmp`.
pub fn ow_ff_stricmp_bytes(a: &[u8], b: &[u8]) -> i32 {
    let min_len = a.len().min(b.len());
    for i in 0..min_len {
        let ca = ff_lower_byte(a[i]);
        let cb = ff_lower_byte(b[i]);
        if ca != cb {
            return (ca as i32) - (cb as i32);
        }
    }
    match a.len().cmp(&b.len()) {
        Ordering::Equal => 0,
        Ordering::Greater => ff_lower_byte(a[min_len]) as i32,
        Ordering::Less => -(ff_lower_byte(b[min_len]) as i32),
    }
}

/// Ordering comparator matching `ow_ff_stricmp` over Latin-1 strings.
pub fn ow_ff_stricmp(a: &str, b: &str) -> Ordering {
    let mut ia = a.chars();
    let mut ib = b.chars();
    loop {
        match (ia.next(), ib.next()) {
            (Some(ca), Some(cb)) => {
                let ba = ff_lower_byte((ca as u32).min(0xFF) as u8);
                let bb = ff_lower_byte((cb as u32).min(0xFF) as u8);
                if ba != bb {
                    return ba.cmp(&bb);
                }
            }
            (Some(_), None) => return Ordering::Greater,
            (None, Some(_)) => return Ordering::Less,
            (None, None) => return Ordering::Equal,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FfEntry {
    pub name: String,
    pub data: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FfEntryInfo {
    pub name: String,
    pub offset: u32,
    pub size: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FfArchive {
    pub entries: Vec<FfEntry>,
}

impl FfArchive {
    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        if data.len() < 4 {
            return Err(FormatError::InvalidData(
                "file is too small to be an .ff archive".into(),
            ));
        }
        let count = u32::from_le_bytes([data[0], data[1], data[2], data[3]]) as usize;
        let table_end = 4usize
            .checked_add(count.checked_mul(FF_ENTRY_SIZE).ok_or_else(|| {
                FormatError::InvalidData(format!("overflow in .ff entry count {count}"))
            })?)
            .ok_or_else(|| FormatError::InvalidData("table size overflow".into()))?;
        if count < 1 || table_end > data.len() {
            return Err(FormatError::InvalidData(format!(
                "implausible .ff entry count {count} for {} bytes",
                data.len()
            )));
        }

        let mut raw_table: Vec<(u32, &[u8])> = Vec::with_capacity(count);
        for i in 0..count {
            let base = 4 + i * FF_ENTRY_SIZE;
            let off = u32::from_le_bytes([
                data[base],
                data[base + 1],
                data[base + 2],
                data[base + 3],
            ]);
            let name_slice = &data[base + 4..base + FF_ENTRY_SIZE];
            raw_table.push((off, name_slice));
        }

        let mut entries = Vec::with_capacity(count - 1);
        for i in 0..(count - 1) {
            let (off, name_slice) = raw_table[i];
            let end = raw_table[i + 1].0;
            let off_u = off as usize;
            let end_u = end as usize;
            if !(table_end <= off_u && off_u <= end_u && end_u <= data.len()) {
                return Err(FormatError::InvalidData(format!(
                    ".ff entry {i} has bad bounds {off}..{end} (table_end={table_end}, len={})",
                    data.len()
                )));
            }
            let nul = name_slice
                .iter()
                .position(|&b| b == 0)
                .unwrap_or(name_slice.len());
            let name = decode_latin1(&name_slice[..nul]);
            entries.push(FfEntry {
                name,
                data: data[off_u..end_u].to_vec(),
            });
        }

        let (sentinel_off, sentinel_name) = raw_table[count - 1];
        if (sentinel_off as usize) != data.len() || sentinel_name.iter().any(|&b| b != 0) {
            return Err(FormatError::InvalidData(format!(
                "invalid .ff sentinel entry (offset={sentinel_off}, file_len={})",
                data.len()
            )));
        }

        Ok(Self { entries })
    }

    pub fn read_table_info(data: &[u8]) -> Result<Vec<FfEntryInfo>> {
        let archive = Self::from_bytes(data)?;
        let total = archive.entries.len() + 1;
        let mut off = (4 + total * FF_ENTRY_SIZE) as u32;
        let mut out = Vec::with_capacity(archive.entries.len());
        for entry in &archive.entries {
            let size = entry.data.len() as u32;
            out.push(FfEntryInfo {
                name: entry.name.clone(),
                offset: off,
                size,
            });
            off = off.saturating_add(size);
        }
        Ok(out)
    }

    /// Pack archive entries using exact `ow_ff_stricmp` sorting and sentinel termination.
    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let mut prepared: Vec<(Vec<u8>, Vec<u8>, &[u8])> = Vec::with_capacity(self.entries.len());
        let mut seen: HashMap<Vec<u8>, &str> = HashMap::with_capacity(self.entries.len());

        for entry in &self.entries {
            if entry.name.is_empty() {
                return Err(FormatError::InvalidData(
                    ".ff entry name must not be empty".into(),
                ));
            }
            if entry.name.contains('/') || entry.name.contains('\\') || entry.name.contains('\0') {
                return Err(FormatError::InvalidData(format!(
                    ".ff entry name {:?} must be a flat filename without path separators or NUL",
                    entry.name
                )));
            }
            let name_bytes = encode_latin1(&entry.name)?;
            if name_bytes.len() > FF_MAX_NAME_LEN {
                return Err(FormatError::LimitExceeded(format!(
                    ".ff entry name {:?} exceeds {} bytes",
                    entry.name, FF_MAX_NAME_LEN
                )));
            }
            let key: Vec<u8> = name_bytes.iter().map(|&b| ff_lower_byte(b)).collect();
            if let Some(prev) = seen.insert(key.clone(), entry.name.as_str()) {
                return Err(FormatError::InvalidData(format!(
                    "duplicate .ff entry name (case-insensitive): {:?} conflicts with {:?}",
                    entry.name, prev
                )));
            }
            prepared.push((key, name_bytes, entry.data.as_slice()));
        }

        prepared.sort_by(|a, b| a.0.cmp(&b.0));

        let total_entries = prepared.len() + 1;
        let table_end = 4usize
            .checked_add(total_entries * FF_ENTRY_SIZE)
            .ok_or_else(|| FormatError::LimitExceeded(".ff table overflow".into()))?;
        let payload_total: usize = prepared.iter().map(|e| e.2.len()).sum();
        let total_size = table_end
            .checked_add(payload_total)
            .ok_or_else(|| FormatError::LimitExceeded(".ff size overflow".into()))?;
        if total_size > u32::MAX as usize {
            return Err(FormatError::LimitExceeded(format!(
                ".ff archive size {total_size} exceeds 32-bit offset limit"
            )));
        }

        let mut w = BinWriter::with_capacity(total_size);
        w.u32(total_entries as u32);
        let mut offset = table_end as u32;
        for (_, name_bytes, payload) in &prepared {
            w.u32(offset);
            let mut field = [0u8; FF_NAME_FIELD_LEN];
            field[..name_bytes.len()].copy_from_slice(name_bytes);
            w.raw(&field);
            offset += payload.len() as u32;
        }
        // Final sentinel: offset == total file size, 40 zero bytes
        w.u32(offset);
        w.raw(&[0u8; FF_NAME_FIELD_LEN]);

        for (_, _, payload) in &prepared {
            w.raw(payload);
        }

        Ok(w.into_bytes())
    }

    pub fn get(&self, name: &str) -> Option<&FfEntry> {
        self.entries
            .iter()
            .find(|e| ow_ff_stricmp(&e.name, name) == Ordering::Equal)
    }
}
