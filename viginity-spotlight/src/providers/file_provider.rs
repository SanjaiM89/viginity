//! FileProvider - faithful port of src/providers/FileProvider.cpp
//!
//! The original provider walked Home/Desktop/Documents/Downloads on every
//! keystroke (maxDepth = 4). That makes each character typed wait on the whole
//! filesystem. This implementation keeps the same scoring rules and roots, but
//! builds an in-memory name index once on a background thread and answers
//! queries from it. Refreshes are transparent: a new index is built off-thread
//! and swapped in atomically.
//!
//! Scoring (C++):
//!   empty: 1.0
//!   exact: 90.0
//!   prefix: 70.0
//!   contains: 50.0
//!   none: 0.0

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, RwLock};
use std::time::{Duration, Instant};

use crate::core::provider::SearchProvider;
use crate::core::search_result::{ResultType, SearchResult};

/// Upper bound for the in-memory index. Keeps a pathological home directory
/// from ballooning the launcher's memory use.
const MAX_INDEX_ENTRIES: usize = 200_000;
/// The provider never needs more than this many rows per query.
const MAX_RESULTS: usize = 200;
/// Keep the candidate pool small before sorting; the engine only shows 50.
const CANDIDATE_LIMIT: usize = 480;
const REFRESH_INTERVAL: Duration = Duration::from_secs(300);

/// Directories that are never useful for launcher results and can be huge.
const SKIPPED_DIRS: &[&str] = &[
    "node_modules",
    "target",
    "build",
    "dist",
    "vendor",
    "venv",
    "__pycache__",
];

#[derive(Debug)]
struct IndexedEntry {
    path: Box<str>,
    /// Lower-cased file name, precomputed so matching does no allocation.
    name_lower: Box<str>,
    is_dir: bool,
}

#[derive(Default)]
struct IndexData {
    entries: Vec<IndexedEntry>,
    /// Byte-trigram -> entry indices, for substring candidate pruning.
    trigrams: std::collections::HashMap<[u8; 3], Vec<u32>>,
}

#[derive(Default)]
struct FileIndex {
    data: RwLock<IndexData>,
    ready: AtomicBool,
}

fn build_trigrams(entries: &[IndexedEntry]) -> std::collections::HashMap<[u8; 3], Vec<u32>> {
    let mut map: std::collections::HashMap<[u8; 3], Vec<u32>> = std::collections::HashMap::new();
    for (idx, entry) in entries.iter().enumerate() {
        let bytes = entry.name_lower.as_bytes();
        if bytes.len() < 3 {
            continue;
        }
        for window in bytes.windows(3) {
            let key = [window[0], window[1], window[2]];
            map.entry(key).or_default().push(idx as u32);
        }
    }
    map
}

pub struct FileProvider {
    roots: Vec<PathBuf>,
    max_depth: usize,
    include_hidden: bool,
    index: Arc<FileIndex>,
    stop: Arc<AtomicBool>,
}

impl FileProvider {
    /// Index the user's home tree in the background so the window can open
    /// immediately. Results start flowing as soon as the first build finishes.
    pub fn new() -> Self {
        let provider = Self::from_roots(default_roots());
        provider.start_refresh_thread(false);
        provider
    }

    /// Build the index before returning, then keep refreshing it in the
    /// background. The launcher uses this so a query typed (or passed with
    /// --query) before the first keystroke never sees a half-built index.
    pub fn new_blocking() -> Self {
        let provider = Self::from_roots(default_roots());
        provider.rebuild_now();
        provider.start_refresh_thread(true);
        provider
    }

    pub fn empty() -> Self {
        let provider = Self::from_roots(Vec::new());
        provider.rebuild_now();
        provider
    }

    pub fn with_roots(roots: Vec<PathBuf>) -> Self {
        let provider = Self::from_roots(roots);
        provider.rebuild_now();
        provider
    }

    fn from_roots(roots: Vec<PathBuf>) -> Self {
        Self {
            roots: dedupe_roots(roots),
            max_depth: 4,
            include_hidden: false,
            index: Arc::new(FileIndex::default()),
            stop: Arc::new(AtomicBool::new(false)),
        }
    }

    pub fn set_max_depth(&mut self, d: usize) {
        self.max_depth = d;
        if !self.roots.is_empty() {
            self.rebuild_now();
        }
    }

    pub fn include_hidden(&mut self, b: bool) {
        self.include_hidden = b;
        if !self.roots.is_empty() {
            self.rebuild_now();
        }
    }

    /// Wait (briefly) for the background index. Returns true when ready.
    pub fn wait_until_ready(&self, timeout: Duration) -> bool {
        let started = Instant::now();
        while !self.index.ready.load(Ordering::Acquire) {
            if started.elapsed() >= timeout {
                return false;
            }
            std::thread::sleep(Duration::from_millis(10));
        }
        true
    }

    pub fn is_ready(&self) -> bool {
        self.index.ready.load(Ordering::Acquire)
    }

    fn rebuild_now(&self) {
        let entries = build_entries(&self.roots, self.max_depth, self.include_hidden, &self.stop);
        let trigrams = build_trigrams(&entries);
        if let Ok(mut current) = self.index.data.write() {
            *current = IndexData { entries, trigrams };
        }
        self.index.ready.store(true, Ordering::Release);
    }

    fn start_refresh_thread(&self, delay_first: bool) {
        let roots = self.roots.clone();
        let max_depth = self.max_depth;
        let include_hidden = self.include_hidden;
        let index = Arc::clone(&self.index);
        let stop = Arc::clone(&self.stop);

        let _ = std::thread::Builder::new()
            .name("spotlight-file-index".into())
            .spawn(move || {
                if delay_first && !wait_refresh(&stop) {
                    return;
                }
                loop {
                    let entries = build_entries(&roots, max_depth, include_hidden, &stop);
                    if stop.load(Ordering::Relaxed) {
                        return;
                    }
                    let trigrams = build_trigrams(&entries);
                    if let Ok(mut current) = index.data.write() {
                        *current = IndexData { entries, trigrams };
                    }
                    index.ready.store(true, Ordering::Release);

                    if !wait_refresh(&stop) {
                        return;
                    }
                }
            });
    }

    fn score_for(name_lower: &str, q_lower: &str) -> f64 {
        if q_lower.is_empty() {
            return 1.0;
        }
        if name_lower == q_lower {
            90.0
        } else if name_lower.starts_with(q_lower) {
            70.0
        } else if name_lower.contains(q_lower) {
            50.0
        } else {
            0.0
        }
    }

    /// Add a bounded tie-breaker (< 6 points, well below the 20-point tier gaps)
    /// so top-level folders and shallower paths outrank deeply nested files.
    fn ranked_score(base_score: f64, entry: &IndexedEntry) -> f64 {
        let slashes = entry.path.bytes().filter(|&b| b == b'/').count().max(1) as f64;
        let depth_bonus = 4.0 / slashes;
        let dir_bonus = if entry.is_dir { 1.5 } else { 0.0 };
        base_score + depth_bonus + dir_bonus
    }

    fn result_for(entry: &IndexedEntry, score: f64) -> SearchResult {
        let path = entry.path.as_ref();
        let name = Path::new(path)
            .file_name()
            .map(|n| n.to_string_lossy().into_owned())
            .unwrap_or_else(|| path.to_string());
        let location = path.to_string();
        let icon_source = if entry.is_dir {
            "image://spotlight/folder".to_string()
        } else {
            let ext = Path::new(path)
                .extension()
                .and_then(|e| e.to_str())
                .unwrap_or("");
            format!("image://spotlight/file:f.{ext}")
        };
        SearchResult {
            id: location.clone(),
            name,
            description: location.clone(),
            location,
            typ: if entry.is_dir {
                ResultType::Folder
            } else {
                ResultType::File
            },
            category: if entry.is_dir { "Folders" } else { "Files" }.to_string(),
            score,
            frequency: 0,
            last_used: None,
            icon_source,
            data: None,
        }
    }
}

impl SearchProvider for FileProvider {
    fn name(&self) -> &str {
        "Files"
    }

    fn search(&self, query: &str, out: &mut Vec<SearchResult>) {
        // The index builds on a background thread so startup never stalls on
        // a filesystem walk. The first queries wait (bounded) for it instead
        // of silently missing files; later queries never wait.
        if !self.roots.is_empty() && !self.is_ready() {
            self.wait_until_ready(Duration::from_millis(1500));
        }
        let data = match self.index.data.read() {
            Ok(data) => data,
            Err(poisoned) => poisoned.into_inner(),
        };
        let entries = &data.entries;
        if entries.is_empty() {
            return;
        }

        let q = query.to_lowercase();
        if q.is_empty() {
            for entry in entries.iter().take(MAX_RESULTS) {
                out.push(Self::result_for(entry, 1.0));
            }
            return;
        }

        // Substring queries with >= 3 bytes only need entries sharing the
        // query's rarest trigram; everything else cannot contain the query.
        let mut candidates: Vec<(f64, &IndexedEntry)> = Vec::new();
        let qb = q.as_bytes();
        if qb.len() >= 3 {
            let rarest = qb
                .windows(3)
                .filter_map(|w| {
                    let key = [w[0], w[1], w[2]];
                    data.trigrams.get(&key).map(|list| (list.len(), list))
                })
                .min_by_key(|(len, _)| *len);
            if let Some((_, list)) = rarest {
                for &idx in list {
                    if let Some(entry) = entries.get(idx as usize) {
                        let score = Self::score_for(&entry.name_lower, &q);
                        if score > 0.0 {
                            candidates.push((Self::ranked_score(score, entry), entry));
                        }
                    }
                }
            }
        } else {
            for entry in entries.iter() {
                let score = Self::score_for(&entry.name_lower, &q);
                if score > 0.0 {
                    candidates.push((Self::ranked_score(score, entry), entry));
                }
            }
        }
        if candidates.is_empty() {
            return;
        }

        let compare = |a: &(f64, &IndexedEntry), b: &(f64, &IndexedEntry)| {
            b.0.partial_cmp(&a.0)
                .unwrap_or(std::cmp::Ordering::Equal)
                .then_with(|| a.1.name_lower.cmp(&b.1.name_lower))
        };
        if candidates.len() > CANDIDATE_LIMIT {
            candidates.select_nth_unstable_by(CANDIDATE_LIMIT, compare);
            candidates.truncate(CANDIDATE_LIMIT);
        }
        candidates.sort_unstable_by(compare);

        for (score, entry) in candidates.iter().take(MAX_RESULTS) {
            out.push(Self::result_for(entry, *score));
        }
    }
}

impl Drop for FileProvider {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

impl Default for FileProvider {
    fn default() -> Self {
        Self::new()
    }
}

fn default_roots() -> Vec<PathBuf> {
    let mut roots = Vec::new();
    if let Some(home) = dirs::home_dir() {
        if let Some(d) = home_desktop(&home) {
            roots.push(d);
        }
        if let Some(d) = home_docs(&home) {
            roots.push(d);
        }
        if let Some(d) = home_downloads(&home) {
            roots.push(d);
        }
        roots.push(home);
    }
    roots
}

/// Sleep until the next refresh, waking every half second so shutdown does
/// not have to wait out the full interval. Returns false when told to stop.
fn wait_refresh(stop: &AtomicBool) -> bool {
    let mut waited = Duration::ZERO;
    while waited < REFRESH_INTERVAL {
        if stop.load(Ordering::Relaxed) {
            return false;
        }
        std::thread::sleep(Duration::from_millis(500));
        waited += Duration::from_millis(500);
    }
    true
}

fn build_entries(
    roots: &[PathBuf],
    max_depth: usize,
    include_hidden: bool,
    stop: &AtomicBool,
) -> Vec<IndexedEntry> {
    // Collect the first level synchronously, then fan the subtrees out over
    // worker threads. Walking a home tree is I/O bound, so this cuts the
    // cold-index build several-fold versus one sequential recursive walk.
    let mut entries = Vec::with_capacity(4096);
    let mut tasks: Vec<PathBuf> = Vec::new();
    for root in roots {
        let Ok(read) = std::fs::read_dir(root) else {
            continue;
        };
        for entry in read.flatten() {
            if stop.load(Ordering::Relaxed) || entries.len() >= MAX_INDEX_ENTRIES {
                return entries;
            }
            let name = entry.file_name();
            let name = name.to_string_lossy();
            if !include_hidden && name.starts_with('.') {
                continue;
            }
            let path = entry.path();
            let is_dir = path.is_dir();
            if is_dir {
                if include_hidden || !is_skipped_dir(&name) {
                    // Record the directory itself (as the sequential walk did),
                    // then queue its subtree. Never descend into symlinked dirs.
                    entries.push(IndexedEntry {
                        path: path.to_string_lossy().into_owned().into_boxed_str(),
                        name_lower: name.to_lowercase().into_boxed_str(),
                        is_dir: true,
                    });
                    if !path.is_symlink() {
                        tasks.push(path);
                    }
                }
                continue;
            }
            entries.push(IndexedEntry {
                path: path.to_string_lossy().into_owned().into_boxed_str(),
                name_lower: name.to_lowercase().into_boxed_str(),
                is_dir: false,
            });
        }
    }
    if tasks.is_empty() || max_depth <= 1 {
        return entries;
    }

    let workers = 4usize.min(tasks.len());
    let mut chunks: Vec<Vec<PathBuf>> = (0..workers).map(|_| Vec::new()).collect();
    for (i, task) in tasks.into_iter().enumerate() {
        chunks[i % workers].push(task);
    }
    let mut parts: Vec<Vec<IndexedEntry>> = Vec::new();
    std::thread::scope(|scope| {
        let handles: Vec<_> = chunks
            .into_iter()
            .map(|chunk| {
                scope.spawn(move || {
                    let mut local = Vec::with_capacity(4096);
                    for dir in &chunk {
                        walk_index(dir, max_depth - 1, include_hidden, stop, &mut local);
                        if local.len() >= MAX_INDEX_ENTRIES || stop.load(Ordering::Relaxed) {
                            break;
                        }
                    }
                    local
                })
            })
            .collect();
        for handle in handles {
            if let Ok(mut part) = handle.join() {
                parts.push(std::mem::take(&mut part));
            }
        }
    });
    for mut part in parts {
        entries.append(&mut part);
        if entries.len() >= MAX_INDEX_ENTRIES {
            break;
        }
    }
    entries.truncate(MAX_INDEX_ENTRIES);
    entries
}

fn walk_index(
    dir: &Path,
    depth: usize,
    include_hidden: bool,
    stop: &AtomicBool,
    out: &mut Vec<IndexedEntry>,
) {
    if depth == 0 || out.len() >= MAX_INDEX_ENTRIES || stop.load(Ordering::Relaxed) {
        return;
    }
    let entries = match std::fs::read_dir(dir) {
        Ok(entries) => entries,
        Err(_) => return,
    };

    for entry in entries.flatten() {
        if out.len() >= MAX_INDEX_ENTRIES || stop.load(Ordering::Relaxed) {
            return;
        }
        let file_type = match entry.file_type() {
            Ok(kind) => kind,
            Err(_) => continue,
        };
        let name = entry.file_name();
        let name = name.to_string_lossy();
        if !include_hidden && name.starts_with('.') {
            continue;
        }

        let is_symlink = file_type.is_symlink();
        let path = entry.path();
        let is_dir = if is_symlink {
            path.is_dir()
        } else {
            file_type.is_dir()
        };
        if is_dir && !include_hidden && is_skipped_dir(&name) {
            continue;
        }

        out.push(IndexedEntry {
            path: path.to_string_lossy().into_owned().into_boxed_str(),
            name_lower: name.to_lowercase().into_boxed_str(),
            is_dir,
        });

        // Never follow directory symlinks: they can point back up the tree.
        if is_dir && !is_symlink {
            walk_index(&path, depth - 1, include_hidden, stop, out);
        }
    }
}

fn is_skipped_dir(name: &str) -> bool {
    SKIPPED_DIRS
        .iter()
        .any(|skipped| name.eq_ignore_ascii_case(skipped))
}

/// Drop roots that are already covered by another (shallower) root.
fn dedupe_roots(roots: Vec<PathBuf>) -> Vec<PathBuf> {
    let mut result: Vec<PathBuf> = Vec::new();
    for root in roots {
        if result.iter().any(|kept| root.starts_with(kept)) {
            continue; // already inside a root we scan
        }
        result.retain(|kept| !kept.starts_with(&root)); // this root subsumes them
        result.push(root);
    }
    result
}

fn home_desktop(home: &std::path::Path) -> Option<PathBuf> {
    // QStandardPaths::DesktopLocation is typically ~/Desktop
    let d = home.join("Desktop");
    if d.is_dir() {
        Some(d)
    } else {
        None
    }
}

fn home_docs(home: &std::path::Path) -> Option<PathBuf> {
    let d = home.join("Documents");
    if d.is_dir() {
        Some(d)
    } else {
        None
    }
}

fn home_downloads(home: &std::path::Path) -> Option<PathBuf> {
    let d = home.join("Downloads");
    if d.is_dir() {
        Some(d)
    } else {
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn score_exact() {
        assert_eq!(FileProvider::score_for("terminal", "terminal"), 90.0);
    }

    #[test]
    fn score_prefix() {
        assert_eq!(FileProvider::score_for("terminal", "term"), 70.0);
    }

    #[test]
    fn score_contains() {
        assert_eq!(FileProvider::score_for("terminal", "rmin"), 50.0);
    }

    #[test]
    fn score_none() {
        assert_eq!(FileProvider::score_for("terminal", "xyz"), 0.0);
    }

    #[test]
    fn score_empty() {
        assert_eq!(FileProvider::score_for("terminal", ""), 1.0);
    }

    #[test]
    fn nested_roots_are_collapsed() {
        let roots = dedupe_roots(vec![
            PathBuf::from("/home/user/Desktop"),
            PathBuf::from("/home/user/Documents"),
            PathBuf::from("/home/user"),
        ]);
        assert_eq!(roots, vec![PathBuf::from("/home/user")]);
    }

    #[test]
    fn overlapping_roots_do_not_duplicate_results() {
        let dir = std::env::temp_dir().join("spotlight-dedupe-test");
        let nested = dir.join("child");
        let _ = std::fs::create_dir_all(&nested);
        std::fs::write(nested.join("unique-file.txt"), b"x").unwrap();

        let provider = FileProvider::with_roots(vec![nested.clone(), dir.clone()]);
        let mut results = Vec::new();
        provider.search("unique", &mut results);
        let ids: std::collections::HashSet<_> = results.iter().map(|r| r.id.clone()).collect();
        assert_eq!(ids.len(), results.len());
        assert!(!results.is_empty());

        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn index_search_is_case_insensitive_and_prioritises_prefixes() {
        let dir = std::env::temp_dir().join("spotlight-index-test");
        let _ = std::fs::remove_dir_all(&dir);
        let _ = std::fs::create_dir_all(dir.join("Folder"));
        std::fs::write(dir.join("notes.md"), b"x").unwrap();
        std::fs::write(dir.join("my-notes.md"), b"x").unwrap();
        std::fs::write(dir.join("unrelated.txt"), b"x").unwrap();

        let provider = FileProvider::with_roots(vec![dir.clone()]);
        assert!(provider.is_ready());

        let mut results = Vec::new();
        provider.search("NOTES", &mut results);
        assert_eq!(results.len(), 2);
        assert_eq!(results[0].name, "notes.md");
        assert!(results.iter().all(|r| r.typ == ResultType::File));

        let mut folders = Vec::new();
        provider.search("folder", &mut folders);
        assert_eq!(folders.len(), 1);
        assert_eq!(folders[0].typ, ResultType::Folder);

        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn index_skips_heavy_build_directories() {
        let dir = std::env::temp_dir().join("spotlight-skip-test");
        let _ = std::fs::remove_dir_all(&dir);
        let _ = std::fs::create_dir_all(dir.join("target"));
        std::fs::write(dir.join("target").join("needle.txt"), b"x").unwrap();
        std::fs::write(dir.join("needle-visible.txt"), b"x").unwrap();

        let provider = FileProvider::with_roots(vec![dir.clone()]);
        let mut results = Vec::new();
        provider.search("needle", &mut results);
        assert_eq!(results.len(), 1);
        assert_eq!(results[0].name, "needle-visible.txt");

        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn shallow_folders_outrank_deep_files_with_same_prefix() {
        let dir = std::env::temp_dir().join("spotlight-depth-rank-test");
        let _ = std::fs::remove_dir_all(&dir);
        let deep = dir.join("Pictures").join("Part1").join("Show");
        std::fs::create_dir_all(&deep).unwrap();
        std::fs::create_dir_all(dir.join("Downloads")).unwrap();
        std::fs::write(deep.join("Downloaded_image.png"), b"x").unwrap();

        let provider = FileProvider::with_roots(vec![dir.clone()]);
        let mut results = Vec::new();
        provider.search("down", &mut results);
        assert_eq!(results.len(), 2);
        assert_eq!(results[0].name, "Downloads");
        assert_eq!(results[1].name, "Downloaded_image.png");

        let _ = std::fs::remove_dir_all(dir);
    }
}
