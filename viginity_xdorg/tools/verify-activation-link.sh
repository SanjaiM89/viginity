#!/usr/bin/env bash
# Checks that a link opened through the portal brings an existing Brave window
# forward, including from another desk.
#
# Run it after logging out and back in, so the new compositor is running:
#     ./verify-activation-link.sh
#
# It leaves Brave focused on success and puts the desktop back on the desk it
# started from on failure.

set -u

D=org.viginity.Desks
P=/org/viginity/Desks
W=org.viginity.WindowDebug1
WP=/org/viginity/WindowDebug1
G=org.viginity.Activation1
GP=/org/viginity/Activation1

fail() {
    echo "FAIL: $*"
    exit 1
}

step() {
    echo "== $*"
}

windows() {
    busctl --user call "$W" "$WP" "$W" ListWindows | sed 's/^s //'
}

active_desk() {
    busctl --user get-property "$D" "$P" "$D" Active | awk '{print $2}'
}

step "activation service"
busctl --user introspect "$G" "$GP" "$G" >/dev/null 2>&1 ||
    fail "org.viginity.Activation1 is not on the bus; log out and back in so the new compositor starts"
echo "ok: the compositor offers org.viginity.Activation1"

step "a normal process is refused"
refusal=$(busctl --user call "$G" "$GP" "$G" CreateToken 2>&1)
if [[ "$refusal" != *"denied"* && "$refusal" != *"Denied"* ]]; then
    fail "a normal process was not refused: $refusal"
fi
echo "ok: refused with: $refusal"

step "find Brave"
json=$(windows)
brave=$(python3 -c '
import json, sys
a = json.loads(json.loads(sys.stdin.read()))
print(next((str(w["id"]) for w in a if w.get("appId") == "brave-browser"), ""))
' <<<"$json")
[ -n "$brave" ] || fail "no brave-browser window is open"
echo "brave window $brave"

step "quiet the desktop"
quieted=()
while read -r id; do
    [ -n "$id" ] || continue
    if busctl --user call "$W" "$WP" "$W" MinimizeWindow t "$id" >/dev/null; then
        quieted+=("$id")
    fi
done < <(python3 -c '
import json, sys
a = json.loads(json.loads(sys.stdin.read()))
for w in a:
    if w.get("appId") == "vlc" and not w.get("minimized"):
        print(w["id"])
' <<<"$json")
echo "minimized ${#quieted[@]} window(s)"

restore() {
    for id in "${quieted[@]:-}"; do
        [ -n "$id" ] && busctl --user call "$W" "$WP" "$W" RestoreWindow t "$id" >/dev/null 2>&1
    done
}

step "switch away"
cur=$(active_desk)
count=$(busctl --user get-property "$D" "$P" "$D" Count | awk '{print $2}')
target=$(( (cur + 1) % count ))
busctl --user call "$D" "$P" "$D" activateDesk i "$target" >/dev/null
sleep 2
now=$(active_desk)
[ "$now" = "$target" ] || { restore; fail "could not switch to desk $target (stuck on $now)"; }
echo "on desk $target (was $cur)"

step "open a link"
gdbus call --session --dest org.freedesktop.portal.Desktop \
    --object-path /org/freedesktop/portal/desktop \
    --method org.freedesktop.portal.OpenURI.OpenURI \
    "" "https://example.com/viginity-activation-check" "{}" >/dev/null

step "wait for Brave"
focused=0
for _ in $(seq 1 40); do
    sleep 0.25
    if windows | python3 -c '
import json, sys
a = json.loads(json.loads(sys.stdin.read()))
sys.exit(0 if any(str(w.get("id")) == "'"$brave"'" and w.get("active") for w in a) else 1)
'; then
        focused=1
        break
    fi
done

restore

if [ "$focused" = 1 ]; then
    echo "PASS: Brave is focused; the desk is now $(active_desk) (opened from $target)"
    exit 0
fi

if [ "$(active_desk)" != "$cur" ]; then
    busctl --user call "$D" "$P" "$D" activateDesk i "$cur" >/dev/null
fi
fail "Brave did not become active within 10 seconds"
