# Build Notes

## Rust
- Toolchain: Rust 1.100.0 (cached in user cargo).
- GPUI 0.2.2 is built from crates.io source with Wayland feature only.
- A local `vendor/xattr` patch maps legacy `ENOATTR` to `ENODATA` for modern Linux libc compatibility.
- On this Debian system, `libxkbcommon-x11.so` dev symlink is missing; `vendor/lib/libxkbcommon-x11.so` points to installed runtime lib and `LIBRARY_PATH` is set by build scripts.

## Compositor
- Existing CMake/Ninja build in `/home/sanjaim/Desktop/Projects/viginity-compositor/build`.
- Added `dynamic_island_bridge.cpp/h` and env-gated popup suppression in `NotificationUi`.

## Install/rollback
- Install: build release binary and place in `/usr/local/bin` or user bin; launch with session.
- Rollback: unset `VIGINITY_DYNAMIC_ISLAND`, remove bridge startup, rebuild compositor from previous commit/branch.
