#!/usr/bin/env bash
# Gig Rig: the rig's own Wi-Fi (13 Dec 2026, Tom's yes; docs/rig-wifi.md is the guide).
#
# Tom's wish: never think about Wi-Fi. At home the rig computer joins the home Wi-Fi as it always did (so Claude can
# still reach it over the internet). Anywhere the home Wi-Fi is not there, it makes its own private Wi-Fi, a "hotspot",
# and the tablet joins that by itself. One bookmark on the tablet works in both places: the hotspot takes the very address
# the home router gives the rig (so Chrome's remembered page opens at a gig too), and the computer's name.local works too.
#
#   sudo linux/rig-wifi.sh setup [--name NAME] [--password WORDS] [--country AU] [--host NAME]
#                                  make the hotspot's two set-ups and the start-up service (safe to run again; keeps the password)
#   linux/rig-wifi.sh status       how things stand (with sudo it also shows the password and a code the tablet's camera can read)
#   sudo linux/rig-wifi.sh try 20  the hotspot NOW for a test, for 20 minutes (1 to 240), then back to the home Wi-Fi BY ITSELF
#   sudo linux/rig-wifi.sh back    end a test now: hotspot off, home Wi-Fi back
#   sudo linux/rig-wifi.sh auto    (the usual) at each start: home Wi-Fi if it is there, else the hotspot
#   sudo linux/rig-wifi.sh always  at each start: always the hotspot (then Claude reaches the rig only by a network cable)
#   sudo linux/rig-wifi.sh never   no hotspot at all (back to how it was before; the home Wi-Fi comes back now)
#   sudo linux/rig-wifi.sh remove  undo everything this script made (the way back); your own Wi-Fi set-ups are never touched
#   sudo linux/rig-wifi.sh band 5  for a venue whose 2.4 GHz is packed: try 5 GHz first (band 2.4 = the usual, back again)
#   sudo linux/rig-wifi.sh password  change the hotspot's password (asks for it; or the app's Wi-Fi card on the rig's own screen)
#
# What the app may run as root with no password (one sudo rule, written by setup; nothing the app sends is part of the words):
#   gigrig-wifi app-show       the name, the password and a join code (an SVG picture, base64) for the rig's OWN screen
#   gigrig-wifi app-password   a new password read from the first line of what it is given (never from its words)
#   gigrig-wifi app-hotspot    the hotspot now (Tom's "Use rig Wi-Fi" button): "try 240" set going as its own job, so it
#                              comes back to the home Wi-Fi by itself after 4 hours at most (rule 3)
#   gigrig-wifi app-home       back to the home Wi-Fi now, ONLY if it is there ("seek-home", as its own job). Tom, 13 Dec
#                              2026: pressed by mistake at a gig it must never strand the tablet. The hotspot is off for
#                              about 15 seconds while it looks; no home Wi-Fi seen, or not joined, and it comes straight back.
#
# THE RULES (do not weaken them, a later Claude: the rig computer is reached by Claude over the home Wi-Fi):
#   1. Nothing here ever deletes or changes a Wi-Fi set-up it did not make. Its own two are named "GigRig hotspot ...".
#   2. The hotspot never starts by itself while the home Wi-Fi is joined. At a start it waits for the home Wi-Fi first,
#      and the home Wi-Fi must be gone for two whole minutes before the hotspot takes the radio from it.
#   3. Every test ("try") comes back to the home Wi-Fi by itself: the way back is booked BEFORE the hotspot starts.
#   4. A change of mode only acts at the next start, except "never" and "back", which only ever bring the home Wi-Fi back.
#   5. The password is never written anywhere the app or a report reads (only in NetworkManager's own root-only file).
#
# One radio, one job at a time: the computer's Wi-Fi is EITHER joined to the home network OR being the hotspot. (The
# MT7922 chip may allow both on one channel, but nothing here relies on it; "status" prints what the chip says.)
#
# CI tests it against a pretend NetworkManager: linux/rig-wifi-test.sh. Run as root except "status".

set -euo pipefail

ROOT="${GIGRIG_WIFI_ROOT:-}"                    # only the test sets this: every file goes under it
CONF_DIR="$ROOT/etc/gigrig-wifi"
CONF="$CONF_DIR/wifi.conf"
RUN_DIR="$ROOT/run/gigrig-wifi"
STATE="$RUN_DIR/state.txt"
HELPER="$ROOT/usr/local/sbin/gigrig-wifi"
UNIT="$ROOT/etc/systemd/system/gigrig-wifi.service"
MODPROBE="$ROOT/etc/modprobe.d/gigrig-wifi.conf"
DNSMASQ="$ROOT/etc/NetworkManager/dnsmasq-shared.d/gigrig-wifi.conf"
HOSTS="$ROOT/etc/hosts"
SUDOERS="$ROOT/etc/sudoers.d/gigrig-wifi"
LOG="$ROOT/var/log/gigrig-wifi.log"
CON5="GigRig hotspot 5 GHz"
CON24="GigRig hotspot 2.4 GHz"
# The hotspot's own address. It FOLLOWS the address the home router gives this computer (Tom, 13 Dec 2026: Chrome on his
# tablet remembers the rig's home address, he types "rig" and it finds the page). So the very same address works at home
# and on the hotspot. 10.42.0.1 until the home Wi-Fi has been seen. Set again by follow_home_address.
ADDRESS="10.42.0.1"
WAIT_HOME="${GIGRIG_WIFI_WAIT:-45}"             # seconds a start waits for the home Wi-Fi before it makes the hotspot
LOOK_EVERY="${GIGRIG_WIFI_LOOK_EVERY:-600}"     # with the hotspot on and nobody joined: look for home this often ...
LOOK_FOR="${GIGRIG_WIFI_LOOK_FOR:-3600}"        # ... for this long after a start (the router is slower than the rig after a power cut)
ROUNDS="${GIGRIG_WIFI_ROUNDS:-0}"               # the test runs the start-up loop this many times; 0 = for ever

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*" >&2; exit 1; }
logline() { mkdir -p "$(dirname "$LOG")"; echo "$(date '+%F %T') $*" >> "$LOG" 2>/dev/null || true; }

need_root() { [ -n "$ROOT" ] || [ "$(id -u)" -eq 0 ] || fail "Run it with sudo in front: sudo $0 $*"; }

conf_get() { [ -f "$CONF" ] && sed -n "s/^$1 *= *//p" "$CONF" | head -n 1 || true; }
hotspot_address() { local a; a="$(conf_get address)"; echo "${a:-$ADDRESS}"; }
conf_set() {   # conf_set key value: replaces the line, or adds it
    mkdir -p "$CONF_DIR"
    touch "$CONF"
    if grep -q "^$1 *=" "$CONF"; then sed -i "s|^$1 *=.*|$1 = $2|" "$CONF"; else echo "$1 = $2" >> "$CONF"; fi
}

wifi_dev() { nmcli -t -f DEVICE,TYPE device status 2>/dev/null | awk -F: '$2 == "wifi" { print $1; exit }'; }

# The active connection on the Wi-Fi that is NOT ours (the home Wi-Fi), or nothing.
home_active() {
    nmcli -t -f NAME,TYPE,DEVICE connection show --active 2>/dev/null \
        | awk -F: -v a="$CON5" -v b="$CON24" '$2 == "802-11-wireless" && $1 != a && $1 != b { print $1; exit }'
}
# Which of our two is on, or nothing.
hotspot_active() {
    nmcli -t -f NAME,TYPE,DEVICE connection show --active 2>/dev/null \
        | awk -F: -v a="$CON5" -v b="$CON24" '$1 == a || $1 == b { print $1; exit }'
}
# The networks this computer has joined before (its own Wi-Fi set-ups that join a network, not ours), one name each.
home_ssids() {
    local name
    nmcli -t -f NAME,TYPE connection show 2>/dev/null | awk -F: '$2 == "802-11-wireless" { print $1 }' | while IFS= read -r name; do
        [ "$name" = "$CON5" ] || [ "$name" = "$CON24" ] && continue
        [ "$(nmcli -g 802-11-wireless.mode connection show id "$name" 2>/dev/null)" = ap ] && continue
        printf '%s\n' "$(nmcli -g 802-11-wireless.ssid connection show id "$name" 2>/dev/null || true)"
    done
}
joined_count() {   # devices joined to the hotspot now (iw's own list; without iw, the devices the hotspot has heard from lately)
    local dev="$1" n
    if command -v iw > /dev/null 2>&1; then
        n="$(iw dev "$dev" station dump 2>/dev/null | grep -c '^Station' || true)"
    else
        n="$(ip neigh show dev "$dev" 2>/dev/null | grep -cE 'REACHABLE|STALE|DELAY|PROBE' || true)"
    fi
    echo "${n:-0}"
}

# The address the home router gave this computer, made the hotspot's own too (only our two set-ups change, rule 1).
# Only a home-network address (192.168.x, 10.x, 172.16-31.x) is followed. A router that hands out a different address
# each time is followed each time; a fixed one ("reserved" in the router's settings) never moves.
follow_home_address() {
    local dev cidr ip c
    dev="$(wifi_dev || true)"
    [ -n "$dev" ] && [ -n "$(home_active)" ] || return 0
    cidr="$(nmcli -g IP4.ADDRESS device show "$dev" 2>/dev/null | head -n 1 | cut -d'|' -f1 | tr -d ' ')"
    ip="${cidr%/*}"
    [[ "$ip" =~ ^(192\.168\.|10\.|172\.(1[6-9]|2[0-9]|3[01])\.) ]] || return 0
    [ "$ip" = "$(hotspot_address)" ] && return 0
    for c in "$CON5" "$CON24"; do nmcli connection modify id "$c" ipv4.addresses "$cidr" > /dev/null 2>&1 || true; done
    conf_set address "$ip"
    write_dns_names
    logline "the hotspot's address now follows home: $ip"
}

write_dns_names() {   # the hotspot's own name server answers gigrig.local and gigrig.lan with the hotspot's address
    local host; host="$(conf_get host)"; host="${host:-gigrig}"
    mkdir -p "$(dirname "$DNSMASQ")"
    printf 'address=/%s.local/%s\naddress=/%s.lan/%s\n' "$host" "$(hotspot_address)" "$host" "$(hotspot_address)" > "$DNSMASQ"
}

write_state() {   # write_state now [why] [band] [until]: the few words the app and "status" read (never the password)
    mkdir -p "$RUN_DIR"
    local dev; dev="$(wifi_dev || true)"
    {
        echo "mode: $(conf_get mode)"
        echo "now: $1"
        echo "name: $(conf_get name)"
        echo "address: $(hotspot_address)"
        echo "host: $(conf_get host)"
        echo "device: $dev"
        [ -n "${3:-}" ] && echo "band: $3"
        [ -n "${4:-}" ] && echo "until: $4"
        [ "$1" = hotspot ] || [ "$1" = trying ] && [ -n "$dev" ] && echo "joined: $(joined_count "$dev")"
        [ "$1" = home ] && echo "home: $(home_active || true)"
        [ -n "${2:-}" ] && echo "why: $2"
        echo "at: $(date +%s)"
    } > "$STATE.tmp"
    mv -f "$STATE.tmp" "$STATE"
}
state_get() { [ -f "$STATE" ] && sed -n "s/^$1: //p" "$STATE" | head -n 1 || true; }

band_of() { [ "$1" = "$CON5" ] && echo "5 GHz" || echo "2.4 GHz"; }

# The quietest of the three 2.4 GHz channels that do not overlap (1, 6, 11), from a scan made just before the hotspot
# starts (Tom, 13 Dec 2026: 2.4 GHz for its reach through a crowd). Every network heard counts against its own channel and
# the ones within four of it, the stronger the more. Prints 1, 6 or 11 (6 when nothing could be heard).
quietest_channel() {
    local dev="$1" heard
    heard="$(nmcli -t -f CHAN,SIGNAL device wifi list ifname "$dev" --rescan yes 2>/dev/null || true)"
    awk -F: 'BEGIN { s[1] = 0; s[6] = 0; s[11] = 0 }
             $1 ~ /^[0-9]+$/ && $1 <= 14 { for (c in s) { d = $1 - c; if (d < 0) d = -d; if (d <= 4) s[c] += 1 + $2 / 20 } }
             END { best = 6; for (c in s) if (s[c] < s[best] || (s[c] == s[best] && c + 0 < best)) best = c + 0; print best }' <<< "$heard"
}

# Bring the hotspot up. 2.4 GHz on its quietest channel (the usual, "band = 2.4"); with "band = 5" (a venue whose 2.4 GHz is
# packed: sudo linux/rig-wifi.sh band 5) 5 GHz first and 2.4 GHz if the chip will not have it (the W1's MT7922 refused 5 GHz on
# 13 Dec 2026: "Failed to start AP functionality"). Returns 1 if none would.
start_hotspot() {   # start_hotspot now-word [until]
    local dev c said="" ch list
    dev="$(wifi_dev)"
    [ -n "$dev" ] || { write_state failed "No Wi-Fi in this computer was found."; return 1; }
    if [ "$(conf_get band)" = 5 ]; then list=("$CON5" "$CON24"); else list=("$CON24"); fi
    for c in "${list[@]}"; do
        if [ "$c" = "$CON24" ]; then
            ch="$(quietest_channel "$dev")"
            nmcli connection modify id "$CON24" 802-11-wireless.channel "$ch" > /dev/null 2>&1 || true
        fi
        if said="$(timeout 60 nmcli --wait 40 connection up id "$c" ifname "$dev" 2>&1)"; then
            logline "hotspot on: $c${ch:+, channel $ch}"
            write_state "$1" "" "$(band_of "$c")${ch:+, channel $ch}" "${2:-}"
            return 0
        fi
        logline "hotspot $c would not start: $(echo "$said" | tail -n 1)"
    done
    write_state failed "The hotspot would not start: $(echo "$said" | tail -n 1)"
    return 1
}

stop_hotspot() {
    local c
    for c in "$CON5" "$CON24"; do nmcli connection down id "$c" > /dev/null 2>&1 || true; done
}

# The home Wi-Fi back: our hotspot off, and NetworkManager joins the best network it knows (as it would at a start).
back_home() {
    local dev i
    stop_hotspot
    dev="$(wifi_dev || true)"
    [ -n "$dev" ] && nmcli device connect "$dev" > /dev/null 2>&1 || true
    for ((i = 0; i < 30; i++)); do
        [ -n "$(home_active)" ] && { logline "home Wi-Fi back: $(home_active)"; follow_home_address; write_state home; return 0; }
        sleep 1
    done
    write_state stopped "The hotspot is off. The home Wi-Fi was not joined within 30 seconds (out of range, or the router is starting)."
    return 0
}

# With the hotspot on and nobody joined: is the home Wi-Fi there after all? (A power cut at home: the rig starts
# before the router.) About 30 seconds without the hotspot; it comes straight back if home is not seen.
look_for_home() {
    local dev seen ssid
    dev="$(wifi_dev)"
    logline "nobody joined: looking for the home Wi-Fi"
    stop_hotspot
    sleep 3
    nmcli device wifi rescan ifname "$dev" > /dev/null 2>&1 || true
    sleep 12
    seen="$(nmcli -t -f SSID device wifi list ifname "$dev" 2>/dev/null || true)"
    while IFS= read -r ssid || [ -n "$ssid" ]; do
        [ -n "$ssid" ] && grep -qxF -- "$ssid" <<< "$seen" && { back_home; [ -n "$(home_active)" ] && return 0; break; }
    done < <(home_ssids)
    start_hotspot hotspot || true
}

# ---- run by gigrig-wifi.service at every start ----
boot() {
    local mode dev i last=0 started=$SECONDS round=0 homes
    mode="$(conf_get mode)"
    mkdir -p "$RUN_DIR"
    for ((i = 0; i < 30; i++)); do dev="$(wifi_dev || true)"; [ -n "$dev" ] && break; sleep 1; done
    [ -n "${dev:-}" ] || { write_state failed "No Wi-Fi in this computer was found."; return 0; }
    case "$mode" in
        never)  write_state off "Switched off (sudo linux/rig-wifi.sh auto switches it back on)."; return 0 ;;
        always) start_hotspot hotspot || true ;;
        *)      homes="$(home_ssids)"
                if [ -n "$homes" ]; then
                    write_state waiting "Looking for the home Wi-Fi for $WAIT_HOME seconds."
                    for ((i = 0; i < WAIT_HOME; i++)); do [ -n "$(home_active)" ] && break; sleep 1; done
                fi
                if [ -n "$(home_active)" ]; then
                    sleep 5       # the router's address arrives a moment after joining
                    follow_home_address
                    write_state home
                    logline "start: home Wi-Fi joined ($(home_active)), no hotspot"
                else
                    start_hotspot hotspot || true
                fi ;;
    esac
    # Then every 30 seconds, for as long as the computer runs:
    #  - on the home Wi-Fi: if it has been gone for two minutes (the rig carried out of the house still running, or the
    #    router died) and nothing else is on the radio, the hotspot comes up (Tom: "as soon as I disconnect from my home
    #    network, it should become active"). A short drop never does it (rule 2: NetworkManager rejoins by itself).
    #  - on the hotspot: put it back if it drops, keep the count of joined devices fresh, and (auto only, nobody joined,
    #    within an hour of the hotspot coming up) look for home every ten minutes.
    #  - a "try" is left alone: it has its own way back.
    local gone=0
    while :; do
        round=$((round + 1))
        sleep 30
        mode="$(conf_get mode)"
        [ "$mode" = never ] && return 0
        if [ "$(state_get now)" = home ] || [ "$(state_get now)" = stopped ]; then
            if [ -n "$(home_active)" ]; then
                gone=0
                [ "$(state_get now)" = home ] || write_state home
                follow_home_address
            elif [ -n "$(hotspot_active)" ]; then
                gone=0          # a test (try) is on: leave it
            else
                gone=$((gone + 1))
                if [ "$gone" -ge 4 ] && [ "$mode" != never ]; then
                    logline "home Wi-Fi gone for two minutes: hotspot"
                    gone=0; started=$SECONDS; last=$SECONDS
                    start_hotspot hotspot || true
                fi
            fi
        elif [ "$(state_get now)" = trying ]; then
            # a test: its own timer brings home back; only the count of joined devices is kept fresh
            [ -n "$(hotspot_active)" ] && write_state trying "" "$(state_get band)" "$(state_get until)"
        elif [ -z "$(hotspot_active)" ]; then
            if [ -n "$(home_active)" ]; then write_state home
            else logline "hotspot was off: starting it again"; start_hotspot hotspot || true; fi
        else
            write_state hotspot "" "$(state_get band)"
            if [ "$mode" = auto ] && [ "$(state_get joined)" = 0 ] && [ -n "$(home_ssids)" ] \
               && [ $((SECONDS - started)) -lt "$LOOK_FOR" ] && [ $((SECONDS - last)) -ge "$LOOK_EVERY" ]; then
                last=$SECONDS
                look_for_home
            fi
        fi
        [ "$ROUNDS" -gt 0 ] && [ "$round" -ge "$ROUNDS" ] && return 0
    done
}

# ---- the password ----
# A good password for WPA2: 8 to 63 ordinary letters, numbers, spaces or signs (no accents), not starting or ending
# with a space (Tom types it on a tablet). Prints why not, or nothing.
password_problem() {
    local pw="$1"
    [ "${#pw}" -ge 8 ] || { echo "The password needs at least 8 letters."; return 0; }
    [ "${#pw}" -le 63 ] || { echo "The password can be at most 63 letters."; return 0; }
    LC_ALL=C grep -q '^[ -~]*$' <<< "$pw" || { echo "Only ordinary letters, numbers and signs (no accents or emoji)."; return 0; }
    case "$pw" in " "*|*" ") echo "The password cannot start or end with a space."; return 0 ;; esac
    return 0
}
current_password() { nmcli -s -g 802-11-wireless-security.psk connection show id "$CON5" 2>/dev/null || true; }
join_text() {   # the words a camera reads to join a Wi-Fi: WIFI:T:WPA;S:name;P:password;; with \ ; , : " escaped
    local n p
    n="$(sed 's/[\\;,:"]/\\&/g' <<< "$1")"
    p="$(sed 's/[\\;,:"]/\\&/g' <<< "$2")"
    printf 'WIFI:T:WPA;S:%s;P:%s;;' "$n" "$p"
}

set_password() {   # set_password new: both hotspot set-ups take it; a hotspot that is on starts again with it
    local pw="$1" why c
    [ -f "$CONF" ] || { echo "Not set up yet."; return 1; }
    why="$(password_problem "$pw")"
    [ -z "$why" ] || { echo "$why"; return 1; }
    for c in "$CON5" "$CON24"; do
        nmcli connection modify id "$c" wifi-sec.psk "$pw" > /dev/null 2>&1 || { echo "The hotspot set-up \"$c\" would not take it."; return 1; }
    done
    logline "password changed"
    # A hotspot that is on still uses the old one until it starts again. Done as its own job a moment later, so the screen
    # that asked hears "done" first, and a test's own way back (try) is left as it is.
    if [ -n "$(hotspot_active)" ]; then
        systemd-run --unit=gigrig-wifi-rejoin --on-active=3s --timer-property=AccuracySec=1s "$HELPER" rejoin > /dev/null 2>&1 \
            || logline "could not book the hotspot's restart: it takes the new password at its next start"
        echo "restarting"
    fi
    return 0
}

rejoin() {   # the hotspot that is on, started again (it then asks for the new password)
    local c now until
    c="$(hotspot_active)"
    [ -n "$c" ] || return 0
    now="$(state_get now)"; until="$(state_get until)"
    [ "$now" = trying ] || now=hotspot
    logline "hotspot restarting with the new password"
    nmcli connection down id "$c" > /dev/null 2>&1 || true
    start_hotspot "$now" "$until" || true
}

app_show() {   # for the app (the rig's own screen only): name, password, join code. Never written to a file.
    [ -f "$CONF" ] || { echo "error: Not set up yet."; return 1; }
    local name pw
    name="$(conf_get name)"
    pw="$(current_password)"
    [ -n "$pw" ] || { echo "error: The password could not be read."; return 1; }
    echo "name: $name"
    echo "password: $pw"
    if command -v qrencode > /dev/null 2>&1; then
        echo "code: $(qrencode -t SVG -m 2 -o - "$(join_text "$name" "$pw")" 2>/dev/null | base64 -w 0)"
    fi
    return 0
}

app_password() {   # for the app: the new password is the first line of what it is given, never one of its words
    local pw said
    IFS= read -r -t 5 pw || [ -n "${pw:-}" ] || { echo "error: No password arrived."; return 1; }
    if said="$(set_password "$pw")"; then echo "ok ${said}"; return 0; fi
    echo "error: $said"
    return 1
}

app_switch() {   # app_switch try|back: set going as its own job and answer at once (the app must not wait a minute)
    [ -f "$CONF" ] || { echo "error: Not set up yet."; return 1; }
    systemctl stop gigrig-wifi-now.service > /dev/null 2>&1 || true
    systemctl reset-failed gigrig-wifi-now.service > /dev/null 2>&1 || true
    if [ "$1" = try ]; then
        systemd-run --unit=gigrig-wifi-now --no-block "$HELPER" try 240 > /dev/null 2>&1 || { echo "error: The hotspot could not be started."; return 1; }
        logline "app: hotspot now (back home by itself in 4 hours at most)"
    else
        systemd-run --unit=gigrig-wifi-now --no-block "$HELPER" seek-home > /dev/null 2>&1 || { echo "error: The home Wi-Fi could not be asked for."; return 1; }
        logline "app: back to the home Wi-Fi"
    fi
    echo "ok"
}

# The timed way back of a "try" (rule 3). Away from home (nothing joined after 30 seconds) the hotspot comes straight back
# rather than after two minutes, so a test started at home and carried to a gig drops the tablet for under a minute.
timeup() {
    logline "the test's time is up"
    back_home
    [ -n "$(home_active)" ] || { logline "no home Wi-Fi: hotspot again"; start_hotspot hotspot || true; }
}

seek_home() {   # the app's "Back to home Wi-Fi": home only if it is really there, else the hotspot straight back
    systemctl stop gigrig-wifi-back.timer > /dev/null 2>&1 || true
    if [ -z "$(hotspot_active)" ]; then back_home; return 0; fi
    logline "app: looking for the home Wi-Fi"
    look_for_home
    if [ -n "$(home_active)" ]; then return 0; fi
    # Not found (or not joined): look_for_home has put the hotspot back. Say so, and keep a test's own way back if there was one.
    [ "$(state_get now)" = hotspot ] && write_state hotspot "Home Wi-Fi not found, so the rig's own Wi-Fi stayed on." "$(state_get band)"
    logline "app: home Wi-Fi not found, hotspot kept"
}

password_cmd() {   # sudo linux/rig-wifi.sh password: asks twice, then as app_password
    need_root password
    local a b said
    read -r -s -p "   New hotspot password: " a; echo
    read -r -s -p "   Once more: " b; echo
    [ "$a" = "$b" ] || fail "The two did not match. Nothing was changed."
    said="$(set_password "$a")" || fail "$said"
    ok "Password changed. The tablet must join again with the new one."
    show_code "$(conf_get name)" "$a"
}

write_sudo_rule() {   # the app may run exactly app-show and app-password as root, nothing else
    local user="${SUDO_USER:-}" tmp
    [ -n "$user" ] && [ "$user" != root ] || { note "Run setup with sudo from Tom's own log-in so the app can show and change the password."; return 0; }
    mkdir -p "$(dirname "$SUDOERS")"
    tmp="$(mktemp)"
    printf '%s ALL=(root) NOPASSWD: /usr/local/sbin/gigrig-wifi app-show, /usr/local/sbin/gigrig-wifi app-password, /usr/local/sbin/gigrig-wifi app-hotspot, /usr/local/sbin/gigrig-wifi app-home\n' "$user" > "$tmp"
    if [ -n "$ROOT" ] || visudo -cf "$tmp" > /dev/null 2>&1; then
        install -m 0440 "$tmp" "$SUDOERS"
        ok "The app may show and change the hotspot's password (on the rig's own screen)"
    else
        note "Could not write the rule that lets the app show the password. Everything else is set up."
    fi
    rm -f "$tmp"
}

# ---- set-up ----
make_profiles() {   # make_profiles dev name password address/prefix
    local c
    for c in "$CON5" "$CON24"; do nmcli connection delete id "$c" > /dev/null 2>&1 || true; done   # rule 1: only ours, by exact name
    nmcli connection add type wifi ifname "$1" con-name "$CON5" autoconnect no ssid "$2" \
        802-11-wireless.mode ap 802-11-wireless.band a 802-11-wireless.channel 36 802-11-wireless.powersave 2 \
        ipv4.method shared ipv4.addresses "$4" ipv6.method disabled \
        wifi-sec.key-mgmt wpa-psk wifi-sec.psk "$3" wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp wifi-sec.pmf 1 > /dev/null
    nmcli connection add type wifi ifname "$1" con-name "$CON24" autoconnect no ssid "$2" \
        802-11-wireless.mode ap 802-11-wireless.band bg 802-11-wireless.channel 6 802-11-wireless.powersave 2 \
        ipv4.method shared ipv4.addresses "$4" ipv6.method disabled \
        wifi-sec.key-mgmt wpa-psk wifi-sec.psk "$3" wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp wifi-sec.pmf 1 > /dev/null
}

set_host_name() {   # the name the tablet's bookmark uses (gigrig.local); the old one is kept for "remove"
    local want="$1" was
    was="$(hostname 2>/dev/null || true)"
    [ "$was" = "$want" ] && return 0
    [ -n "$(conf_get oldhost)" ] || conf_set oldhost "$was"
    hostnamectl set-hostname "$want" 2>/dev/null || { note "Could not set the computer's name to $want."; return 0; }
    if [ -f "$HOSTS" ] && grep -q '^127\.0\.1\.1' "$HOSTS"; then sed -i "s/^127\.0\.1\.1.*/127.0.1.1\t$want/" "$HOSTS"
    elif [ -f "$HOSTS" ]; then printf '127.0.1.1\t%s\n' "$want" >> "$HOSTS"; fi
    ok "The computer is now called $want, so the tablet finds it as $want.local"
}

setup() {
    need_root setup
    local name="" pw="" country="AU" host="" dev old
    while [ $# -gt 0 ]; do
        case "$1" in
            --name) name="$2"; shift 2 ;;
            --password) pw="$2"; shift 2 ;;
            --country) country="$2"; shift 2 ;;
            --host) host="$2"; shift 2 ;;
            *) fail "Unknown word: $1" ;;
        esac
    done
    command -v nmcli > /dev/null || fail "NetworkManager (nmcli) is not here. This is for Ubuntu Desktop."
    dev="$(wifi_dev)"
    [ -n "$dev" ] || fail "No Wi-Fi was found in this computer."
    [ -n "$name" ] || name="$(conf_get name)"
    [ -n "$name" ] || name="GigRig"
    [ "${#name}" -le 32 ] || fail "The Wi-Fi name can be at most 32 letters."
    if [ -z "$pw" ]; then
        old="$(current_password)"
        if [ -n "$old" ]; then pw="$old"
        else pw="$(head -c 600 /dev/urandom | LC_ALL=C tr -dc 'abcdefghjkmnpqrstuvwxyz23456789')"; pw="${pw:0:12}"; fi
    fi
    [ -z "$(password_problem "$pw")" ] || fail "$(password_problem "$pw")"
    # The computer keeps its own name unless --host asks for another (a new name is a change Claude's remote connection
    # may show; the address that follows home is the main bookmark, the name only a second way).
    [ -n "$host" ] || host="$(conf_get host)"
    [ -n "$host" ] || host="$(hostname 2>/dev/null | tr 'A-Z' 'a-z')"
    [[ "$host" =~ ^[a-z0-9-]{1,40}$ ]] || fail "The computer's name may hold only small letters, numbers and -."

    say "The rig's own Wi-Fi"
    [ -n "$(conf_get mode)" ] || conf_set mode auto
    [ -n "$(conf_get band)" ] || conf_set band 2.4
    conf_set name "$name"
    conf_set country "$country"
    conf_set host "$host"
    [ -n "$(conf_get address)" ] || conf_set address "$ADDRESS"
    chmod 644 "$CONF"
    make_profiles "$dev" "$name" "$pw" "$(hotspot_address)/24"
    follow_home_address
    ok "Two hotspot set-ups made: \"$CON5\" and \"$CON24\" (same name and password; neither starts by itself)"

    # The country decides which 5 GHz channels a hotspot may use. Channel 36 is allowed in Australia.
    mkdir -p "$(dirname "$MODPROBE")"
    echo "options cfg80211 ieee80211_regdom=$country" > "$MODPROBE"
    iw reg set "$country" > /dev/null 2>&1 || true
    ok "Wi-Fi country: $country"

    # The tablet's one bookmark: the hotspot's own name server answers gigrig.local, and the computer's own name answers
    # it on any network (Avahi, Ubuntu's own). Both, because older tablets ask one way and newer ones the other.
    write_dns_names
    if [ -z "$ROOT" ]; then
        command -v avahi-daemon > /dev/null || { apt-get install -y avahi-daemon > /dev/null && ok "Avahi installed"; }
        systemctl enable --now avahi-daemon > /dev/null 2>&1 || note "Avahi could not be started: gigrig.local may only work on the hotspot."
        command -v qrencode > /dev/null || apt-get install -y qrencode > /dev/null 2>&1 || true
        # iw counts the devices joined to the hotspot. Without that count the rig would think nobody had joined and go
        # looking for home now and then in the first hour (13 Dec 2026: the W1 had no iw).
        command -v iw > /dev/null || apt-get install -y iw > /dev/null 2>&1 || note "iw could not be installed: joined devices are counted another way."
    fi
    [ "$host" = "$(hostname 2>/dev/null | tr 'A-Z' 'a-z')" ] || set_host_name "$host"

    mkdir -p "$(dirname "$HELPER")" "$(dirname "$UNIT")"
    cp "$0" "$HELPER"
    chmod 755 "$HELPER"
    cat > "$UNIT" << EOF
[Unit]
Description=Gig Rig: the rig's own Wi-Fi (the home Wi-Fi at home, its own hotspot anywhere else)
After=NetworkManager.service
Wants=NetworkManager.service

[Service]
Type=simple
ExecStart=/usr/local/sbin/gigrig-wifi boot
Restart=on-failure
RestartSec=10

[Install]
WantedBy=multi-user.target
EOF
    systemctl daemon-reload > /dev/null 2>&1 || true
    systemctl enable gigrig-wifi.service > /dev/null 2>&1 || true
    write_sudo_rule
    ok "Starts by itself at every start (mode: $(conf_get mode))"
    logline "setup: name $name, country $country, host $host, mode $(conf_get mode)"
    echo
    echo "   Hotspot name:   $name"
    echo "   Password:       $pw"
    echo "   Tablet address: http://$(hotspot_address):8080 (the same at home and on the hotspot), or http://$host.local:8080"
    echo
    echo "   Nothing changed in your Wi-Fi now. From the next start: the home Wi-Fi if it is there, else the hotspot."
    echo "   To try the hotspot now for 20 minutes:  sudo $0 try 20"
    show_code "$name" "$pw"
}

show_code() {   # a picture the tablet's camera can read to join (only if qrencode is installed)
    command -v qrencode > /dev/null 2>&1 || return 0
    echo "   Or point the tablet's camera at this to join:"
    qrencode -t ansiutf8 "$(join_text "$1" "$2")" || true
}

set_band() {   # band 2.4 (the usual) or band 5; acts the next time the hotspot starts
    need_root band
    [ -f "$CONF" ] || fail "Not set up yet: run  sudo $0 setup  first."
    case "${1:-}" in
        2.4|2) conf_set band 2.4; ok "The hotspot uses 2.4 GHz, on the quietest of channels 1, 6 and 11 (the usual: it reaches further through a crowd)." ;;
        5)     conf_set band 5;   ok "The hotspot tries 5 GHz first (for a venue whose 2.4 GHz is packed), and 2.4 GHz if the chip will not."
               note "The W1's chip refused a 5 GHz hotspot on 13 Dec 2026, so expect 2.4 GHz anyway." ;;
        *)     fail "Say  band 2.4  or  band 5." ;;
    esac
    logline "band: $(conf_get band)"
}

set_mode() {
    need_root "$1"
    [ -f "$CONF" ] || fail "Not set up yet: run  sudo $0 setup  first."
    conf_set mode "$1"
    logline "mode: $1"
    case "$1" in
        auto)   ok "From the next start: the home Wi-Fi if it is there, else the hotspot." ;;
        always) ok "From the next start: always the hotspot."
                note "Then Claude can reach the rig only through a network cable (Ethernet)." ;;
        never)  [ -n "$(hotspot_active)" ] && back_home
                write_state off "Switched off (sudo linux/rig-wifi.sh auto switches it back on)."
                ok "No hotspot from now on." ;;
    esac
}

try_now() {
    need_root try
    [ -f "$CONF" ] || fail "Not set up yet: run  sudo $0 setup  first."
    local minutes="${1:-20}" until
    [[ "$minutes" =~ ^[0-9]+$ ]] && [ "$minutes" -ge 1 ] && [ "$minutes" -le 240 ] || fail "Minutes must be 1 to 240."
    # Rule 3: book the way back FIRST, as its own job, so it happens even if this window or the connection goes.
    systemctl stop gigrig-wifi-back.timer > /dev/null 2>&1 || true
    systemctl reset-failed gigrig-wifi-back.service > /dev/null 2>&1 || true
    systemd-run --unit=gigrig-wifi-back --on-active="${minutes}m" --timer-property=AccuracySec=5s "$HELPER" timeup > /dev/null \
        || fail "Could not book the way back, so the hotspot was not started."
    until=$(( $(date +%s) + minutes * 60 ))
    logline "try: hotspot for $minutes minutes"
    echo "   The hotspot starts now, for $minutes minutes. Then this computer goes back to the home Wi-Fi by itself."
    echo "   (If Claude reached this computer over the home Wi-Fi, it loses it until then.)"
    sleep 2
    start_hotspot trying "$until" || { back_home; fail "The hotspot would not start: $(state_get why)"; }
    ok "Hotspot on: $(conf_get name) ($(state_get band)). Back at $(date -d "@$until" '+%-I:%M %p' 2>/dev/null || echo "$until")."
}

back() {
    need_root back
    systemctl stop gigrig-wifi-back.timer > /dev/null 2>&1 || true
    logline "back"
    back_home
    ok "Hotspot off. Now: $(state_get now) $(state_get home)"
}

remove() {
    need_root remove
    say "Taking the rig's own Wi-Fi away"
    systemctl stop gigrig-wifi-back.timer gigrig-wifi.service > /dev/null 2>&1 || true
    systemctl disable gigrig-wifi.service > /dev/null 2>&1 || true
    back_home
    local c old
    for c in "$CON5" "$CON24"; do nmcli connection delete id "$c" > /dev/null 2>&1 || true; done
    old="$(conf_get oldhost)"
    if [ -n "$old" ] && [ -z "$ROOT" ]; then
        hostnamectl set-hostname "$old" 2>/dev/null || true
        [ -f "$HOSTS" ] && sed -i "s/^127\.0\.1\.1.*/127.0.1.1\t$old/" "$HOSTS"
        ok "The computer's name is $old again"
    fi
    rm -f "$UNIT" "$HELPER" "$MODPROBE" "$DNSMASQ" "$CONF" "$SUDOERS"
    rmdir "$CONF_DIR" 2>/dev/null || true
    rm -rf "$RUN_DIR"
    systemctl daemon-reload > /dev/null 2>&1 || true
    logline "removed"
    ok "Removed. Your own Wi-Fi set-ups were not touched."
}

status() {
    say "The rig's own Wi-Fi"
    if [ ! -f "$CONF" ]; then echo "   Not set up (sudo linux/rig-wifi.sh setup)."; return 0; fi
    local dev pw
    dev="$(wifi_dev || true)"
    echo "   Mode:        $(conf_get mode)   (auto = home Wi-Fi at home, hotspot anywhere else)"
    echo "   Band:        $(conf_get band) GHz"
    echo "   Now:         $(state_get now) $(state_get band) $(state_get home)"
    [ -n "$(state_get why)" ] && echo "   Why:         $(state_get why)"
    [ -n "$(state_get until)" ] && echo "   Back home at $(date -d "@$(state_get until)" '+%-I:%M %p' 2>/dev/null || state_get until)"
    echo "   Hotspot:     $(conf_get name), address $(hotspot_address) (the same as at home), or http://$(conf_get host).local:8080"
    [ -n "$dev" ] && [ -n "$(hotspot_active)" ] && echo "   Joined now:  $(joined_count "$dev")"
    echo "   Wi-Fi chip:  ${dev:-none found}"
    if [ "$(id -u)" -eq 0 ] || [ -n "$ROOT" ]; then
        pw="$(current_password)"
        echo "   Password:    ${pw:-(not readable)}"
        show_code "$(conf_get name)" "$pw"
    else
        echo "   Password:    sudo $0 status  shows it"
    fi
    if command -v iw > /dev/null 2>&1; then
        echo "   What the chip says it can do at once:"
        iw list 2>/dev/null | sed -n '/valid interface combinations/,/^[[:space:]]*$/p' | sed 's/^/      /' | head -n 8 || true
    fi
    [ -f "$LOG" ] && { echo "   Last lines of $LOG:"; tail -n 5 "$LOG" | sed 's/^/      /'; }
    return 0
}

case "${1:-status}" in
    setup)  shift; setup "$@" ;;
    status) status ;;
    try)    try_now "${2:-20}" ;;
    back)   back ;;
    auto|always|never) set_mode "$1" ;;
    band)   set_band "${2:-}" ;;
    remove) remove ;;
    boot)   need_root boot; boot ;;
    password)     password_cmd ;;
    app-show)     need_root app-show; app_show ;;
    app-password) need_root app-password; app_password ;;
    rejoin)       need_root rejoin; rejoin ;;
    timeup)       need_root timeup; timeup ;;
    seek-home)    need_root seek-home; seek_home ;;
    app-hotspot)  need_root app-hotspot; app_switch try ;;
    app-home)     need_root app-home; app_switch back ;;
    *)      sed -n '2,40p' "$0"; exit 1 ;;
esac
