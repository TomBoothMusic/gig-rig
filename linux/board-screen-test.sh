#!/usr/bin/env bash
# Gig Rig: the test of linux/board-screen.sh that CI runs (it is never run on the rig).
#
# It runs the script against a pretend desktop (small xrandr, xinput, curl and browser programs made here, which keep
# the screens and touch devices as files) and proves what the board's screen must do: the 10.1 inch 1024 x 600 screen is
# found and turned round with its touch, a big monitor is never taken for it or turned, the page opens on the board's
# screen (also with a monitor beside it) and only when it is plugged in, and closes when it is unplugged.
#
#   linux/board-screen-test.sh
#
# Needs no root and no screen. Everything it makes is under one temporary folder.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="$HERE/board-screen.sh"
WORK="$(mktemp -d /tmp/gigrig-board-test.XXXXXX)"
trap 'pkill -f -- "$WORK" > /dev/null 2>&1 || true; rm -rf "$WORK"' EXIT
fails=0

ok()   { printf 'PASS  %s\n' "$1"; }
bad()  { printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

export FAKE="$WORK/fake"
BIN="$WORK/bin"
export HOME="$WORK/home"
mkdir -p "$BIN" "$FAKE" "$HOME/.config/GigRig"
printf 'on = 1\nport = 8080\n' > "$HOME/.config/GigRig/remote.txt"

# ---- the pretend programs ----
cat > "$BIN/xrandr" << 'X'
#!/usr/bin/env bash
echo "xrandr $*" >> "$FAKE/calls"
if [ "${1:-}" = --current ]; then cat "$FAKE/screens"; exit 0; fi
if [ "${1:-}" = --output ] && [ "${3:-}" = --rotate ]; then
    sed -i -E "/^$2 connected/ s/(\+[0-9]+\+[0-9]+) (normal |left |right |inverted )?\(/\1 $4 (/" "$FAKE/screens"; exit 0
fi
exit 1
X
cat > "$BIN/xinput" << 'X'
#!/usr/bin/env bash
echo "xinput $*" >> "$FAKE/calls"
case "${1:-}" in
    list) cat "$FAKE/inputs" 2>/dev/null ;;
    map-to-output) echo "$2 $3" >> "$FAKE/mapped" ;;
    list-props) echo "	Coordinate Transformation Matrix (190):	-1.000000, 0.000000, 1.000000" ;;
esac
X
printf '#!/usr/bin/env bash\nexit 0\n' > "$BIN/curl"
cat > "$BIN/chromium" << 'X'
#!/usr/bin/env bash
echo "$*" > "$FAKE/browser"
exec python3 -c 'import time; time.sleep(300)' "$@"
X
cat > "$BIN/sleep" << 'X'
#!/usr/bin/env bash
# the watcher's pause: runs the test's next plug change, once
# (moved aside first, so a change may leave the next one in its place)
if [ -f "$FAKE/on-sleep" ]; then mv "$FAKE/on-sleep" "$FAKE/on-sleep.now"; bash "$FAKE/on-sleep.now"; rm -f "$FAKE/on-sleep.now"; fi
X
chmod +x "$BIN"/*
export PATH="$BIN:$PATH"
export GIGRIG_BOARD_NO_FULLSCREEN=1   # no real desktop to ask; and its pause must not run the pretend plugs
export GIGRIG_BOARD_LOGIN_WAIT=0       # the log-in's settling pause is for a real desktop

# Screens as xrandr --current prints them.
NEWHAVEN_ALONE='Screen 0: minimum 320 x 200, current 1024 x 600, maximum 16384 x 16384
HDMI-A-0 connected primary 1024x600+0+0 (normal left inverted right x axis y axis) 222mm x 125mm
   1024x600      60.00*+
   800x600       60.32
DisplayPort-0 disconnected (normal left inverted right x axis y axis)'
MONITOR_ALONE='Screen 0: minimum 320 x 200, current 3440 x 1440, maximum 16384 x 16384
HDMI-A-0 connected primary 3440x1440+0+0 (normal left inverted right x axis y axis) 800mm x 335mm
   3440x1440     59.97*+  49.99
   1920x1080     60.00
DisplayPort-0 disconnected (normal left inverted right x axis y axis)'
BOTH='Screen 0: minimum 320 x 200, current 4464 x 1440, maximum 16384 x 16384
DisplayPort-0 connected primary 3440x1440+0+0 (normal left inverted right x axis y axis) 800mm x 335mm
   3440x1440     59.97*+  49.99
HDMI-A-0 connected 1024x600+3440+0 (normal left inverted right x axis y axis) 222mm x 125mm
   1024x600      60.00*+'
CAMERA='Screen 0: minimum 320 x 200, current 1280 x 720, maximum 16384 x 16384
HDMI-A-0 connected primary 1280x720+0+0 (normal left inverted right x axis y axis) 150mm x 90mm
   1280x720      60.00*+'
INPUTS='⎡ Virtual core pointer                    	id=2	[master pointer  (3)]
⎜   ↳ Virtual core XTEST pointer              	id=4	[slave  pointer  (2)]
	Reporting 2 classes:
		Class originated from: 4. Type: XIValuatorClass
		Detail for Valuator 0:
		  Label: Abs X
		  Mode: absolute
⎜   ↳ Logitech USB Optical Mouse              	id=9	[slave  pointer  (2)]
	Reporting 3 classes:
		Class originated from: 9. Type: XIValuatorClass
		Detail for Valuator 0:
		  Label: Rel X
		  Mode: relative
⎜   ↳ ILITEK ILITEK-TP                        	id=11	[slave  pointer  (2)]
	Reporting 4 classes:
		Class originated from: 11. Type: XITouchClass
			Touch mode: direct
⎜   ↳ wch.cn USB2IIC_CTP_CONTROL              	id=12	[slave  pointer  (2)]
	Reporting 3 classes:
		Class originated from: 12. Type: XIValuatorClass
		Detail for Valuator 0:
		  Label: Abs MT Position X
		  Range: 0.000000 - 1023.000000
		  Mode: absolute
⎣ Virtual core keyboard                   	id=3	[master keyboard (2)]
    ↳ Video Bus                               	id=6	[slave  keyboard (3)]'

fresh() {   # fresh <screens>: a clean pretend desktop
    pkill -f -- "$WORK/home" > /dev/null 2>&1 || true
    rm -f "$FAKE"/calls "$FAKE"/mapped "$FAKE"/browser "$FAKE"/on-sleep "$HOME/gigrig/board-screen.txt"
    printf '%s\n' "$1" > "$FAKE/screens"; printf '%s\n' "$INPUTS" > "$FAKE/inputs"
}
rot_of() { awk -v n="$1" '$1 == n { for (i = 1; i <= NF; i++) if ($i ~ /^\(/) { print ($(i-1) ~ /^(left|right|inverted)$/) ? $(i-1) : "normal"; exit } }' "$FAKE/screens"; }
wait_for() { for _ in $(seq 1 50); do [ -s "$FAKE/$1" ] && return 0; /bin/sleep 0.1; done; return 1; }

# ---- 1. The Newhaven alone ----
fresh "$NEWHAVEN_ALONE"
"$SCRIPT" > /dev/null
wait_for browser || true
check "the 10.1 inch screen is turned upside down" '[ "$(rot_of HDMI-A-0)" = inverted ]'
check "its touch is put on it (touch class)" 'grep -qx "11 HDMI-A-0" "$FAKE/mapped"'
check "a single-touch board with absolute X is put on it too" 'grep -qx "12 HDMI-A-0" "$FAKE/mapped"'
check "the mouse and the pretend XTEST pointer are left alone" '! grep -Eq "^(4|9) " "$FAKE/mapped"'
check "the page opens at zoom 1 on it" 'grep -q -- "--force-device-scale-factor=1.00" "$FAKE/browser" && grep -q -- "--window-position=0,0" "$FAKE/browser"'
check "the page is the board page" 'grep -q "127.0.0.1:8080/?board" "$FAKE/browser"'
"$SCRIPT" --check > "$FAKE/said"
check "--check says what it found" 'grep -q "Board.s screen: HDMI-A-0, turned inverted" "$FAKE/said"'

# ---- 2. A big monitor alone ----
fresh "$MONITOR_ALONE"
"$SCRIPT" > /dev/null
wait_for browser || true
check "a big monitor is never turned" '[ "$(rot_of HDMI-A-0)" = normal ] && ! grep -q -- "--rotate" "$FAKE/calls"'
check "no touch is mapped with no board screen" '[ ! -s "$FAKE/mapped" ]'

# ---- 3. Both at once: the page goes on the board's screen ----
fresh "$BOTH"
"$SCRIPT" > /dev/null
wait_for browser || true
check "with a monitor beside it, only the board's screen is turned" '[ "$(rot_of HDMI-A-0)" = inverted ] && [ "$(rot_of DisplayPort-0)" = normal ]'
check "the page is put on the board's screen" 'grep -q -- "--window-position=3440,0" "$FAKE/browser" && grep -q -- "--window-size=1024,600" "$FAKE/browser"'
check "touch goes on the board's screen, not the monitor" 'grep -qx "11 HDMI-A-0" "$FAKE/mapped"'

# ---- 4. --turn 0 and a camera monitor ----
fresh "$NEWHAVEN_ALONE"
"$SCRIPT" --turn 0 > /dev/null
check "--turn 0 leaves it the right way up" '[ "$(rot_of HDMI-A-0)" = normal ]'
fresh "$CAMERA"
"$SCRIPT" > /dev/null
wait_for browser || true
check "a 1280 x 720 stand-in screen is the board's screen but not turned unless asked" '[ "$(rot_of HDMI-A-0)" = normal ] && grep -qx "11 HDMI-A-0" "$FAKE/mapped"'

# ---- 5. After log-in: plug in, unplug ----
fresh "$MONITOR_ALONE"
printf 'printf "%%s\\n" "%s" > "$FAKE/screens"\n' "$NEWHAVEN_ALONE" > "$FAKE/on-sleep"
GIGRIG_BOARD_WATCH_ONCE=1 "$SCRIPT" --at-login > /dev/null
wait_for browser || true
check "with only a monitor at log-in, the desktop is left until the board's screen is plugged in" '! grep -q -- "--rotate" <(head -3 "$FAKE/calls")'
check "plugging the board's screen in turns it and opens the page" '[ "$(rot_of HDMI-A-0)" = inverted ] && [ -s "$FAKE/browser" ]'
check "the page is running" 'pgrep -f -- "$HOME/gigrig/board-screen-browser" > /dev/null'
printf 'printf "%%s\\n" "%s" > "$FAKE/screens"\n' "$MONITOR_ALONE" > "$FAKE/on-sleep"
GIGRIG_BOARD_WATCH_ONCE=1 "$SCRIPT" --watch > /dev/null
/bin/sleep 0.3
check "unplugging it closes the page (the monitor gets the desktop; also proves the browser never holds the watcher's lock)" '! pgrep -f -- "$HOME/gigrig/board-screen-browser" > /dev/null'

# ---- 5b. A monitor plugged in beside the board's screen: the page is put back on the board's screen ----
fresh "$NEWHAVEN_ALONE"
"$SCRIPT" > /dev/null; wait_for browser || true
rm -f "$FAKE/browser" "$FAKE/mapped"
printf 'printf "%%s\\n" "%s" > "$FAKE/screens"\n' "$BOTH" > "$FAKE/on-sleep"
GIGRIG_BOARD_WATCH_ONCE=1 "$SCRIPT" --watch > /dev/null
wait_for browser || true
check "a monitor plugged in beside it: the page opens again on the board's screen" 'grep -q -- "--window-position=3440,0" "$FAKE/browser"'
check "and its touch is put on the board's screen again" 'grep -qx "11 HDMI-A-0" "$FAKE/mapped"'

# ---- 5c. The board's screen's own power pulled and put back, a monitor beside it (W1, 1 Jan 2027) ----
# The board's screen is missing for one look and back at the next: one round puts it right, and the round after must
# not take it for another screen plugged in and open the page again (the loading screen came back after the page showed).
fresh "$BOTH"
"$SCRIPT" > /dev/null; wait_for browser || true
rm -f "$FAKE/browser" "$HOME/gigrig/board-screen.log"
MONITOR_ONLY="$(printf '%s\n' "$BOTH" | sed -E 's/^HDMI-A-0 connected 1024x600\+3440\+0/HDMI-A-0 disconnected/; /^   1024x600/d')"
printf 'printf "%%s\\n" "%s" > "$FAKE/screens"\n' "$BOTH" > "$FAKE/back"
{ printf 'printf "%%s\\n" "%s" > "$FAKE/screens"\n' "$MONITOR_ONLY"; echo 'cp "$FAKE/back" "$FAKE/on-sleep"'; } > "$FAKE/on-sleep"
GIGRIG_BOARD_WATCH_ONCE=3 "$SCRIPT" --watch > /dev/null
/bin/sleep 0.3
check "power back on the board's screen: it is put right once" '[ "$(grep -c "gone for a moment" "$HOME/gigrig/board-screen.log")" = 1 ]'
check "and the next look does not take it for another screen and open the page again" '! grep -q "another screen" "$HOME/gigrig/board-screen.log" && [ ! -s "$FAKE/browser" ]'

# ---- 6. The desktop turns it back: put right again ----
fresh "$NEWHAVEN_ALONE"
printf 'sed -i "s/1024x600+0+0 inverted (/1024x600+0+0 (/" "$FAKE/screens"\n' > "$FAKE/on-sleep"
xrandr --output HDMI-A-0 --rotate inverted
GIGRIG_BOARD_WATCH_ONCE=1 "$SCRIPT" --watch > /dev/null
check "turned back by the desktop, it is turned again" '[ "$(rot_of HDMI-A-0)" = inverted ]'

# ---- 7. --desktop, --on-start, --off ----
fresh "$NEWHAVEN_ALONE"
"$SCRIPT" > /dev/null; wait_for browser || true
"$SCRIPT" --desktop > /dev/null; /bin/sleep 0.3
check "--desktop closes the page" '! pgrep -f -- "$HOME/gigrig/board-screen-browser" > /dev/null'
"$SCRIPT" --on-start > /dev/null < /dev/null
check "--on-start sets up the log-in and two icons" '[ -f "$HOME/.config/autostart/gigrig-board-screen.desktop" ] && grep -q -- "--at-login" "$HOME/.config/autostart/gigrig-board-screen.desktop" && [ -f "$HOME/.local/share/applications/gigrig-desktop.desktop" ] && [ -f "$HOME/.local/share/applications/gigrig-board-screen.desktop" ]'
"$SCRIPT" --off > /dev/null
check "--off takes them all away" '[ ! -f "$HOME/.config/autostart/gigrig-board-screen.desktop" ] && [ ! -f "$HOME/.local/share/applications/gigrig-desktop.desktop" ]'
"$SCRIPT" --turn 180 --desktop > /dev/null
check "the settings file keeps its words" 'grep -qx "turn = 180" "$HOME/gigrig/board-screen.txt"'

echo
if [ "$fails" -eq 0 ]; then echo "All board's screen checks passed."; else echo "$fails board's screen check(s) FAILED."; exit 1; fi
