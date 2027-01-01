# Wayland / Presentation

## Current compositor behavior
- Notification popups are internal compositor `ShellWindow`s with `wm::WindowRole::Notification`.
- Positioned top-right in primary output work area; no layer-shell protocol.
- Notification centre is a grabbing popup under the status bar clock.

## Rust Dynamic Island
- GPUI 0.2.2 Wayland window, `WindowKind::PopUp`, transparent, non-focus-stealing (`focus: false`).
- Placed at top-center of the primary display by bounds computation.
- The compositor always uses DynamicIslandBridge as its notification UI; it forwards events to this process and never shows the old built-in popup banners.

## Input region / click-through (implemented)
GPUI 0.2.2 does not expose layer-shell/empty-input regions, so the compositor provides a small safe integration:
- `compositor::Surface` gained a server-side `inputRegionOverride` (applied immediately and re-applied on client commits) in the Viginity compositor.
- `org.viginity.DynamicIsland` bridge exposes `SetInputRegion(x,y,width,height)` and `ClearInputRegion`.
- The Rust island reports its visible pill/card rect on state changes, and a top-bar centre hover zone while collapsed; the compositor applies it only to windows with `app_id == "viginity-dynamic-island"`.

This gives click-through outside the visible island without exposing unrestricted shell access. It is compositor-assisted, not a native GPUI layer-shell protocol.
