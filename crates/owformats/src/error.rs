use sha2::{Digest, Sha256};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum FormatError {
    #[error("unexpected end of data at offset {offset:#x} (wanted {wanted} bytes, {remaining} remaining)")]
    UnexpectedEof {
        offset: usize,
        wanted: usize,
        remaining: usize,
    },
    #[error("invalid magic: expected {expected}, got {got}")]
    InvalidMagic { expected: &'static str, got: String },
    #[error("invalid data: {0}")]
    InvalidData(String),
    #[error("value out of bounds: {0}")]
    LimitExceeded(String),
    #[error("encoding error: {0}")]
    Encoding(String),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

pub type Result<T> = std::result::Result<T, FormatError>;

/// Compute lowercase hex SHA-256 of arbitrary bytes.
pub fn sha256_hex(data: &[u8]) -> String {
    let mut hasher = Sha256::new();
    hasher.update(data);
    let digest = hasher.finalize();
    let mut out = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{b:02x}");
    }
    out
}

/// Decode Latin-1 (ISO-8859-1) bytes losslessly into a Rust `String`.
pub fn decode_latin1(bytes: &[u8]) -> String {
    bytes.iter().map(|&b| b as char).collect()
}

/// Encode a Rust `str` into Latin-1 bytes, failing if any scalar exceeds U+00FF.
pub fn encode_latin1(s: &str) -> Result<Vec<u8>> {
    let mut out = Vec::with_capacity(s.len());
    for ch in s.chars() {
        let code = ch as u32;
        if code > 0xFF {
            return Err(FormatError::Encoding(format!(
                "character U+{code:04X} ({ch:?}) is not representable in Latin-1"
            )));
        }
        out.push(code as u8);
    }
    Ok(out)
}

/// Little-endian binary reader cursor.
pub struct BinReader<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> BinReader<'a> {
    pub fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    pub fn pos(&self) -> usize {
        self.pos
    }

    pub fn remaining(&self) -> usize {
        self.data.len().saturating_sub(self.pos)
    }

    pub fn take(&mut self, n: usize) -> Result<&'a [u8]> {
        if self.pos.checked_add(n).is_none_or(|end| end > self.data.len()) {
            return Err(FormatError::UnexpectedEof {
                offset: self.pos,
                wanted: n,
                remaining: self.remaining(),
            });
        }
        let slice = &self.data[self.pos..self.pos + n];
        self.pos += n;
        Ok(slice)
    }

    pub fn u8(&mut self) -> Result<u8> {
        Ok(self.take(1)?[0])
    }

    pub fn u16(&mut self) -> Result<u16> {
        let b = self.take(2)?;
        Ok(u16::from_le_bytes([b[0], b[1]]))
    }

    pub fn i16(&mut self) -> Result<i16> {
        let b = self.take(2)?;
        Ok(i16::from_le_bytes([b[0], b[1]]))
    }

    pub fn u32(&mut self) -> Result<u32> {
        let b = self.take(4)?;
        Ok(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
    }

    pub fn i32(&mut self) -> Result<i32> {
        let b = self.take(4)?;
        Ok(i32::from_le_bytes([b[0], b[1], b[2], b[3]]))
    }

    pub fn f32(&mut self) -> Result<f32> {
        let b = self.take(4)?;
        Ok(f32::from_le_bytes([b[0], b[1], b[2], b[3]]))
    }

    pub fn pstr(&mut self) -> Result<String> {
        let len = self.u8()? as usize;
        let bytes = self.take(len)?;
        Ok(decode_latin1(bytes))
    }

    pub fn count(&mut self, what: &str, limit: usize) -> Result<usize> {
        let start = self.pos;
        let n = self.i32()?;
        if n < 0 || (n as usize) > limit {
            return Err(FormatError::InvalidData(format!(
                "implausible {what} count {n} at {start:#x} (limit {limit})"
            )));
        }
        Ok(n as usize)
    }
}

/// Little-endian binary writer buffer.
#[derive(Default)]
pub struct BinWriter {
    buf: Vec<u8>,
}

impl BinWriter {
    pub fn new() -> Self {
        Self { buf: Vec::new() }
    }

    pub fn with_capacity(cap: usize) -> Self {
        Self {
            buf: Vec::with_capacity(cap),
        }
    }

    pub fn into_bytes(self) -> Vec<u8> {
        self.buf
    }

    pub fn raw(&mut self, bytes: &[u8]) {
        self.buf.extend_from_slice(bytes);
    }

    pub fn u8(&mut self, v: u8) {
        self.buf.push(v);
    }

    pub fn u16(&mut self, v: u16) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn i16(&mut self, v: i16) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn u32(&mut self, v: u32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn i32(&mut self, v: i32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn f32(&mut self, v: f32) {
        self.buf.extend_from_slice(&v.to_le_bytes());
    }

    pub fn pstr(&mut self, s: &str) -> Result<()> {
        let bytes = encode_latin1(s)?;
        if bytes.len() > 255 {
            return Err(FormatError::LimitExceeded(format!(
                "Pascal string longer than 255 bytes ({} bytes): {:?}",
                bytes.len(),
                &s[..s.len().min(40)]
            )));
        }
        self.u8(bytes.len() as u8);
        self.raw(&bytes);
        Ok(())
    }

    pub fn count(&mut self, len: usize, limit: usize, what: &str) -> Result<()> {
        if len > limit {
            return Err(FormatError::LimitExceeded(format!(
                "{len} {what}; maximum allowed is {limit}"
            )));
        }
        self.i32(len as i32);
        Ok(())
    }
}
