//! SearchResultsTable - shim mirroring original broken file but corrected.
//! Use ResultsModel in new code.

use crate::core::search_result::SearchResult;

pub struct SearchResultsTable {
    results: Vec<SearchResult>,
}

impl SearchResultsTable {
    pub fn new() -> Self {
        Self {
            results: Vec::new(),
        }
    }

    pub fn update_results(&mut self, results: Vec<SearchResult>) {
        self.results = results;
    }

    pub fn results(&self) -> &[SearchResult] {
        &self.results
    }

    pub fn clear(&mut self) {
        self.results.clear();
    }
}

impl Default for SearchResultsTable {
    fn default() -> Self {
        Self::new()
    }
}
