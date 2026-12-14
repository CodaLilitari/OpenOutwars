use crate::model::{CustomMissionMeta, OW_NET_MAX_MIS_BYTES};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::path::{Path, PathBuf};

/// Exact Outwars `.MIS` Pascal header magic (`src/net/ow_net_http.c:24-25`).
pub const MIS_MAGIC_V18: &[u8; 21] = b"\x14Mission Builder v1.8";
pub const MIS_MAGIC_V19: &[u8; 21] = b"\x14Mission Builder v1.9";

/// Retail Outwars stock `.MIS` filenames (`misn/` + `netmisn/`).
/// Hosting original game data is forbidden (`docs/multiplayer.md:132`).
const STOCK_RETAIL_MISSIONS: &[&str] = &[
    // 11 multiplayer arenas in netmisn/
    "anub1m.mis",
    "anub2m.mis",
    "anub3m.mis",
    "dead1m.mis",
    "dead2m.mis",
    "mikhal1m.mis",
    "oasis1m.mis",
    "oasis6m.mis",
    "rag2m.mis",
    "rag3m.mis",
    "rag4m.mis",
    // 27 single-player campaign missions in misn/
    "anub01.mis",
    "anub02.mis",
    "anub03.mis",
    "anub04.mis",
    "anub05.mis",
    "dead01.mis",
    "dead02.mis",
    "dead03.mis",
    "dead04.mis",
    "ia01.mis",
    "jug01.mis",
    "jug02.mis",
    "jug03.mis",
    "mik01.mis",
    "oasis1.mis",
    "oasis2.mis",
    "oasis3.mis",
    "oasis4.mis",
    "oasis5.mis",
    "oasis6.mis",
    "oasis7.mis",
    "rag01.mis",
    "rag02.mis",
    "rag03.mis",
    "rag04.mis",
    "rag05.mis",
    "rag06.mis",
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum MissionError {
    InvalidFilename(&'static str),
    StockMissionForbidden(&'static str),
    Conflict(String),
    Oversized(usize),
    InvalidMagic(&'static str),
    Io(String),
}

impl std::fmt::Display for MissionError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::InvalidFilename(msg) => write!(f, "invalid mission filename: {msg}"),
            Self::StockMissionForbidden(msg) => write!(f, "stock mission forbidden: {msg}"),
            Self::Conflict(existing) => write!(
                f,
                "mission '{existing}' already exists with different content (immutable upload)"
            ),
            Self::Oversized(sz) => {
                write!(f, "mission exceeds {OW_NET_MAX_MIS_BYTES} byte limit ({sz} bytes)")
            }
            Self::InvalidMagic(msg) => write!(f, "invalid .MIS payload: {msg}"),
            Self::Io(msg) => write!(f, "mission storage I/O error: {msg}"),
        }
    }
}

impl std::error::Error for MissionError {}

/// Strict filename validation matching `ow_net_http_validate_mis_name` (`src/net/ow_net_http.c:66-99`).
pub fn validate_mis_filename(name: &str) -> Result<(), MissionError> {
    if name.is_empty() {
        return Err(MissionError::InvalidFilename("empty filename"));
    }
    let bytes = name.as_bytes();
    if bytes.len() < 5 || bytes.len() > 120 {
        return Err(MissionError::InvalidFilename("length must be 5..=120 bytes"));
    }
    if bytes[0] == b'.' || bytes[0] == b'/' || bytes[0] == b'\\' {
        return Err(MissionError::InvalidFilename("leading dot or path separator"));
    }
    if !name.to_ascii_lowercase().ends_with(".mis") {
        return Err(MissionError::InvalidFilename("must end with .mis"));
    }
    for (i, &c) in bytes.iter().enumerate() {
        if !(0x21..0x7F).contains(&c) {
            return Err(MissionError::InvalidFilename(
                "whitespace, non-ASCII, or control character",
            ));
        }
        if matches!(
            c,
            b'/' | b'\\'
                | b':'
                | b'*'
                | b'?'
                | b'"'
                | b'<'
                | b'>'
                | b'|'
                | b'%'
                | b'#'
                | b'&'
                | b';'
                | b'\''
                | b'`'
        ) {
            return Err(MissionError::InvalidFilename("disallowed path or URL character"));
        }
        if c == b'.' && i + 1 < bytes.len() && bytes[i + 1] == b'.' {
            return Err(MissionError::InvalidFilename("parent directory traversal '..'"));
        }
    }
    Ok(())
}

/// Returns true if `name` matches any shipped retail Outwars `.MIS` filename (case-insensitive).
pub fn is_stock_retail_mission(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    STOCK_RETAIL_MISSIONS.iter().any(|&stock| stock == lower)
}

#[derive(Debug, Clone)]
pub struct ValidatedMisInfo {
    pub version: &'static str,
    pub title: Option<String>,
    pub sha256: String,
}

/// Strict payload validation matching `ow_net_http_validate_mis_bytes` (`src/net/ow_net_http.c:126-136`).
pub fn validate_mis_bytes(data: &[u8]) -> Result<ValidatedMisInfo, MissionError> {
    if data.len() > OW_NET_MAX_MIS_BYTES {
        return Err(MissionError::Oversized(data.len()));
    }
    if data.len() < MIS_MAGIC_V18.len() {
        return Err(MissionError::InvalidMagic("payload shorter than 21-byte header"));
    }
    let version = if data.starts_with(MIS_MAGIC_V19) {
        "v1.9"
    } else if data.starts_with(MIS_MAGIC_V18) {
        "v1.8"
    } else {
        return Err(MissionError::InvalidMagic(
            "missing '\\x14Mission Builder v1.8' or 'v1.9' header",
        ));
    };

    let title = extract_pascal_title(&data[MIS_MAGIC_V18.len()..]);
    let sha256 = compute_sha256_hex(data);
    Ok(ValidatedMisInfo {
        version,
        title,
        sha256,
    })
}

fn extract_pascal_title(tail: &[u8]) -> Option<String> {
    let &len = tail.first()?;
    let n = usize::from(len);
    if n == 0 || n > 96 || tail.len() < 1 + n {
        return None;
    }
    let slice = &tail[1..1 + n];
    if slice.iter().all(|&b| (0x20..=0x7E).contains(&b)) {
        String::from_utf8(slice.to_vec())
            .ok()
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
    } else {
        None
    }
}

pub fn compute_sha256_hex(data: &[u8]) -> String {
    let digest = Sha256::digest(data);
    let mut out = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{b:02x}");
    }
    out
}

#[derive(Debug, Clone)]
pub struct StoredMission {
    pub meta: CustomMissionMeta,
    pub bytes: Vec<u8>,
}

/// Custom `.MIS` repository with optional atomic disk backing (`<data_dir>/missions`).
pub struct MissionStore {
    storage_dir: Option<PathBuf>,
    reject_stock_names: bool,
    /// Keyed by lowercase canonical filename so lookups are case-insensitive (like VFS).
    entries: HashMap<String, StoredMission>,
}

impl MissionStore {
    pub fn new(storage_dir: Option<PathBuf>, reject_stock_names: bool) -> Result<Self, MissionError> {
        let mut store = Self {
            storage_dir,
            reject_stock_names,
            entries: HashMap::new(),
        };
        if let Some(dir) = store.storage_dir.clone() {
            std::fs::create_dir_all(&dir)
                .map_err(|e| MissionError::Io(format!("create_dir_all {}: {e}", dir.display())))?;
            store.load_existing_from_disk(&dir)?;
        }
        Ok(store)
    }

    fn load_existing_from_disk(&mut self, dir: &Path) -> Result<(), MissionError> {
        let rd = std::fs::read_dir(dir)
            .map_err(|e| MissionError::Io(format!("read_dir {}: {e}", dir.display())))?;
        for entry in rd.flatten() {
            let path = entry.path();
            if !path.is_file() {
                continue;
            }
            let Some(name) = path.file_name().and_then(|s| s.to_str()) else {
                continue;
            };
            if validate_mis_filename(name).is_err() {
                continue;
            }
            if self.reject_stock_names && is_stock_retail_mission(name) {
                continue;
            }
            let Ok(bytes) = std::fs::read(&path) else {
                continue;
            };
            let Ok(info) = validate_mis_bytes(&bytes) else {
                continue;
            };
            let key = name.to_ascii_lowercase();
            let meta = CustomMissionMeta {
                name: name.to_string(),
                size_bytes: bytes.len(),
                version: info.version.to_string(),
                title: info.title,
                sha256: info.sha256,
                uploader: "disk".to_string(),
                uploaded_at_ms: 0,
                url: format!("/mission/{name}"),
            };
            self.entries.insert(key, StoredMission { meta, bytes });
        }
        Ok(())
    }

    /// Store a validated custom `.MIS` mission immutably.
    /// Returns `(meta, created)`:
    /// - `created = true` when newly stored;
    /// - `created = false` when an identical SHA-256 already exists (idempotent, no duplicate file);
    /// - `Err(MissionError::Conflict)` when the same case-insensitive name exists with different bytes.
    pub fn put(
        &mut self,
        name: &str,
        bytes: Vec<u8>,
        uploader: String,
        now_ms: u64,
        max_missions: usize,
    ) -> Result<(CustomMissionMeta, bool), MissionError> {
        validate_mis_filename(name)?;
        if self.reject_stock_names && is_stock_retail_mission(name) {
            return Err(MissionError::StockMissionForbidden(
                "original Outwars missions cannot be uploaded; only fan-made custom .MIS files are permitted",
            ));
        }
        let info = validate_mis_bytes(&bytes)?;
        let key = name.to_ascii_lowercase();

        if let Some(existing) = self.entries.get(&key) {
            if existing.meta.sha256 == info.sha256 {
                return Ok((existing.meta.clone(), false));
            }
            return Err(MissionError::Conflict(existing.meta.name.clone()));
        }

        if self.entries.len() >= max_missions {
            return Err(MissionError::Io(format!(
                "custom mission store reached capacity ({max_missions})"
            )));
        }

        if let Some(dir) = &self.storage_dir {
            let final_path = dir.join(name);
            let tmp_path = dir.join(format!(".{name}.tmp.{now_ms}"));
            std::fs::write(&tmp_path, &bytes)
                .map_err(|e| MissionError::Io(format!("write tmp {}: {e}", tmp_path.display())))?;
            if let Err(e) = std::fs::rename(&tmp_path, &final_path) {
                let _ = std::fs::remove_file(&tmp_path);
                return Err(MissionError::Io(format!(
                    "rename {} -> {}: {e}",
                    tmp_path.display(),
                    final_path.display()
                )));
            }
        }

        let meta = CustomMissionMeta {
            name: name.to_string(),
            size_bytes: bytes.len(),
            version: info.version.to_string(),
            title: info.title,
            sha256: info.sha256,
            uploader,
            uploaded_at_ms: now_ms,
            url: format!("/mission/{name}"),
        };
        self.entries.insert(
            key,
            StoredMission {
                meta: meta.clone(),
                bytes,
            },
        );
        Ok((meta, true))
    }

    pub fn get(&self, name: &str) -> Result<Option<&StoredMission>, MissionError> {
        validate_mis_filename(name)?;
        Ok(self.entries.get(&name.to_ascii_lowercase()))
    }

    pub fn get_meta(&self, name: &str) -> Option<CustomMissionMeta> {
        if validate_mis_filename(name).is_err() {
            return None;
        }
        self.entries
            .get(&name.to_ascii_lowercase())
            .map(|s| s.meta.clone())
    }

    pub fn list(&self) -> Vec<CustomMissionMeta> {
        let mut out: Vec<CustomMissionMeta> =
            self.entries.values().map(|s| s.meta.clone()).collect();
        out.sort_by(|a, b| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()));
        out
    }

    pub fn count(&self) -> usize {
        self.entries.len()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn filename_validation_matches_phase3_rules() {
        assert!(validate_mis_filename("arena_01.mis").is_ok());
        assert!(validate_mis_filename("MY_MAP.MIS").is_ok());
        assert!(validate_mis_filename("../escape.mis").is_err());
        assert!(validate_mis_filename("..\\escape.mis").is_err());
        assert!(validate_mis_filename("sub/dir.mis").is_err());
        assert!(validate_mis_filename("C:drive.mis").is_err());
        assert!(validate_mis_filename(".hidden.mis").is_err());
        assert!(validate_mis_filename("a..b.mis").is_err());
        assert!(validate_mis_filename("payload.exe").is_err());
        assert!(validate_mis_filename(".mis").is_err());
        assert!(validate_mis_filename("bad#hash.mis").is_err());
        assert!(validate_mis_filename("has space.mis").is_err());
    }

    #[test]
    fn stock_mission_guard_blocks_retail_files() {
        assert!(is_stock_retail_mission("Mik01.mis"));
        assert!(is_stock_retail_mission("MIK01.MIS"));
        assert!(is_stock_retail_mission("anub1m.mis"));
        assert!(is_stock_retail_mission("RAG4M.MIS"));
        assert!(!is_stock_retail_mission("fan_dropzone_01.mis"));
    }

    #[test]
    fn payload_validation_enforces_magic_and_size() {
        let mut valid_v18 = MIS_MAGIC_V18.to_vec();
        valid_v18.push(4);
        valid_v18.extend_from_slice(b"Test");
        let info = validate_mis_bytes(&valid_v18).unwrap();
        assert_eq!(info.version, "v1.8");
        assert_eq!(info.title.as_deref(), Some("Test"));
        assert_eq!(info.sha256.len(), 64);

        let valid_v19 = MIS_MAGIC_V19.to_vec();
        assert_eq!(validate_mis_bytes(&valid_v19).unwrap().version, "v1.9");

        assert!(matches!(
            validate_mis_bytes(b"\x14Mission Builder v1.7"),
            Err(MissionError::InvalidMagic(_))
        ));
        assert!(matches!(
            validate_mis_bytes(b"short"),
            Err(MissionError::InvalidMagic(_))
        ));

        let mut oversized = vec![0u8; OW_NET_MAX_MIS_BYTES + 1];
        oversized[..MIS_MAGIC_V19.len()].copy_from_slice(MIS_MAGIC_V19);
        assert!(matches!(
            validate_mis_bytes(&oversized),
            Err(MissionError::Oversized(_))
        ));
    }
}
