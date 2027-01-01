//! MPRIS media integration.

pub mod mpris;

use serde::{Deserialize, Serialize};

use crate::notifications::notification::now_ms;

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
    /// When `position_micros` was sampled, for local progress interpolation.
    #[serde(default)]
    pub sampled_at_ms: i64,
    pub length_micros: i64,
    pub can_play: bool,
    pub can_pause: bool,
    pub can_next: bool,
    pub can_previous: bool,
}

impl MediaState {
    pub fn is_playing(&self) -> bool { self.playback_status == "Playing" }
    pub fn has_track(&self) -> bool { !self.title.is_empty() || !self.artist.is_empty() }

    /// Whether the change is worth surfacing; playback position alone is not.
    pub fn differs_meaningfully(&self, other: &Self) -> bool {
        self.service != other.service
            || self.identity != other.identity
            || self.title != other.title
            || self.artist != other.artist
            || self.album != other.album
            || self.art_url != other.art_url
            || self.playback_status != other.playback_status
            || self.length_micros != other.length_micros
            || self.can_play != other.can_play
            || self.can_pause != other.can_pause
            || self.can_next != other.can_next
            || self.can_previous != other.can_previous
    }

    pub fn effective_position_micros(&self) -> i64 {
        let elapsed = if self.is_playing() && self.sampled_at_ms > 0 {
            (now_ms() - self.sampled_at_ms).max(0).saturating_mul(1000)
        } else {
            0
        };
        let position = self.position_micros.saturating_add(elapsed).max(0);
        if self.length_micros > 0 { position.min(self.length_micros) } else { position }
    }

    pub fn progress(&self) -> f32 {
        if self.length_micros <= 0 { return 0.0; }
        (self.effective_position_micros() as f64 / self.length_micros as f64).clamp(0.0, 1.0) as f32
    }

    pub fn position_text(&self) -> String {
        format_time(self.effective_position_micros() / 1_000_000)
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

    #[test]
    fn position_only_updates_are_not_meaningful() {
        let mut a = MediaState::default();
        a.title = "Track".into();
        a.position_micros = 1_000_000;
        a.sampled_at_ms = 10;
        let mut b = a.clone();
        b.position_micros = 1_500_000;
        b.sampled_at_ms = 20;
        assert!(!a.differs_meaningfully(&b));
        b.title = "Next".into();
        assert!(a.differs_meaningfully(&b));
    }

    #[test]
    fn effective_position_advances_while_playing() {
        let mut m = MediaState::default();
        m.playback_status = "Playing".into();
        m.length_micros = 300_000_000;
        m.position_micros = 1_000_000;
        m.sampled_at_ms = now_ms() - 2_000;
        let position = m.effective_position_micros();
        assert!(position >= 2_900_000 && position <= 3_500_000, "position was {position}");
        m.playback_status = "Paused".into();
        assert_eq!(m.effective_position_micros(), 1_000_000);
    }
}
