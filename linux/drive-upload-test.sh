#!/usr/bin/env bash
# CI's check of linux/drive-upload.sh against pretend programs (nmcli, pgrep, rclone, systemctl): its five rules hold.
# Changes nothing outside a folder of its own. docs/drive-upload.md is the guide.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
FAILS=0
pass() { echo "ok   $1"; }
fail() { echo "FAIL $1"; FAILS=$((FAILS + 1)); }
check() { if eval "$2"; then pass "$1"; else fail "$1"; fi; }

mkdir -p "$T/bin" "$T/drive" "$T/rec" "$T/run"
export GIGRIG_DRIVE_BASE="$T/base" GIGRIG_BUSY_FILE="$T/rig-busy.txt" GIGRIG_WIFI_STATE="$T/run/state.txt" \
       GIGRIG_RECORDINGS="$T/rec" GIGRIG_UNIT_DIR="$T/units" GIGRIG_STILL_SECONDS=0 GIGRIG_WATCH_SECONDS=1 \
       PRETEND="$T" PATH="$T/bin:$PATH"

# The pretend programs. Wi-Fi and the app come from small files the test writes.
cat > "$T/bin/nmcli" <<'EOF'
#!/usr/bin/env bash
case "$*" in
  *"dev wifi list"*) [ -f "$PRETEND/ssid" ] && echo "yes:$(cat "$PRETEND/ssid")"; echo "no:Next door" ;;
  *"device status"*) echo "wlp1s0:wifi"; echo "usb0:ethernet" ;;
  *"con show --active"*) [ -f "$PRETEND/hotspot" ] && echo "GigRig hotspot 2.4 GHz"; echo "Wired connection 1" ;;
esac
EOF
# The way out to the internet: the Wi-Fi unless the test says otherwise.
cat > "$T/bin/ip" <<'EOF'
#!/usr/bin/env bash
[ "$*" = "route get 1.1.1.1" ] && echo "1.1.1.1 via 192.168.1.1 dev $(cat "$PRETEND/way" 2>/dev/null || echo wlp1s0) src 192.168.1.118"
[ "$*" = "-6 route get 2606:4700:4700::1111" ] && [ -f "$PRETEND/way6" ] && echo "2606:4700:4700::1111 from :: via fe80::1 dev $(cat "$PRETEND/way6") src 2001:db8::2"
[ "$*" = "route get 1.1.1.1" ] || [ "$*" = "-6 route get 2606:4700:4700::1111" ]
EOF
cat > "$T/bin/pgrep" <<'EOF'
#!/usr/bin/env bash
[ -f "$PRETEND/app" ]
EOF
cat > "$T/bin/rclone" <<'EOF'
#!/usr/bin/env bash
echo "rclone $*" >> "$PRETEND/rclone.calls"
case "$1" in
  listremotes) [ -f "$PRETEND/signed-in" ] && echo "gigrig-drive:" ;;
  config) [ "$2" = create ] && touch "$PRETEND/signed-in"; [ "$2" = delete ] && rm -f "$PRETEND/signed-in"; exit 0 ;;
  copyto)
    for a in "$@"; do case "$a" in gigrig-drive:*) dest="${a#gigrig-drive:}" ;; -*|copyto|[0-9]*) ;; *) [ -f "$a" ] && src="$a" ;; esac; done
    [ -n "${PRETEND_SLOW:-}" ] && sleep "$PRETEND_SLOW"
    [ -n "${PRETEND_REFUSE:-}" ] && case "$dest" in *"$PRETEND_REFUSE"*) exit 3 ;; esac
    mkdir -p "$PRETEND/drive/$(dirname "$dest")"
    [ -e "$PRETEND/drive/$dest" ] && exit 0          # --immutable: never written again
    cp "$src" "$PRETEND/drive/$dest" ;;
  *) ;;
esac
EOF
printf '#!/usr/bin/env bash\necho "systemctl $*" >> "$PRETEND/systemctl.calls"\n' > "$T/bin/systemctl"
printf '#!/usr/bin/env bash\necho "sudo $*" >> "$PRETEND/sudo.calls"\n' > "$T/bin/sudo"
chmod +x "$T/bin/"*

S="$HERE/drive-upload.sh"
busy() { printf 'busy: %s\nat: %s\n' "$1" "${2:-$(date +%s)}" > "$GIGRIG_BUSY_FILE"; }

# A night: two masters (one cut short), a client copy, raw tracks, stems and the recording mix.
R="$T/rec/2026-12-29 20-00-00"; mkdir -p "$R"
for f in "Master 2026-12-30 10-00-00 (95 to 312 s).wav" "Master 2026-12-30 11-00-00 (cut short).wav" "In 1 electric.wav" \
         "Recording mix.wav" "Recording mix before mastering.wav" "Made-up tune two - 2026-12-29.mp3" "Stem 3.wav"; do
    echo "$f" > "$R/$f"
done
echo "Made-up tune two - 2026-12-29.mp3 = Master 2026-12-30 10-00-00 (95 to 312 s).wav" > "$R/Client copies.txt"

# ---- set-up ----
"$S" setup > /dev/null 2>&1
check "setup refuses with no Wi-Fi joined, and changes nothing" "[ ! -f '$T/base/drive-upload.conf' ] && [ ! -f '$T/signed-in' ]"
echo "Home net" > "$T/ssid"; touch "$T/hotspot"
"$S" setup > /dev/null 2>&1
check "setup refuses while the rig's own hotspot is on" "[ ! -f '$T/base/drive-upload.conf' ]"
rm -f "$T/hotspot"
"$S" setup > /dev/null 2>&1
check "setup notes the home Wi-Fi and signs in with the scope that sees only the rig's own files" \
      "grep -qx 'home: Home net' '$T/base/drive-upload.conf' && grep -q 'config create gigrig-drive drive scope=drive.file' '$T/rclone.calls'"
check "setup starts the ten-minute timer" "grep -q 'enable --now gigrig-drive-upload.timer' '$T/systemctl.calls' && grep -q 'OnUnitActiveSec=10min' '$T/units/gigrig-drive-upload.timer'"
check "nothing secret in the files the app reads" "! grep -Eiq 'token|password|secret' '$T/base/drive-upload.conf' '$T/base/state.txt'"

# ---- rule 2: only at home ----
echo "Venue guest" > "$T/ssid"
"$S" run > /dev/null
check "another Wi-Fi uploads nothing" "[ -z \"\$(ls -A '$T/drive')\" ] && grep -q 'not on the home Wi-Fi' '$T/base/state.txt'"
rm -f "$T/ssid"
"$S" run > /dev/null
check "a cable alone uploads nothing" "[ -z \"\$(ls -A '$T/drive')\" ]"
echo "Home net" > "$T/ssid"; echo "now: try" > "$T/run/state.txt"
"$S" run > /dev/null
check "a hotspot being tried uploads nothing, even with the home name joined" "[ -z \"\$(ls -A '$T/drive')\" ] && grep -q 'hotspot' '$T/base/state.txt'"
echo "now: home" > "$T/run/state.txt"
echo usb0 > "$T/way"
"$S" run > /dev/null
check "at home with a tethering phone carrying the internet, nothing goes over the phone's data" \
      "[ -z \"\$(ls -A '$T/drive')\" ] && grep -q 'not going through the home Wi-Fi' '$T/base/state.txt'"
rm -f "$T/way"

# ---- rule 3: only when the rig is free ----
touch "$T/app"; rm -f "$GIGRIG_BUSY_FILE"
"$S" run > /dev/null
check "the app running without its busy note uploads nothing" "[ -z \"\$(ls -A '$T/drive')\" ]"
for w in recording soundcheck master tune "client copy" "gig mode"; do
    busy "$w"; "$S" run > /dev/null
    check "busy ($w) uploads nothing" "[ -z \"\$(ls -A '$T/drive')\" ]"
done
busy none $(( $(date +%s) - 600 )); "$S" run > /dev/null
check "an old 'none' (the app stuck) uploads nothing" "[ -z \"\$(ls -A '$T/drive')\" ] && grep -q 'old' '$T/base/state.txt'"

# ---- rule 4: only finished masters and client copies ----
busy none; "$S" run > /dev/null
D="$T/drive/GigRig recordings/2026-12-29 20-00-00"
check "the finished master and its client copy went up" "[ -f '$D/Master 2026-12-30 10-00-00 (95 to 312 s).wav' ] && [ -f '$D/Made-up tune two - 2026-12-29.mp3' ]"
check "never a cut-short master, a raw track, a stem or the recording mix" \
      "[ \$(ls '$D' | wc -l) -eq 2 ]"
check "each is noted in the recording's own folder" "[ \$(grep -c ' = ' '$R/Uploaded to Drive.txt') -eq 2 ] && grep -q 'up to date' '$T/base/state.txt'"
check "uploads only with copyto --immutable, never sync, move or delete" \
      "grep -q 'copyto --immutable' '$T/rclone.calls' && ! grep -Eq 'rclone (sync|move|delete|purge|deletefile)' '$T/rclone.calls'"

# ---- rule 1: nothing sent twice, nothing on the rig touched ----
before="$(grep -c copyto "$T/rclone.calls")"
"$S" run > /dev/null
check "a second look sends nothing again" "[ \"\$(grep -c copyto '$T/rclone.calls')\" -eq $before ]"
check "every file on the rig is still there, unchanged" "[ \$(ls '$R' | wc -l) -eq 9 ] && [ \"\$(cat '$R/In 1 electric.wav')\" = 'In 1 electric.wav' ]"

# A file still being written waits.
echo new > "$R/Master 2026-12-30 12-00-00.wav"
GIGRIG_STILL_SECONDS=120 "$S" run > /dev/null
check "a master still being written waits" "[ ! -f '$D/Master 2026-12-30 12-00-00.wav' ]"

# ---- rule 3 again: the rig gets busy part way through an upload ----
( sleep 1; busy recording ) &
PRETEND_SLOW=4 "$S" run > /dev/null
wait
check "an upload stops when the rig starts recording, and is not noted as sent" \
      "[ ! -f '$D/Master 2026-12-30 12-00-00.wav' ] && ! grep -q '12-00-00' '$R/Uploaded to Drive.txt' && grep -q 'busy (recording)' '$T/base/state.txt'"
busy none; "$S" run > /dev/null
check "it goes up at the next look once the rig is free" "[ -f '$D/Master 2026-12-30 12-00-00.wav' ]"

# The app closed: nothing to disturb.
rm -f "$T/app" "$GIGRIG_BUSY_FILE"; echo "x" > "$R/Master 2026-12-30 13-00-00.wav"
"$S" run > /dev/null
check "with the app closed it uploads" "[ -f '$D/Master 2026-12-30 13-00-00.wav' ]"

# IPv6 (bug check, 30 Dec 2026): metrics only rank within one family, so a phone's IPv6 way out can win with the home
# Wi-Fi joined. Then nothing goes up.
echo z > "$R/Master 2026-12-30 15-00-00.wav"
echo usb0 > "$T/way6"; "$S" run > /dev/null
check "the internet's IPv6 way out by the phone uploads nothing" "[ ! -f '$D/Master 2026-12-30 15-00-00.wav' ]"
echo wlp1s0 > "$T/way6"; "$S" run > /dev/null
check "with IPv6 by the Wi-Fi as well it uploads" "[ -f '$D/Master 2026-12-30 15-00-00.wav' ]"
rm -f "$T/way6"

# A copy whose name ends another one's already sent is still sent (the note is matched from the line's start).
echo a > "$R/Girl - 2026-12-29.mp3"
echo "Girl - 2026-12-29.mp3 = Master 2026-12-30 10-00-00 (95 to 312 s).wav" >> "$R/Client copies.txt"
echo "Brown Eyed Girl - 2026-12-29.mp3 = 2026-12-30 09:00" >> "$R/Uploaded to Drive.txt"
"$S" run > /dev/null
check "a name ending another one's sent is still sent" "[ -f '$D/Girl - 2026-12-29.mp3' ]"

# A master a crash left half written keeps "(being written)" in its name and never goes up.
echo d > "$R/Master 2026-12-30 18-00-00 (being written).wav"
"$S" run > /dev/null
check "a master left half written by a crash is never sent" "[ ! -f '$D/Master 2026-12-30 18-00-00 (being written).wav' ]"

# One file Drive refuses never holds up the others.
echo b > "$R/Master 2026-12-30 16-00-00.wav"; echo c > "$R/Master 2026-12-30 17-00-00.wav"
PRETEND_REFUSE="16-00-00" "$S" run > /dev/null
check "a file Drive refuses does not stop the ones after it" \
      "[ ! -f '$D/Master 2026-12-30 16-00-00.wav' ] && [ -f '$D/Master 2026-12-30 17-00-00.wav' ] && grep -q 'could not upload 1 file' '$T/base/state.txt'"

# ---- off, on and the way back ----
"$S" off > /dev/null; echo y > "$R/Master 2026-12-30 14-00-00.wav"; "$S" run > /dev/null
check "off: the timer's look sends nothing" "[ ! -f '$D/Master 2026-12-30 14-00-00.wav' ]"
"$S" on > /dev/null
"$S" remove > /dev/null
check "remove: timer and sign-in gone, Drive and the rig untouched" \
      "[ ! -f '$T/units/gigrig-drive-upload.timer' ] && [ ! -f '$T/signed-in' ] && [ -f '$D/Master 2026-12-30 13-00-00.wav' ] && [ -f '$R/Uploaded to Drive.txt' ]"

echo
[ "$FAILS" -eq 0 ] && echo "All drive upload checks passed." || echo "$FAILS drive upload check(s) FAILED."
exit "$FAILS"
