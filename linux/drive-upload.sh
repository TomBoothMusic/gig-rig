#!/usr/bin/env bash
# Gig Rig: finished recordings to Google Drive, by itself, once the rig is home (29 Dec 2026, Tom: "once I'm on my own
# Wi-Fi", masters and client copies only; docs/drive-upload.md is the guide).
#
#   linux/drive-upload.sh setup     once, at the rig's own screen while on the home Wi-Fi: installs rclone if it is missing
#                                   (asks for the computer's password), opens Google's sign-in in the browser, notes this
#                                   Wi-Fi as home and starts the ten-minute timer. Safe to run again.
#   linux/drive-upload.sh status    how things stand (what was uploaded last, what waits, why it is waiting)
#   linux/drive-upload.sh run       one look now (the timer runs this every ten minutes)
#   linux/drive-upload.sh off       stop the timer (nothing is deleted anywhere); "on" starts it again
#   linux/drive-upload.sh remove    the way back: timer gone, Google's sign-in forgotten on this computer. Files already in
#                                   Drive stay there, and nothing on the rig is touched.
#
# THE RULES (do not weaken them, a later Claude):
#   1. Nothing is ever deleted or changed, on the rig or in Drive. Files go up with "rclone copyto --immutable" (never
#      "sync", never "move"): a file already in Drive is never written again, and a change on the rig is never mirrored.
#   2. Only on the home Wi-Fi: the Wi-Fi noted at setup must be the one joined, and never while the rig's own hotspot is
#      on or being tried (/run/gigrig-wifi/state.txt). A network cable alone, or any other Wi-Fi, uploads nothing.
#      And the way out to the internet must be that Wi-Fi itself (29 Dec 2026): a phone on USB tethering, plugged in at
#      home, never carries a master over its data (linux/phone-internet.sh keeps the phone last; this checks anyway).
#   3. Never while the rig is busy: the app's "rig-busy.txt" must say "busy: none" and be under three minutes old whenever
#      the app is running. While it records, plays a soundcheck or a master, tunes a vocal, makes a client copy or is in gig
#      mode, nothing starts; and an upload going stops within ten seconds of any of them starting.
#   4. Only finished masters ("Master <time>.wav", not "(cut short)" or "(being written)", in a recording's own folder) and the client copies
#      named in that folder's "Client copies.txt". Never a raw track, a stem or the recording mix. A file is sent only once
#      its size has held still for a quarter of an hour.
#   5. Nothing secret is in a file the app reads: Google's sign-in stays in rclone's own file (~/.config/rclone, only
#      Tom's user can read it). The state file and the "Uploaded to Drive.txt" notes hold names and times only.
#
# Gentle on the rig: the upload runs at the lowest priority for the processor and the drive (nice 19, ionice idle) and at
# most 2 MB a second, so the house's internet is not filled either.

set -u

BASE="${GIGRIG_DRIVE_BASE:-$HOME/gigrig/drive-upload}"
CONF="$BASE/drive-upload.conf"
STATE="$BASE/state.txt"
LOG="$BASE/upload.log"
BUSY="${GIGRIG_BUSY_FILE:-$HOME/.config/GigRig/rig-busy.txt}"
WIFI_STATE="${GIGRIG_WIFI_STATE:-/run/gigrig-wifi/state.txt}"
RECORDINGS="${GIGRIG_RECORDINGS:-$HOME/Documents/GigRig/Recordings}"
UNIT_DIR="${GIGRIG_UNIT_DIR:-$HOME/.config/systemd/user}"
REMOTE="gigrig-drive"
LEDGER="Uploaded to Drive.txt"      # in each recording's folder: "<file> = <date and time>" (never rename)
BWLIMIT="${GIGRIG_DRIVE_BWLIMIT:-2M}"
STILL_SECONDS="${GIGRIG_STILL_SECONDS:-900}"   # a quarter of an hour: time to answer Keep or Discard first
BUSY_STALE="${GIGRIG_BUSY_STALE:-180}"

mkdir -p "$BASE"

say() { echo "$*"; }
logline() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$LOG"; }

conf_get() { [ -f "$CONF" ] && sed -n "s/^$1: //p" "$CONF" | head -1; }

write_state() {   # write_state "<now words>": the few words the app's report reads (never the sign-in)
    local tmp="$STATE.new"
    {
        echo "# Written by linux/drive-upload.sh for the app's report (docs/drive-upload.md). Names and times only."
        echo "now: $1"
        local last; last="$(conf_get last)"
        if [ -n "$last" ]; then echo "last: $last"; fi
        echo "waiting: $(waiting_count) file(s)"
    } > "$tmp" && mv "$tmp" "$STATE"
}

note_last() {   # note_last "<words>": kept in the conf file so the state file can be written afresh each time
    local tmp="$CONF.new"
    grep -v '^last: ' "$CONF" > "$tmp" 2>/dev/null
    echo "last: $1" >> "$tmp"
    mv "$tmp" "$CONF"
}

# ---- where the rig is ----

joined_wifi() {   # the name of the Wi-Fi joined now, or nothing
    nmcli -t -f ACTIVE,SSID dev wifi list --rescan no 2>/dev/null | sed -n 's/^yes://p' | head -1
}

wifi_way_out() {   # yes when the internet's way out is the Wi-Fi itself (never a tethering phone or a cable)
    local way dev
    local way6
    way="$(ip route get 1.1.1.1 2>/dev/null | sed -n 's/.* dev \([^ ]*\).*/\1/p' | head -1 || true)"
    dev="$(nmcli -t -f DEVICE,TYPE device status 2>/dev/null | awk -F: '$2 == "wifi" { print $1; exit }' || true)"
    # IPv6 too: route metrics only rank within one family, so a phone's IPv6 way out wins when the home Wi-Fi has none.
    way6="$(ip -6 route get 2606:4700:4700::1111 2>/dev/null | sed -n 's/.* dev \([^ ]*\).*/\1/p' | head -1 || true)"
    [ -n "$way" ] && [ "$way" = "$dev" ] && { [ -z "$way6" ] || [ "$way6" = "$dev" ]; }
}

hotspot_on() {   # yes when the rig's own hotspot is on or being tried
    if [ -f "$WIFI_STATE" ] && grep -Eq '^now: *(hotspot|try)' "$WIFI_STATE"; then return 0; fi
    nmcli -t -f NAME con show --active 2>/dev/null | grep -q '^GigRig hotspot'
}

why_not_home() {   # nothing when this is the home Wi-Fi; else the reason
    local home; home="$(conf_get home)"
    [ -z "$home" ] && { echo "not set up (no home Wi-Fi noted)"; return; }
    hotspot_on && { echo "the rig's own hotspot is on"; return; }
    local now; now="$(joined_wifi)"
    [ "$now" = "$home" ] || { echo "not on the home Wi-Fi"; return; }
    wifi_way_out || echo "the internet is not going through the home Wi-Fi (a phone or a cable?)"
}

app_running() { pgrep -x GigRig > /dev/null 2>&1; }

why_busy() {   # nothing when the rig is free; else the reason
    app_running || return 0          # the app closed: nothing to disturb
    [ -f "$BUSY" ] || { echo "the app has not said it is free yet"; return; }
    local at word now
    word="$(sed -n 's/^busy: //p' "$BUSY" | head -1)"
    at="$(sed -n 's/^at: //p' "$BUSY" | head -1)"
    now="$(date +%s)"
    case "$at" in ''|*[!0-9]*) echo "the app's busy note cannot be read"; return ;; esac
    [ $((now - at)) -gt "$BUSY_STALE" ] && { echo "the app's busy note is old (the app may be stuck)"; return; }
    [ "$word" = none ] || echo "the rig is busy ($word)"
}

# ---- what goes up ----

list_wanted() {   # each line: <recording folder name>/<file name>, for files not yet uploaded
    [ -d "$RECORDINGS" ] || return 0
    local dir rec f
    for dir in "$RECORDINGS"/*/; do
        [ -d "$dir" ] || continue
        rec="$(basename "$dir")"
        {
            for f in "$dir"Master\ *.wav; do
                [ -f "$f" ] || continue
                case "$(basename "$f")" in *"(cut short)"*|*"(being written)"*) continue ;; esac     # a crash leaves "(being written)"
                basename "$f"
            done
            if [ -f "$dir/Client copies.txt" ]; then
                sed -n 's/^\(.*[^ ]\) = .*$/\1/p' "$dir/Client copies.txt"
            fi
        } | sort -u | while IFS= read -r f; do
            [ -n "$f" ] || continue
            case "$f" in */*|.*) continue ;; esac          # a name only, in this folder
            [ -f "$dir$f" ] || continue
            if [ -f "$dir$LEDGER" ] && F="$f = " awk 'index($0, ENVIRON["F"]) == 1 { found = 1 } END { exit ! found }' "$dir$LEDGER"; then continue; fi
            echo "$rec/$f"
        done
    done
}

waiting_count() { list_wanted | grep -c . ; }

held_still() {   # held_still <file>: its size and time unchanged for STILL_SECONDS
    local m; m="$(stat -c %Y "$1" 2>/dev/null || echo 0)"
    [ $(( $(date +%s) - m )) -ge "$STILL_SECONDS" ]
}

upload_one() {   # upload_one <recording>/<file>: 0 when it is in Drive
    local rel="$1" rec="${1%%/*}" file="${1#*/}"
    local folder; folder="$(conf_get folder)"; folder="${folder:-GigRig recordings}"
    nice -n 19 ionice -c 3 rclone copyto --immutable --bwlimit "$BWLIMIT" --retries 2 --low-level-retries 5 \
        "$RECORDINGS/$rel" "$REMOTE:$folder/$rec/$file" >> "$LOG" 2>&1 9>&- &
    local pid=$!
    # Rule 3: stop at once if the rig gets busy or leaves home while a file goes up. Nothing is half-written in Drive:
    # rclone only makes the file there when the whole of it has arrived.
    while kill -0 "$pid" 2>/dev/null; do
        sleep "${GIGRIG_WATCH_SECONDS:-10}"
        if [ -n "$(why_busy)" ] || [ -n "$(why_not_home)" ]; then
            kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
            logline "stopped $rel: $(why_busy)$(why_not_home)"
            return 2
        fi
    done
    wait "$pid"
}

do_run() {
    [ -f "$CONF" ] || { say "Not set up: run 'linux/drive-upload.sh setup' at the rig's own screen."; exit 0; }
    [ "$(conf_get timer)" = off ] && [ "${1:-}" != now ] && { write_state "off"; exit 0; }

    exec 9> "$BASE/.lock"
    flock -n 9 || { say "Already uploading."; exit 0; }

    local why
    why="$(why_not_home)"; [ -n "$why" ] && { write_state "waiting, $why"; say "Waiting: $why."; exit 0; }
    why="$(why_busy)";     [ -n "$why" ] && { write_state "waiting, $why"; say "Waiting: $why."; exit 0; }

    local sent=0 failed=0 rel
    while IFS= read -r rel; do
        [ -n "$rel" ] || continue
        held_still "$RECORDINGS/$rel" || continue
        write_state "uploading $rel"
        if upload_one "$rel"; then
            echo "${rel#*/} = $(date '+%Y-%m-%d %H:%M')" >> "$RECORDINGS/${rel%%/*}/$LEDGER"
            logline "uploaded $rel"
            sent=$((sent + 1))
        else
            [ -n "$(why_busy)$(why_not_home)" ] && { write_state "waiting, $(why_busy)$(why_not_home)"; exit 0; }
            logline "could not upload $rel (see above); tried again in ten minutes"
            failed=$((failed + 1))          # the others still go up: one file Drive refuses never holds up the rest
        fi
    done < <(list_wanted)

    [ "$sent" -gt 0 ] && note_last "$(date '+%Y-%m-%d %H:%M'), $sent file(s)"
    if [ "$failed" -gt 0 ]; then
        write_state "could not upload $failed file(s), tried again in ten minutes"
        exit 1
    fi
    write_state "up to date"
}

# ---- set-up ----

write_units() {
    mkdir -p "$UNIT_DIR"
    local me; me="$(readlink -f "$0")"
    cat > "$UNIT_DIR/gigrig-drive-upload.service" <<EOF
[Unit]
Description=Gig Rig: masters and client copies to Google Drive (only on the home Wi-Fi, only when the rig is free)

[Service]
Type=oneshot
ExecStart=$me run
Nice=19
IOSchedulingClass=idle
EOF
    cat > "$UNIT_DIR/gigrig-drive-upload.timer" <<EOF
[Unit]
Description=Gig Rig: look for finished masters to upload every ten minutes

[Timer]
OnBootSec=5min
OnUnitActiveSec=10min

[Install]
WantedBy=timers.target
EOF
    systemctl --user daemon-reload 2>/dev/null
    systemctl --user enable --now gigrig-drive-upload.timer 2>/dev/null
}

do_setup() {
    if ! command -v rclone > /dev/null 2>&1; then
        say "Installing rclone (the program that copies to Google Drive). The computer may ask for its password."
        sudo apt-get install -y rclone || { say "rclone could not be installed. Nothing else was changed."; exit 1; }
    fi
    local home; home="$(joined_wifi)"
    if [ -z "$home" ] || hotspot_on; then
        say "Run this while the rig is joined to your home Wi-Fi (not its own hotspot). Nothing was changed."
        exit 1
    fi
    if ! rclone listremotes 2>/dev/null | grep -qx "$REMOTE:"; then
        say "Google's sign-in opens in the browser now. Sign in and press Allow: the rig may then see only the files it puts in Drive."
        rclone config create "$REMOTE" drive scope=drive.file || { say "The sign-in did not finish. Nothing else was changed."; exit 1; }
    fi
    {
        echo "# linux/drive-upload.sh (docs/drive-upload.md). Names and times only: the Google sign-in is kept by rclone, not here."
        echo "home: $home"
        echo "folder: GigRig recordings"
        echo "timer: on"
        local last; last="$(conf_get last)"
        if [ -n "$last" ]; then echo "last: $last"; fi
    } > "$CONF.new"
    mv "$CONF.new" "$CONF"
    write_units
    write_state "set up, first look within ten minutes"
    say "Done. Home Wi-Fi: $home. Finished masters and client copies go to the Drive folder \"GigRig recordings\" whenever the rig is home and free."
}

set_timer() {   # set_timer on|off
    [ -f "$CONF" ] || { say "Not set up."; exit 1; }
    { grep -v '^timer: ' "$CONF"; echo "timer: $1"; } > "$CONF.new" && mv "$CONF.new" "$CONF"
    if [ "$1" = on ]; then systemctl --user enable --now gigrig-drive-upload.timer 2>/dev/null
    else systemctl --user disable --now gigrig-drive-upload.timer 2>/dev/null; fi
    write_state "$1"
    say "Upload timer $1. Nothing was deleted anywhere."
}

do_remove() {
    systemctl --user disable --now gigrig-drive-upload.timer 2>/dev/null
    rm -f "$UNIT_DIR/gigrig-drive-upload.service" "$UNIT_DIR/gigrig-drive-upload.timer"
    systemctl --user daemon-reload 2>/dev/null
    command -v rclone > /dev/null 2>&1 && rclone config delete "$REMOTE" 2>/dev/null
    rm -f "$CONF" "$STATE" "$BASE/.lock"
    say "Removed. Files already in Google Drive stay there; nothing on the rig was touched (the notes of what went up stay in each recording's folder)."
}

do_status() {
    [ -f "$CONF" ] || { say "Not set up."; return; }
    say "Home Wi-Fi: $(conf_get home)   Timer: $(conf_get timer)   Drive folder: $(conf_get folder)"
    local w; w="$(why_not_home)$(why_busy)"
    say "Now: ${w:-free to upload}"
    say "Last upload: $(conf_get last)"
    say "Waiting to go up: $(waiting_count) file(s)"
    list_wanted | sed 's/^/   /'
}

case "${1:-status}" in
    setup)  do_setup ;;
    run)    do_run "${2:-}" ;;
    status) do_status ;;
    on|off) set_timer "$1" ;;
    remove) do_remove ;;
    *) sed -n '2,15p' "$0"; exit 1 ;;
esac
