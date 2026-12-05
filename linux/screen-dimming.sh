#!/usr/bin/env bash
# Gig Rig: can the main screen be dimmed down its own video (HDMI) lead?
#
#   linux/screen-dimming.sh            look only: changes nothing
#   linux/screen-dimming.sh --setup    install the small program that does it (ddcutil) and let
#                                      this user use it. Asks for the password. Log out and in after.
#   linux/screen-dimming.sh --try      dim the screen for three seconds, then back to full
#
# Many screens take a brightness setting down the video lead (it is called DDC/CI). Some small
# HDMI screens do not. This script says which yours is, in plain words. If it can, choose
# "DDC" for "Main by" on the Rig screen's Brightness card (docs/brightness.md), and the app
# dims the screen's real backlight, which also saves power on a USB bank.
#
# Never run --setup or --try while playing: ask first. Paste the whole output to Claude.
#
# NOT YET RUN ON HARDWARE (5 Dec 2026): the main screen is not bought.

set -uo pipefail

MODE="${1:-look}"

say() { printf '%s\n' "$*"; }

say "GIG RIG SCREEN DIMMING  $(date '+%F %T')"
say "---------------------------------------------------"

if [ "$MODE" = "--setup" ]; then
    say "Installing ddcutil and letting $USER use it (this asks for the password)."
    sudo apt-get install -y ddcutil || { say "FAIL  ddcutil could not be installed."; exit 1; }
    sudo modprobe i2c-dev || true
    echo i2c-dev | sudo tee /etc/modules-load.d/gigrig-i2c.conf >/dev/null
    getent group i2c >/dev/null || sudo groupadd --system i2c
    sudo usermod -aG i2c "$USER"
    say "Done. What this changed: the ddcutil package, the file /etc/modules-load.d/gigrig-i2c.conf,"
    say "and $USER added to the group i2c. Log out and in (or restart), then run this script again."
    exit 0
fi

if ! command -v ddcutil >/dev/null 2>&1; then
    say "WARN  ddcutil is not installed. Run: linux/screen-dimming.sh --setup"
    exit 0
fi

if ! id -nG "$USER" | tr ' ' '\n' | grep -qx i2c; then
    say "WARN  $USER is not in the group i2c yet. Run --setup, then log out and in."
fi

found="$(ddcutil detect --brief 2>&1)"
say "$found"
say ""

if ! printf '%s' "$found" | grep -q '^Display '; then
    say "FAIL  No screen answered down its video lead. This screen cannot be dimmed this way:"
    say "      leave \"Main by\" on Picture, or use the dimming wire if its driver board has one."
    exit 0
fi

now="$(ddcutil getvcp 10 --brief 2>&1)"
say "Brightness as the screen reports it: $now"

if ! printf '%s' "$now" | grep -q '^VCP 10 C'; then
    say "FAIL  The screen answered, but has no brightness setting it lets the computer change."
    exit 0
fi

say "PASS  The screen has a brightness setting the computer can change."

if [ "$MODE" = "--try" ]; then
    say "Dimming to 25 for three seconds, then back to 100. Watch the screen."
    ddcutil setvcp 10 25 --noverify && sleep 3
    ddcutil setvcp 10 100 --noverify
    say "If the whole screen went darker, blacks included, choose DDC for \"Main by\" on the Rig screen."
else
    say "Next: linux/screen-dimming.sh --try   (dims the screen for three seconds)"
fi
