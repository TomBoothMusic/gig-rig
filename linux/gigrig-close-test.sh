#!/usr/bin/env bash
# Checks the step that asks the app to close when the rig computer shuts down (gigrig-close, written by
# linux/install.sh), against a pretend app and a pretend "systemctl".
#
#   linux/gigrig-close-test.sh [path to gigrig-close]     (default: the one inside linux/install.sh)
#
# Changes nothing on the computer: everything happens in a temporary folder. It starts a small stand-in program
# named GigRig, so do not run it while the real app is running on the same computer (it refuses to).
set -u
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'pkill -KILL -x GigRig -P $$ 2>/dev/null; rm -rf "$work"' EXIT

if pgrep -x GigRig > /dev/null; then echo "The app is running here: not testing against it."; exit 0; fi

close="${1:-}"
if [ -z "$close" ]; then
    close="$work/gigrig-close"
    sed -n "/^put_file \/usr\/local\/sbin\/gigrig-close '#!\/bin\/sh\$/,/^exit 0' || true\$/p" "$here/install.sh" \
        | sed -e "1s/.*/#!\/bin\/sh/" -e '$d' > "$close"
    [ -s "$close" ] || { echo "FAIL  could not find the closing step inside install.sh"; exit 1; }
fi

fails=0
say() { if [ "$1" = ok ]; then echo "ok    $2"; else echo "FAIL  $2"; fails=$((fails + 1)); fi; }

# A pretend systemctl that answers "is-system-running" with the word in $work/state.
mkdir -p "$work/bin"
cat > "$work/bin/systemctl" <<FAKE
#!/bin/sh
cat "$work/state"
FAKE
chmod +x "$work/bin/systemctl"

# A pretend app: closes the ordinary way a moment after it is asked (leaving word), or never (stubborn).
cat > "$work/GigRig" <<'APP'
#!/bin/bash
if [ "$1" = stubborn ]; then trap '' TERM; else trap 'sleep 0.5; echo closed > "$2"; exit 0' TERM; fi
while :; do sleep 0.1; done
APP
chmod +x "$work/GigRig"
running() { pgrep -x GigRig > /dev/null; }
start() { "$work/GigRig" "$1" "$work/word" & app=$!; sleep 0.3; }

# 1. A shut-down: the app is asked, and the step waits until it has closed.
rm -f "$work/word"; echo stopping > "$work/state"; start polite
PATH="$work/bin:$PATH" sh "$close"
if [ "$(cat "$work/word" 2>/dev/null)" = closed ] && ! running; then say ok "at a shut-down the app is asked to close and the step waits for it"
else say bad "at a shut-down the app was not closed the ordinary way before the step ended"; fi
kill -KILL "$app" 2>/dev/null; wait "$app" 2>/dev/null

# 2. Not a shut-down (the service restarted by hand, or by install.sh): the app is left alone.
rm -f "$work/word"; echo running > "$work/state"; start polite
PATH="$work/bin:$PATH" sh "$close"
sleep 1
if running && [ ! -e "$work/word" ]; then say ok "when the computer is not shutting down the app is left alone"
else say bad "the app was closed although the computer was not shutting down"; fi
kill -KILL "$app" 2>/dev/null; wait "$app" 2>/dev/null

# 3. An app that will not close: the step gives up after about five seconds and never hangs the shut-down.
echo stopping > "$work/state"; start stubborn
began=$(date +%s)
PATH="$work/bin:$PATH" sh "$close"
took=$(( $(date +%s) - began ))
if [ "$took" -ge 4 ] && [ "$took" -le 8 ]; then say ok "an app that will not close holds the shut-down up for about five seconds, no longer ($took s)"
else say bad "an app that will not close held the step for $took s (about 5 expected)"; fi
kill -KILL "$app" 2>/dev/null; wait "$app" 2>/dev/null

# 4. No app running: nothing to do, at once.
began=$(date +%s)
PATH="$work/bin:$PATH" sh "$close"; code=$?
if [ "$code" -eq 0 ] && [ $(( $(date +%s) - began )) -le 1 ]; then say ok "with no app running the step ends at once"
else say bad "with no app running the step did not end cleanly at once"; fi

[ "$fails" -eq 0 ] && { echo "All checks passed."; exit 0; }
echo "$fails check(s) failed."; exit 1
