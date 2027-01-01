# Notifications

## Supported
- Freedesktop Notifications 1.2: Notify, CloseNotification, ActionInvoked, NotificationClosed.
- Replacement by `replaces_id`.
- Dismissal, timeout expiry, critical sticky notifications.
- Action buttons including `default`.
- DND and per-application mode in settings model.
- Persistent history (JSON, 0600 permissions).

## UI behavior
- Idle: hidden; the top-bar centre hover zone stays click-through except for opening the pill.
- Hover: moving the pointer over the centre of the top bar opens the compact pill (or the Now Playing pill while media is loaded).
- Preview: expands for an incoming notification or a media change, then auto-collapses after `banner_timeout_ms` (4 s by default). Hovering pauses the countdown; sticky notifications keep their preview timeout but stay reachable from the expanded card.
- Click: clicking the pill or preview banner expands the full card.
- Expanded: active notification, recent history, media, and reply affordance when supported; clicking outside or pressing Escape collapses it.
- No focus stealing on arrival.

## Duplicate prevention
- In bridge mode the compositor remains the single D-Bus owner of org.freedesktop.Notifications.
- Rust receives forwarded events only; no second freedesktop server is started.
