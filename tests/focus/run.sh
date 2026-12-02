#!/bin/bash
# Tests mdeck-focus (rootfs/src/mdeck-focus.c) against a real X server: a window with no _NET_WM_PID (like an SDL 1.2 game), started under a
# process that looks like `reaper SteamLaunch AppId=123`, must be recognised as app 123, published as focusable, and brought to the front
# when Steam's base layer asks for it. Needs: gcc, libx11-dev, libxres-dev, xvfb, openbox, x11-utils, x11-apps (xmessage), xdotool.
#   tests/focus/run.sh          (CI installs the packages; locally: tests/focus/docker.sh)
set -euo pipefail
cd "$(dirname "$0")/../.."
fail() { echo "FAIL $*"; exit 1; }
gcc -O2 -Wall -o /tmp/mdeck-focus rootfs/src/mdeck-focus.c -lX11 -lXRes
gcc -O2 -Wall -o /tmp/mdeck-scale rootfs/src/mdeck-scale.c -lX11 -lXcomposite -lXdamage -lXfixes -lGL
gcc -O2 -Wall -o /tmp/mdeck-menu rootfs/src/mdeck-menu.c $(pkg-config --cflags --libs libdrm freetype2 fontconfig x11)
Xvfb :99 -screen 0 640x480x24 >/dev/null 2>&1 &
sleep 2
# the preflight menu picks its default item when the countdown ends (no pad here, so nothing stops it)
tab=$(printf '\t')
[ "$(printf 'a%sOne\nb%sTwo\n' "$tab" "$tab" | MDECK_MENU_OUT=/tmp/menu.ppm timeout 10 /tmp/mdeck-menu -s 1 -d 1)" = b ] || fail "mdeck-menu did not pick the default item when the countdown ended"
# a list longer than the screen: up from the first item wraps to the last one, which scrolls into view
long=$(for i in $(seq 0 29); do printf 'i%s%sItem %s\n' "$i" "$tab" "$i"; done)
[ "$(echo "$long" | MDECK_MENU_OUT=/tmp/menu.ppm MDECK_MENU_KEYS="up a" timeout 10 /tmp/mdeck-menu)" = i29 ] || fail "mdeck-menu did not wrap to the last of 30 items"
[ "$(echo "$long" | MDECK_MENU_OUT=/tmp/menu.ppm MDECK_MENU_KEYS="b" timeout 10 /tmp/mdeck-menu)" = back ] || fail "mdeck-menu B did not answer back"
# as the FEX overlay drives it: presses arrive as words on a pipe, a while after it opened; the window carries gamescope's overlay mark
rm -f /tmp/menu-keys && mkfifo /tmp/menu-keys
exec 4<>/tmp/menu-keys   # the writer is there before the menu opens the pipe, as the overlay's is
(sleep 1; echo down >&4; sleep 0.3; echo a >&4) &
picked=$(echo "$long" | DISPLAY=:99 MDECK_MENU_OVERLAY=1 MDECK_MENU_KEYPIPE=/tmp/menu-keys timeout 10 /tmp/mdeck-menu -i 3 &
  sleep 0.5
  for w in $(DISPLAY=:99 xwininfo -root -children | awk '/0x/ {print $1}'); do
    DISPLAY=:99 xprop -id "$w" GAMESCOPE_EXTERNAL_OVERLAY 2>/dev/null | grep -q '= 1' && touch /tmp/menu-overlay-mark
  done; wait)
[ "$picked" = i4 ] || fail "mdeck-menu did not follow the key pipe (picked '$picked', want i4)"
[ -e /tmp/menu-overlay-mark ] || fail "the overlay menu window lacks GAMESCOPE_EXTERNAL_OVERLAY"
exec 4>&-
# the overlay dying with the menu open: its end of the pipe closes, and the menu gives up instead of staying on screen
rm -f /tmp/menu-keys2 && mkfifo /tmp/menu-keys2
(exec 5<>/tmp/menu-keys2; sleep 1.5) &
sleep 0.3
[ "$(echo "$long" | DISPLAY=:99 MDECK_MENU_OVERLAY=1 MDECK_MENU_KEYPIPE=/tmp/menu-keys2 timeout 10 /tmp/mdeck-menu)" = back ] ||
  fail "mdeck-menu stayed open after the key pipe closed"
# the on-screen keyboard starts on q: q, w, capitals, W; Y types a space, B deletes it, L1 opens the symbols (")" where w was)
kb() { MDECK_MENU_OUT=/tmp/menu.ppm MDECK_MENU_KEYS="$1" timeout 10 /tmp/mdeck-menu -k -t Test "${@:2}" </dev/null; }
[ "$(kb "a right a x a y b lb a start")" = "qwW)" ] || fail "keyboard typed '$(kb "a right a x a y b lb a start")', want qwW)"
# down three rows from q reaches the bottom row; two to the right is Space
[ "$(kb "down down down right right a a start")" = "  " ] || fail "keyboard bottom row navigation"
[ "$(kb "a start" -p)" = q ] || fail "masked keyboard did not return the text"
kb "b" >/dev/null && fail "B on an empty field did not cancel"
kb "a select" >/dev/null && fail "Select did not cancel"
export DISPLAY=:99
openbox >/dev/null 2>&1 &
sleep 2
mkdir -p /tmp/fake && cp "$(command -v bash)" /tmp/fake/reaper
# the game: a child of "reaper ... SteamLaunch AppId=123", its window carries no _NET_WM_PID
/tmp/fake/reaper -c 'xmessage -name Game123 -geometry 200x100+0+0 "game" & wait' SteamLaunch AppId=123 >/dev/null 2>&1 &
sleep 3
# a second window of no app, mapped later (the "Steam" window stand-in)
xmessage -name Other -geometry 200x100+300+0 "other" >/dev/null 2>&1 &
sleep 2
# stands in for mdeck-fit: records what the daemon asks for
cat > /tmp/fake-fit <<'EOF'
#!/bin/sh
echo "$@" >> /tmp/fit.calls
EOF
chmod +x /tmp/fake-fit; rm -f /tmp/fit.calls
MDECK_FIT=/tmp/fake-fit /tmp/mdeck-focus >/tmp/focus.log 2>&1 &
sleep 2
xprop -root GAMESCOPE_FOCUSABLE_APPS | grep -q 123 || { cat /tmp/focus.log; fail "app 123 is not listed as focusable"; }
echo "ok   the PID-less window was recognised as app 123 through XRes"
# Steam asks for app 123 on top
xprop -root -f GAMESCOPECTRL_BASELAYER_APPID 32c -set GAMESCOPECTRL_BASELAYER_APPID 123
sleep 2
active=$(xprop -root _NET_ACTIVE_WINDOW | grep -o '0x[0-9a-f]*')
game=$(xwininfo -root -tree | grep Game123 | grep -o '0x[0-9a-f]*' | head -1)
[ -n "$game" ] || fail "the game window does not exist"
[ "$(printf '%d' "$active")" = "$(printf '%d' "$game")" ] || fail "active window $active is not the game's $game"
echo "ok   the game window was activated"
# a game window bigger than the 640x480 screen: the screen is fitted to it; when it shrinks back, the fit is undone
xdotool windowsize "$game" 800 600
sleep 3
grep -q "^800 600$" /tmp/fit.calls || { cat /tmp/fit.calls /tmp/focus.log; fail "no fit to 800x600 for a window bigger than the screen"; }
echo "ok   a window bigger than the screen was fitted (mdeck-fit 800 600)"
xdotool windowsize "$game" 200 100
sleep 3
tail -1 /tmp/fit.calls | grep -q "^reset$" || { cat /tmp/fit.calls /tmp/focus.log; fail "the fit was not undone when the window shrank"; }
echo "ok   the fit was undone"
# with mdeck-scale installed the screen is never resized: the daemon names the window in MDECK_SCALE_WINDOW and starts the scaler
# (a stand-in here, Xvfb has no texture-from-pixmap), also for a window smaller than the screen, and takes the name away again
pkill -x mdeck-focus || true
sleep 1
cat > /tmp/fake-scaler <<'EOF2'
#!/bin/sh
echo started >> /tmp/scaler.calls
sleep 30
EOF2
chmod +x /tmp/fake-scaler; rm -f /tmp/scaler.calls /tmp/fit.calls
MDECK_SCALE_CMD=/tmp/fake-scaler /tmp/mdeck-focus >/tmp/focus2.log 2>&1 &
sleep 2
xdotool windowsize "$game" 424 240
sleep 3
xprop -root MDECK_SCALE_WINDOW | grep -q "$(printf '%d' "$game")" || { cat /tmp/focus2.log; xprop -root MDECK_SCALE_WINDOW; fail "the scaler window was not named for a 424x240 window"; }
[ "$(cat /tmp/scaler.calls 2>/dev/null | wc -l)" = 1 ] || fail "the scaler was not started exactly once"
[ ! -s /tmp/fit.calls ] || fail "the screen was resized although the scaler is in use"
echo "ok   a window smaller than the screen is named for the scaler (no screen change)"
# a scaler that died is started again (after a short pause so a broken one cannot spin)
pkill -f /tmp/fake-scaler || true
sleep 9
[ "$(cat /tmp/scaler.calls 2>/dev/null | wc -l)" = 2 ] || { cat /tmp/focus2.log; fail "a scaler that died was not started again"; }
echo "ok   a scaler that died is started again"
xdotool windowsize "$game" 640 480
sleep 3
xprop -root MDECK_SCALE_WINDOW | grep -q "not found" || fail "the scaler window was not cleared for a window the size of the screen"
echo "ok   the scaler window is cleared for a window the size of the screen"
echo "focus daemon test passed"
