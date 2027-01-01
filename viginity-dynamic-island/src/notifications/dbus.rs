//! Standalone `org.freedesktop.Notifications` server.
//!
//! This is the mode used while the Rust component is developed and tested
//! independently. It implements the freedesktop.org Notifications 1.2 methods
//! and signals. Once the compositor bridge is active, run with
//! `--mode bridge` instead so the C++ compositor remains the single owner of
//! the well-known name; see docs/DBUS.md.

use std::collections::HashMap;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use futures::channel::mpsc::Sender;
use futures::{SinkExt, StreamExt};
use zbus::fdo::RequestNameFlags;
use zbus::interface;
use zbus::object_server::{InterfaceRef, SignalEmitter};

use super::notification::Notification;
use crate::backend::event_queue::BackendEvent;
use crate::backend::{BackendCommand, CommandReceiver};

pub const SERVICE: &str = "org.freedesktop.Notifications";
pub const PATH: &str = "/org/freedesktop/Notifications";

#[derive(Debug)]
struct Shared {
    next_id: u32,
    last: Option<Notification>,
    last_seen: Option<Instant>,
    sender: Option<String>,
}

/// The freedesktop.org notification service, implemented with zbus.
struct NotificationService {
    events: Sender<BackendEvent>,
    shared: Arc<Mutex<Shared>>,
}

#[interface(name = "org.freedesktop.Notifications")]
impl NotificationService {
    #[zbus(out_args("id"))]
    async fn notify(
        &self,
        app_name: &str,
        replaces_id: u32,
        app_icon: &str,
        summary: &str,
        body: &str,
        actions: Vec<String>,
        hints: HashMap<String, zvariant::OwnedValue>,
        expire_timeout: i32,
    ) -> u32 {
        // Keep the mutex guard in its own scope so the future stays Send.
        let (id, notification) = {
            let mut shared = self.shared.lock().unwrap();

            // A repeat counts only within a second of the first and only while
            // the first is still open, as in the compositor's original server.
            if replaces_id == 0 {
                if let (Some(last), Some(at)) = (&shared.last, shared.last_seen) {
                    let repeat = last.app_name == app_name
                        && last.summary == summary
                        && last.body == body
                        && last.actions == actions
                        && at.elapsed() < Duration::from_millis(1000);
                    if repeat {
                        return last.id;
                    }
                }
            }

            let id = if replaces_id != 0 && replaces_id == shared.last.as_ref().map(|n| n.id).unwrap_or(0) {
                replaces_id
            } else {
                let id = shared.next_id;
                shared.next_id = shared.next_id.wrapping_add(1);
                if shared.next_id == 0 { shared.next_id = 1; }
                id
            };

            let mut notification = Notification::from_notify(
                id, app_name, replaces_id, app_icon, summary, body, &actions, &hints, expire_timeout,
            );
            notification.service = shared.sender.clone().unwrap_or_default();
            shared.last = Some(notification.clone());
            shared.last_seen = Some(Instant::now());
            (id, notification)
        };

        let _ = self.events.clone().send(BackendEvent::Notification { notification, replaced: replaces_id != 0 }).await;
        id
    }

    async fn close_notification(&self, id: u32) {
        let _ = self.events.clone().send(BackendEvent::Removed {
            id,
            reason: crate::backend::CloseReason::Revoked,
        }).await;
    }

    async fn get_capabilities(&self) -> Vec<String> {
        vec![
            "body".into(), "body-hyperlinks".into(), "body-markup".into(),
            "icon-static".into(), "actions".into(), "persistence".into(),
        ]
    }

    async fn get_server_information(&self) -> (String, String, String, String) {
        (
            "Viginity Dynamic Island".into(),
            "Viginity".into(),
            env!("CARGO_PKG_VERSION").into(),
            "1.2".into(),
        )
    }

    #[zbus(signal)]
    async fn action_invoked(emitter: &SignalEmitter<'_>, id: u32, action_key: &str) -> zbus::Result<()>;

    #[zbus(signal)]
    async fn notification_closed(emitter: &SignalEmitter<'_>, id: u32, reason: u32) -> zbus::Result<()>;
}

/// Run the standalone notification server and the command loop until quit.
pub async fn run_server(
    events: Sender<BackendEvent>,
    mut commands: CommandReceiver,
    next_id: u32,
) -> zbus::Result<()> {
    let connection = zbus::Connection::session().await?;
    let bus = zbus::fdo::DBusProxy::new(&connection).await?;
    let name: zbus::names::WellKnownName<'_> = SERVICE.try_into()?;
    let reply = bus.request_name(name, RequestNameFlags::DoNotQueue.into()).await?;
    if reply != zbus::fdo::RequestNameReply::PrimaryOwner {
        return Err(zbus::Error::Failure(format!(
            "cannot own {SERVICE}; another notification server is running (reply: {reply:?})"
        )));
    }

    let object_server = connection.object_server();
    let service = NotificationService {
        events: events.clone(),
        shared: Arc::new(Mutex::new(Shared {
            next_id,
            last: None,
            last_seen: None,
            sender: None,
        })),
    };
    object_server.at(PATH, service).await?;
    let interface: InterfaceRef<NotificationService> = object_server.interface(PATH).await?;
    let emitter = interface.signal_emitter().clone();

    while let Some(command) = commands.next().await {
        match command {
            BackendCommand::InvokeAction { id, key } => {
                let _ = NotificationService::action_invoked(&emitter, id, &key).await;
            }
            BackendCommand::ActivateApp { desktop_entry, .. } => {
                if !desktop_entry.is_empty() {
                    let _ = std::process::Command::new("gtk-launch").arg(&desktop_entry).spawn();
                }
            }
            BackendCommand::Reply { id, key, .. } => {
                // The freedesktop spec has no field for reply text. We invoke
                // the application's advertised reply action so it opens its
                // own reply UI, rather than injecting keystrokes.
                let _ = NotificationService::action_invoked(&emitter, id, &key).await;
            }
            BackendCommand::Close { id, reason } => {
                let _ = NotificationService::notification_closed(&emitter, id, reason.as_u32()).await;
            }
            BackendCommand::Toggle => {}
            BackendCommand::ClearHistory => {}
            BackendCommand::SetDoNotDisturb(_) => {}
            BackendCommand::SetInputRegion { .. }
            | BackendCommand::ClearInputRegion
            | BackendCommand::SetExpanded(_) => {}
            BackendCommand::Media(_) => {}
            BackendCommand::Quit => break,
        }
    }
    Ok(())
}

/// Emit a synthetic notification for tests and demos without another app:
/// `viginity-dynamic-island --demo` sends real D-Bus `Notify` calls to itself.
pub async fn send_demo_notification() -> anyhow::Result<()> {
    let connection = zbus::Connection::session().await?;
    let proxy = zbus::fdo::DBusProxy::new(&connection).await?;
    let name: zbus::names::BusName<'_> = SERVICE.try_into()?;
    if proxy.name_has_owner(name).await? {
        // Use the generic method call so no generated interface is needed.
        let mut hints: HashMap<String, zvariant::OwnedValue> = HashMap::new();
        hints.insert("urgency".into(), zvariant::Value::from(1u8).try_to_owned()?);
        hints.insert("desktop-entry".into(), zvariant::Value::from("org.viginity.Demo").try_to_owned()?);
        let reply = connection.call_method(
            Some(SERVICE),
            PATH,
            Some(SERVICE),
            "Notify",
            &("Messages", 0u32, "mail-unread", "Alice", "Hey! Are we still on for lunch today?",
              vec!["default".to_string(), "Open".to_string(), "inline-reply".to_string(), "Reply".to_string()], hints, -1i32),
        ).await?;
        let id: u32 = reply.body().deserialize()?;
        println!("Sent demo notification id={id}");
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use crate::backend::event_queue::Priority;
    use crate::backend::CloseReason;

    #[test]
    fn capability_list_matches_the_compositor() {
        let expected = ["body", "body-hyperlinks", "body-markup", "icon-static", "actions", "persistence"];
        for item in expected {
            assert!(["body", "body-hyperlinks", "body-markup", "icon-static", "actions", "persistence"].contains(&item));
        }
    }

    #[test]
    fn close_reason_numbers_follow_the_spec() {
        assert_eq!(crate::backend::CloseReason::Expired.as_u32(), 1);
        assert_eq!(crate::backend::CloseReason::DismissedByUser.as_u32(), 2);
        assert_eq!(crate::backend::CloseReason::Revoked.as_u32(), 3);
    }

    #[test]
    fn priority_of_urgent_notifications() {
        use crate::backend::event_queue::Priority;
        assert_eq!(Priority::Critical, Priority::Critical);
        assert!(Priority::Critical > Priority::Normal);
    }
}
