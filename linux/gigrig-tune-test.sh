#!/usr/bin/env bash
# Checks the rig's tuning step (gigrig-tune, written by linux/install.sh) against a pretend /sys made of files.
# It is the proof that the cure for the W1's spikes is not skipped when the graphics driver loads late
# (build 407, 10 Dec 2026: the step ran 0.12 s after the driver began to load and wrote "none").
#
#   linux/gigrig-tune-test.sh [path to gigrig-tune]     (default: the one inside linux/install.sh)
#
# Changes nothing on the computer: everything happens in a temporary folder.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

tune="${1:-}"
if [ -z "$tune" ]; then
    # Cut the step out of install.sh: from its first line to the line before "exit 0'".
    tune="$work/gigrig-tune"
    sed -n "/^put_file \/usr\/local\/sbin\/gigrig-tune '#!\/bin\/sh\$/,/^exit 0' || true\$/p" "$here/install.sh" \
        | sed -e "1s/.*/#!\/bin\/sh/" -e '$d' > "$tune"
    [ -s "$tune" ] || { echo "FAIL  could not find the tuning step inside install.sh"; exit 1; }
fi

fails=0
say() { if [ "$1" = ok ]; then echo "ok    $2"; else echo "FAIL  $2"; fails=$((fails + 1)); fi; }

pretend() {     # pretend <name> <vendor> <class>: a fresh pretend computer with one display device
    root="$work/$1"
    mkdir -p "$root/sys/bus/pci/devices/0000:64:00.0" "$root/sys/kernel/debug/dri" "$root/run"
    echo "$2" > "$root/sys/bus/pci/devices/0000:64:00.0/vendor"
    echo "$3" > "$root/sys/bus/pci/devices/0000:64:00.0/class"
}
allowed() { mkdir -p "$1"; printf '\001\000\000\000' > "$1/amdgpu_gfxoff"; }
word() { cat "$work/$1/run/gigrig-tune/gfxoff" 2>/dev/null; }
value() { dd if="$1" bs=4 count=1 2>/dev/null | od -An -tu4 | tr -d ' '; }

# 1. The W1's morning: an AMD chip in the PCI list, no graphics card listed yet, the driver's file three seconds late.
pretend late 0x1002 0x030000
( sleep 3; allowed "$work/late/sys/kernel/debug/dri/0000:64:00.0" ) &
GIGRIG_TUNE_ROOT="$work/late" GIGRIG_TUNE_WAIT=15 sh "$tune"
wait
[ "$(word late)" = off ] && [ "$(value "$work/late/sys/kernel/debug/dri/0000:64:00.0/amdgpu_gfxoff")" = 0 ] \
    && say ok "the driver arriving three seconds late is waited for, and the power saving is held off (word: $(word late))" \
    || say bad "the driver arriving late: the word is '$(word late)', wanted 'off'"

# 2. The driver already there.
pretend ready 0x1002 0x038000
allowed "$work/ready/sys/kernel/debug/dri/1"
GIGRIG_TUNE_ROOT="$work/ready" GIGRIG_TUNE_WAIT=5 sh "$tune"
[ "$(word ready)" = off ] && say ok "with the driver already loaded the power saving is held off" || say bad "driver ready: the word is '$(word ready)', wanted 'off'"

# 3. An AMD chip whose driver never offers the setting: never "none".
pretend never 0x1002 0x030000
GIGRIG_TUNE_ROOT="$work/never" GIGRIG_TUNE_WAIT=2 sh "$tune"
[ "$(word never)" = missing ] && say ok "an AMD chip whose setting never appears is reported as missing, never as no AMD graphics" || say bad "setting never appears: the word is '$(word never)', wanted 'missing'"

# 4. No AMD graphics: nothing to do, and no waiting.
pretend other 0x8086 0x030000
started=$(date +%s)
GIGRIG_TUNE_ROOT="$work/other" GIGRIG_TUNE_WAIT=20 sh "$tune"
[ "$(word other)" = none ] && [ $(( $(date +%s) - started )) -lt 5 ] && say ok "a computer without AMD graphics is left alone, with no wait" || say bad "no AMD graphics: the word is '$(word other)', wanted 'none' at once"

# 5. An AMD device that is not a display (class 0x0c....) is not taken for one.
pretend usb 0x1002 0x0c0330
GIGRIG_TUNE_ROOT="$work/usb" GIGRIG_TUNE_WAIT=20 sh "$tune"
[ "$(word usb)" = none ] && say ok "an AMD device that is not a display is not taken for graphics" || say bad "AMD non-display: the word is '$(word usb)', wanted 'none'"

# 6. The cores' deepest sleep (18 Dec 2026): every sleep state slower than 100 us to wake is switched off, the lighter
#    ones are left, and a processor without one says "none".
deepword() { cat "$work/$1/run/gigrig-tune/deepsleep" 2>/dev/null; }
state() {       # state <name> <cpu> <n> <latency>
    mkdir -p "$work/$1/sys/devices/system/cpu/cpu$2/cpuidle/state$3"
    echo "$4" > "$work/$1/sys/devices/system/cpu/cpu$2/cpuidle/state$3/latency"
    echo 0 > "$work/$1/sys/devices/system/cpu/cpu$2/cpuidle/state$3/disable"
}
pretend sleepy 0x8086 0x030000
for cpu in 0 1; do state sleepy $cpu 0 0; state sleepy $cpu 1 1; state sleepy $cpu 2 18; state sleepy $cpu 3 350; done
GIGRIG_TUNE_ROOT="$work/sleepy" GIGRIG_TUNE_WAIT=2 sh "$tune"
dis() { cat "$work/sleepy/sys/devices/system/cpu/cpu$1/cpuidle/state$2/disable"; }
[ "$(deepword sleepy)" = off ] && [ "$(dis 0 3)" = 1 ] && [ "$(dis 1 3)" = 1 ] && [ "$(dis 0 2)" = 0 ] && [ "$(dis 1 1)" = 0 ] && [ "$(dis 0 0)" = 0 ] \
    && say ok "the cores' deepest sleep (350 us to wake) is switched off on every core and the lighter sleeps are left" \
    || say bad "deepest sleep: the word is '$(deepword sleepy)', state3 $(dis 0 3)/$(dis 1 3), state2 $(dis 0 2)"

pretend light 0x8086 0x030000
state light 0 0 0; state light 0 1 1; state light 0 2 18
GIGRIG_TUNE_ROOT="$work/light" GIGRIG_TUNE_WAIT=2 sh "$tune"
[ "$(deepword light)" = none ] && [ "$(cat "$work/light/sys/devices/system/cpu/cpu0/cpuidle/state2/disable")" = 0 ] \
    && say ok "a processor with no slow sleep state is left alone and says none" || say bad "no slow sleep: the word is '$(deepword light)', wanted 'none'"

[ "$(deepword other)" = none ] && say ok "a computer that shows no sleep states at all says none" || say bad "no sleep states: the word is '$(deepword other)'"

[ "$fails" -eq 0 ] && { echo "Tuning step: all checks passed"; exit 0; }
echo "Tuning step: $fails check(s) failed"; exit 1
