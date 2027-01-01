//! Client side of the small compositor integration layer.
//!
//! In bridge mode the C++ compositor keeps ownership of
//! `org.freedesktop.Notifications` (the single authoritative reception path)
//! and forwards notification events over `org.viginity.DynamicIsland`. The
//! Rust process renders the Dynamic Island and calls back for actions, close
//! and centre toggling. No second notification server is started.

use std::collections::HashMap;

use futures::channel::mpsc::Sender;
use futures::{SinkExt, StreamExt};
use zbus::message::Type as MessageType;
use zbus::{MatchRule, MessageStream};

use super::notification::{now_ms, Notification};
use crate::backend::event_queue::BackendEvent;
use crate::backend::{BackendCommand, CommandReceiver, CloseReason};

pub const BRIDGE_SERVICE: &str = "org.viginity.DynamicIsland";
pub const BRIDGE_PATH: &str = "/DynamicIsland";
pub const BRIDGE_INTERFACE: &str = "org.viginity.DynamicIsland";

/// An entire notification on the wire. Kept in one tuple so the C++ and Rust
/// sides share a single, explicit signature; see docs/DBUS.md.
pub type Forwarded = (
    u32,                                        // id
    String,                                     // appName
    String,                                     // appIcon
    String,                                     // summary
    String,                                     // body
    Vec<String>,                                // actions (key, label, ...)
    HashMap<String, zvariant::OwnedValue>,      // hints
    i32,                                        // expire timeout
    String,                                     // sender service
);

fn decode((id, app_name, app_icon, summary, body, actions, hints, timeout, service): Forwarded) -> Notification {
    let mut n = Notification::from_notify(id, &app_name, id, &app_icon, &summary, &body, &actions, &hints, timeout);
    n.id = id;
    n.service = service;
    if n.created == 0 {
        n.created = now_ms();
        n.updated = n.created;
    }
    n
}

fn decode_message_item(body: &zbus::message::Body) -> Option<Notification> {
    if let Ok(value) = body.deserialize::<Forwarded>() {
        return Some(decode(value));
    }
    if let Ok(variant) = body.deserialize::<zvariant::OwnedValue>() {
        if let Ok(value) = Forwarded::try_from(variant) {
            return Some(decode(value));
        }
    }
    None
}

fn decode_message_list(body: &zbus::message::Body) -> Option<Vec<Notification>> {
    if let Ok(list) = body.deserialize::<Vec<Forwarded>>() {
        return Some(list.into_iter().map(decode).collect());
    }
    if let Ok(variants) = body.deserialize::<Vec<zvariant::OwnedValue>>() {
        let mut out = Vec::with_capacity(variants.len());
        for v in variants {
            if let Ok(item) = Forwarded::try_from(v) {
                out.push(decode(item));
            }
        }
        return Some(out);
    }
    None
}

/// Connect to the compositor bridge and pump events until the UI asks to quit.
pub async fn run_bridge(
    events: Sender<BackendEvent>,
    mut commands: CommandReceiver,
) -> zbus::Result<()> {
    let connection = zbus::Connection::session().await?;

    // Replay anything that arrived before this process was ready.
    replay(&connection, &events, "GetActive", true).await;
    replay(&connection, &events, "GetHistory", false).await;

    let rule = MatchRule::builder()
        .msg_type(MessageType::Signal)
        .interface(BRIDGE_INTERFACE)?
        .build();
    let mut stream = MessageStream::for_match_rule(rule, &connection, Some(64)).await?;

    loop {
        tokio::select! {
            message = stream.next() => {
                let Some(message) = message else { break };
                let Ok(message) = message else { continue };
                let Some(member) = message.header().member().map(|m| m.to_string()) else { continue };
                match member.as_str() {
                    "NotificationAdded" => {
                        if let Some(notification) = decode_message_item(&message.body()) {
                            let _ = events.clone().send(BackendEvent::Notification {
                                notification, replaced: false,
                            }).await;
                        }
                    }
                    "NotificationReplaced" => {
                        if let Some(notification) = decode_message_item(&message.body()) {
                            let _ = events.clone().send(BackendEvent::Notification {
                                notification, replaced: true,
                            }).await;
                        }
                    }
                    "NotificationRemoved" => {
                        if let Ok((id, reason)) = message.body().deserialize::<(u32, u32)>() {
                            let _ = events.clone().send(BackendEvent::Removed {
                                id,
                                reason: CloseReason::from_u32(reason).unwrap_or(CloseReason::Revoked),
                            }).await;
                        }
                    }
                    "ToggleRequested" => {
                        let _ = events.clone().send(BackendEvent::Toggle).await;
                    }
                    "CollapseRequested" => {
                        let _ = events.clone().send(BackendEvent::Collapse).await;
                    }
                    _ => {}
                }
            }
            command = commands.next() => {
                let Some(command) = command else { break };
                if matches!(command, BackendCommand::Quit) {
                    break;
                }
                let _ = dispatch_command(&connection, command).await;
            }
        }
    }
    Ok(())
}

async fn replay(connection: &zbus::Connection, events: &Sender<BackendEvent>, method: &str, active: bool) {
    let Ok(reply) = connection.call_method(
        Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE), method, &(),
    ).await else { return; };
    let Some(records) = decode_message_list(&reply.body()) else { return; };
    if active {
        for notification in records {
            let _ = events.clone().send(BackendEvent::Notification { notification, replaced: false }).await;
        }
    } else {
        let _ = events.clone().send(BackendEvent::History(records)).await;
    }
}

async fn dispatch_command(connection: &zbus::Connection, command: BackendCommand) -> zbus::Result<()> {
    match command {
        BackendCommand::InvokeAction { id, key } => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "InvokeAction", &(id, key)).await?;
        }
        BackendCommand::ActivateApp { desktop_entry, app_name } => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "ActivateApp", &(desktop_entry, app_name)).await?;
        }
        BackendCommand::Reply { id, key, .. } => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "InvokeAction", &(id, key)).await?;
        }
        BackendCommand::Close { id, reason } => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "Close", &(id, reason.as_u32())).await?;
        }
        BackendCommand::Toggle => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "Toggle", &()).await?;
        }
        BackendCommand::ClearHistory => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "ClearHistory", &()).await?;
        }
        BackendCommand::SetDoNotDisturb(value) => {
            connection.call_method(Some("org.viginity.Notification"), "/Notification",
                                   Some("org.viginity.Notification"), "setDoNotDisturb", &(value,)).await?;
        }
        BackendCommand::SetInputRegion { x, y, width, height } => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "SetInputRegion", &(x, y, width, height)).await?;
        }
        BackendCommand::ClearInputRegion => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "ClearInputRegion", &()).await?;
        }
        BackendCommand::SetExpanded(expanded) => {
            connection.call_method(Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE),
                                   "SetExpanded", &(expanded,)).await?;
        }
        BackendCommand::Media(_) | BackendCommand::Quit => {}
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn forwarded_notification_decodes() {
        let mut hints = HashMap::new();
        hints.insert("urgency".to_string(), zvariant::Value::from(2u8).try_to_owned().unwrap());
        let value: Forwarded = (
            4, "Chat".into(), "chat".into(), "Alice".into(), "Hello".into(),
            vec!["default".into(), "Open".into()], hints, 5000, ":1.2".into(),
        );
        let n = decode(value.clone());
        assert_eq!(n.id, 4);
        assert_eq!(n.app_name, "Chat");
        assert_eq!(n.urgency, 2);
        assert_eq!(n.service, ":1.2");
        assert!(n.has_action("default"));

        let wrapped = zvariant::Value::from(value).try_to_owned().unwrap();
        let unwrapped = Forwarded::try_from(wrapped).unwrap();
        assert_eq!(unwrapped.0, 4);
        assert_eq!(unwrapped.1, "Chat");
    }
}
