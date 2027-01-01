//! Capability-driven messaging integrations.
//!
//! We never invent reply support and never inject synthetic keystrokes into
//! another application. Inline replies are offered only when the notification
//! itself advertises a reply action (the freedesktop.org `actions` array), or
//! when a known application's documented action key is present. Everything
//! else gets an "Open Application" action via the `default` action key.
//!
//! Message contents are never logged.

use crate::notifications::notification::Notification;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum MessagingApp {
    Telegram,
    WhatsApp,
    Discord,
    Signal,
    Slack,
    Generic,
}

impl MessagingApp {
    pub fn from_desktop_entry(entry: &str) -> Self {
        let e = entry.to_lowercase();
        if e.contains("telegram") { Self::Telegram }
        else if e.contains("whatsapp") { Self::WhatsApp }
        else if e.contains("discord") { Self::Discord }
        else if e.contains("signal") { Self::Signal }
        else if e.contains("slack") { Self::Slack }
        else { Self::Generic }
    }

    /// Keys the application is known to advertise for an inline reply.
    /// An empty list means "no documented inline reply" - the Open action
    /// is used instead. This table is deliberately conservative.
    pub fn known_reply_keys(self) -> &'static [&'static str] {
        match self {
            // Signal Desktop implements the freedesktop inline-reply action.
            Self::Signal => &["inline-reply", "reply"],
            // Slack and Telegram advertise a reply action when enabled.
            Self::Slack => &["reply", "inline-reply"],
            Self::Telegram => &["reply"],
            // WhatsApp Desktop/Web and Discord do not expose a standard
            // freedesktop reply action; they are opened through "default".
            Self::WhatsApp | Self::Discord | Self::Generic => &[],
        }
    }

    pub fn display_name(self) -> &'static str {
        match self {
            Self::Telegram => "Telegram",
            Self::WhatsApp => "WhatsApp",
            Self::Discord => "Discord",
            Self::Signal => "Signal",
            Self::Slack => "Slack",
            Self::Generic => "Application",
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum ReplyCapability {
    /// An inline reply is possible; the first key is the action to invoke.
    Inline { action_key: String },
    /// No reply mechanism: activate the application instead.
    OpenOnly,
}

/// Decide how a notification can be replied to, based only on advertised
/// capabilities. Action keys are case-insensitive.
pub fn reply_capability(notification: &Notification) -> ReplyCapability {
    let app = MessagingApp::from_desktop_entry(&notification.desktop_entry);
    let actions = notification.action_list();

    // Prefer an explicitly advertised reply action from any application:
    // this is capability-driven and works for clients we do not know.
    for action in &actions {
        let key = action.key.to_lowercase();
        if key.contains("inline-reply") || key.contains("reply") || key == "message" {
            return ReplyCapability::Inline { action_key: action.key.clone() };
        }
    }

    for key in app.known_reply_keys() {
        if actions.iter().any(|a| a.key.eq_ignore_ascii_case(key)) {
            return ReplyCapability::Inline { action_key: (*key).to_string() };
        }
    }

    ReplyCapability::OpenOnly
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct MessagePreview {
    pub sender: String,
    pub preview: String,
    pub capability: ReplyCapability,
}

/// Build a message preview without retaining or logging private content.
pub fn message_preview(notification: &Notification) -> MessagePreview {
    let sender = if notification.app_name.is_empty() {
        MessagingApp::from_desktop_entry(&notification.desktop_entry).display_name().to_string()
    } else {
        notification.app_name.clone()
    };
    MessagePreview {
        sender,
        preview: notification.preview(),
        capability: reply_capability(notification),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn notification_with(actions: &[&str], entry: &str) -> Notification {
        let mut n = Notification::new(1);
        n.actions = actions.iter().flat_map(|a| [*a, "Label"]).map(str::to_string).collect();
        n.desktop_entry = entry.into();
        n
    }

    #[test]
    fn advertised_reply_action_is_detected() {
        let n = notification_with(&["default", "inline-reply"], "org.example.Chat");
        assert!(matches!(reply_capability(&n), ReplyCapability::Inline { .. }));
    }

    #[test]
    fn discord_has_no_invented_reply_support() {
        let n = notification_with(&["default"], "com.discordapp.Discord");
        assert_eq!(reply_capability(&n), ReplyCapability::OpenOnly);
    }

    #[test]
    fn signal_known_key_is_used() {
        let n = notification_with(&["default", "inline-reply"], "org.signal.Signal");
        assert!(matches!(reply_capability(&n), ReplyCapability::Inline { action_key } if action_key == "inline-reply"));
    }

    #[test]
    fn preview_uses_the_summary() {
        let mut n = Notification::new(1);
        n.app_name = "Chat".into();
        n.summary = "Alice".into();
        n.body = "Hello".into();
        let preview = message_preview(&n);
        assert_eq!(preview.sender, "Chat");
        assert_eq!(preview.preview, "Alice");
    }
}
