#!/usr/bin/env bash
set -euo pipefail
PREFIX="${PREFIX:-/usr/local}"
rm -f "$PREFIX/bin/viginity-dynamic-island"
echo "Removed $PREFIX/bin/viginity-dynamic-island"
