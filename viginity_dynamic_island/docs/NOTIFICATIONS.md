# Notifications

## Supported
- Freedesktop Notifications 1.2: Notify, CloseNotification, ActionInvoked, NotificationClosed.
- Replacement by `replaces_id`.
- Dismissal, timeout expiry, critical sticky notifications.
- Action buttons including `default`.
- DND and per-application mode in settings model.
- Persistent history (JSON, 0600 permissions).

## UI behavior
- Idle: compact black pill.
- Preview: expands for incoming notification, auto-collapses by configurable timeout.
- Expanded: active notification, recent history, media, and reply affordance when supported.
- No focus stealing on arrival.

## Duplicate prevention
- In bridge mode the compositor remains the single D-Bus owner of org.freedesktop.Notifications.
- Rust receives forwarded events only; no second freedesktop server is started.
