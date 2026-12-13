#!/usr/bin/env bash
# Gig Rig: the test of linux/rig-wifi.sh that CI runs (it is never run on the rig).
#
# It runs the script against a pretend NetworkManager (a small nmcli made here, which keeps its "Wi-Fi set-ups" and
# "networks in range" as files) and proves the rules at the top of rig-wifi.sh: the home Wi-Fi is never dropped for
# the hotspot at a start, Tom's own set-ups are never touched, a test always comes back by itself, 2.4 GHz takes the quietest
# channel (5 GHz by choice, falling back), the hotspot takes the home address, and the password never reaches a file the app reads.
#
#   linux/rig-wifi-test.sh
#
# Needs no root. Everything it makes is under one temporary folder.

# shellcheck disable=SC2034     # the checks below are run by "eval", which shellcheck can not see into
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="$HERE/rig-wifi.sh"
WORK="$(mktemp -d /tmp/gigrig-wifi-test.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
fails=0

ok()   { printf 'PASS  %s\n' "$1"; }
bad()  { printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

FAKE="$WORK/fake"
BIN="$WORK/bin"
mkdir -p "$BIN"

# ---- the pretend programs ----
cat > "$BIN/nmcli" << 'EOF'
#!/usr/bin/env bash
# A pretend nmcli: set-ups are folders under $FAKE/saved/<name>/ with one file per setting; the one in use is in $FAKE/active.
F="$FAKE"; mkdir -p "$F/saved"; touch "$F/active" "$F/seen"
echo "nmcli $*" >> "$F/calls"
case "$*" in *CHAN,SIGNAL*) CHANS=1 ;; esac
args=("$@"); i=0
while [ "${args[$i]:-}" = -t ] || [ "${args[$i]:-}" = -f ] || [ "${args[$i]:-}" = -g ] || [ "${args[$i]:-}" = -s ] || [ "${args[$i]:-}" = --wait ]; do
    case "${args[$i]}" in -f|-g|--wait) [ "${args[$i]}" = -g ] && G="${args[$((i+1))]}"; i=$((i+2)) ;; *) i=$((i+1)) ;; esac
done
set -- "${args[@]:$i}"
get() { cat "$F/saved/$1/$2" 2>/dev/null || true; }
case "$1 $2" in
    "device status") echo "wlp1s0:wifi"; echo "enp2s0:ethernet" ;;
    "device show")    [ -s "$F/active" ] && [ "$(get "$(cat "$F/active")" 802-11-wireless.mode)" != ap ] && cat "$F/homeip" 2>/dev/null; true ;;
    "device connect") for d in "$F"/saved/*/; do n="$(basename "$d")"
                          [ "$(get "$n" autoconnect)" != no ] && grep -qxF "$(get "$n" 802-11-wireless.ssid)" "$F/seen" && { echo "$n" > "$F/active"; exit 0; }
                      done; exit 10 ;;
    "device wifi")    if [ "$3" = list ] && [ -n "${CHANS:-}" ]; then cat "$F/chans" 2>/dev/null; elif [ "$3" = list ]; then cat "$F/seen"; fi; true ;;
    "connection show")
        if [ "${3:-}" = --active ]; then [ -s "$F/active" ] && echo "$(cat "$F/active"):802-11-wireless:wlp1s0"; exit 0; fi
        if [ "${3:-}" = id ]; then [ -d "$F/saved/$4" ] || exit 10; get "$4" "$G"; exit 0; fi
        for d in "$F"/saved/*/; do [ -d "$d" ] && echo "$(basename "$d"):802-11-wireless"; done; true ;;
    "connection add")
        shift 2; name=""; declare -A kv=()
        while [ $# -gt 0 ]; do kv["$1"]="$2"; [ "$1" = con-name ] && name="$2"; shift 2; done
        mkdir -p "$F/saved/$name"
        for k in "${!kv[@]}"; do key="$k"; [ "$k" = ssid ] && key=802-11-wireless.ssid; [ "$k" = wifi-sec.psk ] && key=802-11-wireless-security.psk
            printf '%s' "${kv[$k]}" > "$F/saved/$name/$key"; done ;;
    "connection modify") key="$5"; [ "$key" = wifi-sec.psk ] && key=802-11-wireless-security.psk; printf '%s' "$6" > "$F/saved/$4/$key" ;;
    "connection delete") [ -d "$F/saved/$4" ] || exit 10; rm -rf "${F:?}/saved/$4" ;;
    "connection up")
        [ -d "$F/saved/$4" ] || exit 10
        if [ "$(get "$4" 802-11-wireless.mode)" = ap ]; then
            [ "$(get "$4" 802-11-wireless.band)" = a ] && [ -f "$F/fail5" ] && { echo "Error: 5 GHz refused"; exit 4; }
            [ -f "$F/failall" ] && { echo "Error: AP mode refused"; exit 4; }
        fi
        echo "$4" > "$F/active" ;;
    "connection down") [ "$(cat "$F/active")" = "$4" ] && : > "$F/active"; true ;;
    *) true ;;
esac
EOF
printf '#!/bin/sh\necho "$*" >> "$FAKE/systemd-run"; echo "systemd-run $*" >> "$FAKE/calls"\n' > "$BIN/systemd-run"
printf '#!/bin/sh\nexit 0\n' > "$BIN/systemctl"
printf '#!/bin/sh\n[ -f "$FAKE/onsleep" ] && sh "$FAKE/onsleep"\nexit 0\n' > "$BIN/sleep"
printf '#!/bin/sh\nexit 0\n' > "$BIN/hostnamectl"
printf '#!/bin/sh\n[ "$3" = station ] && [ -f "$FAKE/station" ] && echo "Station aa:bb (on wlp1s0)"\nexit 0\n' > "$BIN/iw"
printf '#!/bin/sh\necho w1\n' > "$BIN/hostname"
printf '#!/bin/sh\nfor a; do last="$a"; done; echo "$last" > "$FAKE/qrtext"; echo "<svg>code</svg>"\n' > "$BIN/qrencode"
printf '#!/bin/sh\nshift; "$@"\n' > "$BIN/timeout"      # no real waiting in the pretend world
chmod +x "$BIN"/*

export PATH="$BIN:$PATH" FAKE SUDO_USER=tom GIGRIG_WIFI_ROOT="$WORK/root" GIGRIG_WIFI_WAIT=3 GIGRIG_WIFI_ROUNDS=1 GIGRIG_WIFI_LOOK_EVERY=0
STATE="$GIGRIG_WIFI_ROOT/run/gigrig-wifi/state.txt"
CONF="$GIGRIG_WIFI_ROOT/etc/gigrig-wifi/wifi.conf"
mkdir -p "$GIGRIG_WIFI_ROOT/etc"

fresh() {   # a world with Tom's home Wi-Fi saved; $1 = in range (yes/no)
    rm -rf "$FAKE" "$GIGRIG_WIFI_ROOT"; mkdir -p "$FAKE/saved/Home" "$GIGRIG_WIFI_ROOT/etc"
    printf 'Booth Home' > "$FAKE/saved/Home/802-11-wireless.ssid"
    printf 'homepass1' > "$FAKE/saved/Home/802-11-wireless-security.psk"
    printf '192.168.1.23/24' > "$FAKE/homeip"
    : > "$FAKE/seen"; : > "$FAKE/active"
    if [ "$1" = yes ]; then echo "Booth Home" > "$FAKE/seen"; echo Home > "$FAKE/active"; fi
}
home_untouched() { [ "$(cat "$FAKE/saved/Home/802-11-wireless.ssid")" = "Booth Home" ] && [ "$(cat "$FAKE/saved/Home/802-11-wireless-security.psk")" = homepass1 ]; }
now() { sed -n 's/^now: //p' "$STATE"; }
active() { cat "$FAKE/active"; }

echo "== set-up"
fresh yes
"$SCRIPT" setup --name "TestRig" > "$WORK/setup.txt" 2>&1 || { cat "$WORK/setup.txt"; bad "setup ran"; }
check "both hotspot set-ups are made" '[ -d "$FAKE/saved/GigRig hotspot 5 GHz" ] && [ -d "$FAKE/saved/GigRig hotspot 2.4 GHz" ]'
check "neither starts by itself" '[ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/autoconnect")" = no ] && [ "$(cat "$FAKE/saved/GigRig hotspot 2.4 GHz/autoconnect")" = no ]'
check "setting up changed nothing in the Wi-Fi in use" '[ "$(active)" = Home ]'
check "Tom's own Wi-Fi set-up is untouched" home_untouched
PW="$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")"
check "a password of 12 letters was made" '[ "${#PW}" -eq 12 ]'
check "the hotspot takes the home address (Chrome's remembered page works at a gig)" 'grep -q "^address = 192.168.1.23$" "$CONF" && [ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/ipv4.addresses")" = 192.168.1.23/24 ]'
check "mode starts as auto" 'grep -q "^mode = auto$" "$CONF"'
"$SCRIPT" setup > /dev/null 2>&1
check "setting up again keeps the password" '[ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")" = "$PW" ]'
check "the password is not in the set-up file the app reads" '! grep -qF "$PW" "$CONF"'

echo "== a start at home"
"$SCRIPT" boot > /dev/null 2>&1
check "the home Wi-Fi stays joined" '[ "$(active)" = Home ] && [ "$(now)" = home ]'
check "the hotspot was never started at home" '! grep -q "connection up id GigRig" "$FAKE/calls"'

echo "== carried out of the house still running (the home Wi-Fi goes)"
printf ': > "$FAKE/active"; : > "$FAKE/seen"\n' > "$FAKE/onsleep"
echo Home > "$FAKE/active"; echo "Booth Home" > "$FAKE/seen"; : > "$FAKE/calls"
GIGRIG_WIFI_ROUNDS=3 "$SCRIPT" boot > /dev/null 2>&1
check "a minute and a half without it: still no hotspot" '! grep -q "connection up id GigRig" "$FAKE/calls"'
echo Home > "$FAKE/active"; echo "Booth Home" > "$FAKE/seen"
GIGRIG_WIFI_ROUNDS=4 "$SCRIPT" boot > /dev/null 2>&1
check "two minutes without it: the hotspot comes up by itself" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = hotspot ]'
rm -f "$FAKE/onsleep"

echo "== a start away from home"
cp -r "$FAKE/saved" "$WORK/saved"; fresh no; rm -rf "$FAKE/saved"; cp -r "$WORK/saved" "$FAKE/saved"
"$SCRIPT" setup > /dev/null 2>&1
"$SCRIPT" boot > /dev/null 2>&1
check "the hotspot comes up on 2.4 GHz (the usual: reaches further through a crowd)" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = hotspot ] && grep -q "^band: 2.4 GHz, channel " "$STATE"'
check "the password never reaches the state file" '! grep -qF "$PW" "$STATE"'
printf '1:80\n1:60\n6:70\n6:40\n11:20\n36:90\n' > "$FAKE/chans"; : > "$FAKE/active"
"$SCRIPT" boot > /dev/null 2>&1
check "it takes the quietest of channels 1, 6 and 11" '[ "$(cat "$FAKE/saved/GigRig hotspot 2.4 GHz/802-11-wireless.channel")" = 11 ] && grep -q "^band: 2.4 GHz, channel 11$" "$STATE"'
printf '11:90\n10:80\n9:70\n' > "$FAKE/chans"; : > "$FAKE/active"
"$SCRIPT" boot > /dev/null 2>&1
check "a busy channel 11 moves it to channel 1" '[ "$(cat "$FAKE/saved/GigRig hotspot 2.4 GHz/802-11-wireless.channel")" = 1 ]'
rm -f "$FAKE/chans"
"$SCRIPT" band 5 > /dev/null 2>&1; : > "$FAKE/active"
"$SCRIPT" boot > /dev/null 2>&1
check "band 5: 5 GHz first" '[ "$(active)" = "GigRig hotspot 5 GHz" ] && grep -q "^band: 5 GHz$" "$STATE"'
: > "$FAKE/active"; touch "$FAKE/fail5"
"$SCRIPT" boot > /dev/null 2>&1
check "band 5 refused by the chip: 2.4 GHz instead" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && grep -q "^band: 2.4 GHz" "$STATE"'
: > "$FAKE/active"; touch "$FAKE/failall"
"$SCRIPT" boot > /dev/null 2>&1
check "neither will start: it says failed, and why" '[ "$(now)" = failed ] && grep -q "^why: .*refused" "$STATE"'
rm -f "$FAKE/fail5" "$FAKE/failall"
"$SCRIPT" band 2.4 > /dev/null 2>&1
check "band 2.4: back to the usual" 'grep -q "^band = 2.4$" "$CONF"' 

echo "== the home router comes up after the rig (a power cut)"
: > "$FAKE/active"
"$SCRIPT" boot > /dev/null 2>&1      # one round: hotspot up, nobody joined, home now in range -> back home
echo "Booth Home" > "$FAKE/seen"; : > "$FAKE/active"; : > "$FAKE/calls"
GIGRIG_WIFI_ROUNDS=2 "$SCRIPT" boot > /dev/null 2>&1
check "with nobody joined, it finds the home Wi-Fi again" '[ "$(active)" = Home ] && [ "$(now)" = home ]'
: > "$FAKE/seen"; : > "$FAKE/active"; touch "$FAKE/station"
GIGRIG_WIFI_ROUNDS=2 "$SCRIPT" boot > /dev/null 2>&1
echo "Booth Home" > "$FAKE/seen"; : > "$FAKE/calls"
GIGRIG_WIFI_ROUNDS=2 "$SCRIPT" boot > /dev/null 2>&1
check "with the tablet joined, it never goes looking (no gap at a gig)" '! grep -q "wifi rescan" "$FAKE/calls"'
mv "$BIN/iw" "$WORK/iw.away"
printf '#!/bin/sh\n[ -f "$FAKE/station" ] && echo "10.42.0.5 lladdr aa:bb REACHABLE"\nexit 0\n' > "$BIN/ip"; chmod +x "$BIN/ip"
: > "$FAKE/calls"
GIGRIG_WIFI_ROUNDS=2 "$SCRIPT" boot > /dev/null 2>&1
check "without iw, a joined tablet is still counted (no gap at a gig)" '! grep -q "wifi rescan" "$FAKE/calls" && grep -q "^joined: 1$" "$STATE"'
rm -f "$BIN/ip"; mv "$WORK/iw.away" "$BIN/iw"
rm -f "$FAKE/station"

echo "== a test at home"
fresh yes; cp -r "$WORK/saved/." "$FAKE/saved/"
"$SCRIPT" setup > /dev/null 2>&1
: > "$FAKE/calls"
"$SCRIPT" try 20 > /dev/null 2>&1
check "the way back runs timeup" 'grep -q "gigrig-wifi-back .* timeup" "$FAKE/systemd-run"'
check "the way back was booked BEFORE the hotspot started" '[ "$(grep -n "^systemd-run" "$FAKE/calls" | head -n1 | cut -d: -f1)" -lt "$(grep -n "connection up id GigRig" "$FAKE/calls" | head -n1 | cut -d: -f1)" ]'
check "the hotspot is on for the test" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = trying ] && grep -q "^until: " "$STATE"'
"$SCRIPT" back > /dev/null 2>&1
check "back: the home Wi-Fi is joined again" '[ "$(active)" = Home ] && [ "$(now)" = home ]'
check "refuses minutes out of range" '! "$SCRIPT" try 999 > /dev/null 2>&1'

: > "$FAKE/seen"; : > "$FAKE/active"
"$SCRIPT" try 20 > /dev/null 2>&1
"$SCRIPT" timeup > /dev/null 2>&1
check "time up away from home: the hotspot comes straight back" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = hotspot ]'
echo "Booth Home" > "$FAKE/seen"
"$SCRIPT" timeup > /dev/null 2>&1
check "time up at home: the home Wi-Fi" '[ "$(active)" = Home ] && [ "$(now)" = home ]'

: > "$FAKE/seen"; "$SCRIPT" try 20 > /dev/null 2>&1
"$SCRIPT" seek-home > /dev/null 2>&1
check "Back to home Wi-Fi away from home: the rig's own Wi-Fi stays on, and says why" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = hotspot ] && grep -q "^why: Home Wi-Fi not found" "$STATE"'
echo "Booth Home" > "$FAKE/seen"
"$SCRIPT" seek-home > /dev/null 2>&1
check "Back to home Wi-Fi at home: the home Wi-Fi" '[ "$(active)" = Home ] && [ "$(now)" = home ]'

echo "== modes"
"$SCRIPT" never > /dev/null 2>&1
: > "$FAKE/seen"; : > "$FAKE/active"; : > "$FAKE/calls"
"$SCRIPT" boot > /dev/null 2>&1
check "never: no hotspot even away from home" '! grep -q "connection up id GigRig" "$FAKE/calls" && [ "$(now)" = off ]'
"$SCRIPT" always > /dev/null 2>&1
echo "Booth Home" > "$FAKE/seen"; echo Home > "$FAKE/active"
check "always: nothing changes until the next start" '[ "$(active)" = Home ]'
"$SCRIPT" boot > /dev/null 2>&1
check "always: the hotspot at the start" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ]'
"$SCRIPT" auto > /dev/null 2>&1

echo "== the password from the app (the rig's own screen)"
SUDOERS="$GIGRIG_WIFI_ROOT/etc/sudoers.d/gigrig-wifi"
check "setup wrote the sudo rule for exactly the four app words" 'grep -qx "tom ALL=(root) NOPASSWD: /usr/local/sbin/gigrig-wifi app-show, /usr/local/sbin/gigrig-wifi app-password, /usr/local/sbin/gigrig-wifi app-hotspot, /usr/local/sbin/gigrig-wifi app-home" "$SUDOERS"'
: > "$FAKE/systemd-run"
"$SCRIPT" app-hotspot > "$WORK/hs.txt" 2>&1
check "app-hotspot sets a 4-hour try going as its own job and answers at once" 'grep -q "^ok" "$WORK/hs.txt" && grep -q "gigrig-wifi-now --no-block .* try 240" "$FAKE/systemd-run"'
"$SCRIPT" app-home > /dev/null 2>&1
check "app-home sets the way back going as its own job" 'grep -q "gigrig-wifi-now --no-block .* seek-home" "$FAKE/systemd-run"'
PW="$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")"
"$SCRIPT" app-show > "$WORK/show.txt" 2>&1
check "app-show gives the name, the password and a join code" 'grep -qx "name: GigRig" "$WORK/show.txt" && grep -qx "password: $PW" "$WORK/show.txt" && grep -qx "code: $(printf "<svg>code</svg>\n" | base64 -w 0)" "$WORK/show.txt"'
: > "$FAKE/systemd-run"
check "app-password refuses a short one and changes nothing" '! echo "short" | "$SCRIPT" app-password > "$WORK/pw.txt" 2>&1 && grep -q "^error: .*at least 8" "$WORK/pw.txt" && [ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")" = "$PW" ]'
check "app-password refuses a space at the end" '! echo "longenough " | "$SCRIPT" app-password > /dev/null 2>&1'
check "app-password takes no password from its words" '! "$SCRIPT" app-password "words1234" < /dev/null > /dev/null 2>&1 && [ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")" = "$PW" ]'
echo "Booth;Rig 1" | "$SCRIPT" app-password > "$WORK/pw.txt" 2>&1
check "app-password: both set-ups take the new one" '[ "$(cat "$FAKE/saved/GigRig hotspot 5 GHz/802-11-wireless-security.psk")" = "Booth;Rig 1" ] && [ "$(cat "$FAKE/saved/GigRig hotspot 2.4 GHz/802-11-wireless-security.psk")" = "Booth;Rig 1" ] && grep -q "^ok" "$WORK/pw.txt"'
check "a hotspot that is on is booked to start again with it" 'grep -q "gigrig-wifi-rejoin" "$FAKE/systemd-run" && grep -q "rejoin" "$FAKE/systemd-run"'
check "the new password is in no file the app reads, nor the log" '! grep -rqF "Booth;Rig 1" "$CONF" "$STATE" "$GIGRIG_WIFI_ROOT/var/log"'
"$SCRIPT" app-show > /dev/null 2>&1
check "the join code escapes the ; in the password" 'grep -qF "P:Booth\;Rig 1;;" "$FAKE/qrtext"'
"$SCRIPT" rejoin > /dev/null 2>&1
check "rejoin: the hotspot is back on" '[ "$(active)" = "GigRig hotspot 2.4 GHz" ] && [ "$(now)" = hotspot ]'

echo "== status and remove"
check "status runs" '"$SCRIPT" status > /dev/null 2>&1'
"$SCRIPT" remove > /dev/null 2>&1
check "remove: our set-ups are gone" '[ ! -d "$FAKE/saved/GigRig hotspot 5 GHz" ] && [ ! -d "$FAKE/saved/GigRig hotspot 2.4 GHz" ] && [ ! -f "$CONF" ]'
check "remove: the sudo rule is gone" '[ ! -f "$SUDOERS" ]'
check "remove: home Wi-Fi joined, Tom's set-up untouched" '[ "$(active)" = Home ] && home_untouched'

echo
if [ "$fails" -eq 0 ]; then echo "All passed."; else echo "$fails FAILED."; exit 1; fi
