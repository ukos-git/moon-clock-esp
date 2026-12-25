#!/bin/bash
# The moon-clock kiosk session (experimental Linux port): openbox + the
# live clock app -- the ONLY X application, started by the tty1 login
# session (getty autologin + startx; see getty-tty1-autologin.conf).
# When the app exits (or dies) the session ends and the login respawns
# the whole stack.
#
# Overridable for the bench:
#   MOON_CLOCK_APP  the moon-clock-live binary (default: the deploy checkout)
#   MOON_CLOCK_TZ   explicit timezone override, passed as --tz (default:
#                   none -- the app follows the box's SYSTEM timezone,
#                   resolved by live.c from $TZ / /etc/localtime)
#   MOON_CLOCK_ARGS extra moon-clock-live args (default: --fill -- the panel
#                   bilinearly scaled to the screen height, letterboxed;
#                   drop --fill for the 1:1 panel-size window)
set -u

APP="${MOON_CLOCK_APP:-/home/matthias/moon-phase/app/build/moon-clock-live}"
ARGS="${MOON_CLOCK_ARGS:---fill}"

# The kiosk keeps the user's settings across restarts (the stubs.c
# persistence seam); snapshots never set it, so their canned state is
# untouched.
export MOON_CLOCK_SETTINGS_FILE="${MOON_CLOCK_SETTINGS_FILE:-$HOME/.moon-clock-settings.ini}"

# The clock follows the BOX's system timezone: live.c resolves the
# system default zone at every startup ($TZ, then the /etc/localtime
# symlink) and applies it over anything a previous session persisted, so
# the glass always shows the machine's locality -- no seeding here, no
# hardcoded bench city. MOON_CLOCK_TZ stays as the explicit override.
if [ -n "${MOON_CLOCK_TZ:-}" ]; then
    ARGS="$ARGS --tz $MOON_CLOCK_TZ"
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
