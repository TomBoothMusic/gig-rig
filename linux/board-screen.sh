#!/usr/bin/env bash
# Gig Rig: the board's screen.
#
# Opens the rig's own control page (the same page the tablet and the phone use) full screen on the board's own
# screen, with nothing else showing: the board's touchscreen becomes the rig's main screen. The sound never depends
# on it: if the browser closed or froze, the audio carries on. Plain-language steps: docs/linux-setup.md, "The
# board's screen". The page itself: docs/remote.md.
#
#   linux/board-screen.sh              open it now (waits up to two minutes for the app's page)
#   linux/board-screen.sh --on-start   from the next log-in: the page opens by itself whenever the board's screen is
#                                      plugged in, and closes when it is unplugged; adds two icons, "Gig Rig: board
#                                      screen" and "Gig Rig: desktop"
#   linux/board-screen.sh --off        stop all that (the app is not touched)
#   linux/board-screen.sh --desktop    close the page now and leave the ordinary desktop (the app keeps running)
#   linux/board-screen.sh --turn 180   the board's screen is mounted upside down: turn its picture and its touch round.
#                                      --turn 0 = the right way up. Never set: a 1024 x 600 screen (the Newhaven 10.1 inch,
#                                      mounted turned round on the plywood board and in Rev C) is turned, any other is not
#   linux/board-screen.sh --check      say which screen is the board's, how it is turned and what touches it; changes nothing
#   linux/board-screen.sh --zoom 1.25  how big everything is drawn; by default worked out from the board screen's size
#                                      (1 on the 10.1 inch 1024 x 600 screen, 1.25 on a 1280 x 800 one)
#
# Which screen is the board's: the one named in the settings file (below), or else a plugged-in screen of 1280 x 800
# or smaller (the Newhaven is 1024 x 600). A big monitor is never taken for it, never turned, and gets the ordinary
# desktop. Settings, kept between runs: ~/gigrig/board-screen.txt (turn, zoom, output, touch, name).
#
# While the page opens the board's screen is held black (the cover, below), so the desktop never shows on it.
#
# Needs the app's Remote screen switched on (the tick box on its Remote screen tab). --on-start offers to
# switch it on for the next start. To get out of the full-screen page with a keyboard: Alt+F4.
#
# Run it as the normal user, not with sudo. It changes nothing outside the user's own folders, and nothing it does to a
# screen outlasts the log-in: it is done again at each one.

set -euo pipefail

RIG_HOME="${GIGRIG_HOME:-$HOME/gigrig}"
SETTINGS="$HOME/.config/GigRig/remote.txt"
MINE="$RIG_HOME/board-screen.txt"
AUTOSTART="$HOME/.config/autostart/gigrig-board-screen.desktop"
APPS="$HOME/.local/share/applications"
PROFILE="$RIG_HOME/board-screen-browser"
LOCK="$RIG_HOME/board-screen-watch.lock"
SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
WATCH_SECONDS="${GIGRIG_BOARD_WATCH_SECONDS:-1}"
COVER="$RIG_HOME/board-screen-cover.pid"

MODE="open"
ZOOM_ASKED=""
TURN_ASKED=""

while [ $# -gt 0 ]; do
    case "$1" in
        --on-start) MODE="on-start" ;;
        --off)      MODE="off" ;;
        --desktop)  MODE="desktop" ;;
        --check)    MODE="check" ;;
        --at-login) MODE="at-login" ;;     # what the log-in runs (--on-start sets it up)
        --watch)    MODE="watch" ;;        # the same, without the first look (for the test)
        --turn)     TURN_ASKED="${2:?--turn needs 180 or 0}"; shift ;;
        --zoom)     ZOOM_ASKED="${2:?--zoom needs a number, such as 1.25}"; shift ;;
        -h|--help)  sed -n '2,30p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
    shift
done

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }
log()  { [ "$MODE" = at-login ] || [ "$MODE" = watch ] && printf '%s %s\n' "$(date '+%F %T')" "$*" >> "$RIG_HOME/board-screen.log" 2>/dev/null; true; }

[ "$(id -u)" -ne 0 ] || { echo "Run this as your normal user, without sudo."; exit 1; }
mkdir -p "$RIG_HOME"

# ---------------------------------------------------------------------------
# The settings file: "key = value" lines. Words kept on Tom's disk: turn, zoom, output, touch, name (never rename).
setting() {   # setting <key> <default>
    local v
    v="$(sed -n "s/^ *$1 *= *\(.*[^ ]\) *$/\1/p" "$MINE" 2>/dev/null | tail -1)"
    echo "${v:-$2}"
}
remember() {  # remember <key> <value>
    local tmp="$MINE.new"
    { [ -f "$MINE" ] && grep -v "^ *$1 *=" "$MINE" || printf '# Gig Rig: the board'"'"'s screen (linux/board-screen.sh --help)\n'; } > "$tmp"
    printf '%s = %s\n' "$1" "$2" >> "$tmp"
    mv "$tmp" "$MINE"
}

if [ -n "$TURN_ASKED" ]; then
    case "$TURN_ASKED" in 0|180) remember turn "$TURN_ASKED" ;; *) echo "--turn takes 180 or 0"; exit 2 ;; esac
fi
[ -z "$ZOOM_ASKED" ] || remember zoom "$ZOOM_ASKED"

port() {
    local p
    p="$(sed -n 's/^ *port *= *\([0-9][0-9]*\).*/\1/p' "$SETTINGS" 2>/dev/null | tail -1)"
    echo "${p:-8080}"
}
remote_on() { grep -Eq '^ *on *= *1' "$SETTINGS" 2>/dev/null; }

# ---------------------------------------------------------------------------
# The screens. "xrandr --current" only reads what the desktop already knows: it never makes the graphics chip look
# for screens again, which is kinder to the sound while the app plays.

# One line per plugged-in screen: name, width, height, x, y, turn (normal/left/right/inverted), preferred size, or
# "off" for the last five when the screen is plugged in but not showing anything.
screens() {
    xrandr --current 2>/dev/null | awk '
        function flush() { if (name != "") print name, geo, rot, pref; name = "" }
        / connected/ {
            flush(); name = $1; geo = "off off off off"; rot = "off"; pref = "?"
            for (i = 3; i <= NF; i++) if ($i ~ /^[0-9]+x[0-9]+\+[0-9]+\+[0-9]+$/) {
                split($i, a, /[x+]/); geo = a[1] " " a[2] " " a[3] " " a[4]
                rot = ($(i + 1) ~ /^(left|right|inverted)$/) ? $(i + 1) : "normal"
            }
            next
        }
        /^[^ ]/ { flush(); next }
        name != "" && /^ +[0-9]+x[0-9]+/ && /\+/ && pref == "?" { pref = $1 }
        END { flush() }'
}

# The board's screen: the one named in the settings, else a plugged-in one of 1280 x 800 or smaller. Prints its line.
board_screen() {
    local want line
    want="$(setting output auto)"
    while read -r line; do
        [ -n "$line" ] || continue
        set -- $line
        if [ "$want" != auto ]; then
            [ "$1" = "$want" ] && { echo "$line"; return 0; }
            continue
        fi
        local p="$7" w h
        [ "$p" != "?" ] || p="$2x$3"
        w="${p%%x*}"; h="${p#*x}"; h="${h%%[^0-9]*}"
        if [ "${w:-0}" -le 1280 ] 2>/dev/null && [ "${h:-0}" -le 800 ] 2>/dev/null && [ "${w:-0}" -gt 0 ]; then
            echo "$line"; return 0
        fi
    done < <(screens)
    return 1
}

# Touch devices: by name from the settings, else every pointing device that reports where it is touched (a touch class,
# or absolute X and Y), never the desktop's own pretend devices. One "id<TAB>name" line each.
touch_devices() {
    local want
    want="$(setting touch auto)"
    xinput list --long 2>/dev/null | awk -v want="$want" '
        function flush() { if (id != "" && slave && !fake && (want == "auto" ? (touch || absx) : name == want)) print id "\t" name; id = "" }
        /id=[0-9]+/ {
            flush()
            line = $0; sub(/^[^A-Za-z0-9]*/, "", line)
            name = line; sub(/[ \t]+id=[0-9]+.*/, "", name)
            match($0, /id=[0-9]+/); id = substr($0, RSTART + 3, RLENGTH - 3)
            slave = ($0 ~ /slave +pointer/); fake = (name ~ /XTEST|Virtual core/)
            touch = 0; absx = 0; next
        }
        /XITouchClass/ { touch = 1 }
        /Label:/ { lab = ($0 ~ /Label: (Abs X|Abs MT Position X)[ \t]*$/); next }
        /Valuator|Class originated/ { lab = 0 }
        lab && /Mode: absolute/ { absx = 1 }
        END { flush() }'
}

# How the board's screen should be turned. "auto" (never set): upside down for a 1024 x 600 screen (the Newhaven,
# mounted turned round on the plywood board and in Rev C), the right way up for any other.
turn_word() {   # turn_word <the board screen's line>
    local t
    t="$(setting turn auto)"
    if [ "$t" = auto ]; then set -- $1; if [ "${7:-}" = 1024x600 ]; then t=180; else t=0; fi; fi
    case "$t" in 180) echo inverted ;; *) echo normal ;; esac
}

# Turn the board's screen as set, and put every touch device on it (turned with it). Says what it did.
set_up_screen() {
    local line name rot want id dev
    line="$(board_screen)" || { log "no board screen plugged in"; return 1; }
    set -- $line; name="$1"; rot="$6"
    want="$(turn_word "$line")"
    if [ "$rot" != off ] && [ "$rot" != "$want" ]; then
        if xrandr --output "$name" --rotate "$want" 2>/dev/null; then
            log "turned $name $want"; [ "$MODE" = check ] || ok "Board's screen ($name) turned: $want"
        else
            log "could not turn $name"; note "Could not turn $name: turn it in Settings, Displays, Orientation"
        fi
    fi
    while IFS=$'\t' read -r id dev; do
        [ -n "$id" ] || continue
        if xinput map-to-output "$id" "$name" 2>/dev/null; then
            log "touch '$dev' on $name"
        else
            log "could not put touch '$dev' on $name"
        fi
    done < <(touch_devices)
    return 0
}

# Chromium, which can be put on one screen. The snap's own folder too: a log-in's programs may start without it on PATH.
find_chromium() {
    command -v chromium || command -v chromium-browser || command -v google-chrome \
        || { [ -x /snap/bin/chromium ] && echo /snap/bin/chromium; }
}

# Ask the desktop to put the page's window full screen (the _NET_WM_STATE message, which wmctrl would send; wmctrl
# and xdotool are not on the rig, python3 and libX11 always are). The page's window: Chromium's own window for the
# page's address. Tries for twenty seconds while the page opens; does nothing if it never shows.
full_screen_page() {
    [ -z "${GIGRIG_BOARD_NO_FULLSCREEN:-}" ] || return 0
    command -v python3 > /dev/null 2>&1 || return 0
    python3 -I - <<'PY'
import ctypes, ctypes.util, time
x = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11") or "libX11.so.6")
x.XOpenDisplay.restype = ctypes.c_void_p
x.XDefaultRootWindow.restype = ctypes.c_ulong
x.XInternAtom.restype = ctypes.c_ulong
x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
x.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long, ctypes.c_long,
    ctypes.c_int, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_void_p)]
d = x.XOpenDisplay(None)
if not d:
    raise SystemExit(0)
root = x.XDefaultRootWindow(d)
A = lambda n: x.XInternAtom(d, n.encode(), 0)

def prop(w, name, kind):
    t, f, n, left, data = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_void_p()
    if x.XGetWindowProperty(d, w, A(name), 0, 65536, 0, 0, ctypes.byref(t), ctypes.byref(f), ctypes.byref(n),
                            ctypes.byref(left), ctypes.byref(data)) != 0 or not data.value:
        return None
    if kind == "s":
        out = ctypes.string_at(data.value, n.value)
    else:
        out = list(ctypes.cast(data.value, ctypes.POINTER(ctypes.c_ulong))[:n.value])
    x.XFree(data)
    return out

class Msg(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("l", ctypes.c_long * 5)]
class Event(ctypes.Union):
    _fields_ = [("m", Msg), ("pad", ctypes.c_long * 24)]
x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(Event)]

for _ in range(40):
    done = False
    for w in prop(root, "_NET_CLIENT_LIST", "l") or []:
        cls = (prop(w, "WM_CLASS", "s") or b"").lower()
        if b"127.0.0.1" not in cls:
            continue
        state = prop(w, "_NET_WM_STATE", "l") or []
        if A("_NET_WM_STATE_FULLSCREEN") in state:
            done = True; continue
        e = Event(); e.m.type = 33; e.m.send_event = 1; e.m.window = w
        e.m.message_type = A("_NET_WM_STATE"); e.m.format = 32
        e.m.l[0] = 1; e.m.l[1] = A("_NET_WM_STATE_FULLSCREEN"); e.m.l[3] = 1
        x.XSendEvent(d, root, 0, (1 << 20) | (1 << 19), ctypes.byref(e))
        x.XFlush(d)
    if done:
        break
    time.sleep(0.5)
PY
}

# With a monitor plugged in beside the board's screen, every other window sitting on the board's screen (the app's
# own window, an updater) is moved onto the monitor, so clicking it opens it there, not under the page (W1, 23 Dec
# 2026: the app's window had been left on the Newhaven from a start with it alone). With the board's screen alone
# nothing is moved: the board must stay usable on its own.
move_off_board_screen() {
    [ -z "${GIGRIG_BOARD_NO_FULLSCREEN:-}" ] || return 0
    command -v python3 > /dev/null 2>&1 || return 0
    local line bx by bw bh tx="" ty="" s
    line="$(board_screen)" || return 0
    set -- $line; [ "$2" != off ] || return 0
    bw="$2"; bh="$3"; bx="$4"; by="$5"
    while read -r s; do       # the monitor: the primary one if it is not the board's, else the first other one
        set -- $s
        [ "$1" != "$(echo "$line" | awk '{ print $1 }')" ] && [ "$2" != off ] || continue
        if [ -z "$tx" ] || xrandr --current 2>/dev/null | grep -q "^$1 connected primary"; then tx="$4"; ty="$5"; fi
    done < <(screens)
    [ -n "$tx" ] || return 0
    sleep 3                   # let the desktop settle after a plug
    python3 -I - "$bx" "$by" "$bw" "$bh" "$tx" "$ty" <<'PY'
import ctypes, ctypes.util, sys
bx, by, bw, bh, tx, ty = (int(a) for a in sys.argv[1:7])
x = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11") or "libX11.so.6")
x.XOpenDisplay.restype = ctypes.c_void_p
x.XDefaultRootWindow.restype = ctypes.c_ulong
x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
x.XInternAtom.restype = ctypes.c_ulong
x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
x.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long, ctypes.c_long,
    ctypes.c_int, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
    ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_void_p)]
x.XTranslateCoordinates.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
    ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_ulong)]
x.XGetGeometry.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong)] + \
    [ctypes.POINTER(ctypes.c_int)] * 2 + [ctypes.POINTER(ctypes.c_uint)] * 4
d = x.XOpenDisplay(None)
if not d:
    raise SystemExit(0)
root = x.XDefaultRootWindow(d)
A = lambda n: x.XInternAtom(d, n.encode(), 0)

def prop(w, name, kind):
    t, f, n, left, data = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_void_p()
    if x.XGetWindowProperty(d, w, A(name), 0, 65536, 0, 0, ctypes.byref(t), ctypes.byref(f), ctypes.byref(n),
                            ctypes.byref(left), ctypes.byref(data)) != 0 or not data.value:
        return None
    out = ctypes.string_at(data.value, n.value) if kind == "s" else \
        list(ctypes.cast(data.value, ctypes.POINTER(ctypes.c_ulong))[:n.value])
    x.XFree(data)
    return out

class Msg(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("l", ctypes.c_long * 5)]
class Event(ctypes.Union):
    _fields_ = [("m", Msg), ("pad", ctypes.c_long * 24)]
x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(Event)]

skip = {A("_NET_WM_WINDOW_TYPE_DESKTOP"), A("_NET_WM_WINDOW_TYPE_DOCK")}
for w in prop(root, "_NET_CLIENT_LIST", "l") or []:
    if b"127.0.0.1" in (prop(w, "WM_CLASS", "s") or b"").lower():
        continue                                    # the page itself
    if skip & set(prop(w, "_NET_WM_WINDOW_TYPE", "l") or []):
        continue
    gx, gy, child = ctypes.c_int(), ctypes.c_int(), ctypes.c_ulong()
    rw, ix, iy = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_int()
    ww, wh, bd, dp = ctypes.c_uint(), ctypes.c_uint(), ctypes.c_uint(), ctypes.c_uint()
    if not x.XGetGeometry(d, w, ctypes.byref(rw), ctypes.byref(ix), ctypes.byref(iy), ctypes.byref(ww),
                          ctypes.byref(wh), ctypes.byref(bd), ctypes.byref(dp)):
        continue
    x.XTranslateCoordinates(d, w, root, 0, 0, ctypes.byref(gx), ctypes.byref(gy), ctypes.byref(child))
    cx, cy = gx.value + ww.value // 2, gy.value + wh.value // 2
    if not (bx <= cx < bx + bw and by <= cy < by + bh):
        continue
    e = Event(); e.m.type = 33; e.m.send_event = 1; e.m.window = w
    e.m.message_type = A("_NET_MOVERESIZE_WINDOW"); e.m.format = 32
    e.m.l[0] = 10 | (1 << 8) | (1 << 9) | (2 << 12)  # static gravity, x and y, from a tool
    e.m.l[1] = tx + 200; e.m.l[2] = ty + 150
    x.XSendEvent(d, root, 0, (1 << 20) | (1 << 19), ctypes.byref(e))
x.XFlush(d)
PY
}

# ---------------------------------------------------------------------------
# The black cover (Tom, 24 Dec 2026: at power-on the Newhaven showed the Ubuntu desktop the right way up for a few
# seconds, then turned it over, then the page came). A plain black window over the board's screen alone, put up the
# moment the board's screen is seen and taken down only once the page fills the screen, so the board shows black and
# then the page. It sits above every window (an "override-redirect" window, which the desktop never moves or hides)
# and takes no keys; it never touches the monitor beside it. It takes itself down after two and a half minutes
# whatever happens, so a stuck start can never leave the board black: the desktop (and any warning) shows instead.
# The picture on it (Tom, 27 Dec 2026: a loading screen, the logo in a ring that glows round while the rig starts, the
# name under it) is drawn by board-cover.py beside this script, with Pillow; without Pillow it stays plain black.
COVER_PY="$(dirname "$SELF")/board-cover.py"
cover_logo() {
    if [ -f "$RIG_HOME/splash.png" ]; then echo "$RIG_HOME/splash.png"; else echo "$(dirname "$SELF")/../remote/logo.png"; fi
}

cover_is_mine() { [ -n "${1:-}" ] && tr '\0' ' ' < "/proc/$1/cmdline" 2>/dev/null | grep -q gigrig-board-cover; }

# Put the black cover over the board's screen as it is now (a new one first, then the old one goes: no gap).
cover_on() {
    [ -z "${GIGRIG_BOARD_NO_FULLSCREEN:-}" ] || return 0
    command -v python3 > /dev/null 2>&1 || return 0
    local line old
    line="$(board_screen)" || return 0
    set -- $line; [ "$2" != off ] || return 0
    old="$(cat "$COVER" 2>/dev/null || true)"
    [ -f "$COVER_PY" ] || return 0
    python3 -I "$COVER_PY" gigrig-board-cover "$4" "$5" "$2" "$3" "${GIGRIG_BOARD_COVER_SECONDS:-150}" \
        "$(cover_logo)" "$(setting name "Black Box")" "$(basename "$(readlink -f "$RIG_HOME/current" 2>/dev/null)" 2>/dev/null | sed 's/^build-//')" \
        "$(port)" > /dev/null 2>&1 < /dev/null 9>&- &
    echo $! > "$COVER"
    sleep 0.3
    if cover_is_mine "$old"; then kill "$old" 2>/dev/null || true; fi
    log "black cover on $1"
}
# Before the cover comes off: the board's screen must have stayed the right way up for two seconds running. On a plug-in
# the desktop sometimes turns it back a few seconds after it was turned (Tom, 25 Dec 2026: the page showed upside down,
# then flicked round); it is turned again here, still under the cover. Gives up after ten seconds.
turn_settled() {
    [ -z "${GIGRIG_BOARD_NO_FULLSCREEN:-}" ] || return 0     # the test's pretend desktop: its pauses run the pretend plugs
    local line steady=0 i
    for i in $(seq 1 20); do
        line="$(board_screen)" || return 0
        if [ "$(echo "$line" | awk '{ print $6 }')" = "$(turn_word "$line")" ]; then
            steady=$((steady + 1)); [ "$steady" -lt 4 ] || return 0
        else
            steady=0; set_up_screen > /dev/null 2>&1 || true
        fi
        sleep 0.5
    done
}
# The cover comes down once it has been up three seconds at least (Tom, 27 Dec 2026: better a moment longer than a flash).
cover_off() {
    local c age
    c="$(cat "$COVER" 2>/dev/null || true)"
    if cover_is_mine "$c"; then
        age=$(( $(date +%s) - $(stat -c %Y "$COVER" 2>/dev/null || date +%s) ))
        [ "$age" -ge "${GIGRIG_BOARD_COVER_MIN:-3}" ] || sleep $(( ${GIGRIG_BOARD_COVER_MIN:-3} - age ))
        kill "$c" 2>/dev/null || true; log "black cover off"
    fi
    rm -f "$COVER"
}

page_running() { pgrep -f -- "$PROFILE" > /dev/null 2>&1; }
close_page()   { pkill -f -- "$PROFILE" > /dev/null 2>&1 || true; }

# ---------------------------------------------------------------------------
# Open the page on the board's screen (or, with none found, on whatever screen there is). Returns at once.
open_page() {
    local url line x=0 y=0 w="" h="" zoom browser
    url="http://127.0.0.1:$(port)/?board"

    # Wait for the app's page (the app may still be starting after log-in).
    for i in $(seq 1 120); do
        if curl -s -o /dev/null --max-time 1 "$url"; then break; fi
        if [ "$i" -eq 120 ]; then
            msg="The rig's page did not answer at $url. Is the app open, with 'Remote screen on' ticked on its Remote screen tab?"
            echo "$msg"; log "$msg"
            cover_off
            command -v zenity > /dev/null 2>&1 && zenity --warning --no-wrap --text="$msg" 2>/dev/null || true
            return 1
        fi
        sleep 1
    done

    if line="$(board_screen)"; then
        set -- $line
        if [ "$2" != off ]; then w="$2"; h="$3"; x="$4"; y="$5"; fi
    fi
    if [ -z "$w" ]; then
        read -r w h < <(xdpyinfo 2>/dev/null | awk '/dimensions:/ { split($2, a, "x"); print a[1], a[2]; exit }') || true
    fi

    # How big to draw it: the page is laid out for 1024 x 600 and up, so a 1280 x 800 screen is drawn 1.25 times as big.
    zoom="$(setting zoom auto)"
    if [ "$zoom" = auto ]; then
        zoom="$(awk -v w="${w:-1024}" -v h="${h:-600}" 'BEGIN { z = w / 1024; if (h / 600 < z) z = h / 600
            z = int(z * 4) / 4; if (z < 1) z = 1; printf "%.2f", z }')"
    fi

    close_page
    mkdir -p "$PROFILE"
    if browser="$(find_chromium)"; then
        # Chromium goes full screen on the screen its window starts on, so it is put on the board's screen even
        # with a monitor plugged in as well.
        setsid "$browser" --kiosk --app="$url" --force-device-scale-factor="$zoom" --user-data-dir="$PROFILE/chromium" \
            --window-position="$x,$y" --window-size="${w:-1024},${h:-600}" \
            --noerrdialogs --disable-infobars --no-first-run --disable-session-crashed-bubble --disable-pinch \
            --overscroll-history-navigation=0 --disable-features=Translate,TouchpadOverscrollHistoryNavigation \
            > /dev/null 2>&1 < /dev/null 9>&- &
        log "page open (Chromium, zoom $zoom, at $x,$y)"
        # Snap Chromium 159 on the W1 opened in an ordinary window, title bar, dock and top bar showing, whatever its
        # options (23 Dec 2026). So the desktop is asked to make the page's window full screen: it then fills the
        # screen the window is on. In the background, so this returns at once.
        # The black cover comes off once the page fills the screen and has had a moment to draw.
        ( { full_screen_page; sleep 1.5; turn_settled; cover_off; } > /dev/null 2>&1 & ) 9>&-
        ( move_off_board_screen > /dev/null 2>&1 & ) 9>&-
        return 0
    fi

    if command -v firefox > /dev/null 2>&1; then
        # Ubuntu's own browser. Its settings live in a profile of its own, so the everyday browser is not changed.
        mkdir -p "$PROFILE/firefox"
        cat > "$PROFILE/firefox/user.js" <<EOF
// Gig Rig: the board's screen (linux/board-screen.sh writes this file each time)
user_pref("layout.css.devPixelsPerPx", "$zoom");
user_pref("browser.sessionstore.resume_from_crash", false);
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.aboutwelcome.enabled", false);
user_pref("browser.startup.homepage_override.mstone", "ignore");
user_pref("datareporting.policy.dataSubmissionEnabled", false);
user_pref("toolkit.telemetry.reportingpolicy.firstRun", false);
user_pref("browser.translations.automaticallyPopup", false);
user_pref("apz.allow_zooming", false);
user_pref("browser.gesture.swipe.left", "");
user_pref("browser.gesture.swipe.right", "");
user_pref("dom.w3c_touch_events.enabled", 1);
EOF
        if [ "$(screens | wc -l)" -gt 1 ]; then
            note "Two screens are plugged in and Firefox opens where it likes. For the page always on the board's screen: sudo snap install chromium"
        fi
        # MOZ_USE_XINPUT2 lets a touchscreen touch (not just click) on the X11 desktop.
        MOZ_USE_XINPUT2=1 setsid firefox --kiosk --no-remote --profile "$PROFILE/firefox" "$url" > /dev/null 2>&1 < /dev/null 9>&- &
        log "page open (Firefox, zoom $zoom)"
        ( { sleep 6; cover_off; } > /dev/null 2>&1 & ) 9>&-
        return 0
    fi

    cover_off
    echo "No web browser found. Ubuntu comes with Firefox: install it with  sudo snap install firefox"
    log "no browser"
    return 1
}

# ---------------------------------------------------------------------------
# After log-in: set the board's screen up, open the page if it is plugged in, then keep an eye on the plugs every few
# seconds: plugged in = turn it, put the touch on it and open the page; unplugged = close the page (a big monitor then
# has the ordinary desktop); a touch lead plugged in again = put it back on the board's screen.
watch_plugs() {
    exec 9> "$LOCK"
    flock -n 9 || { log "already watching"; exit 0; }
    local was had now touchnow layout laidnow rounds=0
    was="$(board_screen | awk '{ print $1 }' || true)"
    had="$(touch_devices | md5sum)"
    layout="$(screens | awk '{ print $1 }' | sort | md5sum)"
    while sleep "$WATCH_SECONDS"; do
        now="$(board_screen | awk '{ print $1 }' || true)"
        touchnow="$(touch_devices | md5sum)"
        laidnow="$(screens | awk '{ print $1 }' | sort | md5sum)"
        if [ -n "$now" ] && [ "$now" = "$was" ] && [ "$laidnow" != "$layout" ]; then
            # Another screen (a monitor) plugged in or out beside the board's: the desktop moves windows about when that
            # happens and took the page onto the monitor (W1, 23 Dec 2026). Let it settle, then put the board's screen
            # and its touch right again and open the page afresh where the board's screen now is.
            log "another screen plugged in or out: page put back on $now"
            cover_on; sleep 2; set_up_screen || true; cover_on
            if page_running; then close_page; sleep 1; fi
            open_page || true
        elif [ "$now" != "$was" ]; then
            if [ -n "$now" ]; then
                log "board screen plugged in: $now"
                cover_on; sleep 1; set_up_screen || true
                if page_running; then cover_off; else cover_on; open_page || true; fi
            else
                # Gone for a moment only? When the screen's power comes back, or its touch lead is plugged in, the desktop
                # reads the screens again and the board's can be missing for a second (W1, 27 Dec 2026: the page was closed
                # and the desktop showed). Looked at again before the page is closed.
                sleep 1.5
                now="$(board_screen | awk '{ print $1 }' || true)"
                if [ -n "$now" ]; then
                    log "board screen gone for a moment: $now"
                    cover_on; set_up_screen || true; turn_settled
                    if page_running; then cover_off; else open_page || true; fi
                    # The screens and touch are read again now it is back: the readings at the top of this round were
                    # taken while it was missing, and kept they made the next round see "another screen" and open the
                    # page a second time, the loading screen coming back after the page had shown (W1, 1 Jan 2027).
                    laidnow="$(screens | awk '{ print $1 }' | sort | md5sum)"
                    touchnow="$(touch_devices | md5sum)"
                else
                    log "board screen unplugged: page closed, desktop left"
                    close_page; cover_off
                fi
            fi
        elif [ -n "$now" ] && line="$(board_screen)" && [ "$(echo "$line" | awk '{ print $6 }')" != off ] \
                && [ "$(echo "$line" | awk '{ print $6 }')" != "$(turn_word "$line")" ]; then
            # The desktop put it back the other way up: a monitor plugged in, or the screen's own power pulled and put back
            # with its lead left in (W1, 27 Dec 2026: no plug is seen then, only its touch coming back). Looked at before
            # the touch below, so it is turned again under the cover.
            cover_on; set_up_screen || true; turn_settled; page_running && cover_off
        elif [ -n "$now" ] && [ "$touchnow" != "$had" ]; then
            set_up_screen || true
        fi
        was="$now"; had="$touchnow"; layout="$laidnow"
        rounds=$((rounds + 1))   # the test's GIGRIG_BOARD_WATCH_ONCE: how many rounds to watch (1 = one)
        [ -z "${GIGRIG_BOARD_WATCH_ONCE:-}" ] || [ "$rounds" -lt "$GIGRIG_BOARD_WATCH_ONCE" ] || break
    done
}

# ---------------------------------------------------------------------------
case "$MODE" in
off)
    rm -f "$AUTOSTART" "$APPS/gigrig-board-screen.desktop" "$APPS/gigrig-desktop.desktop"
    pkill -f -- "$SELF --at-login" > /dev/null 2>&1 || true
    cover_off
    ok "The board's screen no longer opens by itself after log-in, and its two icons are gone. The app still opens."
    ok "Its picture is turned back at the next log-in (or now: Settings, Displays, Orientation)."
    exit 0 ;;

desktop)
    close_page; cover_off
    ok "The board's page is closed; the ordinary desktop is showing. It opens again with the 'Gig Rig: board screen' icon, or when the board's screen is next plugged in."
    exit 0 ;;

check)
    say "Screens plugged in"
    while read -r s; do [ -n "$s" ] && { set -- $s; echo "   $1: ${2}x${3} at $4,$5, turned $6 (best size $7)"; }; done < <(screens)
    if line="$(board_screen)"; then set -- $line; ok "Board's screen: $1, turned $6 (set: $(turn_word "$line"))"
    else note "No board's screen found (a screen of 1280 x 800 or smaller, or 'output = <name>' in $MINE)"; fi
    say "Touch"
    found=""
    while IFS=$'\t' read -r id dev; do
        [ -n "$id" ] || continue; found=1
        m="$(xinput list-props "$id" 2>/dev/null | sed -n 's/.*Coordinate Transformation Matrix[^:]*:[ \t]*//p')"
        echo "   $dev (id $id): matrix $m"
    done < <(touch_devices)
    [ -n "$found" ] || note "No touch device found. Is the screen's micro-USB lead in? ('touch = <name>' in $MINE names one by hand)"
    say "The page"
    browser="$(find_chromium || command -v firefox || echo none)"
    echo "   Browser: $browser"
    if page_running; then ok "Open"; else echo "   Not open"; fi
    if [ -f "$AUTOSTART" ]; then ok "Opens by itself after log-in"; else echo "   Not set to open after log-in (--on-start)"; fi
    if [ -f "$LOCK" ] && ! flock -n "$LOCK" true 2>/dev/null; then ok "Watching the plugs"; else echo "   Not watching the plugs"; fi
    exit 0 ;;

on-start)
    say "The board's screen, after every log-in"
    mkdir -p "$(dirname "$AUTOSTART")" "$APPS"
    cat > "$AUTOSTART" <<EOF
[Desktop Entry]
Type=Application
Name=Gig Rig: board's screen
Comment=The rig's control page, full screen on the board's screen (linux/board-screen.sh)
Exec="$SELF" --at-login
Terminal=false
X-GNOME-Autostart-Delay=0
EOF
    cat > "$APPS/gigrig-board-screen.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Gig Rig: board screen
Comment=Open the rig's control page full screen on the board's screen
Exec="$SELF"
Icon=video-display
Terminal=false
EOF
    cat > "$APPS/gigrig-desktop.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Gig Rig: desktop
Comment=Close the board's page and show the ordinary desktop (the app keeps running)
Exec="$SELF" --desktop
Icon=user-desktop
Terminal=false
EOF
    ok "From the next log-in the page opens whenever the board's screen is plugged in ($AUTOSTART)."
    ok "Two icons in Show Apps: 'Gig Rig: board screen' and 'Gig Rig: desktop'. --off takes it all away."

    if ! remote_on; then
        printf '   The app'"'"'s Remote screen is switched off, so there is no page to show.\n'
        read -r -p "   Switch it on for the next time the app starts? [Y/n] " answer
        if [ -z "$answer" ] || [ "${answer,,}" = y ] || [ "${answer,,}" = yes ]; then
            mkdir -p "$(dirname "$SETTINGS")"
            printf '# GigRig: the remote screen (docs/remote.md)\non = 1\nport = %s\n' "$(port)" > "$SETTINGS"
            ok "Switched on for the next start (or tick it on the app's Remote screen tab now)"
        else
            note "Left off. Tick 'Remote screen on' on the app's Remote screen tab when you want it."
        fi
    fi
    exit 0 ;;

at-login)
    log "log-in"
    # Black at once, then the same few seconds the log-in used to wait (the autostart's own delay until 24 Dec 2026)
    # for the desktop to settle its screens before they are turned.
    cover_on; [ "${GIGRIG_BOARD_LOGIN_WAIT:-5}" = 0 ] || sleep "${GIGRIG_BOARD_LOGIN_WAIT:-5}"
    if set_up_screen; then
        cover_on
        if page_running; then cover_off; else open_page || true; fi
    else
        cover_off
    fi
    watch_plugs
    exit 0 ;;

watch)
    watch_plugs
    exit 0 ;;

open)
    cover_on
    set_up_screen > /dev/null 2>&1 || true
    cover_on
    open_page
    exit $? ;;
esac
