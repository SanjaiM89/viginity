//! Viginity Spotlight - Rust implementation.
//!
//! Startup mirrors the C++ `src/main.cpp`: if another instance already owns
//! `org.viginity.Spotlight`, ask it to show and exit. Otherwise start the
//! async search worker, register the D-Bus service and open the egui window.
//! Set `RSUT_HEADLESS=1` for a search-only terminal mode (used in CI).

use std::sync::atomic::{AtomicBool, AtomicU32, AtomicUsize, Ordering};
use std::sync::{mpsc, Arc, OnceLock};

use clap::Parser;
use raw_window_handle::{HasWindowHandle as _, RawWindowHandle};
use tracing::info;
use x11rb::connection::Connection;
use x11rb::protocol::xproto::{change_window_attributes, ChangeWindowAttributesAux};
use x11rb::wrapper::ConnectionExt as _;

use rsut::core::async_search::{self, SearchRequest, SearchResults};
use rsut::core::search_engine::SearchEngine;
use rsut::dbus::{self, UiCommand};
use rsut::providers::{ApplicationProvider, FileProvider, SettingsProvider};
use rsut::ui::layout::LauncherLayout as L;
use rsut::ui::SpotlightApp;
use rsut::Application;

#[derive(Parser)]
#[command(
    name = "viginity-spotlight",
    version,
    about = "Viginity Spotlight (Rust)"
)]
struct Args {
    #[arg(short, long, default_value = "")]
    query: String,

    #[arg(long, default_value = "680")]
    width: u32,

    #[arg(long, default_value = "80")]
    height: u32,

    #[arg(long, default_value = "/tmp")]
    base_path: String,

    /// Start with the window closed (for autostart / Super-key activation).
    #[arg(long)]
    hidden: bool,

    /// Ignore the running-instance check and skip D-Bus registration.
    /// Useful for previewing the UI while the C++ app is running.
    #[arg(long)]
    standalone: bool,
}

fn build_engine() -> Arc<SearchEngine> {
    let mut engine = SearchEngine::new();
    engine.register_provider(Box::new(ApplicationProvider::new()));
    engine.register_provider(Box::new(FileProvider::new()));
    engine.register_provider(Box::new(SettingsProvider::new()));
    Arc::new(engine)
}

fn headless(query: &str) {
    let mut app = Application::new();
    app.perform_search(query);
    info!("Headless mode: performed search for {:?}", query);
    info!("Results: {}", app.results_model.row_count());
    for result in app.results_model.results() {
        println!(
            "{} [{}] score={:.1}",
            result.name, result.category, result.score
        );
    }
}

fn main() -> eframe::Result<()> {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env().unwrap_or_else(|_| "info".into()),
        )
        .init();
    let args = Args::parse();
    info!("Viginity Spotlight Rust v{}", env!("CARGO_PKG_VERSION"));

    // Single-instance behaviour: forward to the already-running GUI.
    if !args.standalone && dbus::is_running() {
        info!("Existing instance detected; requesting ShowLauncher");
        if let Err(error) = dbus::request_show() {
            tracing::warn!("Could not reach existing instance: {error}");
        }
        return Ok(());
    }

    Application::ensure_autostart_entry();

    if std::env::var("RSUT_HEADLESS").is_ok() {
        headless(&args.query);
        let _ = args.base_path;
        return Ok(());
    }

    let engine = build_engine();
    let (search_tx, search_rx) = tokio::sync::mpsc::unbounded_channel::<SearchRequest>();
    let (results_tx, results_rx) = mpsc::channel::<SearchResults>();
    let (ui_tx, ui_rx) = mpsc::channel::<UiCommand>();

    let visible = Arc::new(AtomicBool::new(!args.hidden));
    let result_count = Arc::new(AtomicUsize::new(0));

    // The eframe context is created by `run_native`. Workers hold a slot and
    // request repaints whenever they deliver work, so the UI reacts even when
    // the window is idle or hidden.
    let repaint: Arc<OnceLock<egui::Context>> = Arc::new(OnceLock::new());
    let wake_search = Arc::clone(&repaint);
    let wake: Arc<dyn Fn() + Send + Sync> = Arc::new(move || {
        if let Some(ctx) = wake_search.get() {
            ctx.request_repaint();
        }
    });

    // Async search worker: debounced, cancellable, runs providers off-thread.
    let worker_engine = Arc::clone(&engine);
    let wake_worker = Arc::clone(&wake);
    std::thread::Builder::new()
        .name("spotlight-search".into())
        .spawn(move || {
            let runtime = tokio::runtime::Builder::new_multi_thread()
                .worker_threads(2)
                .enable_time()
                .build()
                .expect("failed to build search runtime");
            runtime.block_on(async_search::run(
                worker_engine,
                search_rx,
                results_tx,
                wake_worker,
            ));
        })
        .expect("failed to spawn search worker");

    // D-Bus service on its own thread (zbus drives its own executor).
    if !args.standalone {
        let dbus_commands = ui_tx.clone();
        let dbus_visible = Arc::clone(&visible);
        let dbus_count = Arc::clone(&result_count);
        let wake_dbus = Arc::clone(&wake);
        std::thread::Builder::new()
            .name("spotlight-dbus".into())
            .spawn(move || {
                if let Err(error) = dbus::serve(dbus_commands, dbus_visible, dbus_count, wake_dbus)
                {
                    tracing::warn!("D-Bus service unavailable: {error}");
                }
            })
            .expect("failed to spawn D-Bus worker");
    }

    // On this Wayland stack the app cannot set its own x/y. Default to the
    // X11/XWayland path so the full window is re-centered on every size change.
    let orig_wayland = std::env::var("WAYLAND_DISPLAY").ok();
    rsut::core::launcher::set_wayland_display(orig_wayland);

    let center_mode = std::env::var("LAUNCHER_CENTER").unwrap_or_else(|_| "x11".to_string());
    if center_mode == "x11" {
        // winit picks X11 when WAYLAND_DISPLAY is absent; XWayland lets us set
        // the window position atomically on every resize.
        std::env::remove_var("WAYLAND_DISPLAY");
    }
    tracing::info!("LAUNCHER_CENTER={center_mode}");

    let override_redirect = std::env::var("LAUNCHER_OVERRIDE_REDIRECT")
        .map(|value| value == "1" || value.eq_ignore_ascii_case("true"))
        .unwrap_or(false);
    if override_redirect {
        tracing::info!("LAUNCHER_OVERRIDE_REDIRECT=1");
    }

    let window_id = Arc::new(AtomicU32::new(0));
    let win_for_app = Arc::clone(&window_id);

    let app = SpotlightApp::new(
        args.query.clone(),
        ui_rx,
        results_rx,
        search_tx.clone(),
        Arc::clone(&visible),
        Arc::clone(&result_count),
        win_for_app,
        center_mode == "x11",
        0.0,
        !args.hidden,
    );

    let initial_height = L::COLLAPSED_HEIGHT;
    let initial_mon = rsut::ui::monitor::detect_active_monitor(1.25);
    let initial_pos = [
        initial_mon.x + (initial_mon.width - L::WIDTH) / 2.0,
        initial_mon.y + (initial_mon.height - initial_height) / 2.0,
    ];

    let options = eframe::NativeOptions {
        // Glow/OpenGL, not wgpu: on this XWayland+Vulkan stack the wgpu
        // surface has no alpha compositing, so transparent window margins
        // render as uninitialised black/noise (visible in Alt+Tab previews).
        renderer: eframe::Renderer::Glow,
        multisampling: 0,
        viewport: egui::ViewportBuilder::default()
            .with_app_id("viginity-spotlight")
            .with_title("Viginity Spotlight")
            .with_inner_size([L::WIDTH, initial_height])
            .with_position(initial_pos)
            .with_decorations(false)
            .with_transparent(true)
            .with_always_on_top(),
        ..Default::default()
    };

    let context_slot = Arc::clone(&repaint);
    let win_for_setup = Arc::clone(&window_id);
    eframe::run_native(
        "Viginity Spotlight",
        options,
        Box::new(move |cc| {
            let _ = context_slot.set(cc.egui_ctx.clone());
            if let Ok(handle) = cc.window_handle() {
                let x11_win: Option<u32> = match handle.as_raw() {
                    RawWindowHandle::Xlib(native) => Some(native.window as u32),
                    RawWindowHandle::Xcb(native) => Some(native.window.get()),
                    _ => None,
                };
                if let Some(window) = x11_win {
                    win_for_setup.store(window, Ordering::Relaxed);
                    if let Ok((connection, screen_num)) = x11rb::connect(None) {
                        use x11rb::protocol::xproto::ConnectionExt as _;
                        if override_redirect {
                            let _ = change_window_attributes(
                                &connection,
                                window,
                                &ChangeWindowAttributesAux::new().override_redirect(Some(1)),
                            );
                            tracing::info!("override redirect set on window 0x{window:x}");
                        } else {
                            // Setup managed popup atoms
                            let setup = connection.setup();
                            let root = setup.roots.get(screen_num).map(|r| r.root).unwrap_or(0);
                            if let Ok(type_cookie) =
                                connection.intern_atom(false, b"_NET_WM_WINDOW_TYPE")
                            {
                                if let Ok(util_cookie) =
                                    connection.intern_atom(false, b"_NET_WM_WINDOW_TYPE_UTILITY")
                                {
                                    if let (Ok(type_atom), Ok(util_atom)) =
                                        (type_cookie.reply(), util_cookie.reply())
                                    {
                                        let _ = connection.change_property32(
                                            x11rb::protocol::xproto::PropMode::REPLACE,
                                            window,
                                            type_atom.atom,
                                            x11rb::protocol::xproto::AtomEnum::ATOM,
                                            &[util_atom.atom],
                                        );
                                    }
                                }
                            }
                            if let Ok(state_cookie) =
                                connection.intern_atom(false, b"_NET_WM_STATE")
                            {
                                if let (Ok(above_cookie), Ok(ontop_cookie)) = (
                                    connection.intern_atom(false, b"_NET_WM_STATE_ABOVE"),
                                    connection.intern_atom(false, b"_NET_WM_STATE_STAYS_ON_TOP"),
                                ) {
                                    if let (Ok(state_atom), Ok(above_atom), Ok(ontop_atom)) = (
                                        state_cookie.reply(),
                                        above_cookie.reply(),
                                        ontop_cookie.reply(),
                                    ) {
                                        let _ = connection.change_property32(
                                            x11rb::protocol::xproto::PropMode::REPLACE,
                                            window,
                                            state_atom.atom,
                                            x11rb::protocol::xproto::AtomEnum::ATOM,
                                            &[above_atom.atom, ontop_atom.atom],
                                        );
                                    }
                                }
                            }
                            if let Ok(motif_cookie) =
                                connection.intern_atom(false, b"_MOTIF_WM_HINTS")
                            {
                                if let Ok(motif_atom) = motif_cookie.reply() {
                                    let _ = connection.change_property32(
                                        x11rb::protocol::xproto::PropMode::REPLACE,
                                        window,
                                        motif_atom.atom,
                                        motif_atom.atom,
                                        &[2, 0, 0, 0, 0],
                                    );
                                }
                            }
                            let _ = root;
                        }
                        let _ = connection.flush();
                    }
                }
            }
            Ok(Box::new(app) as Box<dyn eframe::App>)
        }),
    )
}
