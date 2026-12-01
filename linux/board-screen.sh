#!/usr/bin/env bash
# Gig Rig: the board's screen.
#
# Opens the rig's own control page (the same page the tablet and the phone use) full screen on this
# computer's own screen, with nothing else showing: the board's 8 inch touchscreen becomes the rig's
# main screen. The sound never depends on it: if the browser closed or froze, the audio carries on.
# Plain-language steps: docs/linux-setup.md, "The board's screen". The page itself: docs/remote.md.
#
#   linux/board-screen.sh              open it now (waits up to two minutes for the app's page)
#   linux/board-screen.sh --on-start   also open it by itself after every log-in, a few seconds after the app
#   linux/board-screen.sh --off        stop opening it after log-in (the app is not touched)
#   linux/board-screen.sh --zoom 1.25  how big everything is drawn; by default it is worked out from the
#                                      screen's width (1.25 on the 8 inch 1280 x 800 screen)
#
# Needs the app's Remote screen switched on (the tick box on its Remote screen tab). --on-start offers to
# switch it on for the next start. To get out of the full-screen page with a keyboard: Alt+F4.
#
# Run it as the normal user, not with sudo. It changes nothing outside the user's own folders.

set -euo pipefail

RIG_HOME="${GIGRIG_HOME:-$HOME/gigrig}"
SETTINGS="$HOME/.config/GigRig/remote.txt"
AUTOSTART="$HOME/.config/autostart/gigrig-board-screen.desktop"
PROFILE="$RIG_HOME/board-screen-browser"
SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"

MODE="open"
ZOOM=""

while [ $# -gt 0 ]; do
    case "$1" in
        --on-start) MODE="on-start" ;;
        --off)      MODE="off" ;;
        --zoom)     ZOOM="${2:?--zoom needs a number, such as 1.25}"; shift ;;
        -h|--help)  sed -n '2,19p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
    shift
done

say()  { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
ok()   { printf '   \033[32mOK\033[0m   %s\n' "$*"; }
note() { printf '   \033[33mNOTE\033[0m %s\n' "$*"; }

[ "$(id -u)" -ne 0 ] || { echo "Run this as your normal user, without sudo."; exit 1; }

port() {
    local p
    p="$(sed -n 's/^ *port *= *\([0-9][0-9]*\).*/\1/p' "$SETTINGS" 2>/dev/null | tail -1)"
    echo "${p:-8080}"
}
remote_on() { grep -Eq '^ *on *= *1' "$SETTINGS" 2>/dev/null; }

# ---------------------------------------------------------------------------
if [ "$MODE" = off ]; then
    rm -f "$AUTOSTART"
    ok "The board's screen no longer opens by itself after log-in. The app still does."
    exit 0
fi

if [ "$MODE" = on-start ]; then
    say "The board's screen, after every log-in"
    mkdir -p "$(dirname "$AUTOSTART")"
    cat > "$AUTOSTART" <<EOF
[Desktop Entry]
Type=Application
Name=Gig Rig: board's screen
Comment=The rig's control page, full screen (linux/board-screen.sh)
Exec="$SELF"${ZOOM:+ --zoom $ZOOM}
Terminal=false
X-GNOME-Autostart-Delay=6
EOF
    ok "Opens by itself after log-in ($AUTOSTART). linux/board-screen.sh --off takes it away."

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
    exit 0
fi

# ---------------------------------------------------------------------------
# Open it now.
url="http://127.0.0.1:$(port)/?board"

# Wait for the app's page (the app may still be starting after log-in).
for i in $(seq 1 120); do
    if curl -s -o /dev/null --max-time 1 "$url"; then break; fi
    if [ "$i" -eq 120 ]; then
        msg="The rig's page did not answer at $url. Is the app open, with 'Remote screen on' ticked on its Remote screen tab?"
        echo "$msg"
        command -v zenity > /dev/null 2>&1 && zenity --warning --no-wrap --text="$msg" 2>/dev/null || true
        exit 1
    fi
    sleep 1
done

# How big to draw it: the page is laid out for about 1024 x 640, so a 1280 x 800 screen is drawn 1.25 times as big.
if [ -z "$ZOOM" ]; then
    width="$(xdpyinfo 2>/dev/null | awk '/dimensions:/ { split($2, a, "x"); print a[1]; exit }')"
    ZOOM="$(awk -v w="${width:-1280}" 'BEGIN { z = int(w / 1024 * 4) / 4; if (z < 1) z = 1; printf "%.2f", z }')"
fi

mkdir -p "$PROFILE"

if command -v chromium > /dev/null 2>&1 || command -v chromium-browser > /dev/null 2>&1 || command -v google-chrome > /dev/null 2>&1; then
    browser="$(command -v chromium || command -v chromium-browser || command -v google-chrome)"
    exec "$browser" --kiosk --app="$url" --force-device-scale-factor="$ZOOM" --user-data-dir="$PROFILE/chromium" \
        --noerrdialogs --disable-infobars --no-first-run --disable-session-crashed-bubble --disable-pinch \
        --overscroll-history-navigation=0 --disable-features=Translate,TouchpadOverscrollHistoryNavigation
fi

if command -v firefox > /dev/null 2>&1; then
    # Ubuntu's own browser. Its settings live in a profile of its own, so the everyday browser is not changed.
    mkdir -p "$PROFILE/firefox"
    cat > "$PROFILE/firefox/user.js" <<EOF
// Gig Rig: the board's screen (linux/board-screen.sh writes this file each time)
user_pref("layout.css.devPixelsPerPx", "$ZOOM");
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
    export MOZ_USE_XINPUT2=1        # lets a touchscreen touch (not just click) on the X11 desktop
    exec firefox --kiosk --no-remote --profile "$PROFILE/firefox" "$url"
fi

echo "No web browser found. Ubuntu comes with Firefox: install it with  sudo snap install firefox"
exit 1
