//! Serde-backed user configuration for the Dynamic Island.

use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

/// How one application's notifications reach the user. Values match the
/// compositor's `NotificationSettings::ApplicationMode` so the two agree.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum ApplicationMode {
    #[default]
    Banners = 0,
    CenterOnly = 1,
    Off = 2,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Application {
    pub key: String,
    pub name: String,
    pub icon: String,
    pub mode: ApplicationMode,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(default)]
pub struct Settings {
    /// Milliseconds a notification banner or media pill stays before collapsing.
    pub banner_timeout_ms: u64,
    /// The minimum timeout accepted by the specification.
    pub minimum_timeout_ms: u64,
    /// Expand the island on hover instead of only on click.
    pub hover_to_expand: bool,
    /// Show the compact pill even when nothing is happening.
    pub show_idle_pill: bool,
    /// Pause the banner timeout while the pointer is over the island.
    pub pause_on_hover: bool,
    /// Width of the top-bar centre zone that opens the island on hover.
    pub hover_zone_width: f32,
    pub hover_zone_height: f32,
    /// Keep the most recent notifications after they leave the screen.
    pub keep_history: bool,
    pub history_limit: usize,
    /// Width of the compact pill in logical pixels.
    pub compact_width: f32,
    pub compact_height: f32,
    /// Width of the notification preview banner in logical pixels.
    pub preview_width: f32,
    /// Width of the expanded card in logical pixels.
    pub expanded_width: f32,
    pub expanded_height: f32,
    pub do_not_disturb: bool,
    pub applications: Vec<Application>,
    /// "server" owns org.freedesktop.Notifications; "bridge" receives
    /// forwarded events from the compositor (see docs/DBUS.md).
    pub notification_mode: String,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            banner_timeout_ms: 4000,
            minimum_timeout_ms: 2500,
            hover_to_expand: false,
            show_idle_pill: false,
            pause_on_hover: true,
            hover_zone_width: 320.0,
            hover_zone_height: 36.0,
            keep_history: true,
            history_limit: 200,
            compact_width: 132.0,
            compact_height: 28.0,
            preview_width: 368.0,
            expanded_width: 400.0,
            expanded_height: 520.0,
            do_not_disturb: false,
            applications: Vec::new(),
            notification_mode: "server".into(),
        }
    }
}

impl Settings {
    pub fn application_mode(&self, key: &str) -> ApplicationMode {
        self.applications.iter().find(|a| a.key == key).map(|a| a.mode).unwrap_or_default()
    }

    pub fn note_application(&mut self, key: &str, name: &str, icon: &str) {
        if key.is_empty() || self.applications.iter().any(|a| a.key == key) {
            return;
        }
        self.applications.push(Application {
            key: key.to_string(),
            name: name.to_string(),
            icon: icon.to_string(),
            mode: ApplicationMode::default(),
        });
    }

    pub fn set_application_mode(&mut self, key: &str, mode: ApplicationMode) {
        if let Some(app) = self.applications.iter_mut().find(|a| a.key == key) {
            app.mode = mode;
        }
    }

    pub fn is_bridge_mode(&self) -> bool {
        self.notification_mode.eq_ignore_ascii_case("bridge")
    }
}

pub fn config_path() -> PathBuf {
    if let Ok(dir) = std::env::var("VIGINITY_ISLAND_CONFIG_DIR") {
        return PathBuf::from(dir).join("settings.json");
    }
    let base = std::env::var("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|_| dirs::home_dir().unwrap_or_default().join(".config"));
    base.join("viginity").join("dynamic-island").join("settings.json")
}

pub fn load(path: &Path) -> Settings {
    std::fs::read_to_string(path)
        .ok()
        .and_then(|data| serde_json::from_str(&data).ok())
        .unwrap_or_default()
}

pub fn save(path: &Path, settings: &Settings) -> std::io::Result<()> {
    if let Some(parent) = path.parent() {
        std::fs::create_dir_all(parent)?;
    }
    let data = serde_json::to_string_pretty(settings).map_err(|e| std::io::Error::other(e))?;
    std::fs::write(path, data)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn defaults_round_trip() {
        let s = Settings::default();
        let json = serde_json::to_string(&s).unwrap();
        let loaded: Settings = serde_json::from_str(&json).unwrap();
        assert_eq!(loaded.compact_width, 132.0);
        assert_eq!(loaded.preview_width, 368.0);
        assert_eq!(loaded.banner_timeout_ms, 4000);
        assert!(!loaded.show_idle_pill);
        assert!(loaded.pause_on_hover);
        assert_eq!(loaded.hover_zone_width, 320.0);
        assert_eq!(loaded.application_mode("org.example.Chat"), ApplicationMode::Banners);
    }

    #[test]
    fn older_settings_files_keep_the_new_collapse_defaults() {
        let loaded: Settings = serde_json::from_str("{\"compact_width\":140.0}").unwrap();
        assert_eq!(loaded.compact_width, 140.0);
        assert!(!loaded.show_idle_pill);
        assert_eq!(loaded.banner_timeout_ms, 4000);
        assert_eq!(loaded.hover_zone_width, 320.0);
    }

    #[test]
    fn application_modes_are_stored() {
        let mut s = Settings::default();
        s.note_application("org.example.Chat", "Chat", "chat");
        s.set_application_mode("org.example.Chat", ApplicationMode::Off);
        assert_eq!(s.application_mode("org.example.Chat"), ApplicationMode::Off);
        assert_eq!(s.applications.len(), 1);
    }
}
