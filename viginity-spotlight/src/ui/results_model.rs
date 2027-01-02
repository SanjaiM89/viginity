//! ResultsModel - faithful port of src/ui/ResultsModel.h/cpp (QAbstractListModel)
//!
//! C++ Roles: Name, Description, Location, Category, Score, Type, Icon
//!   roleNames: "name", "description", "location", "category", "score", "type", "iconSource"
//!
//! Rust: same roles, via `role_name()` etc on SearchResult

use crate::core::search_result::SearchResult;

pub struct ResultsModel {
    results: Vec<SearchResult>,
    height: usize,
}

impl ResultsModel {
    pub fn new() -> Self {
        Self {
            results: Vec::new(),
            height: 80,
        }
    }

    pub fn set_results(&mut self, results: Vec<SearchResult>) {
        self.results = results;
    }

    pub fn results(&self) -> &[SearchResult] {
        &self.results
    }

    pub fn result_at(&self, row: usize) -> Option<SearchResult> {
        self.results.get(row).cloned()
    }

    pub fn row_count(&self) -> usize {
        self.results.len()
    }

    pub fn resize_height(&mut self, h: usize) {
        self.height = h;
    }

    pub fn height(&self) -> usize {
        self.height
    }

    /// C++: `int h = res.isEmpty() ? 80 : qMin(80 + res.size()*44, 480)`
    pub fn resize_height_for_results(&mut self, count: usize) {
        self.height = if count == 0 {
            80
        } else {
            std::cmp::min(80 + count * 44, 480)
        };
    }
}

impl Default for ResultsModel {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::core::search_result::ResultType;

    #[test]
    fn height_formula() {
        let mut m = ResultsModel::new();
        m.resize_height_for_results(0);
        assert_eq!(m.height(), 80);
        m.resize_height_for_results(10);
        assert_eq!(m.height(), 480); // capped, matching the C++ qMin(..., 480)
        m.resize_height_for_results(100);
        assert_eq!(m.height(), 480);
    }

    #[test]
    fn result_at_out_of_bounds() {
        let m = ResultsModel::new();
        assert!(m.result_at(0).is_none());
        let mut m = ResultsModel::new();
        m.set_results(vec![SearchResult {
            name: "x".into(),
            typ: ResultType::File,
            ..Default::default()
        }]);
        assert_eq!(m.result_at(0).unwrap().name, "x");
        assert!(m.result_at(1).is_none());
    }
}
