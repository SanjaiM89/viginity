//! SettingsProvider - faithful port of src/providers/SettingsProvider.cpp

use crate::core::provider::SearchProvider;
use crate::core::search_result::{ResultType, SearchResult};

#[derive(Debug, Clone)]
struct Item {
    name: String,
    description: String,
    panel: String,
}

pub struct SettingsProvider {
    items: Vec<Item>,
}

impl Default for SettingsProvider {
    fn default() -> Self {
        Self::new()
    }
}

impl SettingsProvider {
    pub fn new() -> Self {
        Self {
            items: vec![
                Item {
                    name: "Wi-Fi".into(),
                    description: "Network settings".into(),
                    panel: "network".into(),
                },
                Item {
                    name: "Bluetooth".into(),
                    description: "Bluetooth devices".into(),
                    panel: "bluetooth".into(),
                },
                Item {
                    name: "Display".into(),
                    description: "Display & brightness".into(),
                    panel: "display".into(),
                },
                Item {
                    name: "Sound".into(),
                    description: "Audio settings".into(),
                    panel: "sound".into(),
                },
                Item {
                    name: "Keyboard".into(),
                    description: "Keyboard shortcuts".into(),
                    panel: "keyboard".into(),
                },
                Item {
                    name: "Mouse".into(),
                    description: "Mouse & trackpad".into(),
                    panel: "mouse".into(),
                },
                Item {
                    name: "Wallpaper".into(),
                    description: "Desktop wallpaper".into(),
                    panel: "appearance".into(),
                },
                Item {
                    name: "Appearance".into(),
                    description: "Theme and colors".into(),
                    panel: "appearance".into(),
                },
                Item {
                    name: "Privacy".into(),
                    description: "Privacy settings".into(),
                    panel: "privacy".into(),
                },
                Item {
                    name: "About".into(),
                    description: "System information".into(),
                    panel: "about".into(),
                },
                Item {
                    name: "Users".into(),
                    description: "User accounts".into(),
                    panel: "users".into(),
                },
                Item {
                    name: "Date & Time".into(),
                    description: "Date and time".into(),
                    panel: "datetime".into(),
                },
                Item {
                    name: "Language".into(),
                    description: "Region and language".into(),
                    panel: "language".into(),
                },
                Item {
                    name: "Startup".into(),
                    description: "Startup applications".into(),
                    panel: "startup".into(),
                },
                Item {
                    name: "Search".into(),
                    description: "Spotlight search settings".into(),
                    panel: "search".into(),
                },
            ],
        }
    }
}

impl SearchProvider for SettingsProvider {
    fn name(&self) -> &str {
        "Settings"
    }

    fn search(&self, query: &str, out: &mut Vec<SearchResult>) {
        let q = query.to_lowercase();
        for it in &self.items {
            let name_low = it.name.to_lowercase();
            let desc_low = it.description.to_lowercase();
            if q.is_empty() || name_low.contains(&q) || desc_low.contains(&q) {
                let score = if q.is_empty() {
                    1.0
                } else if name_low.starts_with(&q) {
                    60.0
                } else {
                    40.0
                };
                out.push(SearchResult {
                    id: format!("setting:{}", it.panel),
                    name: it.name.clone(),
                    description: it.description.clone(),
                    location: String::new(),
                    typ: ResultType::Setting,
                    category: "Settings".to_string(),
                    score,
                    frequency: 0,
                    last_used: None,
                    icon_source: "image://spotlight/preferences-system".to_string(),
                    data: Some(it.panel.clone()),
                });
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::core::provider::SearchProvider;

    #[test]
    fn empty_returns_all() {
        let p = SettingsProvider::new();
        let mut out = Vec::new();
        p.search("", &mut out);
        assert_eq!(out.len(), 15);
    }

    #[test]
    fn wifi_prefix_score() {
        let p = SettingsProvider::new();
        let mut out = Vec::new();
        p.search("w", &mut out);
        assert!(out.iter().any(|r| r.name == "Wi-Fi" && r.score == 60.0));
    }

    #[test]
    fn contains_score() {
        let p = SettingsProvider::new();
        let mut out = Vec::new();
        p.search("network", &mut out);
        assert!(!out.is_empty());
    }
}
