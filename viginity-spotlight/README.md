# Viginity Spotlight (Rust)

A blazing-fast, macOS-inspired Spotlight search launcher for Linux desktop environments (Viginity, GNOME, X11 & Wayland). Completely rewritten in 100% Rust.

> ⚠️ **Looking for the original C++/Qt6 version?**  
> The legacy C++ implementation has been archived on the [legacy branch](https://codeberg.org/sanjaim89/Spotlight-Search/src/branch/legacy).

---

## Highlights

- **100% Modern Rust**: Ultra-low memory footprint (~20–40 MB RAM) and instant startup powered by `egui` and `wgpu`.
- **Blazing Fast Async Search**: Instantaneous search across desktop applications, directories, files, and system settings using the `nucleo-matcher` fuzzy engine.
- **Multi-Monitor Aware**: Automatically detects pointer location and centers the spotlight search window on the active monitor.
- **Input & Focus Management**: Robust persistent focus retention and escape-to-dismiss behavior with X11 window hints (`_NET_WM_WINDOW_TYPE_DIALOG`, override-redirect).
- **Global Hotkey Daemon (`spotlight-daemon`)**: Lightweight `evdev`-based background daemon to bind standalone **Super** (Windows key) tap or **Alt+Space** across Wayland and X11 sessions.
- **D-Bus Service**: Full D-Bus IPC integration implementing `org.viginity.Spotlight` (`/Spotlight`) and `org.viginity.Spotlite` (`/Launcher`) with `Show`, `Hide`, and `Toggle` methods.
- **Refined macOS Glass Aesthetics**: Inter typography, rounded glass cards, subtle borders, and vector icon rendering powered by `resvg`.
- **Full Navigation**: Complete keyboard navigation (Arrow keys, Enter, Escape, Tab) alongside smooth mouse hover selection and click-to-launch.

---

## Architecture & Project Structure

```
├── Cargo.toml                  # Workspace dependencies & build configuration
├── src/
│   ├── main.rs                 # CLI entry point, argument parsing & window initialization
│   ├── lib.rs                  # Core library exports
│   ├── dbus.rs                 # D-Bus server implementation (zbus)
│   ├── core/                   # Core search & indexing engine
│   │   ├── config.rs           # Configuration loader and defaults
│   │   ├── engine.rs           # Search orchestrator
│   │   ├── indexer.rs          # Background filesystem & app indexer
│   │   └── matcher.rs          # Fuzzy scoring using nucleo-matcher
│   ├── providers/              # Search providers
│   │   ├── app_provider.rs     # XDG .desktop application parser & indexer
│   │   ├── file_provider.rs    # Rapid file and directory traversal
│   │   └── settings_provider.rs# System settings provider
│   ├── application/            # Action execution & application launcher
│   │   └── launcher.rs         # Subprocess spawning, XDG-open & terminal commands
│   ├── ui/                     # UI components & windowing
│   │   ├── gui.rs              # egui rendering, input handling & layout
│   │   ├── styles.rs           # Theme colors, palette, fonts & dimensions
│   │   └── icons.rs            # SVG & icon loader using resvg
│   └── bin/
│       └── spotlight-daemon.rs # evdev global shortcut listener for Super / Alt+Space
├── build.sh                    # Convenience release build script
└── build-appimage.sh           # AppImage packaging script
```

---

## Requirements

### Build Dependencies (Ubuntu / Debian)

```bash
sudo apt update
sudo apt install -y \
    build-essential \
    pkg-config \
    libx11-dev \
    libxrandr-dev \
    libxinerama-dev \
    libxcursor-dev \
    libxi-dev \
    libgl1-mesa-dev \
    libfontconfig1-dev
```

Ensure a recent stable Rust toolchain is installed (1.75+ recommended):

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
```

---

## Building & Running

### Build from Source

```bash
# Debug build
cargo build

# Optimized release build
cargo build --release
```

The resulting binaries will be placed in `target/release/`:
- `target/release/viginity-spotlight`: The primary Spotlight GUI and D-Bus service.
- `target/release/spotlight-daemon`: The global shortcut listener daemon.

### Running Spotlight

```bash
# Run interactively (opens Spotlight window immediately)
./target/release/viginity-spotlight

# Run in background daemon mode (starts hidden, registers D-Bus service)
./target/release/viginity-spotlight --hidden

# Headless search via CLI
./target/release/viginity-spotlight search "firefox"
```

---

## Global Hotkey & Systemd Integration

Spotlight can run as a background service waiting to be triggered by D-Bus or global shortcut.

### 1. User Service (Spotlight GUI)

Create `~/.config/systemd/user/viginity-spotlight.service`:

```ini
[Unit]
Description=Viginity Spotlight Search (Rust)
After=graphical-session.target
PartOf=graphical-session.target

[Service]
Type=simple
ExecStart=/usr/bin/viginity-spotlight --hidden
Restart=on-failure

[Install]
WantedBy=graphical-session.target
```

Enable and start:

```bash
systemctl --user daemon-reload
systemctl --user enable --now viginity-spotlight.service
```

### 2. Global Shortcut Daemon (`spotlight-daemon`)

For desktops where binding the standalone **Super** key or **Alt+Space** via desktop shortcut settings is restricted or intercepted, `spotlight-daemon` listens directly to keyboard devices via `evdev` and invokes Spotlight over D-Bus:

```bash
sudo target/release/spotlight-daemon
```

---

## D-Bus Interface

Spotlight exposes a standard D-Bus interface on the session bus under both `org.viginity.Spotlight` and `org.viginity.Spotlite`:

- **Bus Names**: `org.viginity.Spotlight`, `org.viginity.Spotlite`
- **Object Paths**: `/Spotlight`, `/Launcher`
- **Interface**: `org.viginity.Spotlight`

### Available Methods

| Method | Description |
|---|---|
| `Show()` | Displays the search window and focuses the input |
| `Hide()` | Hides the search window |
| `Toggle()` | Toggles visibility of the search window |

### Trigger via CLI

```bash
# Toggle visibility
busctl --user call org.viginity.Spotlight /Spotlight org.viginity.Spotlight Toggle

# Or via qdbus
qdbus org.viginity.Spotlight /Spotlight org.viginity.Spotlight.Toggle
```

---

## Running Tests

All unit and integration tests can be run using Cargo:

```bash
cargo test
```

---

## Contributing

Contributions, bug reports, and pull requests are welcome!

1. Fork or branch from `main`.
2. Ensure code compiles cleanly and passes all tests: `cargo test`.
3. Format code with `cargo fmt`.
4. Submit a pull request.

---

## License

This project is licensed under the [MIT License](LICENSE).
