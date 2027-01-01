# Existing Compositor Notification Analysis

## Scope
Inspected: `/home/sanjaim/Desktop/Projects/viginity-compositor` (clean git tree at `a4ec4e3`).

## Build system
- C++20 CMake/Ninja compositor (`CMakeLists.txt`). No Qt/QML.
- Notifications are compiled into the main `viginity-compositor` binary, not a separate process.
- Backend static lib: `viginity-shell-notification` from `src/shell/notification/CMakeLists.txt`
  - `notification.cpp`, `notification_images.cpp`, `notification_models.cpp`, `notification_server.cpp`, `notification_settings.cpp`, `notifications.cpp`
- UI static lib: `viginity-shell-notification-view` from `src/shell/components.cmake`
  - `notification_card.cpp`, `notification_centre.cpp`, `notification_controls.cpp`, `notification_motion.cpp`, `notification_popups.cpp`, `notification_ui.cpp`
- Linked into compositor through `viginity-shell-notification-view`.

## Runtime initialization
- `src/main.cpp` creates `core::CompositorShell`.
- `core::CompositorShell::initShell()` (`src/core/compositor_shell.cpp`) creates the shell and adds:
  - `NotificationUi(shell, Notifications(bus, shell->applications(), &shell->tasks()))`
  - Registers notification services when not in no-DRM/dev mode.
  - Passes `NotificationSettings` to Control Center DND switch.
  - Adds `NotificationUi` as a status bar panel provider.

## D-Bus services owned by the compositor
- `org.freedesktop.Notifications` at `/org/freedesktop/Notifications` by `NotificationServer`.
  - Methods: `Notify`, `CloseNotification`, `GetCapabilities`, `GetServerInformation`
  - Signals: `ActionInvoked(id, action_key)`, `NotificationClosed(id, reason)`
  - Replies to `Notify` immediately with id; resolves sender/icon/image asynchronously.
  - `requestName(..., DoNotQueue)`; if another server owns the name, registration fails.
- `org.viginity.Notification` at `/Notification` by `Notifications`.
  - Methods: `setDoNotDisturb`, `applications`, `setApplicationMode`
  - Signals: `doNotDisturbChanged`, `applicationsChanged`
  - Property: `doNotDisturb`

## Notification lifecycle
1. Application calls `org.freedesktop.Notifications.Notify`.
2. `NotificationServer` validates/normalizes, deduplicates repeats within 1s, allocates/reuses id.
3. Sender resolved through D-Bus PID -> `TaskManager::resolveProcess`/desktop entry.
4. Settings gate application mode/DND; image hints decoded/cached on file thread.
5. `NotificationBanners` receives `notificationAdded/Replaced/Removed`.
6. `NotificationPopups` renders banner `ShellWindow`s (role `Notification`, NoFocus, top-right).
7. User click/action/close emits action/close; expiry moves record to `NotificationHistory`.
8. `NotificationCentre` shows history when opened from status bar clock.

## UI/presentation
- Custom in-tree toolkit views (`ui::View`), not QML.
- Popups: 380px wide, top-right of primary output work area, 6px edge, 9px spacing, max 60% screen height, first always shown.
- Banner timeout: default 7s, min 3s, critical/timeout==0 sticky, paused while hovered.
- Centre: 380px popup under status bar clock, panel glass, grouped by app, escape/outside click closes, suppresses banners while open.
- No `zwlr_layer_shell_v1`; windows are compositor-internal `ShellWindow` surfaces with WM role stacking.

## Settings/persistence
- `shell.conf` `[Notifications]`: `DoNotDisturb`, per-app mode groups.
- History: `~/.config/viginity/notification-history.json` (0600), limit 200.
- Image cache: `~/.cache/viginity/notification-images`, 0700, pruned.

## Coupling / must-not-delete
- Control Center DND reads/writes `NotificationSettings` directly (`session_services.cpp`).
- Status bar panel interface expects `Panel::NotificationCenter` via `StatusBarPanels`.
- `shell/statusbar/vpn_notifier.cpp` and `shell/screenshot/capture_notifier.cpp` are D-Bus clients of org.freedesktop.Notifications.
- Common infra used by backend: `Applications`, `TaskManager`, `FileThread`, `PendingCalls`, `ListModelSignals`.
- WM stacking role `Notification` remains relevant for shell surfaces.

## Integration decision
Preferred Option A: standalone Rust+GPUI process with a small compositor bridge.
- Rust owns Dynamic Island UI, animation, state, history, media, messaging capability UI.
- Compositor keeps Wayland/WM/output responsibilities.
- To avoid duplicate name ownership, compositor exports a bridge (`org.viginity.DynamicIsland`) forwarding notification events to Rust; Rust can run in `--mode bridge`. Standalone `--mode server` owns org.freedesktop.Notifications for development/testing only when no other server owns it.
