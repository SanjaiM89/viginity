# Architecture

## Preferred Option A: standalone Rust process + small compositor bridge

### Rust process owns
- GPUI Dynamic Island UI, animation and interaction.
- Notification state machine, priority queue, history.
- MPRIS media integration.
- Capability-driven messaging reply UI.
- Configuration/persistence.

### Compositor owns
- Wayland compositing, outputs, work areas, shell window management.
- Existing `org.freedesktop.Notifications` reception (authoritative, single owner).
- Forwarding events to Rust through `org.viginity.DynamicIsland`.
- Existing unrelated shell components.

## Why this split
The existing Viginity compositor is a C++20 in-process shell using its own toolkit (`ui::View`) and WM roles. GPUI 0.2.2 provides its own Wayland windowing/rendering; embedding its render loop inside the C++ compositor is not supported. A separate process keeps the Rust UI independent and makes rollback safe.

## Duplicate service avoidance
- **Standalone dev mode (`--mode server`)**: Rust requests `org.freedesktop.Notifications` with `DoNotQueue`. It fails cleanly if another server owns it.
- **Bridge mode (`--mode bridge`)**: compositor keeps `org.freedesktop.Notifications`; Rust does not claim it. Rust subscribes to `org.viginity.DynamicIsland` signals and calls its action/close methods.

## Data flow (bridge mode)
Application -> org.freedesktop.Notifications -> compositor NotificationServer -> NotificationBanners/History -> DynamicIslandBridge signal -> Rust DynamicIsland UI -> user action -> DynamicIslandBridge method -> compositor NotificationServer ActionInvoked/close.
