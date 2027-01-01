# Viginity Dynamic Island

A macOS-inspired Dynamic Island notification component for the Viginity compositor, written in **Rust + GPUI**.

## What it does
- Owns a Dynamic Island-style notification UI (compact pill, expanded card).
- Receives notifications over D-Bus (`org.freedesktop.Notifications`) in standalone mode.
- Integrates with the Viginity compositor through a small bridge (`org.viginity.DynamicIsland`) in bridge mode.
- Supports notification actions, history, MPRIS media display/controls, and capability-driven inline reply UI.
- Stays collapsed by default: notification previews and media updates close automatically after a few seconds, hovering the centre of the top bar opens the pill, and clicking it expands the card. The desktop session starts it from `/etc/xdg/autostart/viginity-dynamic-island.desktop`.

## Build
```bash
export PATH="$HOME/.cargo/bin:$PATH"
# GPUI 0.2.2 Wayland build on Debian needs libxkbcommon-x11 dev symlink; see docs/BUILD.md.
export LIBRARY_PATH="$PWD/vendor/lib:${LIBRARY_PATH:-}"
cargo build --release
```

## Test
```bash
export PATH="$HOME/.cargo/bin:$PATH"
export LIBRARY_PATH="$PWD/vendor/lib:${LIBRARY_PATH:-}"
cargo test
```

## Run
Standalone notification server (development):
```bash
./target/release/viginity-dynamic-island --mode server
```

Compositor bridge mode (the compositor's notification UI; started automatically by the session):
```bash
viginity-compositor
./target/release/viginity-dynamic-island --mode bridge
```

Demo notification:
```bash
./target/release/viginity-dynamic-island --demo
```

## Docs
- [docs/EXISTING_COMPOSITOR_ANALYSIS.md](docs/EXISTING_COMPOSITOR_ANALYSIS.md)
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- [docs/DBUS.md](docs/DBUS.md)
- [docs/WAYLAND.md](docs/WAYLAND.md)
- [docs/NOTIFICATIONS.md](docs/NOTIFICATIONS.md)
- [docs/MESSAGING.md](docs/MESSAGING.md)
- [docs/TESTING.md](docs/TESTING.md)
- [docs/BUILD.md](docs/BUILD.md)
