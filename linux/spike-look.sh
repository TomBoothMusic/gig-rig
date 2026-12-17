#!/usr/bin/env bash
# Gig Rig: a look at what the rig computer is doing while the app plays (9 Dec 2026, the W1's DSP spikes).
#
# It only LOOKS. It changes no setting and installs nothing. With --deep (needs sudo) it also switches the
# kernel's own stall detector and its "who ran when" tracer on for a few seconds, and switches them off again.
#
#   linux/spike-look.sh              the quick look, about 15 seconds, no password
#   linux/spike-look.sh --deep       the quick look, then about a minute of the kernel's own measurements (sudo)
#   linux/spike-look.sh --seconds 30 watch for longer (the quick look's sampling time)
#
# Run it while the app is open on the interface and the DSP figure is misbehaving. Paste what it prints, or let
# the Claude session on the rig read it. How to read it: docs/health-warning.md, "Looking live on the rig computer".

set -u
shopt -s nullglob
exec < /dev/null     # a "cat" of files that are not there on this computer must not wait for the keyboard
DEEP=0
SECS=10

while [ $# -gt 0 ]; do
    case "$1" in
        --deep)    DEEP=1 ;;
        --seconds) shift; SECS="${1:-10}" ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *)         echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
    shift
done

say()  { printf '\n== %s ==\n' "$1"; }
have() { command -v "$1" > /dev/null 2>&1; }

PID="$(pgrep -x GigRig | head -1)"

say "The computer"
echo "Kernel: $(uname -r) $(uname -v | grep -o 'PREEMPT[_A-Z]*' | head -1)"
echo "Start-up options: $(tr ' ' '\n' < /proc/cmdline | grep -E '^(preempt=|threadirqs|amd_pstate|processor\.|idle=|nosmt|isolcpus|nohz|usbcore|mitigations)' | xargs)"
echo "Speed control: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_driver 2>/dev/null) $(cat /sys/devices/system/cpu/amd_pstate/status 2>/dev/null)"
echo "Governor: $(cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor 2>/dev/null | sort | uniq -c | xargs)"
echo "Power preference: $(cat /sys/devices/system/cpu/cpu*/cpufreq/energy_performance_preference 2>/dev/null | sort | uniq -c | xargs)"
echo "Power Mode service: $(systemctl is-active power-profiles-daemon 2>/dev/null) / $(systemctl is-enabled power-profiles-daemon 2>/dev/null)"
echo "Load: $(cut -d' ' -f1-3 /proc/loadavg)   Uptime: $(uptime -p 2>/dev/null)"
for z in /sys/class/thermal/thermal_zone*/temp; do [ -r "$z" ] && printf 'Temp %s: %s C\n' "$(cat "${z%temp}type" 2>/dev/null)" "$(( $(cat "$z") / 1000 ))"; done
[ -r /dev/cpu_dma_latency ] && echo "cpu_dma_latency rights: $(stat -c '%A %U:%G' /dev/cpu_dma_latency)"

say "The app and its threads (CLS FF = realtime; RTPRIO; PSR = the core it is on)"
if [ -z "$PID" ]; then
    echo "GigRig is NOT running. Start it on the interface and run this again."
else
    ps -L -o tid,cls,rtprio,ni,psr,pcpu,comm -p "$PID" | sort -k3 -n -r | head -25
    AUDIO_TID="$(ps -L -o tid=,cls=,rtprio= -p "$PID" | awk '$2=="FF"{print $3, $1}' | sort -n -r | head -1 | awk '{print $2}')"
    echo "Taken as the audio thread: ${AUDIO_TID:-none found (not realtime?)}"
    [ -r "$HOME/.config/GigRig/audio-tuning.txt" ] && echo "Speed switches: $(tr '\n' ' ' < "$HOME/.config/GigRig/audio-tuning.txt")"
    [ -r "$HOME/.config/GigRig/audio-settings.txt" ] && echo "Audio settings: $(tr '\n' ' ' < "$HOME/.config/GigRig/audio-settings.txt")"
fi

say "Interrupt threads and other realtime work (anything above the audio thread can push it aside)"
ps -eLo cls,rtprio,psr,pcpu,comm | awk '$1=="FF" || $1=="RR"' | sort -k2 -n -r | head -30

say "Who else is busy (top of the whole computer)"
ps -eo pcpu,pmem,psr,comm --sort=-pcpu | head -12

# ---------------------------------------------------------------------------
say "Sampling for $SECS seconds: core speeds, sleep states, interrupts, the audio thread"

snap_idle() { for f in /sys/devices/system/cpu/cpu[0-9]*/cpuidle/state*/time; do printf '%s %s\n' "$f" "$(cat "$f")"; done; }
snap_irq()  { cat /proc/interrupts; }
snap_thread() { [ -n "${AUDIO_TID:-}" ] && grep -E 'voluntary_ctxt_switches|nonvoluntary_ctxt_switches' "/proc/$PID/task/$AUDIO_TID/status" 2>/dev/null | awk '{print $2}' | xargs; }

IDLE_BEFORE="$(snap_idle)"
IRQ_BEFORE="$(snap_irq)"
THREAD_BEFORE="$(snap_thread)"
declare -A LOW HIGH MOVES
LAST_CORE=""
CORE_CHANGES=0
END=$(( $(date +%s) + SECS ))

while [ "$(date +%s)" -lt "$END" ]; do
    for f in /sys/devices/system/cpu/cpu[0-9]*/cpufreq/scaling_cur_freq; do
        c="${f#/sys/devices/system/cpu/cpu}"; c="${c%%/*}"
        v="$(cat "$f" 2>/dev/null || echo 0)"
        [ -z "${LOW[$c]:-}" ] || [ "$v" -lt "${LOW[$c]}" ] && LOW[$c]="$v"
        [ -z "${HIGH[$c]:-}" ] || [ "$v" -gt "${HIGH[$c]}" ] && HIGH[$c]="$v"
    done
    if [ -n "${AUDIO_TID:-}" ]; then
        core="$(awk '{print $39}' "/proc/$PID/task/$AUDIO_TID/stat" 2>/dev/null)"
        [ -n "$LAST_CORE" ] && [ "$core" != "$LAST_CORE" ] && CORE_CHANGES=$(( CORE_CHANGES + 1 ))
        LAST_CORE="$core"
        MOVES[$core]=$(( ${MOVES[$core]:-0} + 1 ))
    fi
    sleep 0.05
done

IDLE_AFTER="$(snap_idle)"
IRQ_AFTER="$(snap_irq)"
THREAD_AFTER="$(snap_thread)"

echo "Core speeds seen, MHz (lowest to highest):"
for c in $(printf '%s\n' "${!LOW[@]}" | sort -n); do printf '  cpu%-2s %5d to %5d   audio thread seen here %s times\n' "$c" $(( LOW[$c] / 1000 )) $(( HIGH[$c] / 1000 )) "${MOVES[$c]:-0}"; done
echo "The audio thread changed core at least $CORE_CHANGES times (sampled 20 times a second, so the true figure is higher)."
[ -n "$THREAD_BEFORE" ] && echo "Audio thread: waited (voluntary) and pushed aside (non-voluntary) switches, before: $THREAD_BEFORE  after: $THREAD_AFTER"

echo "Time each core spent in each sleep state, ms over the sample (deep states with long times mean cores are dozing):"
paste <(echo "$IDLE_BEFORE") <(echo "$IDLE_AFTER") | awk '{
    split($1, p, "/"); cpu = p[6]; st = p[8]; d = ($4 - $2) / 1000; sum[cpu " " st] = d }
    END { for (k in sum) print k, sum[k] }' | sort -V | awk '{ line[$1] = line[$1] sprintf("  %s %6.0f", $2, $3) } END { for (c in line) print "  " c ":" line[c] }' | sort -V
echo "  state names: $(for s in /sys/devices/system/cpu/cpu0/cpuidle/state*; do printf '%s=%s(%sus) ' "$(basename "$s")" "$(cat "$s/name")" "$(cat "$s/latency")"; done)"

echo "Busiest interrupts over the sample (count, name):"
paste -d'|' <(echo "$IRQ_BEFORE") <(echo "$IRQ_AFTER") | awk -F'|' 'NR > 1 {
    n = split($1, a, " "); m = split($2, b, " "); before = 0; after = 0
    for (i = 2; i <= n; i++) if (a[i] ~ /^[0-9]+$/) before += a[i]
    for (i = 2; i <= m; i++) if (b[i] ~ /^[0-9]+$/) after += b[i]
    name = ""; for (i = m; i > 1 && b[i] !~ /^[0-9]+$/; i--) name = b[i] " " name
    if (after - before > 0) printf "  %8d  %s %s\n", after - before, a[1], name }' | sort -n -r | head -14

# The graphics driver's interrupts and its power saving: the W1's spikes were the graphics core waking (GFXOFF).
echo "Graphics driver (amdgpu) interrupts: $(paste -d'|' <(echo "$IRQ_BEFORE") <(echo "$IRQ_AFTER") | awk -F'|' -v secs="$SECS" '/amdgpu/ {
    n = split($1, a, " "); m = split($2, b, " "); before = 0; after = 0
    for (i = 2; i <= n; i++) if (a[i] ~ /^[0-9]+$/) before += a[i]
    for (i = 2; i <= m; i++) if (b[i] ~ /^[0-9]+$/) after += b[i]
    total += after - before; seen = 1 }
    END { if (seen) printf "%d in the sample, %.1f a second", total, total / (secs > 0 ? secs : 1); else printf "none listed (no AMD graphics, or the driver is not loaded)" }')"
echo "Processor's deepest sleep, as the rig's tuning left it at the start: $(cat /run/gigrig-tune/deepsleep 2>/dev/null || echo 'not looked at') (off = not used, the cure of 18 Dec 2026; allowed = a core woken from it runs a block slow)"
echo "Graphics core's power saving, as the rig's tuning left it at the start: $(cat /run/gigrig-tune/gfxoff 2>/dev/null || echo 'not looked at') (off = kept on, the cure; allowed = it can power off and stall every core)"

if [ -r /proc/pressure/cpu ]; then echo "Pressure (cpu / memory / io, 10 s averages): $(grep -h some /proc/pressure/cpu /proc/pressure/memory /proc/pressure/io | awk '{print $2}' | xargs)"; fi

# ---------------------------------------------------------------------------
if [ "$DEEP" = 1 ]; then
    T=/sys/kernel/tracing
    say "Deep look (sudo): the kernel's own stall detector for 30 seconds"
    echo "This asks whether the computer itself (its firmware) stops the cores. The sound may click while it runs."

    if sudo test -w "$T/current_tracer" && sudo grep -qw hwlat "$T/available_tracers"; then
        sudo sh -c "echo 0 > $T/tracing_on; echo hwlat > $T/current_tracer; echo 10 > $T/tracing_thresh; echo > $T/trace; echo 1 > $T/tracing_on"
        sleep 30
        sudo sh -c "echo 0 > $T/tracing_on"
        echo "Stalls of 10 millionths of a second or more that no program caused (none listed = none found):"
        sudo grep -v '^#' "$T/trace" | tail -25
        echo "Longest seen: $(sudo cat "$T/tracing_max_latency" 2>/dev/null) us"
        sudo sh -c "echo nop > $T/current_tracer; echo 0 > $T/tracing_thresh; echo 1 > $T/tracing_on"
    else
        echo "The stall detector (hwlat) is not in this kernel, or sudo was refused."
    fi

    if [ -n "${AUDIO_TID:-}" ] && sudo test -w "$T/events/sched/sched_switch/enable"; then
        say "Deep look (sudo): what ran on the audio thread's core in its place, 10 seconds"
        sudo sh -c "echo 0 > $T/tracing_on; echo nop > $T/current_tracer; echo > $T/trace; echo 'prev_pid == $AUDIO_TID || next_pid == $AUDIO_TID' > $T/events/sched/sched_switch/filter; echo 1 > $T/events/sched/sched_switch/enable; echo 1 > $T/tracing_on"
        sleep 10
        sudo sh -c "echo 0 > $T/tracing_on; echo 0 > $T/events/sched/sched_switch/enable; echo 0 > $T/events/sched/sched_switch/filter"
        echo "Taken off the core while it still wanted to run (prev_state=R), by what, most often first:"
        sudo grep -v '^#' "$T/trace" | grep "prev_pid=$AUDIO_TID " | grep 'prev_state=R' | sed -n 's/.*next_comm=\([^ ]*\).*/\1/p' | sort | uniq -c | sort -n -r | head -12
        echo "Switches seen in all: $(sudo grep -vc '^#' "$T/trace")"
        sudo sh -c "echo > $T/trace; echo 1 > $T/tracing_on"
    fi

    say "Deep look (sudo): the graphics core's power saving right now"
    found=0
    for f in /sys/kernel/debug/dri/*/amdgpu_gfxoff; do
        sudo test -r "$f" || continue
        found=1
        v="$(sudo dd if="$f" bs=4 count=1 2>/dev/null | od -An -tu4 | tr -d ' ')"
        echo "  $f: $v ($([ "$v" = 0 ] && echo 'held off: the graphics core stays on' || echo 'ALLOWED: the graphics core can power off, and each wake stalls every core for about 1.7 ms'))"
    done
    [ "$found" = 1 ] || echo "  No amdgpu_gfxoff file (no AMD graphics, or sudo was refused)."

    say "Deep look (sudo): the system's own messages, last 30 lines that mention trouble"
    sudo dmesg --ctime 2>/dev/null | grep -iE 'xhci|usb|throttl|thermal|amd|mce|firmware|error|fail|stall|rcu' | tail -30
    have turbostat && { say "turbostat, 5 seconds"; sudo turbostat --quiet --interval 5 --num_iterations 1 2>/dev/null | head -24; }
fi

say "Done"
echo "Nothing was changed. The app's own Copy report has the block-by-block figures that go with this."
