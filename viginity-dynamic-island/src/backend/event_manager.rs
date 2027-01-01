//! Drains backend events through the priority queue into the state manager.

use super::event_queue::{BackendEvent, EventQueue};
use super::state_manager::{IslandState, StateManager};
use crate::media::MediaState;

/// Applies queued events to state and reports whether a redraw is needed.
#[derive(Debug, Default)]
pub struct EventManager {
    queue: EventQueue,
}

impl EventManager {
    pub fn new(capacity: usize) -> Self {
        Self { queue: EventQueue::new(capacity) }
    }

    pub fn enqueue(&mut self, event: BackendEvent, priority: super::event_queue::Priority) {
        self.queue.push(event, priority);
    }

    pub fn len(&self) -> usize { self.queue.len() }

    pub fn drain(&mut self, state: &mut StateManager) -> bool {
        let mut unused_media = MediaState::default();
        self.drain_with_media(state, &mut unused_media)
    }

    pub fn drain_with_media(&mut self, state: &mut StateManager, media: &mut MediaState) -> bool {
        let mut changed = false;
        while let Some(event) = self.queue.pop() {
            match event {
                BackendEvent::Notification { notification, replaced } => {
                    changed |= state.upsert(notification, replaced);
                }
                BackendEvent::Removed { id, reason } => {
                    changed |= state.close(id, reason).is_some();
                }
                BackendEvent::History(records) => {
                    for record in records {
                        state.history_mut().add(&record);
                    }
                    changed = true;
                }
                BackendEvent::Media(next_media) => {
                    if *media != next_media {
                        *media = next_media;
                        changed = true;
                    }
                }
                BackendEvent::Toggle => {
                    let next = if state.state() == IslandState::Expanded {
                        IslandState::Idle
                    } else {
                        IslandState::Expanded
                    };
                    changed |= state.transition(next);
                }
                BackendEvent::Collapse => {
                    if state.state() == IslandState::Expanded {
                        changed |= state.transition(IslandState::Idle);
                    }
                }
                BackendEvent::DoNotDisturb(value) => {
                    state.set_do_not_disturb(value);
                    changed = true;
                }
                BackendEvent::Shutdown => {}
            }
        }
        changed
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use super::super::event_queue::Priority;
    use crate::notifications::history::History;
    use crate::notifications::notification::Notification;

    #[test]
    fn drains_everything_in_priority_order() {
        let mut manager = EventManager::new(16);
        let mut state = StateManager::new(History::new(10), 1);
        manager.enqueue(BackendEvent::Toggle, Priority::Normal);
        let mut critical = Notification::new(1);
        critical.urgency = 2;
        manager.enqueue(BackendEvent::Notification { notification: critical, replaced: false }, Priority::Critical);
        assert!(manager.drain(&mut state));
        assert_eq!(state.active().len(), 1);
        assert!(matches!(state.state(), IslandState::Expanded));
        assert_eq!(manager.len(), 0);
    }

    #[test]
    fn drain_with_media_updates_media_state() {
        let mut manager = EventManager::new(16);
        let mut state = StateManager::new(History::new(10), 1);
        let mut media = MediaState::default();
        let mut next = MediaState::default();
        next.title = "Midnight City".into();
        next.playback_status = "Playing".into();
        manager.enqueue(BackendEvent::Media(next), Priority::Low);
        assert!(manager.drain_with_media(&mut state, &mut media));
        assert_eq!(media.title, "Midnight City");
        assert!(media.is_playing());
    }

    #[test]
    fn collapse_event_closes_expanded_state() {
        let mut manager = EventManager::new(16);
        let mut state = StateManager::new(History::new(10), 1);
        state.transition(IslandState::Expanded);
        assert_eq!(state.state(), IslandState::Expanded);
        manager.enqueue(BackendEvent::Collapse, Priority::High);
        assert!(manager.drain(&mut state));
        assert_eq!(state.state(), IslandState::Idle);
    }

    #[test]
    fn toggle_expands_a_preview_and_collapses_expanded() {
        let mut manager = EventManager::new(16);
        let mut state = StateManager::new(History::new(10), 1);
        state.upsert(Notification::new(1), false);
        assert_eq!(state.state(), IslandState::Preview);
        manager.enqueue(BackendEvent::Toggle, Priority::Normal);
        assert!(manager.drain(&mut state));
        assert_eq!(state.state(), IslandState::Expanded);
        manager.enqueue(BackendEvent::Toggle, Priority::Normal);
        assert!(manager.drain(&mut state));
        assert_eq!(state.state(), IslandState::Idle);
    }

    #[test]
    fn collapse_event_leaves_a_preview_alone() {
        let mut manager = EventManager::new(16);
        let mut state = StateManager::new(History::new(10), 1);
        state.upsert(Notification::new(1), false);
        manager.enqueue(BackendEvent::Collapse, Priority::High);
        assert!(!manager.drain(&mut state));
        assert_eq!(state.state(), IslandState::Preview);
    }
}
