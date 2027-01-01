//! Tunable, frame-rate-independent animation constants for the launcher.

pub struct Motion;

impl Motion {
    pub const OPEN: f32 = 0.14;
    pub const CLOSE: f32 = 0.10;
    pub const HEIGHT: f32 = 0.15;
    pub const SELECTION: f32 = 0.09;
    pub const HOVER: f32 = 0.08;
    pub const ROW_ENTRY: f32 = 0.12;
    pub const ROW_STAGGER: f32 = 0.015;
    pub const ROW_STAGGER_LIMIT: usize = 6;
    pub const SLIDE: f32 = 10.0;
}

fn env_flag(name: &str) -> bool {
    std::env::var(name)
        .map(|value| value == "1" || value.eq_ignore_ascii_case("true"))
        .unwrap_or(false)
}

pub fn reduce_motion() -> bool {
    // Called for every animated row each frame; read the environment once.
    static FLAG: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    *FLAG.get_or_init(|| env_flag("LAUNCHER_REDUCE_MOTION"))
}

pub fn debug() -> bool {
    static FLAG: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    *FLAG.get_or_init(|| env_flag("LAUNCHER_DEBUG"))
}

pub fn duration(seconds: f32) -> f32 {
    if reduce_motion() {
        0.0
    } else {
        seconds
    }
}
