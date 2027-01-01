# D-Bus Interfaces

## Standard interface (standalone mode)
`org.freedesktop.Notifications` at `/org/freedesktop/Notifications`
- Methods: `Notify`, `CloseNotification`, `GetCapabilities`, `GetServerInformation`
- Signals: `ActionInvoked(u id, s action_key)`, `NotificationClosed(u id, u reason)`
- Capabilities: `body`, `body-hyperlinks`, `body-markup`, `icon-static`, `actions`, `persistence`

## Compositor bridge (bridge mode)
`org.viginity.DynamicIsland` at `/DynamicIsland`
- `GetActive() -> a(usssssasa{sv}is)` active notifications
- `GetHistory() -> a(usssssasa{sv}is)` persisted history
- `InvokeAction(u id, s key)`
- `Close(u id, u reason)`
- `Toggle()`
- `ClearHistory()`
- `SetInputRegion(i x, i y, i width, i height)`
- `ClearInputRegion()`
- Signals: `NotificationAdded`, `NotificationReplaced` payload `(usssssasa{sv}is)`, `NotificationRemoved(u,u)`, `ToggleRequested`

Payload tuple: `(id, appName, appIcon, summary, body, actions, hints, expire_timeout, service)`.
Hints include `urgency`, `desktop-entry`, `image-path`, `value`.

## Migration rule
Exactly one authoritative freedesktop notification reception path exists. Bridge mode keeps compositor as owner; server mode is for isolated development/testing.
