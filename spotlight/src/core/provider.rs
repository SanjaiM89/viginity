//! SearchProvider trait - mirrors Viginity::SearchProvider (SearchEngine.h)

use crate::core::search_result::SearchResult;

pub trait SearchProvider: Send + Sync {
    fn name(&self) -> &str;
    fn search(&self, query: &str, out: &mut Vec<SearchResult>);
    fn enabled(&self) -> bool {
        true
    }
}
