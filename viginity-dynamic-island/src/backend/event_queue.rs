//! A bounded, priority-ordered event queue. Media and control events are
//! low latency; ordinary notification arrivals are processed in arrival order.

use std::collections::BinaryHeap;

use crate::media::MediaState;
use crate::notifications::notification::{CloseReason, Notification};

/// Priority: smaller numbers are processed first.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Priority {
    Low = 0,
    Normal = 1,
    High = 2,
    Critical = 3,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum BackendEvent {
    Notification { notification: Notification, replaced: bool },
    Removed { id: u32, reason: CloseReason },
    History(Vec<Notification>),
    Media(MediaState),
    Toggle,
    Collapse,
    DoNotDisturb(bool),
    Shutdown,
}

#[derive(Clone, Debug)]
struct Entry {
    priority: Priority,
    sequence: u64,
    event: BackendEvent,
}

impl PartialEq for Entry {
    fn eq(&self, other: &Self) -> bool { self.sequence == other.sequence }
}
impl Eq for Entry {}
impl PartialOrd for Entry {
    fn partial_cmp(&self, other: &Self) -> Option<std::cmp::Ordering> { Some(self.cmp(other)) }
}
impl Ord for Entry {
    fn cmp(&self, other: &Self) -> std::cmp::Ordering {
        // BinaryHeap is a max-heap: greater entries pop first.
        self.priority.cmp(&other.priority)
            .then_with(|| other.sequence.cmp(&self.sequence))
    }
}

/// A queue that keeps critical notifications ahead of routine updates while
/// preserving arrival order inside a priority class.
#[derive(Debug, Default)]
pub struct EventQueue {
    heap: BinaryHeap<Entry>,
    sequence: u64,
    capacity: usize,
}

impl EventQueue {
    pub fn new(capacity: usize) -> Self {
        Self { heap: BinaryHeap::new(), sequence: 0, capacity }
    }

    pub fn len(&self) -> usize { self.heap.len() }
    pub fn is_empty(&self) -> bool { self.heap.is_empty() }

    pub fn push(&mut self, event: BackendEvent, priority: Priority) {
        if self.capacity > 0 && self.heap.len() >= self.capacity {
            // Drop the oldest low-priority event first, never a critical one.
            let mut items: Vec<_> = self.heap.drain().collect();
            if let Some(index) = items.iter().position(|e| e.priority == Priority::Low) {
                items.remove(index);
            } else {
                items.pop();
            }
            self.heap.extend(items);
        }
        let entry = Entry { priority, sequence: self.sequence, event };
        self.sequence = self.sequence.wrapping_add(1);
        self.heap.push(entry);
    }

    pub fn push_notification(&mut self, notification: Notification, replaced: bool) {
        let priority = if notification.urgency >= 2 { Priority::Critical } else { Priority::Normal };
        self.push(BackendEvent::Notification { notification, replaced }, priority);
    }

    pub fn pop(&mut self) -> Option<BackendEvent> {
        self.heap.pop().map(|entry| entry.event)
    }

    pub fn clear(&mut self) {
        self.heap.clear();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn critical_events_overtake_normal() {
        let mut q = EventQueue::new(10);
        q.push(BackendEvent::Toggle, Priority::Normal);
        let mut critical = Notification::new(1);
        critical.urgency = 2;
        q.push_notification(critical, false);
        assert!(matches!(q.pop(), Some(BackendEvent::Notification { .. })));
        assert!(matches!(q.pop(), Some(BackendEvent::Toggle)));
    }

    #[test]
    fn arrival_order_is_kept_within_a_priority() {
        let mut q = EventQueue::new(10);
        q.push(BackendEvent::Toggle, Priority::High);
        q.push(BackendEvent::DoNotDisturb(true), Priority::High);
        assert!(matches!(q.pop(), Some(BackendEvent::Toggle)));
        assert!(matches!(q.pop(), Some(BackendEvent::DoNotDisturb(true))));
    }

    #[test]
    fn capacity_drops_oldest_low_priority() {
        let mut q = EventQueue::new(2);
        q.push(BackendEvent::DoNotDisturb(false), Priority::Low);
        q.push(BackendEvent::Toggle, Priority::Normal);
        q.push(BackendEvent::Shutdown, Priority::Critical);
        assert_eq!(q.len(), 2);
        assert!(matches!(q.pop(), Some(BackendEvent::Shutdown)));
    }
}
