//! MPRIS media integration.

pub mod mpris;

use serde::{Deserialize, Serialize};

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct MediaState {
    pub service: String,
    pub identity: String,
    pub title: String,
    pub artist: String,
    pub album: String,
    pub art_url: String,
    pub playback_status: String,
    pub position_micros: i64,
    pub length_micros: i64,
    pub can_play: bool,
    pub can_pause: bool,
    pub can_next: bool,
    pub can_previous: bool,
}

impl MediaState {
    pub fn is_playing(&self) -> bool { self.playback_status == "Playing" }
    pub fn has_track(&self) -> bool { !self.title.is_empty() || !self.artist.is_empty() }

    pub fn progress(&self) -> f32 {
        if self.length_micros <= 0 { return 0.0; }
        (self.position_micros as f64 / self.length_micros as f64).clamp(0.0, 1.0) as f32
    }

    pub fn position_text(&self) -> String {
        format_time(self.position_micros / 1_000_000)
    }

    pub fn length_text(&self) -> String {
        format_time(self.length_micros / 1_000_000)
    }
}

pub fn format_time(seconds: i64) -> String {
    let seconds = seconds.max(0);
    format!("{:02}:{:02}", seconds / 60, seconds % 60)
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum MediaCommand {
    PlayPause,
    Next,
    Previous,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn formats_track_times() {
        assert_eq!(format_time(0), "00:00");
        assert_eq!(format_time(65), "01:05");
        assert_eq!(format_time(3600), "60:00");
    }

    #[test]
    fn progress_is_clamped() {
        let mut m = MediaState::default();
        assert_eq!(m.progress(), 0.0);
        m.length_micros = 1_000_000;
        m.position_micros = 2_000_000;
        assert_eq!(m.progress(), 1.0);
    }
}
