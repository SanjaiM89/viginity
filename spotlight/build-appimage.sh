#!/bin/bash
# Convenience wrapper: build the release binaries and (if appimagetool is
# installed) package them as an AppImage.
set -euo pipefail
cd "$(dirname "$0")"
BUILD_APPIMAGE=1 exec ./build.sh
