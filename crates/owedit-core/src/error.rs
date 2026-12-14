use thiserror::Error;

#[derive(Debug, Error)]
pub enum EditError {
    #[error("format error: {0}")]
    Format(#[from] owformats::FormatError),
    #[error("invalid patch: {0}")]
    InvalidPatch(String),
    #[error("operation {index} ({op}) failed: {message}")]
    OpFailed {
        index: usize,
        op: &'static str,
        message: String,
    },
    #[error("validation failed ({errors} error(s)): {summary}")]
    ValidationFailed { errors: usize, summary: String },
    #[error("refusing to overwrite original mission file: {0}")]
    OverwriteRefused(String),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

pub type Result<T> = std::result::Result<T, EditError>;
