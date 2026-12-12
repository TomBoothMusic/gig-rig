#!/usr/bin/env bash
# Gig Rig: Claude's remote connection to the rig computer starts by itself.
#
# Claude in the Claude app reaches the rig computer through `claude remote-control`, a
# program that runs in a Terminal window on the rig (docs/linux-setup.md, Part F). Until
# 12 Dec 2026 that window was opened by hand, so after a power cut or a restart nothing
# could reach the rig until someone typed it again. With this switched on, the computer
# opens that window by itself a little after it logs in (the rig logs in by itself), and
# opens the connection again if it stops.
#
#   linux/claude-remote.sh on       switch it on (from the next log-in; it also tells you how to start it now)
#   linux/claude-remote.sh off      switch it off again (the window that is open stays until you close it)
#   linux/claude-remote.sh status   say whether it is on and running, and show the last lines of its log
#
# Why a Terminal window and not a background service: the connection program needs a
# terminal, and the Gig Rig app that Claude restarts from it must get the same real-time
# rights as the app opened from its icon. A window in the desktop session gives both.
#
# Stop it for now: press Ctrl+C in its window, or close the window. It comes back at the next log-in
# unless switched off. Its log: ~/gigrig/logs/claude-remote.log (one line per start and stop).
# Run it as the normal user, not with sudo. It changes nothing outside your own home folder.

set -euo pipefail

LOGDIR="${GIGRIG_HOME:-$HOME/gigrig}/logs"
LOG="$LOGDIR/claude-remote.log"
COPY="$HOME/.local/bin/gigrig-claude-remote"
ENTRY="$HOME/.config/autostart/gigrig-claude-remote.desktop"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CLAUDE="${GIGRIG_CLAUDE:-claude}"     # the program to run; only the script's own test names another

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*"; exit 1; }
logline() { mkdir -p "$LOGDIR"; echo "$(date '+%F %T') $*" >> "$LOG"; }

# The folder Claude works in: the rig's copy of the code (the folder this script is in, one up).
default_folder() { cd "$SCRIPT_DIR/.." && pwd; }

running() {
    if [ "$CLAUDE" = claude ]; then pgrep -u "$(id -u)" -f "^claude remote-control" > /dev/null 2>&1
    else pgrep -u "$(id -u)" -f "$CLAUDE remote-control" > /dev/null 2>&1; fi
}

# The loop the window runs. Never gives up: after a power cut the internet may come back
# minutes after the computer. Ctrl+C or closing the window ends it.
run_loop() {
    local folder
    folder="${1:-$(default_folder)}"
    cd "$folder" || fail "The folder $folder is not there."
    command -v "$CLAUDE" > /dev/null 2>&1 || PATH="$HOME/.local/bin:$PATH"
    command -v "$CLAUDE" > /dev/null 2>&1 || fail "Claude Code is not installed for this user (docs/linux-setup.md, Part F)."
    local stopping=0 wait=10 started code
    trap 'stopping=1' INT TERM HUP
    if running; then
        logline "not started: a remote connection is already running"
        echo "A remote connection is already running on this computer, so this window does nothing. You can close it."
        sleep 30
        return 0
    fi
    while [ "$stopping" -eq 0 ]; do
        logline "starting claude remote-control in $folder"
        started=$(date +%s)
        set +e
        "$CLAUDE" remote-control
        code=$?
        set -e
        logline "claude remote-control ended with code $code"
        [ "$stopping" -eq 0 ] || break
        # It ran for a while: start again soon. It ended at once (no internet yet): wait longer each time, up to 2 minutes.
        if [ $(( $(date +%s) - started )) -gt 120 ]; then wait=10; else wait=$(( wait * 2 > 120 ? 120 : wait * 2 )); fi
        echo "The connection stopped. Starting it again in $wait seconds (Ctrl+C to stop)."
        sleep "$wait" & wait $! || true      # a stop signal ends the wait at once
    done
    logline "stopped by hand"
}

case "${1:-}" in
    on)
        [ "$(id -u)" -ne 0 ] || fail "Run this as your normal user, not with sudo."
        command -v gnome-terminal > /dev/null 2>&1 || fail "This needs the desktop's Terminal (gnome-terminal)."
        folder="$(default_folder)"
        say "Claude's remote connection: switching on"
        mkdir -p "$(dirname "$COPY")" "$(dirname "$ENTRY")" "$LOGDIR"
        # A copy outside the code folder, so a change of branch in the code never stops the start.
        install -m 755 "$0" "$COPY"
        ok "Program: $COPY"
        cat > "$ENTRY" <<EOF
[Desktop Entry]
Type=Application
Name=Claude remote connection
Comment=Lets Claude in the Claude app reach the rig computer (linux/claude-remote.sh)
Exec=gnome-terminal --title="Claude remote connection" --working-directory="$folder" -- "$COPY" run "$folder"
Terminal=false
X-GNOME-Autostart-Delay=20
EOF
        ok "Starts by itself 20 seconds after log-in: $ENTRY"
        ok "Claude works in: $folder"
        if running; then
            note "A remote connection is already running now. Leave it; the automatic one takes over after the next restart."
        else
            note "To start it now without restarting: gnome-terminal -- \"$COPY\" run \"$folder\""
        fi
        echo "   To switch it off: $SCRIPT_DIR/claude-remote.sh off"
        ;;
    off)
        say "Claude's remote connection: switching off"
        rm -f "$ENTRY" "$COPY"
        ok "It no longer starts by itself. A window that is open now stays until you close it."
        ;;
    status)
        if [ -e "$ENTRY" ]; then echo "Starts by itself: yes ($ENTRY)"; else echo "Starts by itself: no"; fi
        if running; then echo "Running now: yes"; else echo "Running now: no"; fi
        if [ -r "$LOG" ]; then echo "Last lines of $LOG:"; tail -n 5 "$LOG"; fi
        ;;
    run)
        shift
        run_loop "$@"
        ;;
    -h|--help|"")
        sed -n '2,22p' "$0"
        ;;
    *)
        echo "Unknown word: $1 (try --help)"; exit 2 ;;
esac
