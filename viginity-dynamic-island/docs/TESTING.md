# Testing

## Automated
```bash
export PATH="$HOME/.cargo/bin:$PATH"
export LIBRARY_PATH="$PWD/vendor/lib:${LIBRARY_PATH:-}"
cargo test
cargo build --release
```

Current automated coverage includes notification parsing/replacement/lifecycle, queue priority, state transitions, settings persistence, history persistence, messaging capability detection, and UI state helpers.

## Manual D-Bus tests
```bash
# With the island running in --mode server
gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications \
  --method org.freedesktop.Notifications.Notify "Demo" 0 "" "Title" "Body" "['default','Open']" "{'urgency': <byte 1>}" 5000
```

## Compositor integration checks
- Start the compositor; it uses the Dynamic Island bridge by default.
- Start island with `--mode bridge`.
- Verify notifications arrive once (no duplicate popups).
- Verify ActionInvoked/NotificationClosed through bridge calls.
- Verify unrelated compositor features (launcher, dock, control center) still work.
