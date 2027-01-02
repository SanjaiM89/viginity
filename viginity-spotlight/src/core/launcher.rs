//! Launcher integration: activate a search result the way the C++ app does.
//!
//! - Applications: parse the desktop-file `Exec` line or launch via `gio launch`,
//!   starting detached.
//! - Files/folders: hand the path to `xdg-open`.
//! - Settings: open `viginity-settings`.

use std::path::PathBuf;
use std::sync::OnceLock;

use crate::core::search_result::{ResultType, SearchResult};

static ORIGINAL_WAYLAND_DISPLAY: OnceLock<Option<String>> = OnceLock::new();

pub fn set_wayland_display(val: Option<String>) {
    let _ = ORIGINAL_WAYLAND_DISPLAY.set(val);
}

pub fn get_wayland_display() -> Option<String> {
    ORIGINAL_WAYLAND_DISPLAY
        .get()
        .and_then(|opt| opt.as_ref())
        .cloned()
}

/// Spawn a child detached: new session (setsid) and no waiter thread.
/// Previously every launch parked a thread in `child.wait()` for the whole
/// lifetime of the launched app (browser/editor = blocked thread forever).
/// SIGCHLD is set to SIG_IGN once so the kernel auto-reaps children.
fn spawn_detached(mut cmd: std::process::Command) -> bool {
    use std::os::unix::process::CommandExt;
    use std::sync::Once;
    static REAP: Once = Once::new();
    REAP.call_once(|| {
        // SAFETY: signal() with SIG_IGN (1) for SIGCHLD (17) on Linux.
        unsafe {
            signal(17, 1);
        }
    });
    // SAFETY: pre_exec closure only calls setsid() (async-signal-safe).
    unsafe {
        cmd.pre_exec(|| {
            if setsid() == -1 {
                Err(std::io::Error::last_os_error())
            } else {
                Ok(())
            }
        });
    }
    cmd.spawn().is_ok()
}

extern "C" {
    fn setsid() -> i32;
    fn signal(signum: i32, handler: usize) -> usize;
}

fn setup_child_env(cmd: &mut std::process::Command) {
    cmd.stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .current_dir(dirs::home_dir().unwrap_or_else(|| PathBuf::from("/")));

    if let Some(w) = get_wayland_display() {
        cmd.env("WAYLAND_DISPLAY", w);
    } else if let Ok(w) = std::env::var("WAYLAND_DISPLAY") {
        cmd.env("WAYLAND_DISPLAY", w);
    } else {
        cmd.env("WAYLAND_DISPLAY", "viginity-0");
    }
    if let Ok(d) = std::env::var("DISPLAY") {
        cmd.env("DISPLAY", d);
    } else {
        cmd.env("DISPLAY", ":1");
    }
}

fn get_desktop_exec(path: &std::path::Path) -> Option<String> {
    let content = std::fs::read_to_string(path).ok()?;
    let mut in_desktop = false;
    for line in content.lines() {
        let line = line.trim();
        if line.starts_with('[') {
            in_desktop = line == "[Desktop Entry]";
            continue;
        }
        if in_desktop && line.starts_with("Exec=") {
            return Some(line["Exec=".len()..].trim().to_string());
        }
    }
    None
}

/// Attempt to activate `result`. Returns `true` when something was launched.
pub fn activate_result(result: &SearchResult) -> bool {
    eprintln!(
        "activate_result: name='{}' typ={:?} location='{}' id='{}'",
        result.name, result.typ, result.location, result.id
    );
    match result.typ {
        ResultType::Application => {
            // 1. Direct spawn from Exec command line (matching reference C++ behavior)
            let exec_str = if let Some(desktop_path) = find_desktop_file(&result.id) {
                get_desktop_exec(&desktop_path).unwrap_or_else(|| result.location.clone())
            } else {
                result.location.clone()
            };

            if let Some((program, args)) = strip_desktop_exec(&exec_str) {
                let mut cmd = std::process::Command::new(&program);
                cmd.args(&args);
                setup_child_env(&mut cmd);
                if spawn_detached(cmd) {
                    return true;
                }
            }

            // 2. Try launching via gio launch with the desktop file if found
            if let Some(desktop_path) = find_desktop_file(&result.id) {
                let mut cmd = std::process::Command::new("gio");
                cmd.args(["launch", desktop_path.to_str().unwrap_or_default()]);
                setup_child_env(&mut cmd);
                if spawn_detached(cmd) {
                    return true;
                }
            }

            // 3. Fallback: try launching directly via shell
            if !exec_str.is_empty() {
                let mut cmd = std::process::Command::new("sh");
                cmd.args(["-c", &exec_str]);
                setup_child_env(&mut cmd);
                if spawn_detached(cmd) {
                    return true;
                }
            }
            false
        }
        ResultType::Setting => {
            let panel = result.data.as_deref().unwrap_or("");
            let bin = if std::path::Path::new("/usr/local/bin/viginity-settings").exists() {
                "/usr/local/bin/viginity-settings"
            } else {
                "viginity-settings"
            };
            let mut cmd = std::process::Command::new(bin);
            if !panel.is_empty() {
                cmd.args(["-p", panel]);
            }
            setup_child_env(&mut cmd);
            if spawn_detached(cmd) {
                return true;
            }
            false
        }
        ResultType::File | ResultType::Folder => {
            let path = std::path::Path::new(&result.location);
            let is_dir = result.typ == ResultType::Folder || path.is_dir();

            let mut cmd = std::process::Command::new("xdg-open");
            cmd.arg(&result.location);
            setup_child_env(&mut cmd);
            if spawn_detached(cmd) {
                return true;
            }

            let mut cmd = std::process::Command::new("gio");
            cmd.args(["open", &result.location]);
            setup_child_env(&mut cmd);
            if spawn_detached(cmd) {
                return true;
            }

            if is_dir {
                let mut cmd = std::process::Command::new("viginity-filemanager");
                cmd.arg(&result.location);
                setup_child_env(&mut cmd);
                if spawn_detached(cmd) {
                    return true;
                }
            }
            false
        }
        _ => false,
    }
}

/// Open the containing folder for a search result and highlight it if supported.
pub fn open_file_location(result: &SearchResult) -> bool {
    let target_path: Option<PathBuf> = match result.typ {
        ResultType::Application => find_desktop_file(&result.id).or_else(|| {
            if let Some((prog, _)) = strip_desktop_exec(&result.location) {
                let p = PathBuf::from(&prog);
                if p.is_absolute() && p.exists() {
                    Some(p)
                } else {
                    None
                }
            } else {
                None
            }
        }),
        ResultType::File | ResultType::Folder => {
            let p = PathBuf::from(&result.location);
            if p.exists() {
                Some(p)
            } else {
                None
            }
        }
        _ => None,
    };

    let Some(path) = target_path else {
        return false;
    };

    let folder_to_open = if path.is_dir() {
        path.clone()
    } else {
        path.parent().map(|p| p.to_path_buf()).unwrap_or(path)
    };

    let mut cmd = std::process::Command::new("xdg-open");
    cmd.arg(&folder_to_open);
    setup_child_env(&mut cmd);
    if spawn_detached(cmd) {
        return true;
    }

    let mut cmd = std::process::Command::new("viginity-filemanager");
    cmd.arg(&folder_to_open);
    setup_child_env(&mut cmd);
    if spawn_detached(cmd) {
        return true;
    }
    false
}

/// Find the .desktop file path corresponding to an application ID.
pub fn find_desktop_file(id: &str) -> Option<PathBuf> {
    let p = std::path::Path::new(id);
    if p.is_absolute() && p.exists() {
        return Some(p.to_path_buf());
    }
    let trimmed = id.strip_suffix(".desktop").unwrap_or(id);
    for dir in crate::providers::application_provider::application_dirs() {
        let candidate1 = dir.join(format!("{}.desktop", trimmed));
        if candidate1.exists() {
            return Some(candidate1);
        }
        let candidate2 = dir.join(id);
        if candidate2.exists() {
            return Some(candidate2);
        }
    }
    None
}

/// Strip the field codes used in desktop entries (`%U`, `%f`, `@@`, `--`, ...).
pub fn strip_desktop_exec(exec: &str) -> Option<(String, Vec<String>)> {
    let parts = shlex::split(exec)?;
    let cleaned: Vec<String> = parts
        .into_iter()
        .filter(|token| {
            token != "--"
                && token != "%U"
                && token != "%u"
                && token != "%F"
                && token != "%f"
                && token != "%i"
                && token != "%c"
                && token != "%k"
                && !token.starts_with("@@")
        })
        .collect();

    if cleaned.is_empty() {
        None
    } else {
        let mut iter = cleaned.into_iter();
        let program = iter.next().unwrap();
        Some((program, iter.collect()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn strips_field_codes() {
        let (program, args) = strip_desktop_exec("firefox %u --new-window").unwrap();
        assert_eq!(program, "firefox");
        assert_eq!(args, vec!["--new-window"]);
    }

    #[test]
    fn handles_quotes() {
        let (program, args) = strip_desktop_exec("'/usr/bin/my app' --flag \"two words\"").unwrap();
        assert_eq!(program, "/usr/bin/my app");
        assert_eq!(args, vec!["--flag", "two words"]);
    }

    #[test]
    fn rejects_empty() {
        assert!(strip_desktop_exec("").is_none());
        assert!(strip_desktop_exec("%U").is_none());
    }
}
