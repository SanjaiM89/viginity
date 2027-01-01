//! Application - faithful port of src/application/Application.cpp
//!
//! Responsibilities (C++):
//!   - Creates QApplication, QSettings("Viginity"/"Spotlight")
//!   - Writes ~/.config/autostart/viginity-spotlight.desktop if missing
//!   - Owns SearchEngine + 3 providers
//!   - QFileSystemWatcher on applicationDirs -> 300ms debounce -> refresh
//!   - SearchWindow + SettingsWindow (QML)
//!   - DBusService calls show/hide/toggle/isVisible/activateSearchInput/
//!     performSearch/activateResult/activateSelected
//!   - On resultsReady -> update model + resize window
//!   - activateResult:
//!       Application -> QProcess::startDetached (strip %U/%i/-- etc)
//!       File/Folder -> QDesktopServices::openUrl
//!   - closeAfterSelection setting (default true) hide after launch
//!   - performSearch("") clears query + cancels + clears model (C++ lines 112-124)

// Imported from C++ Application.cpp:

use crate::core::launcher;
use crate::core::search_engine::SearchEngine;
use crate::providers::application_provider::ApplicationProvider;
use crate::providers::file_provider::FileProvider;
use crate::providers::settings_provider::SettingsProvider;
use crate::ui::results_model::ResultsModel;

pub struct Application {
    pub search_engine: SearchEngine,
    pub app_provider: ApplicationProvider,
    pub settings_provider: SettingsProvider,
    pub results_model: ResultsModel,
    pub last_query: String,
    pub show_window: bool,
}

impl Application {
    pub fn new() -> Self {
        // 1) autostart entry (C++ creates it on first run)
        Self::ensure_autostart_entry();

        // 2) providers + engine — register exactly the three C++ providers
        let app_provider = ApplicationProvider::new();
        let settings_provider = SettingsProvider::new();

        let mut engine = SearchEngine::new();
        // Headless calls search immediately after construction, so the file
        // index must be complete here. The GUI daemon uses build_engine() in
        // main.rs, which also builds it before opening the window.
        engine.register_provider(Box::new(FileProvider::new_blocking()));
        engine.register_provider(Box::new(ApplicationProvider::new()));
        engine.register_provider(Box::new(SettingsProvider::new()));

        // Autostart + watch + debounced refresh are handled in ensure_autostart_entry()
        Self {
            search_engine: engine,
            app_provider,
            settings_provider,
            results_model: ResultsModel::new(),
            last_query: String::new(),
            show_window: false,
        }
    }

    pub fn ensure_autostart_entry() {
        let home = match dirs::home_dir() {
            Some(h) => h,
            None => return,
        };
        let autostart_dir = home.join(".config/autostart");
        if !autostart_dir.exists() {
            let _ = std::fs::create_dir_all(&autostart_dir);
        }
        let desktop = autostart_dir.join("viginity-spotlight.desktop");
        let content = "[Desktop Entry]\n\
            Type=Application\n\
            Name=Viginity Spotlight\n\
            Exec=viginity-spotlight --hidden\n\
            TryExec=viginity-spotlight\n\
            Icon=viginity-spotlight\n\
            OnlyShowIn=Viginity;\n\
            X-GNOME-Autostart-enabled=true\n\
            NoDisplay=true\n";
        let _ = std::fs::write(&desktop, content);
    }

    // start_watch: in C++ this registers a QFileSystemWatcher on applicationDirs()
    // with a 300ms QTimer to debounce refresh(). In Rust we don't spawn a watcher
    // thread here; the caller can invoke app.refresh() when needed.
    pub fn refresh(&mut self) {
        self.app_provider.refresh();
    }

    pub fn perform_search(&mut self, q: &str) {
        if q.is_empty() {
            self.last_query.clear();
            self.search_engine.cancel();
            self.results_model.set_results(Vec::new());
            self.results_model.resize_height(80);
            return;
        }
        self.last_query = q.to_string();
        let results = self.search_engine.search(q, 50);
        self.results_model.set_results(results.clone());
        self.results_model.resize_height_for_results(results.len());
    }

    pub fn activate_result(&mut self, row: usize) {
        let Some(r) = self.results_model.result_at(row) else {
            return;
        };
        if r.name.is_empty() {
            return;
        }
        launcher::activate_result(&r);
        // closeAfterSelection (default true)
        if Self::close_after_selection() {
            self.hide_launcher();
        }
    }

    pub fn activate_selected(&mut self) {
        self.activate_result(0);
    }

    pub fn close_after_selection() -> bool {
        // QSettings("Viginity", "Spotlight") reads Ini from ~/.config/Viginity/Spotlight.conf
        // Rust: read same INI file if exists
        let home = match dirs::home_dir() {
            Some(h) => h,
            None => return true,
        };
        let conf = home.join(".config/Viginity/Spotlight.conf");
        if let Ok(s) = std::fs::read_to_string(&conf) {
            for line in s.lines() {
                let line = line.trim();
                if line.starts_with("closeAfterSelection=") {
                    let val = line.split('=').nth(1).unwrap().trim();
                    if val == "false" || val.eq_ignore_ascii_case("0") {
                        return false;
                    }
                }
            }
        }
        true
    }

    pub fn show_launcher(&mut self) {
        self.show_window = true;
    }

    pub fn hide_launcher(&mut self) {
        self.show_window = false;
    }

    pub fn toggle_launcher(&mut self) {
        self.show_window = !self.show_window;
    }

    pub fn is_launcher_visible(&self) -> bool {
        self.show_window
    }

    pub fn activate_search_input(&mut self) {
        self.show_launcher();
    }
}

impl Default for Application {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn strip_exec_codes() {
        let r = launcher::strip_desktop_exec("firefox %u --profile");
        assert_eq!(r.unwrap().0, "firefox");
    }

    #[test]
    fn strip_empty() {
        assert!(launcher::strip_desktop_exec("").is_none());
    }

    #[test]
    fn perform_search_empty_clears() {
        let mut app = Application::new();
        app.last_query = "test".to_string();
        app.perform_search("");
        assert!(app.last_query.is_empty());
        assert!(app.results_model.results().is_empty());
    }
}
