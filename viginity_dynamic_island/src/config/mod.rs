//! User configuration and persistence.

pub mod persistence;
pub mod settings;

/// Path of the persistent notification history.
pub fn persistence_path() -> std::path::PathBuf {
    crate::notifications::history::default_path()
}
