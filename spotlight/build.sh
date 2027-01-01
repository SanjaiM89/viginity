#!/bin/bash
# Build the Rust Spotlight binaries. Optionally package an AppImage if
# appimagetool is available.
set -euo pipefail

cd "$(dirname "$0")"

PROFILE=release
if [ -n "${BUILD_DEBUG:-}" ]; then
    PROFILE=debug
fi

echo "Building viginity-spotlight ($PROFILE)..."
if [ "$PROFILE" = release ]; then
    cargo build --release
    OUT=target/release
else
    cargo build
    OUT=target/debug
fi

echo "Binaries:"
echo "  $OUT/viginity-spotlight"
echo "  $OUT/spotlight-daemon"

if [ -n "${BUILD_APPIMAGE:-}" ] && command -v appimagetool >/dev/null 2>&1; then
    APPDIR="${APPIMAGE_APPDIR:-/tmp/opencode/spotlight-appdir}"
    rm -rf "$APPDIR"
    mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/applications"
    cp "$OUT/viginity-spotlight" "$APPDIR/usr/bin/viginity-spotlight"
    cp "$OUT/spotlight-daemon" "$APPDIR/usr/bin/spotlight-daemon"
    cat > "$APPDIR/usr/share/applications/viginity-spotlight.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Viginity Spotlight
Exec=viginity-spotlight
Icon=viginity-spotlight
Categories=Utility;
EOF
    appimagetool "$APPDIR" "${APPIMAGE:-$PWD/rsut.AppImage}"
    echo "AppImage: ${APPIMAGE:-$PWD/rsut.AppImage}"
fi
