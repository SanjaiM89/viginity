//! D-Bus service and client, mirroring the C++ `DBusService`.
//!
//! The service owns both well-known names:
//!   * `org.viginity.Spotlight` at `/Spotlight`
//!   * `org.viginity.Spotlite`  at `/Launcher`  (Super-key delegation)
//!
//! Interface methods only push commands to the GUI thread; all window state
//! stays on the GUI side to keep egui single-threaded.

use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::mpsc::Sender;

pub const SERVICE: &str = "org.viginity.Spotlight";
pub const PATH: &str = "/Spotlight";
pub const LAUNCHER_SERVICE: &str = "org.viginity.Spotlite";
pub const LAUNCHER_PATH: &str = "/Launcher";

/// Commands sent from D-Bus callbacks to the GUI event loop.
#[derive(Debug, Clone)]
pub enum UiCommand {
    Show,
    Hide,
    Toggle,
    /// Perform a search (used by the `PerformSearch` D-Bus method).
    Search(String),
}

/// One shared interface state: commands plus cached state for the getters.
#[derive(Clone)]
struct State {
    commands: Sender<UiCommand>,
    visible: std::sync::Arc<AtomicBool>,
    result_count: std::sync::Arc<AtomicUsize>,
    wake: std::sync::Arc<dyn Fn() + Send + Sync>,
}

impl State {
    fn send(&self, command: UiCommand) {
        if self.commands.send(command).is_ok() {
            // Wake the egui event loop even when the window is idle/hidden.
            (self.wake)();
        }
    }
}

struct SpotlightInterface {
    state: State,
}

#[zbus::interface(name = "org.viginity.Spotlight")]
impl SpotlightInterface {
    fn toggle_launcher(&self) {
        self.state.send(UiCommand::Toggle);
    }

    fn show_launcher(&self) {
        self.state.send(UiCommand::Show);
    }

    fn hide_launcher(&self) {
        self.state.send(UiCommand::Hide);
    }

    fn is_launcher_visible(&self) -> bool {
        self.state.visible.load(Ordering::Relaxed)
    }

    fn activate_search_input(&self) {
        self.state.send(UiCommand::Show);
    }

    fn ping(&self) -> String {
        "pong".to_string()
    }

    fn perform_search(&self, query: &str) {
        self.state.send(UiCommand::Search(query.to_string()));
    }

    fn get_result_count(&self) -> i32 {
        self.state.result_count.load(Ordering::Relaxed) as i32
    }

    fn toggle(&self) {
        self.state.send(UiCommand::Toggle);
    }

    fn show(&self) {
        self.state.send(UiCommand::Show);
    }

    fn hide(&self) {
        self.state.send(UiCommand::Hide);
    }

    // The C++ LauncherDBus exports lower-case slots via ExportAllSlots.
    #[zbus(name = "toggle")]
    fn toggle_lower(&self) {
        self.state.send(UiCommand::Toggle);
    }

    #[zbus(name = "show")]
    fn show_lower(&self) {
        self.state.send(UiCommand::Show);
    }

    #[zbus(name = "hide")]
    fn hide_lower(&self) {
        self.state.send(UiCommand::Hide);
    }
}

struct LauncherInterface {
    state: State,
}

#[zbus::interface(name = "org.viginity.Spotlite")]
impl LauncherInterface {
    #[zbus(name = "toggle")]
    fn toggle_lower(&self) {
        self.state.send(UiCommand::Toggle);
    }

    #[zbus(name = "show")]
    fn show_lower(&self) {
        self.state.send(UiCommand::Show);
    }

    #[zbus(name = "hide")]
    fn hide_lower(&self) {
        self.state.send(UiCommand::Hide);
    }
}

/// Register the service and block forever serving D-Bus requests.
pub fn serve(
    commands: Sender<UiCommand>,
    visible: std::sync::Arc<AtomicBool>,
    result_count: std::sync::Arc<AtomicUsize>,
    wake: std::sync::Arc<dyn Fn() + Send + Sync>,
) -> zbus::Result<()> {
    let state = State {
        commands,
        visible,
        result_count,
        wake,
    };

    zbus::block_on(async move {
        let connection = zbus::connection::Builder::session()?
            .name(SERVICE)?
            .serve_at(
                PATH,
                SpotlightInterface {
                    state: state.clone(),
                },
            )?
            .serve_at(LAUNCHER_PATH, LauncherInterface { state })?
            .build()
            .await?;

        // A connection owns only one primary name via the builder; request the
        // second (Super-key) name explicitly, just like the C++ app does.
        connection.request_name(LAUNCHER_SERVICE).await?;

        std::future::pending::<()>().await;
        Ok(())
    })
}

/// Check whether another instance already owns the well-known name.
pub fn is_running() -> bool {
    let connection = match zbus::blocking::Connection::session() {
        Ok(connection) => connection,
        Err(_) => return false,
    };
    let proxy = match zbus::blocking::fdo::DBusProxy::new(&connection) {
        Ok(proxy) => proxy,
        Err(_) => return false,
    };
    proxy
        .name_has_owner(SERVICE.try_into().expect("valid bus name"))
        .unwrap_or(false)
}

/// Ask the running instance to show its launcher, then exit.
pub fn request_show() -> zbus::Result<()> {
    let connection = zbus::blocking::Connection::session()?;
    connection.call_method(Some(SERVICE), PATH, Some(SERVICE), "ShowLauncher", &())?;
    Ok(())
}
