//! Timeout bookkeeping for active notifications.

use std::collections::HashMap;

use super::notification::{now_ms, Notification};
use crate::config::settings::Settings;

/// Tracks when each visible notification should collapse. No polling occurs
/// while there are no active banners.
#[derive(Debug, Default)]
pub struct NotificationManager {
    deadlines: HashMap<u32, i64>,
    paused: bool,
}

impl NotificationManager {
    pub fn new() -> Self { Self::default() }

    pub fn set_paused(&mut self, paused: bool) { self.paused = paused; }
    pub fn is_paused(&self) -> bool { self.paused }
    pub fn contains(&self, id: u32) -> bool { self.deadlines.contains_key(&id) }
    pub fn len(&self) -> usize { self.deadlines.len() }
    pub fn is_empty(&self) -> bool { self.deadlines.is_empty() }

    pub fn track(&mut self, notification: &Notification, settings: &Settings) {
        let mut timeout = notification.timeout_ms(
            settings.banner_timeout_ms as i64,
            settings.minimum_timeout_ms as i64,
        );
        if timeout > 0 && settings.banner_timeout_ms > 0 {
            timeout = timeout.min(settings.banner_timeout_ms as i64);
        }
        if timeout == 0 {
            self.deadlines.remove(&notification.id);
        } else {
            self.deadlines.insert(notification.id, now_ms() + timeout);
        }
    }

    pub fn retrack(&mut self, notification: &Notification, settings: &Settings) {
        self.track(notification, settings);
    }

    pub fn untrack(&mut self, id: u32) {
        self.deadlines.remove(&id);
    }

    /// Keep deadlines only for the given ids.
    pub fn deadlines_retain(&mut self, ids: &[u32]) {
        self.deadlines.retain(|id, _| ids.contains(id));
    }

    pub fn clear(&mut self) {
        self.deadlines.clear();
    }

    /// Notifications whose timeout elapsed; they are returned oldest first.
    pub fn due(&self, now: i64) -> Vec<u32> {
        if self.paused {
            return Vec::new();
        }
        let mut due: Vec<u32> = self.deadlines.iter()
            .filter(|(_, deadline)| **deadline <= now)
            .map(|(id, _)| *id)
            .collect();
        due.sort_unstable();
        due
    }

    /// Milliseconds until the next deadline, if any.
    pub fn next_deadline(&self, now: i64) -> Option<i64> {
        if self.paused {
            return None;
        }
        self.deadlines.values().copied().min().map(|deadline| (deadline - now).max(0))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tracks_and_expires() {
        let mut m = NotificationManager::new();
        let settings = Settings::default();
        let mut n = Notification::new(1);
        n.timeout = 3000;
        m.track(&n, &settings);
        assert_eq!(m.len(), 1);
        assert!(m.due(now_ms() - 1).is_empty());
        assert_eq!(m.due(now_ms() + 4000), vec![1]);
        m.untrack(1);
        assert!(m.is_empty());
    }

    #[test]
    fn critical_notifications_are_never_tracked() {
        let mut m = NotificationManager::new();
        let mut n = Notification::new(1);
        n.urgency = 2;
        m.track(&n, &Settings::default());
        assert!(m.is_empty());
    }

    #[test]
    fn hover_pauses_the_countdown() {
        let mut m = NotificationManager::new();
        let mut n = Notification::new(1);
        n.timeout = 3000;
        m.track(&n, &Settings::default());
        m.set_paused(true);
        assert!(m.due(now_ms() + 10_000).is_empty());
        assert_eq!(m.next_deadline(now_ms()), None);
    }

    #[test]
    fn banner_timeout_caps_long_notification_timeouts() {
        let mut m = NotificationManager::new();
        let mut n = Notification::new(7);
        n.timeout = 10_000;
        m.track(&n, &Settings::default());
        assert!(m.due(now_ms() + 3500).is_empty());
        assert_eq!(m.due(now_ms() + 4500), vec![7]);
    }
}
