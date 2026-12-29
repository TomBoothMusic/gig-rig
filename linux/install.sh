#!/usr/bin/env bash
# Gig Rig: one-command Linux set-up.
#
# Turns a fresh Ubuntu 24.04 LTS desktop into the rig computer: realtime audio
# tuning, the app itself, and (on the real rig) start-up straight into the app.
# Safe to run again at any time: it only changes what is not already right.
#
# Plain-language steps for Tom are in docs/linux-setup.md.
#
#   linux/install.sh                 full rig set-up (the mini PC)
#   linux/install.sh --test          laptop booted from a USB stick: tuning and app only,
#                                    nothing that changes how the computer starts
#   linux/install.sh --version build-42   install that numbered build (default: the latest)
#   linux/install.sh --build         compile this copy of the code instead of downloading
#                                    a build (for a test branch that has no release yet)
#   linux/install.sh --file GigRig-Linux.tar.gz   install a build already downloaded
#   linux/install.sh --app-only      only fetch and switch to a build: no packages, no tuning,
#                                    no password (what linux/update.sh and the Update icon use)
#   linux/install.sh --keep-pipewire leave the desktop sound system on (see the guide)
#   linux/install.sh --yes           no questions (used by the automatic test on GitHub)
#
# Run it as the normal user, not with sudo. It asks for the password when it needs it.

set -euo pipefail

REPO="TomBoothMusic/gig-rig"
RIG_HOME="${GIGRIG_HOME:-$HOME/gigrig}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

MODE="rig"
BUILD_TAG=""
FROM_SOURCE=0
FROM_FILE=""
KEEP_PIPEWIRE=0
ASSUME_YES=0
APP_ONLY=0

while [ $# -gt 0 ]; do
    case "$1" in
        --test)          MODE="test" ;;
        --version)       BUILD_TAG="${2:?--version needs a build name, such as build-42}"; shift ;;
        --build)         FROM_SOURCE=1 ;;
        --file)          FROM_FILE="$(realpath "${2:?--file needs the path of a GigRig-Linux.tar.gz}")"; shift ;;
        --keep-pipewire) KEEP_PIPEWIRE=1 ;;
        --yes|-y)        ASSUME_YES=1 ;;
        --app-only)      APP_ONLY=1 ;;
        -h|--help)       sed -n '2,21p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
    shift
done

# ---------------------------------------------------------------------------
say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
fail() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*"; exit 1; }

# Writes a root-owned file only when its contents differ. Returns 0 if it changed.
put_file() {
    local path="$1" content="$2"
    if [ -f "$path" ] && [ "$(cat "$path")" = "$content" ]; then
        return 1
    fi
    sudo mkdir -p "$(dirname "$path")"
    printf '%s\n' "$content" | sudo tee "$path" > /dev/null
    return 0
}

REBOOT_NEEDED=0
RELOGIN_NEEDED=0

# ---------------------------------------------------------------------------
say "Checking this computer"

[ "$(id -u)" -ne 0 ] || fail "run this as your normal user, without sudo. It asks for the password itself."
command -v apt-get > /dev/null || fail "this script is for Ubuntu (or a close relative). See docs/linux-setup.md."

. /etc/os-release
ok "System: ${PRETTY_NAME:-unknown}"
case "${VERSION_ID:-}" in
    24.04|26.04) ;;
    *) note "Made for Ubuntu 24.04 LTS. This is ${PRETTY_NAME:-something else}; carrying on, but expect surprises." ;;
esac

if [ -d /run/casper ] || grep -qw boot=casper /proc/cmdline 2>/dev/null; then
    if [ "$MODE" = "rig" ]; then
        note "This looks like a USB stick (live session), so switching to --test mode."
        MODE="test"
    fi
fi
ok "Mode: $([ "$MODE" = rig ] && echo 'full rig set-up' || echo 'test (USB stick or trial, start-up left alone)')"

if [ "$APP_ONLY" -eq 1 ]; then
    # An update: the computer was set up by an earlier full run, so only the app changes.
    [ -d "$RIG_HOME/builds" ] || fail "nothing is installed here yet. Run linux/install.sh without --app-only first."
    command -v xvfb-run > /dev/null || fail "this computer was not set up by linux/install.sh. Run it without --app-only first."
    ok "Updating the app only (the computer's own set-up is left as it is)"
else

if [ "$ASSUME_YES" -eq 0 ]; then
    echo
    echo "   This installs packages, tunes the computer for live audio and installs the Gig Rig app."
    [ "$MODE" = rig ] && echo "   It also makes the computer log in and open the app by itself when switched on."
    read -r -p "   Carry on? [Y/n] " answer
    case "${answer:-y}" in [Yy]*) ;; *) echo "Nothing changed."; exit 0 ;; esac
fi

# A computer where this user needs no password for sudo (the W1's day rule for Claude, 10 Dec 2026) has nobody to
# type one: "sudo -v" still asks there, so first see whether sudo already works without asking.
sudo -n true 2>/dev/null || sudo -v || fail "the password was not accepted."
# Asked once only (Tom, 14 Dec 2026: he hates typing it twice). The download and self-test of the app, and building the Scarlett's
# helper, can take longer than sudo remembers a password (15 minutes), and then the steps after them asked again. So it is kept
# fresh in the background, without ever asking, until this script ends. linux/scarlett-controls.sh, run from here, shares it.
( while kill -0 "$$" 2>/dev/null; do sudo -n -v 2>/dev/null || exit 0; sleep 50; done ) < /dev/null > /dev/null 2>&1 &
SUDO_KEEP=$!
trap 'kill "$SUDO_KEEP" 2>/dev/null || true' EXIT

# ---------------------------------------------------------------------------
say "Installing packages (a few minutes the first time)"

RUNTIME_PACKAGES=(
    # The app's own libraries (the -dev names stay the same across Ubuntu releases)
    libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev
    libx11-dev libxext-dev libxrender-dev libxrandr-dev libxinerama-dev
    libxcursor-dev libxcomposite-dev libxi-dev
    # Tools the guide, the check script and Claude use
    # (xauth: xvfb-run cannot start without it, and the build's self-test runs under xvfb-run)
    alsa-utils xvfb xauth gh git curl ca-certificates pciutils usbutils
    # The board screen's loading picture (linux/board-cover.py; without it the cover is plain black)
    python3-pil
    # The client copy of a master, as an MP3 (src/ClientCopy.h; without it the copy is a 16-bit WAV)
    lame
    # Realtime interrupt priorities for the sound and USB hardware
    rtirq-init
)
BUILD_PACKAGES=(build-essential cmake ninja-build pkg-config)

packages=("${RUNTIME_PACKAGES[@]}")
[ "$FROM_SOURCE" -eq 1 ] && packages+=("${BUILD_PACKAGES[@]}")

# gh and rtirq-init come from Ubuntu's "universe" section, which a USB stick may not have on.
if command -v add-apt-repository > /dev/null 2>&1; then
    sudo add-apt-repository -y universe > /dev/null 2>&1 || true
fi
sudo apt-get -o Acquire::Retries=5 update -qq
if ! sudo DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=5 install -y -qq --no-install-recommends "${packages[@]}"; then
    note "Some packages would not install; trying again without rtirq-init."
    trimmed=()
    for p in "${packages[@]}"; do [ "$p" = rtirq-init ] || trimmed+=("$p"); done
    packages=("${trimmed[@]}")
    sudo DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=5 install -y -qq --no-install-recommends "${packages[@]}" \
        || fail "packages would not install. Check the internet connection and run this again."
fi
ok "Packages installed"

# ---------------------------------------------------------------------------
say "Realtime audio rights"

# Lets members of the audio group run the audio thread at realtime priority and
# lock its memory, so nothing else on the computer can interrupt the sound.
if put_file /etc/security/limits.d/95-gigrig-audio.conf "# Gig Rig: realtime audio for the audio group (linux/install.sh)
@audio   -  rtprio     95
@audio   -  memlock    unlimited
@audio   -  nice       -19"; then
    RELOGIN_NEEDED=1
fi
ok "Audio group may use realtime priority 95 and locked memory"

if ! id -nG "$USER" | grep -qw audio; then
    sudo usermod -aG audio "$USER"
    RELOGIN_NEEDED=1
    ok "Added $USER to the audio group"
else
    ok "$USER is in the audio group"
fi

if put_file /etc/sysctl.d/90-gigrig.conf "# Gig Rig (linux/install.sh)
vm.swappiness = 10
fs.inotify.max_user_watches = 524288"; then
    sudo sysctl -q --system || true
fi
ok "Memory settings"

# ---------------------------------------------------------------------------
say "Steady CPU speed and no USB power saving"

# A small service run at every boot: CPU at full speed (no slow wake-ups between
# audio blocks), and USB devices never put to sleep (the interface and the RC-600).
put_file /usr/local/sbin/gigrig-tune '#!/bin/sh
# Gig Rig: run at boot by gigrig-tune.service (linux/install.sh)
# R and WAIT are only ever set by linux/gigrig-tune-test.sh, which runs this against a pretend /sys made of files.
R="${GIGRIG_TUNE_ROOT:-}"
WAIT="${GIGRIG_TUNE_WAIT:-30}"
for g in "$R"/sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    [ -w "$g" ] && echo performance > "$g"
done
for e in "$R"/sys/devices/system/cpu/cpu*/cpufreq/energy_performance_preference; do
    [ -w "$e" ] && echo performance > "$e" 2>/dev/null
done
[ -w "$R"/sys/module/usbcore/parameters/autosuspend ] && echo -1 > "$R"/sys/module/usbcore/parameters/autosuspend
for c in "$R"/sys/bus/usb/devices/*/power/control; do
    [ -w "$c" ] && echo on > "$c"
done

# AMD built-in graphics: never let the graphics core power itself off ("GFXOFF"). Each time it wakes it
# slows EVERY processor core to under a tenth of its speed for about 1.7 ms, which was the whole of the
# DSP spikes of the W1 (found and proven live there, 10 Dec 2026: about 60 slow blocks in 30 s with it allowed,
# none in 120 s with it held off). The setting is a raw 32-bit number in the debug files of the kernel: 0 holds
# the graphics core on, 1 allows it off again. A computer without AMD graphics has no such file: nothing happens.
# What was done is left as one word in /run/gigrig-tune/gfxoff for linux/rig-check.sh and the report of the app.
#
# The chip is looked for in the list of PCI devices, which is there from the first moment, and NOT in the list of
# the graphics driver: this now runs before the desktop signs in, and on the W1 (build 407, 10 Dec 2026) it ran
# 0.12 s after the driver began to load, found no graphics card listed yet, wrote "none" and skipped the cure.
# So: an AMD display device (vendor 0x1002, class 0x03....) in the PCI list means WAIT for the file of the driver.
mkdir -p "$R"/run/gigrig-tune
word=none
amd=0
for d in "$R"/sys/bus/pci/devices/*; do
    [ -r "$d/vendor" ] && [ -r "$d/class" ] || continue
    [ "$(cat "$d/vendor")" = 0x1002 ] || continue
    case "$(cat "$d/class")" in 0x03*) amd=1 ;; esac
done
for v in "$R"/sys/class/drm/card*/device/vendor; do
    [ -r "$v" ] && [ "$(cat "$v")" = 0x1002 ] && amd=1
done
if [ "$amd" = 1 ]; then
    word=missing
    if [ -z "$R" ]; then
        mountpoint -q /sys/kernel/debug 2>/dev/null || mount -t debugfs none /sys/kernel/debug 2>/dev/null
    fi
    n=0
    while [ "$n" -lt "$WAIT" ] && ! ls "$R"/sys/kernel/debug/dri/*/amdgpu_gfxoff > /dev/null 2>&1; do
        sleep 1; n=$((n + 1))          # the graphics driver may still be starting
    done
    for f in "$R"/sys/kernel/debug/dri/*/amdgpu_gfxoff; do
        [ -w "$f" ] || continue
        now="$(dd if="$f" bs=4 count=1 2>/dev/null | od -An -tu4 | tr -d " ")"
        # Only when it is allowed: every 0 written is counted by the driver and wants its own 1 to undo.
        [ "$now" = 0 ] || printf "\000\000\000\000" > "$f" 2>/dev/null
        now="$(dd if="$f" bs=4 count=1 2>/dev/null | od -An -tu4 | tr -d " ")"
        if [ "$now" = 0 ]; then word=off; else word=allowed; fi
    done
fi
echo "$word" > "$R"/run/gigrig-tune/gfxoff
chmod 644 "$R"/run/gigrig-tune/gfxoff

# The deepest sleep of the processor cores is not used (18 Dec 2026, the hour-long stress test on the W1). A core
# that had dozed half a millisecond between two blocks of sound had gone into its deepest sleep ("C3" there, 350
# millionths of a second to wake and its memory of recent work gone cold), and the next block then ran slow in every
# part at once: 6 slow blocks in 30 minutes of full load with it allowed, 2 with it held off, and no other cause
# in the traces. Every sleep state that says it takes longer than 100 millionths of a second to wake is switched
# off; the lighter ones stay, so the cores still rest (holding them all awake ran far hotter and is not needed).
# Undone by writing 0 to the same files, or by a restart without this service. One word in /run/gigrig-tune/deepsleep:
# off (held off), none (this processor has no such state), allowed (could not be switched off).
deep=none
for l in "$R"/sys/devices/system/cpu/cpu*/cpuidle/state*/latency; do
    [ -r "$l" ] || continue
    [ "$(cat "$l")" -gt 100 ] 2>/dev/null || continue
    d="${l%latency}disable"
    [ "$deep" = none ] && deep=off
    echo 1 > "$d" 2>/dev/null
    [ "$(cat "$d" 2>/dev/null)" = 1 ] || deep=allowed
done
echo "$deep" > "$R"/run/gigrig-tune/deepsleep
chmod 644 "$R"/run/gigrig-tune/deepsleep
exit 0' || true
sudo chmod 755 /usr/local/sbin/gigrig-tune

put_file /etc/systemd/system/gigrig-tune.service "[Unit]
Description=Gig Rig: CPU at full speed, no deepest sleep, USB power saving off, graphics core kept on
# Before the desktop signs in, so the app never plays a block with the graphics core's power saving still allowed
# (on the W1, 10 Dec 2026, the app opened 18 s before this ran: 22 slow blocks in its first 15 s). The sign-in
# screen waits for this to finish; the launcher (gigrig) waits for its word too, in case the order is ever lost.
After=sys-kernel-debug.mount systemd-modules-load.service
Before=display-manager.service gdm.service gdm3.service lightdm.service sddm.service

[Service]
Type=oneshot
ExecStart=/usr/local/sbin/gigrig-tune
RemainAfterExit=yes

[Install]
WantedBy=multi-user.target" || true

# Anything plugged in later (the interface, the RC-600) is kept awake too.
put_file /etc/udev/rules.d/90-gigrig-usb-awake.rules \
'# Gig Rig (linux/install.sh): never put USB devices to sleep
ACTION=="add", SUBSYSTEM=="usb", TEST=="power/control", ATTR{power/control}="on"' && sudo udevadm control --reload || true

# The app may ask the system to keep the processor's cores out of their deep sleep (its "Keep the processor awake"
# switch, off unless Tom turns it on; 9 Dec 2026). The system only takes that request from root, so the audio group is let in.
put_file /etc/udev/rules.d/91-gigrig-cpu-awake.rules \
'# Gig Rig (linux/install.sh): the audio group may ask for the processor to be kept awake
KERNEL=="cpu_dma_latency", GROUP="audio", MODE="0660"' && { sudo udevadm control --reload; sudo udevadm trigger --name-match=cpu_dma_latency > /dev/null 2>&1; } || true

# power-profiles-daemon would fight the CPU setting, so it is switched off on the rig.
if [ "$MODE" = rig ] && systemctl list-unit-files power-profiles-daemon.service > /dev/null 2>&1; then
    sudo systemctl disable --now power-profiles-daemon.service > /dev/null 2>&1 || true
    # Switched off is not enough: the desktop's Power Mode menu starts it again by asking for it (seen on the W1,
    # 9 Dec 2026: the menu still read Balanced). Masked, it cannot be started, and the menu entry goes away.
    sudo systemctl mask power-profiles-daemon.service > /dev/null 2>&1 || true
fi

# Closing the app the ordinary way when the computer shuts down or restarts (18 Dec 2026, the W1: a restart was read as a
# crash). The system stops the desktop and, a quarter of a second later, simply kills whatever the log-in left running: the
# app was never asked to close, so it left its "running" mark behind and a recording would have been cut short. This small
# service is stopped BEFORE the log-in's own programs (it is ordered after them), and its stop asks the app to close and
# waits up to five seconds for it. It does nothing unless the computer really is shutting down.
put_file /usr/local/sbin/gigrig-close '#!/bin/sh
# Gig Rig: run by gigrig-close.service as the computer shuts down or restarts (linux/install.sh).
# Asks the app to close the ordinary way and waits for it, at most five seconds. Never at any other time.
[ "$(systemctl is-system-running 2>/dev/null)" = stopping ] || exit 0
pids=$(pgrep -x GigRig) || exit 0
# shellcheck disable=SC2086
kill -TERM $pids 2>/dev/null
n=0
while [ "$n" -lt 50 ] && pgrep -x GigRig > /dev/null; do sleep 0.1; n=$((n + 1)); done
exit 0' || true
sudo chmod 755 /usr/local/sbin/gigrig-close

put_file /etc/systemd/system/gigrig-close.service "[Unit]
Description=Gig Rig: the app is asked to close before the computer shuts down
# Ordered AFTER the log-in's programs and the desktop, so that at a shut-down it is stopped BEFORE them: its stop
# step then reaches the app while it is still running. Starting it does nothing.
After=user@$(id -u).service display-manager.service gigrig-tune.service

[Service]
Type=oneshot
ExecStart=/bin/true
ExecStop=/usr/local/sbin/gigrig-close
RemainAfterExit=yes
TimeoutStopSec=10

[Install]
WantedBy=multi-user.target" || true

sudo systemctl daemon-reload
sudo systemctl enable gigrig-close.service > /dev/null 2>&1 || true
sudo systemctl start gigrig-close.service > /dev/null 2>&1 || true
sudo systemctl enable gigrig-tune.service > /dev/null 2>&1 || true
sudo systemctl restart gigrig-tune.service || note "Could not apply the CPU and USB settings now; they apply at the next start."
ok "CPU at full speed, USB kept awake (now and at every start)"
case "$(cat /run/gigrig-tune/gfxoff 2>/dev/null)" in
    off)     ok "The graphics core is kept on (its power saving made the sound work stall on the W1)" ;;
    allowed) note "The graphics core may still power itself off: the setting did not take. The DSP figure may spike; send Claude the lines of linux/rig-check.sh." ;;
    missing) note "AMD graphics found, but its power-saving setting could not be reached. The DSP figure may spike; send Claude the lines of linux/rig-check.sh." ;;
esac
case "$(cat /run/gigrig-tune/deepsleep 2>/dev/null)" in
    off)     ok "The processor's deepest sleep is not used (a core waking from it ran the next block of sound slow)" ;;
    allowed) note "The processor's deepest sleep could not be switched off. A few blocks an hour may run slow; send Claude the lines of linux/rig-check.sh." ;;
esac

if command -v rtirq > /dev/null 2>&1 || [ -x /etc/init.d/rtirq ]; then
    sudo systemctl enable rtirq > /dev/null 2>&1 || true
    ok "rtirq installed (works once the kernel runs with threadirqs)"
fi

# ---------------------------------------------------------------------------
say "Kernel start-up options"

# preempt=full  : the kernel can stop what it is doing at once for the audio thread
# threadirqs    : hardware interrupts become threads that rtirq can rank (USB and sound first)
# usbcore.autosuspend=-1 : USB never sleeps, from the very start
KERNEL_OPTS="preempt=full threadirqs usbcore.autosuspend=-1"

if [ "$MODE" = rig ]; then
    if [ -d /etc/default/grub.d ] || [ -f /etc/default/grub ]; then
        if put_file /etc/default/grub.d/90-gigrig.cfg "# Gig Rig (linux/install.sh): low-latency kernel options
GRUB_CMDLINE_LINUX_DEFAULT=\"\$GRUB_CMDLINE_LINUX_DEFAULT $KERNEL_OPTS\"
# Show the start-up menu for 2 seconds, so an older kernel can be picked if an update ever misbehaves
GRUB_TIMEOUT_STYLE=menu
GRUB_TIMEOUT=2"; then
            if command -v update-grub > /dev/null 2>&1; then
                sudo update-grub > /dev/null 2>&1 || note "update-grub reported a problem; see the guide's troubleshooting."
            fi
            REBOOT_NEEDED=1
        fi
        ok "Kernel options set: $KERNEL_OPTS"
    else
        note "No GRUB found, so the kernel options were not set. Add these by hand: $KERNEL_OPTS"
    fi
else
    if grep -qw threadirqs /proc/cmdline; then
        ok "Kernel already running with threadirqs"
    else
        note "Test mode leaves start-up alone. For the full effect on a USB stick, type these at the"
        note "start-up menu (press e, add to the line starting 'linux'): $KERNEL_OPTS"
    fi
fi

# ---------------------------------------------------------------------------
say "Desktop sound system"

# The app talks to the interface directly (ALSA), the way the Windows app uses ASIO.
# PipeWire, the desktop's sound system, would otherwise hold the interface and stop
# the app opening it, so it is switched off for this user.
PW_UNITS=(pipewire.socket pipewire.service pipewire-pulse.socket pipewire-pulse.service wireplumber.service)
if [ "$KEEP_PIPEWIRE" -eq 1 ]; then
    systemctl --user unmask "${PW_UNITS[@]}" > /dev/null 2>&1 || true
    note "PipeWire left on (--keep-pipewire). If the app cannot open the interface, run this again without it."
elif systemctl --user show-environment > /dev/null 2>&1; then
    systemctl --user stop "${PW_UNITS[@]}" > /dev/null 2>&1 || true
    systemctl --user mask "${PW_UNITS[@]}" > /dev/null 2>&1 || true
    ok "PipeWire off for $USER (web browser and system sounds go quiet; the app has the interface to itself)"
else
    # No user session (the automatic test on GitHub): mask by links instead.
    mkdir -p "$HOME/.config/systemd/user"
    for u in "${PW_UNITS[@]}"; do ln -sf /dev/null "$HOME/.config/systemd/user/$u"; done
    ok "PipeWire will stay off for $USER from the next log-in"
fi

fi   # the end of everything --app-only skips

# ---------------------------------------------------------------------------
say "Installing the Gig Rig app"

mkdir -p "$RIG_HOME/builds" "$RIG_HOME/logs"

if [ "$FROM_SOURCE" -eq 1 ]; then
    [ -f "$SOURCE_DIR/CMakeLists.txt" ] || fail "--build needs to be run from inside a copy of the code."
    label="src-$(git -C "$SOURCE_DIR" rev-parse --short HEAD 2>/dev/null || date +%Y%m%d-%H%M)"
    say "Compiling the app from $SOURCE_DIR (10 to 20 minutes the first time)"
    cmake -S "$SOURCE_DIR" -B "$RIG_HOME/compile" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGIGRIG_BUILD_LABEL="$label" > "$RIG_HOME/logs/compile.log" 2>&1 \
        || fail "setting up the compile failed. The details are in $RIG_HOME/logs/compile.log"
    cmake --build "$RIG_HOME/compile" --parallel >> "$RIG_HOME/logs/compile.log" 2>&1 \
        || fail "the compile failed. The details are in $RIG_HOME/logs/compile.log"
    mkdir -p "$RIG_HOME/builds/$label"
    cp "$RIG_HOME/compile/GigRig_artefacts/Release/GigRig" "$RIG_HOME/builds/$label/GigRig"
elif [ -n "$FROM_FILE" ]; then
    [ -f "$FROM_FILE" ] || fail "there is no file $FROM_FILE"
    label="${BUILD_TAG:-file-$(date +%Y%m%d-%H%M%S)}"
    mkdir -p "$RIG_HOME/builds/$label"
    tar -xzf "$FROM_FILE" -C "$RIG_HOME/builds/$label"
    ok "Unpacked $FROM_FILE as $label"
else
    # While the code is public, a build downloads with no sign-in at all. If that does not
    # work (the code is private, or GitHub wants a sign-in), gh is used as before.
    base="https://github.com/$REPO/releases"
    if [ -z "$BUILD_TAG" ]; then
        latest="$(curl -fsSL -o /dev/null -w '%{url_effective}' "$base/latest" 2>/dev/null || true)"
        case "$latest" in */releases/tag/*) BUILD_TAG="${latest##*/}" ;; esac
    fi
    got_it=0
    if [ -n "$BUILD_TAG" ] && [ -x "$RIG_HOME/builds/$BUILD_TAG/GigRig" ]; then
        got_it=1
        ok "Build $BUILD_TAG is already here"
    elif [ -n "$BUILD_TAG" ]; then
        tmp="$(mktemp -d)"
        if curl -fsSL --retry 3 -o "$tmp/GigRig-Linux.tar.gz" "$base/download/$BUILD_TAG/GigRig-Linux.tar.gz" 2>/dev/null \
           && tar -tzf "$tmp/GigRig-Linux.tar.gz" > /dev/null 2>&1; then
            mkdir -p "$RIG_HOME/builds/$BUILD_TAG"
            tar -xzf "$tmp/GigRig-Linux.tar.gz" -C "$RIG_HOME/builds/$BUILD_TAG"
            got_it=1
            ok "Downloaded $BUILD_TAG"
        fi
        rm -rf "$tmp"
    fi

    if [ "$got_it" -eq 0 ]; then
        if ! gh auth status > /dev/null 2>&1; then
            [ "$ASSUME_YES" -eq 0 ] || fail "not signed in to GitHub (set GH_TOKEN for an unattended run)."
            say "Signing in to GitHub (the code is private)"
            echo "   A one-time code appears below. Press Enter to open the browser, sign in to GitHub,"
            echo "   and type the code in. Then come back to this window."
            gh auth login --hostname github.com --git-protocol https --web \
                || fail "GitHub sign-in did not finish. Run this script again to retry."
        fi
        if [ -z "$BUILD_TAG" ]; then
            BUILD_TAG="$(gh release view --repo "$REPO" --json tagName -q .tagName)" \
                || fail "could not find the latest build on GitHub."
        fi
        if [ -x "$RIG_HOME/builds/$BUILD_TAG/GigRig" ]; then
            ok "Build $BUILD_TAG is already here"
        else
            tmp="$(mktemp -d)"
            gh release download "$BUILD_TAG" --repo "$REPO" --pattern 'GigRig-Linux.tar.gz' --dir "$tmp" \
                || fail "could not download $BUILD_TAG. Check the name on the Releases page."
            mkdir -p "$RIG_HOME/builds/$BUILD_TAG"
            tar -xzf "$tmp/GigRig-Linux.tar.gz" -C "$RIG_HOME/builds/$BUILD_TAG"
            rm -rf "$tmp"
            ok "Downloaded $BUILD_TAG"
        fi
    fi
    label="$BUILD_TAG"
fi

app="$RIG_HOME/builds/$label/GigRig"
chmod +x "$app"

if ldd "$app" | grep -q 'not found'; then
    ldd "$app" | grep 'not found'
    fail "the app needs a library this computer does not have (listed above)."
fi

# Never switch to a build that fails its own checks.
selftest="$RIG_HOME/logs/self-test-$label.txt"
echo "   Checking build $label with its built-in self-test. This takes a few minutes and"
echo "   nothing shows while it runs. Leave it alone until the next line appears."
if xvfb-run -a "$app" --self-test "$selftest" > /dev/null 2>&1; then
    ok "Build $label passed its self-test"
else
    # Show the checks that failed, not the end of the list: with one failure in two thousand
    # checks the last lines are all "ok" (Tom's W1, 10 Dec 2026).
    if [ -s "$selftest" ]; then
        echo "   The checks that failed:"
        grep '^FAIL' "$selftest" | sed 's/^/   /' || echo "   (no line says FAIL: the whole list is in $selftest)"
        tail -1 "$selftest" | sed 's/^/   /'
        echo "   The whole list: $selftest"
    else
        echo "   The self-test wrote no list at all (it stopped before its end): $selftest"
    fi
    fail "build $label failed its self-test, so it was not switched on. The rig still runs the build it had."
fi

previous="$(readlink "$RIG_HOME/current" 2>/dev/null || true)"
ln -sfn "builds/$label" "$RIG_HOME/current"
[ -n "$previous" ] && [ "$previous" != "builds/$label" ] && ok "Switched from ${previous#builds/} to $label (linux/rollback.sh goes back)"
ok "The rig now runs build $label"

# The launcher: restarts the app if it ever crashes, keeps a dated log.
mkdir -p "$HOME/.local/bin"
cat > "$HOME/.local/bin/gigrig" <<EOF
#!/usr/bin/env bash
# Gig Rig launcher (written by linux/install.sh). Restarts the app if it crashes;
# quitting it normally (exit code 0) stops it for good until the next start.
mkdir -p "$RIG_HOME/logs"
log="$RIG_HOME/logs/app-\$(date +%Y-%m-%d).log"
# Just after switching on: wait for the tuning step (gigrig-tune.service) to have run, so the app's first blocks
# are not played with the graphics core's power saving still allowed. At most 45 s, then start anyway.
if [ -e /etc/systemd/system/gigrig-tune.service ] && [ ! -e /run/gigrig-tune/gfxoff ]; then
    waited=0
    while [ "\$waited" -lt 45 ] && [ ! -e /run/gigrig-tune/gfxoff ]; do sleep 1; waited=\$((waited + 1)); done
    echo "\$(date '+%F %T') waited \$waited s for the tuning step" >> "\$log"
fi
crashes=0
while true; do
    echo "\$(date '+%F %T') starting \$(readlink "$RIG_HOME/current")" >> "\$log"
    started=\$(date +%s)
    "$RIG_HOME/current/GigRig" "\$@" >> "\$log" 2>&1
    code=\$?
    echo "\$(date '+%F %T') app ended with code \$code" >> "\$log"
    [ "\$code" -eq 0 ] && exit 0
    # The computer is shutting down or restarting (12 Dec 2026, the W1: the desktop went first, the app ended, and starting it
    # again with no display crashed it): never start it again then.
    if [ -e /run/nologin ] || [ "\$(systemctl is-system-running 2>/dev/null)" = stopping ]; then
        echo "\$(date '+%F %T') the computer is shutting down: not starting the app again" >> "\$log"
        exit 0
    fi
    if [ \$(( \$(date +%s) - started )) -lt 30 ]; then crashes=\$((crashes + 1)); else crashes=0; fi
    if [ "\$crashes" -ge 5 ]; then
        echo "\$(date '+%F %T') crashed 5 times in a row within 30 s; giving up" >> "\$log"
        exit 1
    fi
    sleep 1
done
EOF
chmod +x "$HOME/.local/bin/gigrig"
ok "Launcher: gigrig (logs in $RIG_HOME/logs)"

# A menu entry, so the app can be opened by clicking it.
mkdir -p "$HOME/.local/share/applications"
cat > "$HOME/.local/share/applications/gigrig.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Gig Rig
Comment=The rig's audio engine, looper and tests
Exec=$HOME/.local/bin/gigrig
Icon=audio-card
Terminal=false
Categories=AudioVideo;Audio;
EOF
ok "Menu entry: Gig Rig"

# Three more icons, so updating, going back and the health check need no typing. Each opens
# a window that shows what it is doing and waits for Enter before it closes.
cat > "$HOME/.local/bin/gigrig-run" <<'EOF'
#!/usr/bin/env bash
# Gig Rig (written by linux/install.sh): runs one of the rig's scripts from an icon and keeps the window open.
"$@"
echo
read -r -p "Press Enter to close this window. " _
EOF
chmod +x "$HOME/.local/bin/gigrig-run"

icon() {    # icon <file> <name> <comment> <script>
    cat > "$HOME/.local/share/applications/$1.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=$2
Comment=$3
Exec="$HOME/.local/bin/gigrig-run" "$4"
Icon=system-software-update
Terminal=true
Categories=AudioVideo;Audio;
EOF
}
icon gigrig-update   "Gig Rig: update"            "Fetch the newest build, check it, and switch to it" "$SCRIPT_DIR/update.sh"
icon gigrig-rollback "Gig Rig: go back a build"   "Switch back to the build that was running before"   "$SCRIPT_DIR/rollback.sh"
icon gigrig-check    "Gig Rig: health check"      "Check the computer's set-up (changes nothing)"      "$SCRIPT_DIR/rig-check.sh"
ok "Icons: Gig Rig: update, go back a build, health check (press the Super key and type Gig)"

# ---------------------------------------------------------------------------
if [ "$MODE" = rig ] && [ "$APP_ONLY" -eq 0 ]; then
    say "Start-up straight into the rig"

    mkdir -p "$HOME/.config/autostart"
    cp "$HOME/.local/share/applications/gigrig.desktop" "$HOME/.config/autostart/gigrig.desktop"
    echo "X-GNOME-Autostart-Delay=2" >> "$HOME/.config/autostart/gigrig.desktop"
    ok "The app opens by itself after log-in"

    if [ -f /etc/gdm3/custom.conf ]; then
        # Log in automatically, and use the X11 desktop rather than Wayland so that
        # Claude can take screenshots when troubleshooting over Remote Control.
        conf="$(sudo cat /etc/gdm3/custom.conf)"
        new="$(printf '%s\n' "$conf" | awk -v user="$USER" '
            BEGIN { done = 0 }
            /^\[daemon\]/ { print; print "AutomaticLoginEnable=true"; print "AutomaticLogin=" user; print "WaylandEnable=false"; done = 1; next }
            /^#? *AutomaticLoginEnable *=/ || /^#? *AutomaticLogin *=/ || /^#? *WaylandEnable *=/ { next }
            { print }
            END { if (!done) { print "[daemon]"; print "AutomaticLoginEnable=true"; print "AutomaticLogin=" user; print "WaylandEnable=false" } }')"
        if [ "$conf" != "$new" ]; then
            sudo cp /etc/gdm3/custom.conf /etc/gdm3/custom.conf.before-gigrig 2>/dev/null || true
            printf '%s\n' "$new" | sudo tee /etc/gdm3/custom.conf > /dev/null
            REBOOT_NEEDED=1
        fi
        ok "Logs in as $USER by itself, on the X11 desktop"
    else
        note "No GDM log-in screen found, so automatic log-in was not set. Set it in the system settings."
    fi

    # No screen lock, blanking or sleep in the middle of a set.
    if [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ] && command -v gsettings > /dev/null 2>&1; then
        gsettings set org.gnome.desktop.session idle-delay 0 2>/dev/null || true
        gsettings set org.gnome.desktop.screensaver lock-enabled false 2>/dev/null || true
        gsettings set org.gnome.desktop.screensaver idle-activation-enabled false 2>/dev/null || true
        gsettings set org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type 'nothing' 2>/dev/null || true
        gsettings set org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type 'nothing' 2>/dev/null || true
        gsettings set org.gnome.settings-daemon.plugins.power idle-dim false 2>/dev/null || true
        gsettings set org.gnome.desktop.notifications show-banners false 2>/dev/null || true
        gsettings set org.gnome.software download-updates false 2>/dev/null || true
        gsettings set org.gnome.software allow-updates false 2>/dev/null || true
        ok "No screen lock, blanking, sleep or pop-ups"
    else
        note "No desktop session, so the screen-lock and sleep settings were skipped. Run this again from the desktop."
    fi

    # Nothing updates by itself: a gig machine changes only when Tom (or Claude) updates it.
    put_file /etc/apt/apt.conf.d/99gigrig-no-auto-updates '// Gig Rig (linux/install.sh): no automatic updates on the rig
APT::Periodic::Update-Package-Lists "0";
APT::Periodic::Download-Upgradeable-Packages "0";
APT::Periodic::Unattended-Upgrade "0";
APT::Periodic::AutocleanInterval "0";' || true
    sudo systemctl disable --now unattended-upgrades.service > /dev/null 2>&1 || true
    sudo systemctl disable --now apt-daily.timer apt-daily-upgrade.timer > /dev/null 2>&1 || true
    if command -v snap > /dev/null 2>&1; then
        sudo snap refresh --hold > /dev/null 2>&1 || true
    fi
    ok "Automatic updates off (update by hand between gigs: see the guide)"

    # The printer finder (cups-browsed) once ignored its stop and held a shut-down of the W1 for 90 seconds
    # (18 Dec 2026). The rig prints nothing, so it is switched off. The way back: systemctl enable --now cups-browsed.
    if systemctl list-unit-files cups-browsed.service > /dev/null 2>&1; then
        sudo systemctl disable --now cups-browsed.service > /dev/null 2>&1 || true
        ok "Printer finder off (it could hold a shut-down for 90 seconds)"
    fi
fi

# ---------------------------------------------------------------------------
# The Scarlett's Gain, 48 V and Inst from the app (11 Dec 2026): Focusrite's helper fcp-server, built by its own
# script, only when a Scarlett 16i16, 18i16 or 18i20 4th gen is plugged in (docs/linux-setup.md, "The Scarlett's controls").
if [ "$APP_ONLY" -eq 0 ] && grep -qsE '^1235:821[bcd]$' /proc/asound/card*/usbid; then
    say "The Scarlett's controls"
    "$SCRIPT_DIR/scarlett-controls.sh" --yes || note "The Scarlett's helper did not install. Run $SCRIPT_DIR/scarlett-controls.sh by itself to see why."
fi

# ---------------------------------------------------------------------------
say "Done"

echo "   Installed build: $label"
if [ "$APP_ONLY" -eq 1 ]; then
    echo "   Quit the Gig Rig app and open it again (or restart the computer) to use it."
    echo "   To go back: $SCRIPT_DIR/rollback.sh (or the 'Gig Rig: go back a build' icon)."
fi
echo "   Check the set-up any time with:  $SCRIPT_DIR/rig-check.sh"
if [ "$REBOOT_NEEDED" -eq 1 ]; then
    echo
    echo "   >>> Restart the computer now to finish. <<<"
    [ "$MODE" = rig ] && echo "   After the restart it logs in and opens the Gig Rig app by itself."
elif [ "$RELOGIN_NEEDED" -eq 1 ]; then
    echo
    echo "   >>> Log out and back in once (top-right menu, Log Out), so the realtime rights apply. <<<"
    [ "$MODE" = test ] && echo "   On a USB stick, click the user name on the log-in screen to get back in (no password)."
fi
echo
