//! Application launch: threads, channels and the GPUI window.

use std::path::PathBuf;

use anyhow::Result;
use gpui::{
    App, Application, Bounds, WindowBounds, prelude::*, px, size,
};
use futures::StreamExt;
use futures::channel::mpsc;

use crate::backend::BackendCommand;
use crate::compositor::surface::island_window_options;
use crate::compositor::wayland::top_center;
use crate::config::settings::Settings;
use crate::media::mpris::MprisWatcher;
use crate::notifications::bridge;
use crate::notifications::dbus;
use crate::notifications::history::History;
use crate::ui::island::Island;

/// Launch the backend on a dedicated current-thread Tokio runtime, then hand
/// control to GPUI's platform event loop.
pub fn run(
    settings: Settings,
    history: History,
    settings_path: PathBuf,
    history_path: PathBuf,
    mode: String,
) -> Result<()> {
    let (events_tx, events_rx) = mpsc::channel(256);
    let (commands_tx, commands_rx) = mpsc::channel(64);
    let next_id = history.records().iter().map(|n| n.id).max().unwrap_or(0) + 1;
    let backend_mode = mode.clone();

    std::thread::Builder::new()
        .name("dynamic-island-backend".into())
        .spawn(move || {
            let runtime = match tokio::runtime::Builder::new_current_thread().enable_all().build() {
                Ok(rt) => rt,
                Err(e) => {
                    eprintln!("dynamic-island: backend runtime failed: {e}");
                    return;
                }
            };
            runtime.block_on(async move {
                let (backend_tx, backend_rx) = mpsc::channel::<BackendCommand>(64);
                let (media_tx, media_rx) = mpsc::channel::<crate::media::MediaCommand>(32);

                tokio::spawn(async move {
                    let mut commands = commands_rx;
                    while let Some(command) = commands.next().await {
                        match command {
                            BackendCommand::Media(c) => { let _ = media_tx.clone().try_send(c); }
                            other => { let _ = backend_tx.clone().try_send(other); }
                        }
                    }
                });

                let watcher = MprisWatcher::new(events_tx.clone(), media_rx);
                tokio::spawn(async move { let _ = watcher.run().await; });

                if backend_mode == "bridge" {
                    if let Err(e) = bridge::run_bridge(events_tx, backend_rx).await {
                        eprintln!("dynamic-island: compositor bridge disconnected: {e}");
                    }
                } else if let Err(e) = dbus::run_server(events_tx, backend_rx, next_id).await {
                    eprintln!("dynamic-island: notification server stopped: {e}");
                }
            });
        })?;

    let ui_settings = settings;
    let ui_history = history;
    let ui_settings_path = settings_path;
    let ui_history_path = history_path;
    let ui_commands = commands_tx;

    Application::new().run(move |cx: &mut App| {
        let island_size = size(
            px(Island::overlay_width(&ui_settings)),
            px(Island::overlay_height(&ui_settings)),
        );
        let bounds: Bounds<gpui::Pixels> = cx
            .displays()
            .first()
            .map(|display| top_center(display.bounds(), island_size, px(2.0)))
            .unwrap_or_else(|| Bounds { origin: gpui::point(px(0.0), px(2.0)), size: island_size });

        let commands = ui_commands.clone();
        let island = cx.new(|_cx| Island::new(
            ui_settings.clone(),
            ui_history.clone(),
            commands,
            ui_settings_path.clone(),
            ui_history_path.clone(),
        ));
        let handle = island.clone();
        island.update(cx, |island, cx| island.start_tasks(handle, events_rx, cx));

        cx.open_window(
            island_window_options(WindowBounds::Windowed(bounds), cx.displays().first().map(|d| d.id())),
            |_, _| island.clone(),
        )
        .expect("open the Dynamic Island window");

        // A notification must never take keyboard focus from the user.
        cx.activate(false);
    });

    Ok(())
}
