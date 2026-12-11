#!/usr/bin/env bash
# Gig Rig: lets the app set the Scarlett 4th gen's Gain, 48 V and Inst from its screens.
#
# The kernel already has Focusrite's driver, but the unit's settings only show up for
# programs while Focusrite's helper program fcp-server runs
# (https://github.com/geoffreybennett/fcp-support, by the author of the Linux driver).
# It is not in Ubuntu's own lists, so this script builds it from one fixed, checked
# version of its code and installs it. After that the computer starts the helper by
# itself whenever a Scarlett is plugged in or the computer starts.
#
#   linux/scarlett-controls.sh            install it (or, if it is already in, check it)
#   linux/scarlett-controls.sh --remove   take it away again (the app then shows "Not ready")
#   linux/scarlett-controls.sh --yes      no questions (used by the automatic test on GitHub)
#
# Plain steps for Tom: docs/linux-setup.md, "The Scarlett's controls".
# Do not run it while playing: starting the helper talks to the unit.
# Run it as the normal user, not with sudo. It asks for the password when it needs it.

set -euo pipefail

FCP_REPO="https://github.com/geoffreybennett/fcp-support.git"
FCP_COMMIT="02be3c9081658af9c5b1246294a054d5eb24ef60"    # 5 Nov 2026, checked 11 Dec 2026: change only on purpose
SRC="${GIGRIG_HOME:-$HOME/gigrig}/fcp-support"

REMOVE=0
ASSUME_YES=0
while [ $# -gt 0 ]; do
    case "$1" in
        --remove)   REMOVE=1 ;;
        --yes|-y)   ASSUME_YES=1 ;;
        -h|--help)  sed -n '2,17p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
    shift
done

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*"; exit 1; }

[ "$(id -u)" -ne 0 ] || fail "Run this as your normal user, not with sudo."

# The card numbers of any Scarlett 16i16, 18i16 or 18i20 4th gen plugged in now (USB 1235:821b, 821c, 821d).
scarlett_cards() {
    for f in /proc/asound/card*/usbid; do
        [ -r "$f" ] || continue
        case "$(cat "$f")" in
            1235:821b|1235:821c|1235:821d) basename "$(dirname "$f")" | sed 's/^card//' ;;
        esac
    done
}

# The sudo password, once (no prompt when the computer already allows it without one).
get_sudo() { sudo -n true 2>/dev/null || sudo -v; }

if [ "$REMOVE" -eq 1 ]; then
    say "Taking the Scarlett's helper away"
    [ -d "$SRC" ] || fail "There is no copy of the helper's code at $SRC, so there is nothing this script installed."
    get_sudo
    for n in $(scarlett_cards); do sudo systemctl stop "fcp-server@$n" 2>/dev/null || true; done
    sudo make -C "$SRC" uninstall
    sudo systemctl daemon-reload
    sudo udevadm control --reload-rules
    ok "Removed. The app's Gain, 48V and Inst show \"Not ready\" until it is installed again."
    exit 0
fi

say "Checking this computer"
KERNEL="$(uname -r)"
major="${KERNEL%%.*}"; rest="${KERNEL#*.}"; minor="${rest%%.*}"
if [ "${GIGRIG_SKIP_KERNEL_CHECK:-0}" = 1 ]; then
    note "Kernel check skipped (the automatic test only)"
elif [ "$major" -lt 6 ] || { [ "$major" -eq 6 ] && [ "$minor" -lt 14 ]; }; then
    fail "This computer runs Linux $KERNEL. The Scarlett's driver needs 6.14 or later (docs/linux-setup.md, \"The Scarlett's controls\")."
else
    ok "Linux $KERNEL has the Scarlett's driver"
fi

if command -v fcp-server >/dev/null && [ -d "$SRC/.git" ] && [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null)" = "$FCP_COMMIT" ] && [ -x "$SRC/fcp-server" ]; then
    ok "The helper is already installed at the checked version"
    BUILT=0
else
    if [ "$ASSUME_YES" -eq 0 ]; then
        echo "   This installs a few build packages and Focusrite's helper program fcp-server."
        echo "   Do not run it while playing."
        read -r -p "   Go ahead? [y/N] " answer
        case "$answer" in y|Y|yes|Yes) ;; *) echo "   Nothing changed."; exit 0 ;; esac
    fi

    say "Packages to build the helper"
    get_sudo
    sudo apt-get update -qq
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq git alsa-utils build-essential libasound2-dev libsystemd-dev \
        libssl-dev zlib1g-dev libjson-c-dev pkg-config >/dev/null
    ok "Build packages in place"

    say "Fetching the helper's code (version ${FCP_COMMIT:0:12})"
    if [ ! -d "$SRC/.git" ]; then
        mkdir -p "$(dirname "$SRC")"
        git clone --quiet "$FCP_REPO" "$SRC"
    fi
    git -C "$SRC" fetch --quiet origin
    git -C "$SRC" checkout --quiet --detach "$FCP_COMMIT"
    [ "$(git -C "$SRC" rev-parse HEAD)" = "$FCP_COMMIT" ] || fail "The helper's code is not at the checked version."
    ok "Code at $SRC"

    say "Building and installing the helper"
    make -C "$SRC" clean >/dev/null 2>&1 || true
    make -C "$SRC" >/dev/null || fail "The helper did not build. Its messages: run  make -C $SRC"
    sudo make -C "$SRC" install >/dev/null
    sudo systemctl daemon-reload
    sudo systemd-tmpfiles --create            # its folder in /run (made at every start from now on)
    sudo udevadm control --reload-rules
    command -v fcp-server >/dev/null || fail "fcp-server is not where it should be after installing."
    ok "fcp-server installed; the computer starts it for each Scarlett by itself"
    BUILT=1
fi

if ! id -nG "$USER" | grep -qw audio; then
    get_sudo
    sudo usermod -aG audio "$USER"
    note "You were added to the audio group: log out and back in (or restart) before the app can reach the Scarlett."
fi

say "The Scarlett"
cards="$(scarlett_cards)"
if [ -z "$cards" ]; then
    note "No Scarlett 16i16, 18i16 or 18i20 4th gen is plugged in now. Its helper starts by itself when it is."
    exit 0
fi

for n in $cards; do
    if ! systemctl is-active --quiet "fcp-server@$n"; then
        get_sudo
        sudo systemctl start "fcp-server@$n" || true
        sleep 2
    fi
    if systemctl is-active --quiet "fcp-server@$n"; then
        gains="$(amixer -c "$n" controls 2>/dev/null | grep -c 'Gain Capture Volume' || true)"
        ok "Card $n: helper running, $gains Gain control(s) found"
    else
        note "Card $n: the helper did not start. Look with:  journalctl -u fcp-server@$n -n 40"
    fi
done

[ "$BUILT" -eq 0 ] || echo "   If the Gig Rig app is running, its Gain knobs wake up by themselves within a few seconds."
