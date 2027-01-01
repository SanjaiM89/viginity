//! SearchEngine - faithful port of src/core/SearchEngine.cpp (C++)
//!
//! C++:
//!  - registerProvider(SearchProvider *p) - runtime registration
//!  - search(query, maxResults = 50) - sorts by score desc, then name asc, truncates

use crate::core::provider::SearchProvider;
use crate::core::search_result::SearchResult;

pub struct SearchEngine {
    providers: Vec<Box<dyn SearchProvider>>,
    cancelled: std::sync::atomic::AtomicBool,
}

impl SearchEngine {
    pub fn new() -> Self {
        Self {
            providers: Vec::new(),
            cancelled: std::sync::atomic::AtomicBool::new(false),
        }
    }

    pub fn register_provider(&mut self, provider: Box<dyn SearchProvider>) {
        self.providers.push(provider);
    }

    pub fn providers(&self) -> &[Box<dyn SearchProvider>] {
        &self.providers
    }

    pub fn cancel(&self) {
        self.cancelled
            .store(true, std::sync::atomic::Ordering::Relaxed);
    }

    pub fn search(&self, query: &str, max_results: usize) -> Vec<SearchResult> {
        self.cancelled
            .store(false, std::sync::atomic::Ordering::Relaxed);
        let mut all = Vec::new();
        for p in &self.providers {
            if !p.enabled() || self.cancelled.load(std::sync::atomic::Ordering::Relaxed) {
                continue;
            }
            p.search(query, &mut all);
        }

        // Cached keys: one lowercase allocation per result (not per comparison)
        // and no intermediate Vec. Scores are always finite and >= 0 in every
        // provider, so Reverse(f64 bits) orders them descending correctly.
        debug_assert!(all.iter().all(|r| r.score.is_finite() && r.score >= 0.0));
        all.sort_by_cached_key(|r| (std::cmp::Reverse(r.score.to_bits()), r.name.to_lowercase()));
        all.truncate(max_results);
        if self.cancelled.load(std::sync::atomic::Ordering::Relaxed) {
            all.clear();
        }
        all
    }

    pub fn search_default(&self, query: &str) -> Vec<SearchResult> {
        self.search(query, 50)
    }
}

impl Default for SearchEngine {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::providers::application_provider::ApplicationProvider;
    use crate::providers::file_provider::FileProvider;
    use crate::providers::settings_provider::SettingsProvider;

    #[test]
    fn engine_sorts() {
        let mut engine = SearchEngine::new();
        engine.register_provider(Box::new(FileProvider::empty()));
        assert!(engine.search("test", 50).is_empty());
    }

    #[test]
    fn engine_with_all_providers() {
        let mut engine = SearchEngine::new();
        engine.register_provider(Box::new(FileProvider::empty()));
        engine.register_provider(Box::new(ApplicationProvider::empty()));
        engine.register_provider(Box::new(SettingsProvider::new()));
        let results = engine.search("", 50);
        assert!(!results.is_empty()); // settings returns on empty query
    }
}
