use viginity_dynamic_island::backend::event_queue::{BackendEvent, EventQueue};
use viginity_dynamic_island::backend::state_manager::{IslandState, StateManager};
use viginity_dynamic_island::notifications::history::History;
use viginity_dynamic_island::notifications::notification::{CloseReason, Notification};

#[test]
fn notification_lifecycle_and_replacement() {
    let mut state = StateManager::new(History::new(20), 1);
    let mut n = Notification::new(1);
    n.summary = "Hello".into();
    state.upsert(n.clone(), false);
    assert_eq!(state.state(), IslandState::Preview);
    let mut n2 = n.clone();
    n2.summary = "Updated".into();
    state.upsert(n2, true);
    assert_eq!(state.active().len(), 1);
    assert_eq!(state.active()[0].summary, "Updated");
    state.close(1, CloseReason::Expired);
    assert_eq!(state.history().records().len(), 1);
}

#[test]
fn queue_priority_prefers_critical() {
    let mut q = EventQueue::new(8);
    q.push(BackendEvent::Toggle, viginity_dynamic_island::backend::event_queue::Priority::Normal);
    let mut critical = Notification::new(9);
    critical.urgency = 2;
    q.push_notification(critical, false);
    assert!(matches!(q.pop(), Some(BackendEvent::Notification { .. })));
}
