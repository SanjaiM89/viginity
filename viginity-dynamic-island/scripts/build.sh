#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export PATH="$HOME/.cargo/bin:$PATH"
export LIBRARY_PATH="$ROOT/vendor/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
cd "$ROOT"
cargo build --release "$@"
