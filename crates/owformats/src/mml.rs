use std::collections::{HashMap, HashSet};
use std::path::Path;

use serde::{Deserialize, Serialize};

use crate::error::{FormatError, Result, decode_latin1, encode_latin1};

pub const MML_RECORD_SIZE: usize = 64;
pub const MML_MAX_ENTRIES: usize = 15;
pub const MML_RETAIL_TAIL_LEN: usize = 44;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MmlEntry {
    pub name: String,
    /// Preserved raw 64-byte record if non-zero padding bytes exist after the NUL terminator.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub raw_record: Option<Vec<u8>>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MmlFile {
    pub entries: Vec<MmlEntry>,
    pub tail: Vec<u8>,
}

impl Default for MmlFile {
    fn default() -> Self {
        Self {
            entries: Vec::new(),
            tail: vec![0u8; MML_RETAIL_TAIL_LEN],
        }
    }
}

impl MmlFile {
    pub fn from_names<I, S>(names: I) -> Self
    where
        I: IntoIterator<Item = S>,
        S: Into<String>,
    {
        Self {
            entries: names
                .into_iter()
                .map(|s| MmlEntry {
                    name: s.into(),
                    raw_record: None,
                })
                .collect(),
            tail: vec![0u8; MML_RETAIL_TAIL_LEN],
        }
    }

    pub fn from_bytes(data: &[u8]) -> Result<Self> {
        let count = data.len() / MML_RECORD_SIZE;
        let mut entries = Vec::with_capacity(count);
        for i in 0..count {
            let rec = &data[i * MML_RECORD_SIZE..(i + 1) * MML_RECORD_SIZE];
            let nul = rec.iter().position(|&b| b == 0).unwrap_or(MML_RECORD_SIZE);
            let name = decode_latin1(&rec[..nul]);
            let has_nonzero_pad = nul < MML_RECORD_SIZE && rec[nul + 1..].iter().any(|&b| b != 0);
            entries.push(MmlEntry {
                name,
                raw_record: if has_nonzero_pad {
                    Some(rec.to_vec())
                } else {
                    None
                },
            });
        }
        let tail = data[count * MML_RECORD_SIZE..].to_vec();
        Ok(Self { entries, tail })
    }

    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let mut out = Vec::with_capacity(self.entries.len() * MML_RECORD_SIZE + self.tail.len());
        for entry in &self.entries {
            let bytes = encode_latin1(&entry.name)?;
            if bytes.len() >= MML_RECORD_SIZE {
                return Err(FormatError::LimitExceeded(format!(
                    "MML mission name {:?} exceeds {} bytes",
                    entry.name,
                    MML_RECORD_SIZE - 1
                )));
            }
            let mut rec = [0u8; MML_RECORD_SIZE];
            if let Some(raw) = &entry.raw_record {
                if raw.len() != MML_RECORD_SIZE {
                    return Err(FormatError::InvalidData(format!(
                        "MML raw_record must be {} bytes, got {}",
                        MML_RECORD_SIZE,
                        raw.len()
                    )));
                }
                rec.copy_from_slice(raw);
                let cur_nul = rec.iter().position(|&b| b == 0).unwrap_or(MML_RECORD_SIZE);
                if cur_nul != bytes.len() || &rec[..cur_nul] != bytes.as_slice() {
                    rec.fill(0);
                }
            }
            rec[..bytes.len()].copy_from_slice(&bytes);
            rec[bytes.len()] = 0;
            out.extend_from_slice(&rec);
        }
        out.extend_from_slice(&self.tail);
        Ok(out)
    }

    /// Validate against game limits (`<= 15` entries, plain printable ASCII, no duplicates,
    /// zero tail, and optional `netmisn/<name>.mis` existence check).
    pub fn validate(&self, game_dir: Option<&Path>) -> Vec<String> {
        let mut problems = Vec::new();
        if self.entries.len() > MML_MAX_ENTRIES {
            problems.push(format!(
                "{} entries; the game takes at most {MML_MAX_ENTRIES}",
                self.entries.len()
            ));
        }
        let mut seen: HashMap<String, usize> = HashMap::new();
        for (i, e) in self.entries.iter().enumerate() {
            if e.name.is_empty() {
                problems.push(format!("entry {i}: empty name"));
            } else if !e
                .name
                .chars()
                .all(|c| c.is_ascii() && (c.is_ascii_graphic() || c == ' '))
            {
                problems.push(format!("entry {i}: {:?} is not plain ASCII", e.name));
            }
            if e.name.len() >= MML_RECORD_SIZE {
                problems.push(format!(
                    "entry {i}: {:?} is too long for a {MML_RECORD_SIZE}-byte field",
                    e.name
                ));
            }
            let key = e.name.to_ascii_lowercase();
            if let Some(prev) = seen.insert(key, i) {
                problems.push(format!("entry {i}: {:?} repeats entry {prev}", e.name));
            }
        }
        if self.tail.iter().any(|&b| b != 0) {
            problems.push("the bytes after the last entry are not all zero".into());
        }
        if let Some(game) = game_dir {
            let mut have: HashSet<String> = HashSet::new();
            if let Ok(read_dir) = std::fs::read_dir(game) {
                for entry in read_dir.flatten() {
                    let path = entry.path();
                    if path.is_dir()
                        && path
                            .file_name()
                            .and_then(|n| n.to_str())
                            .is_some_and(|n| n.eq_ignore_ascii_case("netmisn"))
                        && let Ok(mis_dir) = std::fs::read_dir(path)
                    {
                        for mis in mis_dir.flatten() {
                            let mp = mis.path();
                            if mp
                                .extension()
                                .and_then(|s| s.to_str())
                                .is_some_and(|ext| ext.eq_ignore_ascii_case("mis"))
                                && let Some(stem) = mp.file_stem().and_then(|s| s.to_str())
                            {
                                have.insert(stem.to_ascii_lowercase());
                            }
                        }
                    }
                }
            }
            for (i, e) in self.entries.iter().enumerate() {
                if !e.name.is_empty() && !have.contains(&e.name.to_ascii_lowercase()) {
                    problems.push(format!(
                        "entry {i}: no netmisn/{}.mis in {}",
                        e.name,
                        game.display()
                    ));
                }
            }
        }
        problems
    }
}
