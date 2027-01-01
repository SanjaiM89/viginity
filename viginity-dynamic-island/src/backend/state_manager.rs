//! Notification state machine: which notifications are active, which are
//! archived, and how the island transitions between idle, preview and expanded.

use crate::notifications::history::History;
use crate::notifications::notification::{CloseReason, Notification, DEFAULT_ACTION};

/// Visual state of the island.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum IslandState {
    /// Only the small pill is shown.
    Idle,
    /// The pill expands into a banner for one notification.
    Preview,
    /// The full card with the active notification, recent history and media.
    Expanded,
}

impl IslandState {
    pub fn is_preview(self) -> bool { self == Self::Preview }
    pub fn is_expanded(self) -> bool { self == Self::Expanded }
    pub fn label(self) -> &'static str {
        match self {
            Self::Idle => "idle",
            Self::Preview => "preview",
            Self::Expanded => "expanded",
        }
    }

    /// The legal transitions. Expanding is always possible; a preview can
    /// return to idle, and an expanded card can collapse to a preview when a
    /// notification is still active.
    pub fn can_transition(self, next: Self, has_active: bool) -> bool {
        match (self, next) {
            (a, b) if a == b => true,
            (_, Self::Idle) => true,
            (_, Self::Expanded) => true,
            (Self::Idle, Self::Preview) => has_active,
            (Self::Expanded, Self::Preview) => has_active,
            (Self::Preview, Self::Preview) => has_active,
        }
    }
}

/// Owns the active notification list and the persistent history.
#[derive(Debug)]
pub struct StateManager {
    active: Vec<Notification>,
    history: History,
    state: IslandState,
    next_id: u32,
    do_not_disturb: bool,
}

impl StateManager {
    pub fn new(history: History, next_id: u32) -> Self {
        Self { active: Vec::new(), history, state: IslandState::Idle, next_id, do_not_disturb: false }
    }

    pub fn active(&self) -> &[Notification] { &self.active }
    pub fn history(&self) -> &History { &self.history }
    pub fn history_mut(&mut self) -> &mut History { &mut self.history }
    pub fn state(&self) -> IslandState { self.state }
    pub fn do_not_disturb(&self) -> bool { self.do_not_disturb }
    pub fn set_do_not_disturb(&mut self, value: bool) { self.do_not_disturb = value; }

    pub fn next_id(&mut self) -> u32 {
        let id = self.next_id;
        self.next_id = self.next_id.wrapping_add(1);
        if self.next_id == 0 { self.next_id = 1; }
        id
    }

    pub fn set_next_id(&mut self, id: u32) { self.next_id = id; }

    /// Add a notification or replace one with the same id. Returns true if
    /// the notification list changed.
    pub fn upsert(&mut self, notification: Notification, replaced: bool) -> bool {
        if let Some(existing) = self.active.iter_mut().find(|n| n.id == notification.id) {
            let mut merged = notification.clone();
            merged.created = existing.created;
            *existing = merged;
            if self.state == IslandState::Idle {
                self.state = IslandState::Preview;
            }
            return true;
        }

        if self.do_not_disturb && notification.urgency < 2 {
            self.history.add(&notification);
            return true;
        }

        self.active.insert(0, notification);
        if self.state == IslandState::Idle {
            self.state = IslandState::Preview;
        }
        let _ = replaced;
        true
    }

    /// Close a notification with a spec reason. Returns the removed record,
    /// if it was active.
    pub fn close(&mut self, id: u32, reason: CloseReason) -> Option<Notification> {
        let position = self.active.iter().position(|n| n.id == id)?;
        let removed = self.active.remove(position);
        if reason == CloseReason::Expired {
            self.history.add(&removed);
        } else {
            self.history.remove(id);
        }
        if self.active.is_empty() {
            self.state = IslandState::Idle;
        }
        Some(removed)
    }

    pub fn clear_active(&mut self) {
        for n in self.active.drain(..) {
            self.history.add(&n);
        }
        self.state = IslandState::Idle;
    }

    /// Ask for a state transition; illegal transitions are ignored.
    pub fn transition(&mut self, next: IslandState) -> bool {
        if !self.state.can_transition(next, !self.active.is_empty()) {
            return false;
        }
        self.state = next;
        true
    }

    /// The notification shown as the banner: the newest active one.
    pub fn current(&self) -> Option<&Notification> { self.active.first() }

    /// Which action key a click on the current notification should invoke.
    pub fn default_action_key(&self, id: u32) -> Option<String> {
        self.active.iter().find(|n| n.id == id).and_then(|n| {
            if n.has_action(DEFAULT_ACTION) { Some(DEFAULT_ACTION.to_string()) } else { None }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn state_transitions_follow_the_machine() {
        let mut s = StateManager::new(History::new(10), 1);
        assert_eq!(s.state(), IslandState::Idle);
        assert!(!s.transition(IslandState::Preview));
        s.upsert(Notification::new(1), false);
        assert_eq!(s.state(), IslandState::Preview);
        assert!(s.transition(IslandState::Expanded));
        assert!(s.transition(IslandState::Idle));
    }

    #[test]
    fn expired_notifications_go_to_history() {
        let mut s = StateManager::new(History::new(10), 1);
        s.upsert(Notification::new(5), false);
        s.close(5, CloseReason::Expired);
        assert!(s.active().is_empty());
        assert_eq!(s.history().records()[0].id, 5);
    }

    #[test]
    fn dismissed_notifications_do_not_go_to_history() {
        let mut s = StateManager::new(History::new(10), 1);
        s.upsert(Notification::new(5), false);
        s.close(5, CloseReason::DismissedByUser);
        assert!(s.history().records().is_empty());
    }

    #[test]
    fn replacement_keeps_the_original_creation_time() {
        let mut s = StateManager::new(History::new(10), 1);
        let mut first = Notification::new(9);
        first.created = 123;
        s.upsert(first, false);
        let mut second = Notification::new(9);
        second.created = 999;
        s.upsert(second, true);
        assert_eq!(s.active()[0].created, 123);
    }
}
