#!/usr/bin/env bash
# Gig Rig: load the board's program onto the Teensy, from the rig computer.
#
#   linux/teensy-load.sh              the board program, from the build the rig is running now
#   linux/teensy-load.sh test         the bench test program (one screen and the piezo) instead
#   linux/teensy-load.sh finder       the screen finder: tries each way of talking to one screen
#   linux/teensy-load.sh --version build-481    from another build (the app must match it)
#   add --yes to load with no questions (for a Claude session on the rig, with nobody at the bench)
#
# No button press is needed when the Teensy is running one of our programs: the script asks it to
# restart into its loader through its USB serial port (setting the port to 134 baud is the Teensy's
# own "restart for a new program" sign). The white button is only needed for a Teensy that is blank,
# stuck, or running a program with no USB serial port.
#
# Why: the board check only trusts a Teensy whose program came from the SAME build as the
# app (docs/bench-test.md, "The board check"). This script picks that build by itself.
#
# The first time it asks for the password twice: once to install PJRC's loader program
# (Ubuntu's package teensy-loader-cli) and once to let it reach the Teensy (a udev rule,
# /etc/udev/rules.d/00-teensy.rules). Both are listed in docs/linux-setup.md.
#
# Rules: it loads nothing without a yes; it changes nothing on
# the computer but those two things; the program files are kept in ~/gigrig/controller/<build>/.

set -euo pipefail

REPO="TomBoothMusic/gig-rig"
RIG_HOME="${GIGRIG_HOME:-$HOME/gigrig}"
PROGRAM="board"
TAG=""
ASSUME_YES=0

while [ $# -gt 0 ]; do
    case "$1" in
        board|test|finder) PROGRAM="$1" ;;
        --version)  shift; TAG="${1:-}" ;;
        --yes)      ASSUME_YES=1 ;;
        -h|--help)  sed -n 2,23p "$0"; exit 0 ;;
        *)          echo "I don't know '$1'. Try: linux/teensy-load.sh --help"; exit 1 ;;
    esac
    shift
done

say()  { echo; echo "== $*"; }
ok()   { echo "   OK: $*"; }
fail() { echo; echo "STOPPED: $*"; exit 1; }
ask()  {
    [ "$ASSUME_YES" -eq 1 ] && return 0
    local a; read -r -p "$1 [y/N] " a; case "$a" in [Yy]*) return 0 ;; *) return 1 ;; esac
}

case "$PROGRAM" in
    board) FILE="GigRig-Controller-Board.hex" ;;
    test)  FILE="GigRig-Controller-Test.hex" ;;
    finder) FILE="GigRig-Controller-ScreenFinder.hex" ;;
esac

# 1. Which build: the one running now, unless told.
if [ -z "$TAG" ]; then
    TAG="$(basename "$(readlink "$RIG_HOME/current" 2>/dev/null || true)")"
    [ -n "$TAG" ] && [ "$TAG" != "." ] || fail "no build is installed here yet (run linux/install.sh first), or name one: --version build-NNN"
fi
case "$TAG" in build-*) ;; *) fail "'$TAG' is not a numbered build, so it has no Teensy program on GitHub. Name one: --version build-NNN" ;; esac
say "The $PROGRAM program from $TAG"

# 2. The program file, downloaded once and kept.
dir="$RIG_HOME/controller/$TAG"
hex="$dir/$FILE"
if [ -s "$hex" ]; then
    ok "already here: $hex"
else
    mkdir -p "$dir"
    url="https://github.com/$REPO/releases/download/$TAG/$FILE"
    if curl -fsSL --retry 3 -o "$hex.part" "$url" 2>/dev/null; then
        :
    elif command -v gh > /dev/null 2>&1 && gh auth status > /dev/null 2>&1; then
        rm -f "$hex.part"
        gh release download "$TAG" --repo "$REPO" --pattern "$FILE" --output "$hex.part" \
            || fail "GitHub has no $FILE for $TAG."
    else
        rm -f "$hex.part"
        fail "could not download $FILE for $TAG (no internet, or the code is private and gh is not signed in)."
    fi
    # A program file is lines of text that start with ':' and ends with the end-of-file line.
    head -c 1 "$hex.part" | grep -q ':' && grep -q '^:00000001FF' "$hex.part" \
        || { rm -f "$hex.part"; fail "the file downloaded is not a Teensy program."; }
    mv "$hex.part" "$hex"
    ok "downloaded to $hex"
fi

# 3. The loader program, once.
if ! command -v teensy_loader_cli > /dev/null 2>&1; then
    say "The loader program is not here yet"
    ask "Install Ubuntu's teensy-loader-cli now (asks for the password)?" || fail "nothing was loaded."
    sudo apt-get install -y teensy-loader-cli || fail "the install did not work."
fi

# 4. The udev rule, once (PJRC's rule: lets the loader reach a Teensy without sudo,
#    and keeps ModemManager from poking at it).
RULE=/etc/udev/rules.d/00-teensy.rules
if [ ! -f "$RULE" ]; then
    say "Letting this computer reach the Teensy (one file, $RULE)"
    ask "Write it now (asks for the password)?" || fail "nothing was loaded."
    sudo tee "$RULE" > /dev/null << 'EOF'
# PJRC's rule for Teensy boards, written by gig-rig linux/teensy-load.sh
ATTRS{idVendor}=="16c0", ATTRS{idProduct}=="04[789B]?", ENV{ID_MM_DEVICE_IGNORE}="1", ENV{ID_MM_PORT_IGNORE}="1"
ATTRS{idVendor}=="16c0", ATTRS{idProduct}=="04[789A]?", ENV{MTP_NO_PROBE}="1"
KERNEL=="ttyACM*", ATTRS{idVendor}=="16c0", ATTRS{idProduct}=="04[789B]?", MODE:="0666"
KERNEL=="hidraw*", ATTRS{idVendor}=="16c0", ATTRS{idProduct}=="04[789]?", MODE:="0666"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="16c0", ATTRS{idProduct}=="04[789]?", MODE:="0666"
EOF
    sudo udevadm control --reload-rules
    sudo udevadm trigger --attr-match=idVendor=16c0 > /dev/null 2>&1 || true
    ok "written. If the Teensy is plugged in, unplug it and plug it in again."
fi

# 5. Load it.
say "Ready to load"
echo "   While it loads (about 10 seconds) the board's switches, knobs and small screens stop."
echo "   The sound carries on, but never do this while playing."
ask "Load $FILE from $TAG onto the Teensy now?" || fail "nothing was loaded."
# Ask a running Teensy to restart into its loader: any of its USB serial ports set to 134 baud does it.
soft_restart() {
    local t v
    for t in /sys/class/tty/ttyACM*; do
        [ -e "$t" ] || continue
        v="$(cat "$t/device/../idVendor" 2>/dev/null || true)"
        [ "$v" = "16c0" ] || continue
        stty -F "/dev/$(basename "$t")" 134 > /dev/null 2>&1 && return 0
    done
    return 1
}

echo
WAIT=()
if soft_restart; then
    echo "   The Teensy was asked to restart into its loader: no button needed."
    echo "   (If nothing happens within a minute, press the small white button once.)"
    WAIT=(timeout 60)
else
    echo "   >>> Now press the small white button on the Teensy once. <<<"
    echo "       (Waiting for it; Ctrl+C gives up.)"
    [ "$ASSUME_YES" -eq 1 ] && WAIT=(timeout 120)
fi
# The first write nearly always stops ("error writing to Teensy", every load on the W1, 17 Dec 2026).
# Why: the first block makes a Teensy 4.1 wipe its 8 MB of flash, which takes longer than Ubuntu's older
# teensy-loader-cli waits (PJRC's newer source allows longer for early blocks). The wipe finishes anyway
# and the Teensy stays in its loader, so a second go always works with no button. Expected, not a fault.
if ! "${WAIT[@]}" teensy_loader_cli --mcu=TEENSY41 -w -v "$hex"; then
    echo
    echo "   The first go stopped while the Teensy wiped its memory. That is normal with this loader."
    echo "   Trying again now (no need to press the button)."
    sleep 1
    timeout 60 teensy_loader_cli --mcu=TEENSY41 -w -v "$hex" || fail "the load did not finish. Press the white button and run this again."
fi
echo
ok "Loaded $FILE from $TAG. The Teensy restarts by itself."
[ "$PROGRAM" = board ] && echo "   Next: the Rig screen, Board check (docs/bench-test.md, \"The board check\")."
echo "$(date '+%F %T') $FILE from $TAG" >> "$RIG_HOME/controller/loaded.txt"
exit 0
