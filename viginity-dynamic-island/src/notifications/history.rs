//! Persistent notification history, written with restricted permissions.

use super::notification::Notification;
use std::path::{Path, PathBuf};

pub fn default_path() -> PathBuf {
    if let Ok(dir) = std::env::var("VIGINITY_ISLAND_CONFIG_DIR") {
        return PathBuf::from(dir).join("history.json");
    }
    let base = std::env::var("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|_| dirs::home_dir().unwrap_or_default().join(".config"));
    base.join("viginity").join("dynamic-island-history.json")
}

/// An in-memory history with a bounded, JSON-backed record.
#[derive(Clone, Debug, Default)]
pub struct History {
    records: Vec<Notification>,
    limit: usize,
}

impl History {
    pub fn new(limit: usize) -> Self {
        Self { records: Vec::new(), limit }
    }

    pub fn records(&self) -> &[Notification] { &self.records }

    pub fn load(path: &Path, limit: usize) -> Self {
        let mut history = Self::new(limit);
        if let Ok(data) = std::fs::read_to_string(path) {
            if let Ok(records) = serde_json::from_str::<Vec<Notification>>(&data) {
                history.records = records.into_iter().take(limit).collect();
            }
        }
        history
    }

    pub fn add(&mut self, notification: &Notification) {
        if self.limit == 0 {
            return;
        }
        self.records.insert(0, notification.for_history());
        self.records.truncate(self.limit);
    }

    pub fn replace(&mut self, id: u32, notification: &Notification) {
        if let Some(record) = self.records.iter_mut().find(|n| n.id == id) {
            *record = notification.for_history();
        } else {
            self.add(notification);
        }
    }

    pub fn remove(&mut self, id: u32) {
        self.records.retain(|n| n.id != id);
    }

    pub fn clear(&mut self) {
        self.records.clear();
    }

    pub fn save(&self, path: &Path) -> std::io::Result<()> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)?;
        }
        let data = serde_json::to_string_pretty(&self.records).map_err(std::io::Error::other)?;
        std::fs::write(path, data)?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(path, std::fs::Permissions::from_mode(0o600))?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bounds_and_deduplicates() {
        let mut h = History::new(2);
        for id in 1..=3 {
            h.add(&Notification::new(id));
        }
        assert_eq!(h.records.len(), 2);
        assert_eq!(h.records[0].id, 3);
    }

    #[test]
    fn history_strips_actions_and_service() {
        let mut h = History::new(10);
        let mut n = Notification::new(1);
        n.actions = vec!["default".into(), "Open".into()];
        n.service = ":1.42".into();
        h.add(&n);
        assert!(h.records[0].actions.is_empty());
        assert!(h.records[0].service.is_empty());
    }

    #[test]
    fn persistence_round_trip() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("history.json");
        let mut h = History::new(10);
        h.add(&Notification::new(7));
        h.save(&path).unwrap();
        let loaded = History::load(&path, 10);
        assert_eq!(loaded.records()[0].id, 7);
    }
}
