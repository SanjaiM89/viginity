//! The notification model, mirroring the freedesktop.org Notifications 1.2
//! specification and the Viginity compositor's `Notification` record.

use serde::{Deserialize, Serialize};

/// The four fields of a flat action list entry: key, label, key, label, ...
/// as passed in the `actions` parameter of `Notify`.
pub const DEFAULT_ACTION: &str = "default";

/// One notification, from `Notify()` to the island and the history.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Notification {
    pub id: u32,
    /// The unique D-Bus name of the sender, when known.
    #[serde(default)]
    pub service: String,
    #[serde(default)]
    pub summary: String,
    #[serde(default)]
    pub body: String,
    #[serde(default)]
    pub app_name: String,
    /// An icon name, an absolute path, or a `file:` URI.
    #[serde(default)]
    pub app_icon: String,
    #[serde(default)]
    pub desktop_entry: String,
    /// The local file of the attached picture.
    #[serde(default)]
    pub image: String,
    /// The spec's flat list: key, label, key, label, ...
    #[serde(default)]
    pub actions: Vec<String>,
    /// -1 means use the server default, 0 means never expire.
    #[serde(default = "default_timeout")]
    pub timeout: i32,
    /// 0 low, 1 normal, 2 critical.
    #[serde(default = "default_urgency")]
    pub urgency: u8,
    /// Progress in percent from the "value" hint, or -1.
    #[serde(default = "default_value")]
    pub value: i32,
    /// Milliseconds since the Unix epoch.
    #[serde(default)]
    pub created: i64,
    #[serde(default)]
    pub updated: i64,
}

fn default_timeout() -> i32 { -1 }
fn default_urgency() -> u8 { 1 }
fn default_value() -> i32 { -1 }

/// The reason given with `NotificationClosed`, as defined by the spec.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum CloseReason {
    Expired = 1,
    DismissedByUser = 2,
    Revoked = 3,
}

impl CloseReason {
    pub fn as_u32(self) -> u32 { self as u32 }

    pub fn from_u32(value: u32) -> Option<Self> {
        match value {
            1 => Some(Self::Expired),
            2 => Some(Self::DismissedByUser),
            3 => Some(Self::Revoked),
            _ => None,
        }
    }
}

/// One parsed action button.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Action {
    pub key: String,
    pub label: String,
}

impl Notification {
    pub fn new(id: u32) -> Self {
        let now = now_ms();
        Self {
            id,
            service: String::new(),
            summary: String::new(),
            body: String::new(),
            app_name: String::new(),
            app_icon: String::new(),
            desktop_entry: String::new(),
            image: String::new(),
            actions: Vec::new(),
            timeout: -1,
            urgency: 1,
            value: -1,
            created: now,
            updated: now,
        }
    }

    /// Build from the exact arguments of `org.freedesktop.Notifications.Notify`.
    #[allow(clippy::too_many_arguments)]
    pub fn from_notify(
        id: u32,
        app_name: &str,
        replaces_id: u32,
        app_icon: &str,
        summary: &str,
        body: &str,
        actions: &[String],
        hints: &std::collections::HashMap<String, zvariant::OwnedValue>,
        timeout: i32,
    ) -> Self {
        let mut n = Self::new(if replaces_id != 0 { replaces_id } else { id });
        n.service.clear();
        n.app_name = normalize_local_path(app_name);
        n.app_icon = normalize_local_path(app_icon);
        n.summary = summary.to_string();
        n.body = body.to_string();
        n.actions = actions.to_vec();
        n.timeout = timeout;
        n.desktop_entry = string_hint(hints, "desktop-entry");
        n.urgency = int_hint(hints, "urgency", 1) as u8;
        n.value = int_hint(hints, "value", -1);
        n.image = string_hint(hints, "image-path");
        if n.image.is_empty() {
            n.image = string_hint(hints, "image_path");
        }
        n.image = normalize_local_path(&n.image);
        n
    }

    /// Names the sending application for per-application settings: its desktop
    /// id, else its lower-cased name.
    pub fn application_key(&self) -> String {
        if !self.desktop_entry.is_empty() {
            return self.desktop_entry.clone();
        }
        self.app_name.to_lowercase()
    }

    /// Notifications with the same sender and text are grouped in the centre.
    pub fn group_key(&self) -> String {
        let key = self.application_key();
        if key.is_empty() { "unknown".into() } else { key }
    }

    /// The actions other than the implicit "default".
    pub fn action_list(&self) -> Vec<Action> {
        let mut result = Vec::new();
        let mut iter = self.actions.iter();
        while let Some(key) = iter.next() {
            let label = iter.next().cloned().unwrap_or_default();
            if key.is_empty() {
                continue;
            }
            result.push(Action { key: key.clone(), label });
        }
        result
    }

    pub fn has_action(&self, key: &str) -> bool {
        self.action_list().iter().any(|a| a.key == key)
    }

    /// A short preview for the compact island.
    pub fn preview(&self) -> String {
        let text = if self.summary.is_empty() { &self.body } else { &self.summary };
        text.chars().take(80).collect()
    }

    /// Whether this notification asks to stay until dismissed.
    pub fn is_sticky(&self) -> bool {
        self.urgency >= 2 || self.timeout == 0
    }

    /// The effective timeout in milliseconds, clamped to at least 3 s.
    pub fn timeout_ms(&self, default: i64, minimum: i64) -> i64 {
        if self.is_sticky() {
            return 0;
        }
        if self.timeout > 0 {
            return i64::from(self.timeout).max(minimum);
        }
        default
    }

    /// Strip data that must not be written to a persistent history record.
    /// Actions are omitted because their keys may no longer be valid later.
    pub fn for_history(&self) -> Self {
        let mut copy = self.clone();
        copy.actions.clear();
        copy.service.clear();
        copy
    }
}

pub fn now_ms() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_millis() as i64)
        .unwrap_or(0)
}

fn normalize_local_path(value: &str) -> String {
    if let Some(rest) = value.strip_prefix("file://") {
        rest.to_string()
    } else if let Some(rest) = value.strip_prefix("file:") {
        rest.trim_start_matches('/').to_string()
    } else {
        value.to_string()
    }
}

fn string_hint(hints: &std::collections::HashMap<String, zvariant::OwnedValue>, key: &str) -> String {
    hints.get(key)
        .and_then(|v| v.downcast_ref::<&str>().ok())
        .map(str::to_string)
        .or_else(|| hints.get(key).and_then(|v| v.downcast_ref::<String>().ok()))
        .unwrap_or_default()
}

fn int_hint(hints: &std::collections::HashMap<String, zvariant::OwnedValue>, key: &str, fallback: i32) -> i32 {
    let Some(value) = hints.get(key) else { return fallback };
    if let Ok(v) = value.downcast_ref::<u8>() { return i32::from(v); }
    if let Ok(v) = value.downcast_ref::<i16>() { return i32::from(v); }
    if let Ok(v) = value.downcast_ref::<u16>() { return i32::from(v); }
    if let Ok(v) = value.downcast_ref::<i32>() { return v; }
    if let Ok(v) = value.downcast_ref::<u32>() { return v as i32; }
    if let Ok(v) = value.downcast_ref::<i64>() { return v as i32; }
    if let Ok(v) = value.downcast_ref::<bool>() { return i32::from(v); }
    fallback
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_flat_actions() {
        let mut n = Notification::new(1);
        n.actions = vec!["default".into(), "Open".into(), "reply".into(), "Reply".into()];
        let actions = n.action_list();
        assert_eq!(actions.len(), 2);
        assert_eq!(actions[0].key, "default");
        assert_eq!(actions[1].label, "Reply");
        assert!(n.has_action("reply"));
    }

    #[test]
    fn sticky_notifications_never_expire() {
        let mut n = Notification::new(1);
        n.urgency = 2;
        assert_eq!(n.timeout_ms(7000, 3000), 0);
        n.urgency = 1;
        n.timeout = 0;
        assert_eq!(n.timeout_ms(7000, 3000), 0);
        n.timeout = 500;
        assert_eq!(n.timeout_ms(7000, 3000), 3000);
    }
}
