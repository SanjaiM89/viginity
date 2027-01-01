//! Tunable launcher geometry. All sizes are egui logical points.

pub struct LauncherLayout;

impl LauncherLayout {
    pub const WIDTH: f32 = 680.0;
    /// Height of each result row inside the selector Frame (matching Viginity 44px pitch).
    pub const ROW_HEIGHT: f32 = 42.0;
    /// Total row pitch including spacing between rows.
    pub const ROW_PITCH: f32 = 48.0;
    pub const ICON: f32 = 32.0;
    pub const SEARCH_BAR_HEIGHT: f32 = 56.0;
    pub const COLLAPSED_HEIGHT: f32 = 80.0;
    /// Fallback max height when monitor geometry is not available.
    pub const DEFAULT_MAX_HEIGHT: f32 = 520.0;
    /// Center compensation. Window is placed at the true screen center.
    pub const CENTER_Y_COMPENSATION: f32 = 0.0;
}
