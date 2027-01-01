#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PREFIX="${PREFIX:-/usr/local}"
"$ROOT/scripts/build.sh"
install -Dm755 "$ROOT/target/release/viginity-dynamic-island" "$PREFIX/bin/viginity-dynamic-island"
echo "Installed to $PREFIX/bin/viginity-dynamic-island"
echo "Run it with --mode bridge; the desktop session starts it from /etc/xdg/autostart"
