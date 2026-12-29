#!/usr/bin/env bash
# Gig Rig: internet from Tom's phone over its USB lead, for the songbook's Ultimate Guitar search at a gig (29 Dec 2026,
# Tom: "just stick to phone usb tethering"; docs/rig-wifi.md, "Internet from the phone", is the guide).
#
# The rig computer has one Wi-Fi radio, and at a gig it is the tablet's hotspot. So the internet comes in another way: the
# phone on a USB lead into the board's USB socket, with USB tethering switched on in the phone's settings. The tablet stays
# on the rig's own Wi-Fi, so the phone dropping out (or leaving the room) only loses the song search, never the mixer.
# Ubuntu's NetworkManager already joins a tethering phone by itself; this script only makes sure it is the LAST choice.
#
#   sudo linux/phone-internet.sh setup    once (safe to run again): the rules below, nothing else
#   linux/phone-internet.sh status        how things stand: a phone plugged in? carrying the internet?
#   sudo linux/phone-internet.sh remove   the way back: the one file it wrote is gone, snap's setting as it was
#
# THE RULES (do not weaken them, a later Claude: the rig computer is reached by Claude over the home Wi-Fi):
#   1. Nothing here touches a Wi-Fi set-up, the rig's hotspot or any network set-up of Tom's. It writes ONE file of its own
#      ($CONF below) and one snap setting, and asks NetworkManager to read its files again (never a restart: no network drops).
#   2. The phone never carries the internet while the home Wi-Fi is joined: a tethering phone's way out is made dearer than
#      any Wi-Fi's (route metric 700; Wi-Fi is 600, a cable 100). So at home Claude's connection, the Drive upload and
#      everything else stay on the home Wi-Fi even with the phone plugged in.
#   3. Nothing downloads by itself over the phone's data: snaps wait while the connection is metered (Android says its
#      tethering is), automatic updates are already off (linux/install.sh), and the Drive upload refuses unless the way out
#      is the home Wi-Fi itself (linux/drive-upload.sh, its rule 2).
#   4. "remove" takes away only what "setup" made, and puts snap's setting back as it was.
#   5. Nothing the app sends is ever part of this script's words; the app only READS /sys/class/net and /proc/net/route
#      (src/RigWifi.*, report "PHONE INTERNET:").
#
# CI tests it against pretend programs: linux/phone-internet-test.sh. Run as root except "status".

set -euo pipefail

ROOT="${GIGRIG_PHONE_ROOT:-}"                   # only the test sets this: every file goes under it
CONF="$ROOT/etc/NetworkManager/conf.d/90-gigrig-phone.conf"
KEEP="$ROOT/etc/gigrig-phone/snap-metered-before"
SYS_NET="${GIGRIG_SYS_NET:-/sys/class/net}"
METRIC=700
# The drivers a phone's USB tethering shows up with: Android (RNDIS, and NCM on newer phones), an iPhone (ipheth), and a
# few phones that use plain CDC Ethernet. Never the Scarlett (an audio device) or the W1's own network socket (r8169).
DRIVERS="rndis_host cdc_ncm cdc_ether ipheth"

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*" >&2; exit 1; }
need_root() { [ -n "$ROOT" ] || [ "$(id -u)" -eq 0 ] || fail "Run it with sudo in front: sudo $0 $*"; }

match_list() { local d s=""; for d in $DRIVERS; do s="${s:+$s,}driver:$d"; done; echo "$s"; }

# The phone links plugged in now, one "name driver" per line.
phone_links() {
    local dev drv
    for dev in "$SYS_NET"/*; do
        [ -e "$dev/device/driver" ] || continue
        drv="$(basename "$(readlink -f "$dev/device/driver")")"
        case " $DRIVERS " in *" $drv "*) echo "$(basename "$dev") $drv" ;; esac
    done
}

setup() {
    need_root setup
    command -v nmcli > /dev/null || fail "NetworkManager (nmcli) is not here. This is for Ubuntu Desktop."
    say "Internet from the phone (USB tethering)"
    mkdir -p "$(dirname "$CONF")"
    cat > "$CONF" << EOF
# Gig Rig (linux/phone-internet.sh, docs/rig-wifi.md "Internet from the phone"). A phone on USB tethering is the rig's LAST
# way to the internet: dearer than any Wi-Fi (600) or cable (100), so the home Wi-Fi always wins while it is joined.
# Remove with: sudo linux/phone-internet.sh remove
[connection-gigrig-phone]
match-device=$(match_list)
ipv4.route-metric=$METRIC
ipv6.route-metric=$METRIC
EOF
    chmod 644 "$CONF"
    nmcli general reload conf > /dev/null 2>&1 || note "NetworkManager did not read its files again; it will at the next start."
    ok "A phone on USB tethering never takes the internet from the home Wi-Fi (route metric $METRIC)"

    if command -v snap > /dev/null 2>&1; then
        if [ ! -f "$KEEP" ]; then
            mkdir -p "$(dirname "$KEEP")"
            snap get system refresh.metered 2> /dev/null > "$KEEP" || : > "$KEEP"
        fi
        snap set system refresh.metered=hold > /dev/null 2>&1 && ok "Snaps never update over the phone's data" \
            || note "Snap's setting could not be changed: snaps might update over the phone's data."
    fi
    echo
    echo "   Nothing changed in the Wi-Fi. At a gig: plug the phone into the board's USB socket and switch on"
    echo "   USB tethering (Samsung: Settings, Connections, Mobile Hotspot and Tethering, USB tethering)."
    echo "   Check with:  $0 status"
}

remove() {
    need_root remove
    say "Internet from the phone: taking it away"
    if [ -f "$CONF" ]; then
        rm -f "$CONF"
        nmcli general reload conf > /dev/null 2>&1 || true
        ok "The phone's rule is gone (a tethering phone is treated like any other cable again)"
    else
        ok "Nothing of this script's was set up"
    fi
    if [ -f "$KEEP" ]; then
        local was; was="$(cat "$KEEP")"
        if command -v snap > /dev/null 2>&1; then
            if [ -n "$was" ]; then snap set system "refresh.metered=$was" > /dev/null 2>&1 || true
            else snap unset system refresh.metered > /dev/null 2>&1 || true; fi
            ok "Snap's setting is back as it was"
        fi
        rm -f "$KEEP"
        rmdir "$(dirname "$KEEP")" 2> /dev/null || true
    fi
}

status() {
    say "Internet from the phone"
    if [ -f "$CONF" ]; then ok "Set up (a phone is the last way to the internet)"; else note "Not set up: sudo $0 setup"; fi
    local links name drv way
    links="$(phone_links)"
    if [ -z "$links" ]; then
        echo "   No phone plugged in with USB tethering on."
        return 0
    fi
    way="$(ip route get 1.1.1.1 2> /dev/null | sed -n 's/.* dev \([^ ]*\).*/\1/p' | head -n 1 || true)"
    while read -r name drv; do
        local addr; addr="$(ip -4 -o addr show dev "$name" 2> /dev/null | awk '{ print $4; exit }')"
        echo "   Phone: $name ($drv), address ${addr:-none yet}"
        if [ "$way" = "$name" ]; then echo "   The internet goes through the phone now."
        elif [ -n "$way" ]; then echo "   The internet goes through $way now (the phone waits)."
        else echo "   No way to the internet at all just now."; fi
    done <<< "$links"
}

case "${1:-status}" in
    setup)  setup ;;
    remove) remove ;;
    status) status ;;
    *) fail "Unknown word: $1 (setup, status or remove)" ;;
esac
