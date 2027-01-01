//! Window options for the island surface.

use gpui::{WindowBackgroundAppearance, WindowBounds, WindowDecorations, WindowKind, WindowOptions};

/// A transparent, borderless, non-focus-stealing overlay window that the
/// compositor places at top-centre above normal windows and keeps click-through
/// outside the active Dynamic Island region.
pub fn island_window_options(bounds: WindowBounds, display_id: Option<gpui::DisplayId>) -> WindowOptions {
    WindowOptions {
        window_bounds: Some(bounds),
        display_id,
        titlebar: None,
        window_background: WindowBackgroundAppearance::Transparent,
        focus: false,
        show: true,
        kind: WindowKind::PopUp,
        is_movable: false,
        is_resizable: false,
        is_minimizable: false,
        app_id: Some("viginity-dynamic-island".into()),
        window_min_size: None,
        window_decorations: Some(WindowDecorations::Client),
        tabbing_identifier: None,
        ..Default::default()
    }
}
