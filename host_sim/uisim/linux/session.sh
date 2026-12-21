#!/bin/bash
# The moon-clock kiosk session (experimental Linux port): openbox + the
# live clock app -- the ONLY X application, started by
# moon-clock-kiosk.service via xinit on tty1. When the app exits (or
# dies) the session ends and the unit restarts the whole stack.
#
# Overridable for the bench:
#   MOON_CLOCK_APP  the uisim-live binary (default: the deploy checkout)
#   MOON_CLOCK_TZ   the clock's stored timezone NAME (default: the
#                   bench's locality, Europe/London)
#   MOON_CLOCK_ARGS extra uisim-live args (default: --fill -- the panel
#                   bilinearly scaled to the screen height, letterboxed;
#                   drop --fill for the 1:1 panel-size window)
set -u

APP="${MOON_CLOCK_APP:-/home/matthias/moon-phase/host_sim/uisim/build/uisim-live}"
TZ_NAME="${MOON_CLOCK_TZ:-Europe/London}"
ARGS="${MOON_CLOCK_ARGS:---fill}"

# The kiosk keeps the user's settings across restarts (the stubs.c
# persistence seam); snapshots never set it, so their canned state is
# untouched.
export MOON_CLOCK_SETTINGS_FILE="${MOON_CLOCK_SETTINGS_FILE:-$HOME/.moon-clock-settings.ini}"

# Seed the timezone on FIRST boot only (no settings file yet): after
# that the user's persisted choice -- loaded by the app at startup --
# must win. A hardcoded --tz here would overwrite it every restart and
# undo the persistence.
if [ ! -f "$MOON_CLOCK_SETTINGS_FILE" ]; then
    ARGS="$ARGS --tz $TZ_NAME"
fi

# The glass never blanks, never DPMS-suspends (the app draws its own
# blank-cursor window, so no pointer ever shows).
xset s off 2>/dev/null || true
xset s noblank 2>/dev/null || true
xset -dpms 2>/dev/null || true

openbox &
ob_pid=$!
sleep 0.4

# The app's stdout has no journal under this pattern (the session runs
# under the tty1 login, behind X) -- keep it in a log file for the bench.
# shellcheck disable=SC2086  # ARGS is deliberately word-split
"$APP" $ARGS >>/tmp/moon-clock-live.log 2>&1 || true

# The app is gone: end the session so xinit exits and the unit restarts.
kill "$ob_pid" 2>/dev/null || true
wait "$ob_pid" 2>/dev/null || true
