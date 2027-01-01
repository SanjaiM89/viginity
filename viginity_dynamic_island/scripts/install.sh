#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PREFIX="${PREFIX:-/usr/local}"
"$ROOT/scripts/build.sh"
install -Dm755 "$ROOT/target/release/viginity-dynamic-island" "$PREFIX/bin/viginity-dynamic-island"
echo "Installed to $PREFIX/bin/viginity-dynamic-island"
echo "Enable compositor bridge with VIGINITY_DYNAMIC_ISLAND=1 and run --mode bridge"
