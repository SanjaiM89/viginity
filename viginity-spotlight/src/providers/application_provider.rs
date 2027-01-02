//! ApplicationProvider - faithful port of src/providers/ApplicationProvider.cpp
//!
//! The C++ app used a QFileSystemWatcher + 300 ms debounce so newly installed
//! applications appeared without a restart. This port does the same with
//! inotify, plus a cheap stale-check (directory mtimes) on every search as a
//! safety net: new/removed desktop files are picked up on the next keystroke
//! even if an event was missed. Icon-theme changes invalidate the icon index.

use std::path::PathBuf;
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Instant, SystemTime};

use crate::core::provider::SearchProvider;
use crate::core::search_result::{ResultType, SearchResult};

/// How many scored apps are materialised into SearchResults per query. The
/// engine displays at most 50, so cloning/allocating hundreds is wasted work.
const MAX_APP_RESULTS: usize = 64;
/// Minimum gap between stale checks performed on the search path.
const STALE_CHECK_INTERVAL: std::time::Duration = std::time::Duration::from_secs(1);
/// Debounce for filesystem events (mirrors the C++ 300 ms QTimer).
const WATCH_DEBOUNCE: std::time::Duration = std::time::Duration::from_millis(300);

#[derive(Debug, Clone, Default, serde::Serialize)]
pub struct AppEntry {
    pub id: String,
    pub name: String,
    pub generic_name: String,
    pub description: String,
    pub exec: String,
    pub icon: String,
    pub categories: Vec<String>,
    pub hidden: bool,
    pub no_display: bool,
    pub launch_count: i32,
    /// Precomputed lower-case fields. Matching a query must not allocate or
    /// lower-case the same app names on every keystroke.
    #[serde(skip)]
    pub name_lower: String,
    #[serde(skip)]
    pub generic_lower: String,
    #[serde(skip)]
    pub description_lower: String,
}

pub fn application_dirs() -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    let mut seen = std::collections::HashSet::new();
    let add =
        |p: PathBuf, dirs: &mut Vec<PathBuf>, seen: &mut std::collections::HashSet<PathBuf>| {
            if !p.as_os_str().is_empty() && !seen.contains(&p) {
                seen.insert(p.clone());
                dirs.push(p);
            }
        };
    if let Some(d) = dirs::data_dir() {
        add(d.join("applications"), &mut dirs, &mut seen);
    }
    let xdg = std::env::var("XDG_DATA_DIRS")
        .unwrap_or_else(|_| "/usr/local/share:/usr/share".to_string());
    for part in xdg.split(':') {
        if !part.is_empty() {
            add(
                PathBuf::from(part).join("applications"),
                &mut dirs,
                &mut seen,
            );
        }
    }
    if let Some(home) = dirs::home_dir() {
        add(
            home.join(".local/share/flatpak/exports/share/applications"),
            &mut dirs,
            &mut seen,
        );
    }
    add(
        PathBuf::from("/var/lib/flatpak/exports/share/applications"),
        &mut dirs,
        &mut seen,
    );
    add(
        PathBuf::from("/var/lib/snapd/desktop/applications"),
        &mut dirs,
        &mut seen,
    );
    dirs
}

struct Inner {
    apps: RwLock<Vec<AppEntry>>,
    signature: Mutex<Vec<(PathBuf, Option<SystemTime>)>>,
    last_check: Mutex<Instant>,
}

pub struct ApplicationProvider {
    inner: Arc<Inner>,
}

impl ApplicationProvider {
    pub fn new() -> Self {
        // The per-user applications dir may not exist yet; creating it (like
        // the C++ app) lets the watcher observe apps installed later.
        if let Some(dir) = dirs::data_dir() {
            let _ = std::fs::create_dir_all(dir.join("applications"));
        }
        let provider = Self {
            inner: Arc::new(Inner {
                apps: RwLock::new(Vec::new()),
                signature: Mutex::new(Vec::new()),
                last_check: Mutex::new(Instant::now() - STALE_CHECK_INTERVAL),
            }),
        };
        provider.refresh();
        provider.start_watcher();
        provider
    }

    pub fn empty() -> Self {
        Self {
            inner: Arc::new(Inner {
                apps: RwLock::new(Vec::new()),
                signature: Mutex::new(Vec::new()),
                last_check: Mutex::new(Instant::now()),
            }),
        }
    }

    pub fn refresh(&self) {
        let mut apps = Vec::new();
        let mut seen_ids = std::collections::HashSet::new();
        for dir in application_dirs() {
            if !dir.exists() || !dir.is_dir() {
                continue;
            }
            let entries = match std::fs::read_dir(&dir) {
                Ok(e) => e,
                Err(_) => continue,
            };
            for entry in entries.flatten() {
                let path = entry.path();
                if path.extension().and_then(|s| s.to_str()) != Some("desktop") {
                    continue;
                }
                if let Some(app) = Self::parse_desktop_file(&path) {
                    if app.hidden || app.no_display || app.exec.is_empty() || app.name.is_empty() {
                        continue;
                    }
                    // Prefer the first (user/XDG-ordered) entry for a given id.
                    if !seen_ids.insert(app.id.clone()) {
                        continue;
                    }
                    apps.push(app);
                }
            }
        }
        if let Ok(mut current) = self.inner.apps.write() {
            *current = apps;
        }
        if let Ok(mut signature) = self.inner.signature.lock() {
            *signature = dirs_signature();
        }
        if let Ok(mut last) = self.inner.last_check.lock() {
            *last = Instant::now();
        }
    }

    /// Cheap safety net on the search path: if any applications directory has
    /// changed since the last load, reload before answering. This makes a
    /// newly installed app visible on the next keystroke even when inotify
    /// missed the event (e.g. the directory was created after startup).
    fn refresh_if_stale(&self) {
        {
            let last = match self.inner.last_check.lock() {
                Ok(last) => *last,
                Err(_) => return,
            };
            if last.elapsed() < STALE_CHECK_INTERVAL {
                return;
            }
        }
        if let Ok(mut last) = self.inner.last_check.lock() {
            // Another thread may have refreshed while we waited for the lock.
            if last.elapsed() < STALE_CHECK_INTERVAL {
                return;
            }
            *last = Instant::now();
        }
        let current = dirs_signature();
        let stale = self
            .inner
            .signature
            .lock()
            .map(|stored| *stored != current)
            .unwrap_or(false);
        if stale {
            self.refresh();
        }
    }

    fn start_watcher(&self) {
        use std::sync::OnceLock;
        static STARTED: OnceLock<()> = OnceLock::new();
        STARTED.get_or_init(|| {
            let inner = Arc::clone(&self.inner);
            let _ = std::thread::Builder::new()
                .name("spotlight-app-watch".into())
                .spawn(move || watch_app_dirs(inner));
        });
    }

    pub fn apps(&self) -> Vec<AppEntry> {
        match self.inner.apps.read() {
            Ok(apps) => apps.clone(),
            Err(poisoned) => poisoned.into_inner().clone(),
        }
    }

    fn parse_desktop_file(path: &PathBuf) -> Option<AppEntry> {
        let content = std::fs::read_to_string(path).ok()?;
        let mut app = AppEntry::default();
        let mut in_desktop = false;
        for raw_line in content.lines() {
            let line = raw_line.trim();
            if line.starts_with('[') {
                in_desktop = line == "[Desktop Entry]";
                continue;
            }
            if !in_desktop || line.is_empty() || line.starts_with('#') {
                continue;
            }
            // A line without '=' must not abort parsing of the whole file;
            // real-world desktop files contain such lines.
            let Some(eq) = line.find('=') else { continue };
            let key = line[..eq].trim();
            // Ignore localized keys such as Name[en_US].
            if key.contains('[') {
                continue;
            }
            let val = line[eq + 1..].trim();
            match key {
                "Name" if app.name.is_empty() => app.name = val.to_string(),
                "GenericName" if app.generic_name.is_empty() => app.generic_name = val.to_string(),
                "Comment" if app.description.is_empty() => app.description = val.to_string(),
                "Exec" => app.exec = val.to_string(),
                "Icon" => app.icon = val.to_string(),
                "Categories" => {
                    app.categories = val
                        .split(';')
                        .map(|s| s.trim().to_string())
                        .filter(|s| !s.is_empty())
                        .collect()
                }
                "NoDisplay" => app.no_display = val.eq_ignore_ascii_case("true"),
                "Hidden" => app.hidden = val.eq_ignore_ascii_case("true"),
                "Type" if val != "Application" => app.hidden = true,
                _ => {}
            }
        }
        app.id = path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_string();
        app.name_lower = app.name.to_lowercase();
        app.generic_lower = app.generic_name.to_lowercase();
        app.description_lower = app.description.to_lowercase();
        if app.name.is_empty() {
            None
        } else {
            Some(app)
        }
    }

    fn score_for(&self, app: &AppEntry, q: &str) -> f64 {
        let name = lower_field(&app.name_lower, &app.name);
        let description = lower_field(&app.description_lower, &app.description);
        let generic = lower_field(&app.generic_lower, &app.generic_name);
        self.score_lower(
            app,
            name.as_ref(),
            description.as_ref(),
            generic.as_ref(),
            &q.to_lowercase(),
        )
    }

    /// Query time scoring path: every lower-case string is precomputed and the
    /// query is lowered only once per search.
    fn score_cached(&self, app: &AppEntry, q_lower: &str) -> f64 {
        if app.name_lower.is_empty() && !app.name.is_empty() {
            return self.score_for(app, q_lower);
        }
        self.score_lower(
            app,
            &app.name_lower,
            &app.description_lower,
            &app.generic_lower,
            q_lower,
        )
    }

    fn score_lower(
        &self,
        app: &AppEntry,
        name: &str,
        description: &str,
        generic: &str,
        q: &str,
    ) -> f64 {
        if q.is_empty() {
            return 1.0;
        }
        if name == q {
            return 100.0 + app.launch_count as f64;
        }
        if name.starts_with(q) {
            return 80.0 + app.launch_count as f64 * 0.5;
        }
        if name.contains(q) {
            return 60.0;
        }
        if description.contains(q) {
            return 40.0;
        }
        if generic.contains(q) {
            return 35.0;
        }
        // Subsequence (fuzzy) match over the lower-cased name. Compare chars
        // of q directly instead of indexing its bytes (non-ASCII queries).
        let mut q_chars = q.chars();
        let mut wanted = q_chars.next();
        for c in name.chars() {
            if wanted == Some(c) {
                wanted = q_chars.next();
            }
        }
        if wanted.is_none() && !name.is_empty() {
            return 20.0 + (q.len() as f64 / name.len() as f64) * 10.0;
        }
        0.0
    }
}

impl SearchProvider for ApplicationProvider {
    fn name(&self) -> &str {
        "Applications"
    }
    fn search(&self, query: &str, out: &mut Vec<SearchResult>) {
        self.refresh_if_stale();
        let q = query.to_lowercase();
        let apps = match self.inner.apps.read() {
            Ok(apps) => apps,
            Err(poisoned) => poisoned.into_inner(),
        };

        // Score by reference first; only materialise (clone) the top results.
        let mut scored: Vec<(f64, &AppEntry)> = Vec::new();
        for app in apps.iter() {
            let s = self.score_cached(app, &q);
            if query.is_empty() || s > 0.0 {
                scored.push((s, app));
            }
        }
        let by_score = |a: &(f64, &AppEntry), b: &(f64, &AppEntry)| {
            b.0.partial_cmp(&a.0)
                .unwrap_or(std::cmp::Ordering::Equal)
                .then_with(|| a.1.name_lower.cmp(&b.1.name_lower))
        };
        if scored.len() > MAX_APP_RESULTS {
            scored.select_nth_unstable_by(MAX_APP_RESULTS, by_score);
            scored.truncate(MAX_APP_RESULTS);
        }
        scored.sort_unstable_by(by_score);

        for (score, app) in scored {
            let description = if app.description.is_empty() {
                app.generic_name.clone()
            } else {
                app.description.clone()
            };
            let icon = if app.icon.is_empty() {
                app.id.clone()
            } else {
                app.icon.clone()
            };
            out.push(SearchResult {
                id: app.id.clone(),
                name: app.name.clone(),
                description,
                location: app.exec.clone(),
                typ: ResultType::Application,
                category: "Applications".to_string(),
                score,
                frequency: app.launch_count,
                last_used: None,
                icon_source: format!("image://spotlight/app:{}", icon),
                // Launching re-reads the .desktop Exec line (see launcher.rs);
                // serialising the whole entry per result per keystroke was
                // pure allocation waste.
                data: None,
            });
        }
    }
}

/// Snapshot of (dir, mtime) for every applications directory. Creating,
/// deleting or renaming a .desktop file updates its directory's mtime.
fn dirs_signature() -> Vec<(PathBuf, Option<SystemTime>)> {
    application_dirs()
        .into_iter()
        .map(|dir| {
            let mtime = std::fs::metadata(&dir).and_then(|m| m.modified()).ok();
            (dir, mtime)
        })
        .collect()
}

fn watch_app_dirs(inner: Arc<Inner>) {
    use inotify::{Inotify, WatchMask};

    let mut inotify = match Inotify::init() {
        Ok(inotify) => inotify,
        Err(error) => {
            tracing::warn!("app watcher: inotify unavailable: {error}");
            return;
        }
    };
    let mask = WatchMask::CREATE
        | WatchMask::MODIFY
        | WatchMask::DELETE
        | WatchMask::MOVED_FROM
        | WatchMask::MOVED_TO
        | WatchMask::CLOSE_WRITE
        | WatchMask::DELETE_SELF
        | WatchMask::MOVE_SELF;
    let mut watched = 0usize;
    for dir in application_dirs() {
        if dir.is_dir() && inotify.add_watch(&dir, mask).is_ok() {
            watched += 1;
        }
    }
    if watched == 0 {
        tracing::warn!("app watcher: no applications directories to watch");
        return;
    }
    tracing::info!("app watcher: watching {watched} applications directories");

    let mut buffer = [0u8; 8192];
    loop {
        let events = match inotify.read_events_blocking(&mut buffer) {
            Ok(events) => events,
            Err(error) => {
                tracing::warn!("app watcher: read failed: {error}");
                return;
            }
        };
        let mut relevant = false;
        for event in events {
            if let Some(name) = event.name {
                if name.to_string_lossy().ends_with(".desktop") {
                    relevant = true;
                }
            }
        }
        if !relevant {
            continue;
        }
        // Debounce bursts (installers touch many files at once), then reload.
        std::thread::sleep(WATCH_DEBOUNCE);
        let _ = inotify.read_events(&mut buffer);
        reload(&inner);
        tracing::info!("app watcher: applications index refreshed");
    }
}

fn reload(inner: &Arc<Inner>) {
    // Reuse ApplicationProvider::refresh by constructing a light wrapper view:
    // refresh only touches these fields, so drive it through a provider that
    // shares the same Inner.
    let provider = ApplicationProvider {
        inner: Arc::clone(inner),
    };
    provider.refresh();
    crate::ui::icons::invalidate_icon_index();
}

fn lower_field<'a>(cached: &'a str, source: &'a str) -> std::borrow::Cow<'a, str> {
    if cached.is_empty() {
        std::borrow::Cow::Owned(source.to_lowercase())
    } else {
        std::borrow::Cow::Borrowed(cached)
    }
}

impl Default for ApplicationProvider {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn empty_query_returns_one() {
        assert_eq!(
            ApplicationProvider::empty().score_for(&AppEntry::default(), ""),
            1.0
        );
    }
    #[test]
    fn exact_match_score() {
        let p = ApplicationProvider::empty();
        let app = AppEntry {
            name: "Terminal".into(),
            launch_count: 5,
            ..Default::default()
        };
        assert_eq!(p.score_for(&app, "terminal"), 105.0);
    }
    #[test]
    fn prefix_score() {
        let p = ApplicationProvider::empty();
        let app = AppEntry {
            name: "Terminal".into(),
            ..Default::default()
        };
        assert_eq!(p.score_for(&app, "term"), 80.0);
    }
    #[test]
    fn contains_score() {
        let p = ApplicationProvider::empty();
        let app = AppEntry {
            name: "Terminal".into(),
            ..Default::default()
        };
        assert_eq!(p.score_for(&app, "rmin"), 60.0);
    }
    #[test]
    fn fuzzy_score() {
        let p = ApplicationProvider::empty();
        let app = AppEntry {
            name: "Terminal".into(),
            ..Default::default()
        };
        assert!(p.score_for(&app, "trml") > 0.0);
    }
    #[test]
    fn application_dirs_dedup() {
        let dirs = application_dirs();
        let mut s = std::collections::HashSet::new();
        for d in dirs {
            assert!(s.insert(d.clone()));
        }
    }
    #[test]
    fn parse_ignores_lines_without_equals() {
        let dir = std::env::temp_dir().join("spotlight-parse-test");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let file = dir.join("sample.desktop");
        std::fs::write(
            &file,
            "[Desktop Entry]\nType=Application\nName=Sample App\nthis line has no equals sign\nExec=sample --flag\nIcon=sample-icon\n",
        )
        .unwrap();
        let app = ApplicationProvider::parse_desktop_file(&file).expect("parsed");
        assert_eq!(app.name, "Sample App");
        assert_eq!(app.exec, "sample --flag");
        assert_eq!(app.icon, "sample-icon");
        let _ = std::fs::remove_dir_all(dir);
    }
}
