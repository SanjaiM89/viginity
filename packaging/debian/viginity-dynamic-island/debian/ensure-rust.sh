#!/bin/sh
# Run cargo with a toolchain new enough for gpui 0.2.2 (Rust 1.95+), falling
# back to a minimal rustup toolchain when the system cargo is older or absent.
set -eu

REQUIRED_MAJOR=1
REQUIRED_MINOR=95
RUST_VERSION="${RUST_VERSION:-1.100.0}"

new_enough() {
    version="$("$1" --version 2>/dev/null | awk '{print $2}')" || return 1
    major="$(printf '%s' "$version" | cut -d. -f1)"
    minor="$(printf '%s' "$version" | cut -d. -f2)"
    case "$major:$minor" in
        *[!0-9:]*) return 1 ;;
    esac
    [ "$major" -gt "$REQUIRED_MAJOR" ] \
        || { [ "$major" -eq "$REQUIRED_MAJOR" ] && [ "$minor" -ge "$REQUIRED_MINOR" ]; }
}

for dir in "${CARGO_HOME:-}/bin" "$HOME/.cargo/bin" "/usr/local/cargo/bin" "/usr/bin"; do
    [ -n "$dir" ] || continue
    [ -x "$dir/cargo" ] || continue
    if new_enough "$dir/cargo"; then
        export PATH="$dir:$PATH"
        break
    fi
done

if ! command -v cargo >/dev/null || ! new_enough "$(command -v cargo)"; then
    export CARGO_HOME="${CARGO_HOME:-$HOME/.cargo}"
    export RUSTUP_HOME="${RUSTUP_HOME:-$HOME/.rustup}"
    export PATH="$CARGO_HOME/bin:$PATH"
    if [ ! -x "$CARGO_HOME/bin/cargo" ]; then
        rustup_init="$(mktemp /tmp/rustup-init.XXXXXX.sh)"
        trap 'rm -f "$rustup_init"' EXIT
        curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs -o "$rustup_init"
        sh "$rustup_init" -y --profile minimal --default-toolchain "$RUST_VERSION" --no-modify-path
        rm -f "$rustup_init"
        trap - EXIT
    fi
fi

if [ -e vendor/lib/libxkbcommon-x11.so ]; then
    LIBRARY_PATH="$(pwd)/vendor/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
    export LIBRARY_PATH
fi

exec cargo "$@"
