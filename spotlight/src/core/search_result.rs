//! SearchResult - exact port of src/core/SearchResult.h (C++)
//!
//! C++ SearchResult fields:
//!   id, name, description, location, type: ResultType,
//!   category, score (double, 0.0-100+), frequency, lastUsed, iconSource, data

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum ResultType {
    Application,
    File,
    Folder,
    Setting,
    Recent,
    Bookmark,
    Running,
    Other,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SearchResult {
    pub id: String,
    pub name: String,
    pub description: String,
    pub location: String,
    #[serde(rename = "type")]
    pub typ: ResultType,
    pub category: String,
    pub score: f64,
    pub frequency: i32,
    pub last_used: Option<String>, // ISO8601 string; C++ uses QDateTime
    pub icon_source: String,
    pub data: Option<String>,
}

impl Default for SearchResult {
    fn default() -> Self {
        SearchResult {
            id: String::new(),
            name: String::new(),
            description: String::new(),
            location: String::new(),
            typ: ResultType::Other,
            category: String::new(),
            score: 0.0,
            frequency: 0,
            last_used: None,
            icon_source: String::new(),
            data: None,
        }
    }
}

impl SearchResult {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn with_score(mut self, score: f64) -> Self {
        self.score = score;
        self
    }

    pub fn role_name(&self) -> &str {
        &self.name
    }
    pub fn role_description(&self) -> &str {
        &self.description
    }
    pub fn role_location(&self) -> &str {
        &self.location
    }
    pub fn role_category(&self) -> &str {
        &self.category
    }
    pub fn role_score(&self) -> f64 {
        self.score
    }
    pub fn role_type(&self) -> &ResultType {
        &self.typ
    }
    pub fn role_icon_source(&self) -> &str {
        &self.icon_source
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_is_empty() {
        let r = SearchResult::new();
        assert_eq!(r.score, 0.0);
        assert_eq!(r.typ, ResultType::Other);
    }

    #[test]
    fn json_compat() {
        let mut r = SearchResult::new();
        r.id = "app:1".into();
        r.name = "Terminal".into();
        r.typ = ResultType::Application;
        r.score = 90.0;
        let s = serde_json::to_string(&r).unwrap();
        assert!(s.contains("\"type\""));
    }
}
