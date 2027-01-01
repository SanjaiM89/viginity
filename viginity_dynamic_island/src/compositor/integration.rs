//! Detect whether the compositor's notification bridge is available.

use crate::notifications::bridge::{BRIDGE_INTERFACE, BRIDGE_PATH, BRIDGE_SERVICE};

/// Ask the session bus for the bridge without starting a second notification
/// server. Uses a short-lived blocking connection because this is called once
/// during startup, before GPUI's event loop is running.
pub fn bridge_available() -> bool {
    let Ok(connection) = zbus::blocking::Connection::session() else { return false; };
    let Ok(reply) = connection.call_method(
        Some(BRIDGE_SERVICE), BRIDGE_PATH, Some(BRIDGE_INTERFACE), "GetActive", &(),
    ) else { return false; };
    let body = reply.body();
    body.deserialize::<Vec<crate::notifications::bridge::Forwarded>>().is_ok()
        || body.deserialize::<Vec<zvariant::OwnedValue>>().is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bus_names_are_distinct() {
        assert_ne!(BRIDGE_SERVICE, "org.freedesktop.Notifications");
        assert_eq!(BRIDGE_INTERFACE, BRIDGE_SERVICE);
        assert!(BRIDGE_PATH.starts_with('/'));
    }
}
