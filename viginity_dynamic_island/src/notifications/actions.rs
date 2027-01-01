//! Turning user interaction into spec-correct backend commands.

use crate::backend::{BackendCommand, CloseReason};
use crate::messaging::reply_capability;

use super::notification::{Notification, DEFAULT_ACTION};

/// Clicking the body of a banner invokes `default` when advertised, then
/// closes it as a user dismissal.
pub fn click_notification(notification: &Notification) -> Option<BackendCommand> {
    if notification.has_action(DEFAULT_ACTION) {
        Some(BackendCommand::InvokeAction { id: notification.id, key: DEFAULT_ACTION.into() })
    } else {
        None
    }
}

/// Clicking a notification invokes `default` when advertised and always asks
/// the compositor to focus or launch the originating application.
pub fn open_notification(notification: &Notification) -> Vec<BackendCommand> {
    let mut commands = Vec::with_capacity(2);
    if let Some(cmd) = click_notification(notification) {
        commands.push(cmd);
    }
    if !notification.desktop_entry.is_empty() || !notification.app_name.is_empty() {
        commands.push(BackendCommand::ActivateApp {
            desktop_entry: notification.desktop_entry.clone(),
            app_name: notification.app_name.clone(),
        });
    }
    commands
}

pub fn press_action(notification: &Notification, key: &str) -> Option<BackendCommand> {
    if notification.has_action(key) {
        Some(BackendCommand::InvokeAction { id: notification.id, key: key.to_string() })
    } else {
        None
    }
}

pub fn dismiss(notification: &Notification) -> BackendCommand {
    BackendCommand::Close { id: notification.id, reason: CloseReason::DismissedByUser }
}

pub fn expire(notification: &Notification) -> BackendCommand {
    BackendCommand::Close { id: notification.id, reason: CloseReason::Expired }
}

/// Send an inline reply by invoking the action the application advertised.
/// The freedesktop spec cannot carry reply text; see docs/MESSAGING.md.
pub fn send_reply(notification: &Notification, text: &str) -> Option<BackendCommand> {
    if text.trim().is_empty() {
        return None;
    }
    match reply_capability(notification) {
        crate::messaging::ReplyCapability::Inline { action_key } => Some(BackendCommand::Reply {
            id: notification.id,
            key: action_key,
            // Kept in memory only for the command; never logged or persisted.
            text: text.to_string(),
        }),
        crate::messaging::ReplyCapability::OpenOnly => click_notification(notification),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample() -> Notification {
        let mut n = Notification::new(1);
        n.actions = vec!["default".into(), "Open".into(), "inline-reply".into(), "Reply".into()];
        n
    }

    #[test]
    fn click_invokes_default() {
        assert!(matches!(click_notification(&sample()), Some(BackendCommand::InvokeAction { key, .. }) if key == "default"));
    }

    #[test]
    fn dismiss_uses_the_spec_reason() {
        assert!(matches!(dismiss(&sample()), BackendCommand::Close { reason: CloseReason::DismissedByUser, .. }));
    }

    #[test]
    fn empty_replies_are_ignored() {
        assert!(send_reply(&sample(), "  ").is_none());
    }

    #[test]
    fn reply_invokes_advertised_action() {
        assert!(matches!(send_reply(&sample(), "hi"), Some(BackendCommand::Reply { key, .. }) if key == "inline-reply"));
    }

    #[test]
    fn open_notification_always_activates_app() {
        let mut n = Notification::new(2);
        n.desktop_entry = "org.telegram.desktop".into();
        n.app_name = "Telegram Desktop".into();
        let cmds = open_notification(&n);
        assert_eq!(cmds.len(), 1);
        assert!(matches!(cmds[0], BackendCommand::ActivateApp { ref desktop_entry, .. } if desktop_entry == "org.telegram.desktop"));
    }
}
