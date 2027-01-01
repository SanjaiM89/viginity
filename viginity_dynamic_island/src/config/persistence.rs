//! Persistence helpers shared by the UI and the configuration module.

use std::path::Path;

use crate::notifications::history::History;

pub fn save_history(path: &Path, history: &History) -> std::io::Result<()> {
    history.save(path)
}

pub fn load_history(path: &Path, limit: usize) -> History {
    History::load(path, limit)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn history_can_be_loaded_through_the_helper() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("history.json");
        let mut h = History::new(5);
        h.add(&crate::notifications::notification::Notification::new(2));
        save_history(&path, &h).unwrap();
        assert_eq!(load_history(&path, 5).records()[0].id, 2);
    }
}
