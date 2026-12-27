# The Linux live app (experimental port)

The clock as a **native Linux application**: the same compile set as the
snapshot simulator (the real device `screens.c` + styles + fonts, the portable
moon core, LVGL 9.6's SW renderer) running live in an X11 window under a
minimal kiosk session — on the bench that is a private-network print-server box
(its name is kept out of the repo on purpose), where a 12.1" touch panel is the
only display.

This is an experiment (branch `feature/linux_app`), not a supported board:
nothing here touches the firmware trees, and the device builds are untouched by
it.

## The pieces

| File                        | What it is                                                                                                                             |
| --------------------------- | -------------------------------------------------------------------------------------------------------------------------------------- |
| `app/live.c`                | the app: X11 window + touch indev + system-clock tick + present loop                                                                   |
| `app/build.sh live`         | builds it -> `build/moon-clock-live` (the snapshot binary is never clobbered; the object cache is shared)                              |
| `session.sh`                | the kiosk session: `xset` anti-blank + openbox + the app, nothing else                                                                 |
| `getty-tty1-autologin.conf` | the console hand-over: getty@tty1 autologs the kiosk user; the shell profile starts the X session (the pattern that works — see below) |

How `live.c` maps the device's behaviour onto the host:

- **Clock**: the system clock (`localtime_r` in the stored zone, seeded by
  `clock_tz_apply_stored` at the bake) fed through the device's own path —
  `action_clock_widget_label` (the HH:MM var), `set_var_clock_seconds` (the
  arc), `tick_user_widget_clock` (the real odometer roll, via
  `OBJECTS_CLOCK_WIDGET_SLOT` — never a hand-pinned index) and `ui_tick` (the
  loaded screen's tick). Once a second.
- **Input**: the X core pointer events — the libinput touchscreen delivers its
  taps as `ButtonPress`/`Motion`/`ButtonRelease` — drive ONE LVGL pointer
  indev, read ad hoc on every state change and every loop pass (the sim's
  `--wheel` manual `lv_indev_read` path, with the real monotonic stamp so a
  long press ages like the device's). The bench's IRTOUCH frame is an absolute
  pointer in X; `panel_from_window` inverse-maps window pixels to panel pixels
  (the panel is scaled + letterboxed inside the window under `--fill`) before
  the point reaches LVGL — feeding raw window coordinates is the "taps land in
  the wrong place" failure.
- **Timezone**: the box's SYSTEM zone is the clock's zone. `live.c` resolves
  the machine's default zone at every startup (`$TZ`, then the `/etc/localtime`
  symlink target) and applies it over anything a previous session persisted, so
  the glass always shows the machine's locality — a board carries its own
  curated zone list because it has no OS timezone, but the kiosk glass sits on
  a machine that does. An in-table zone goes through the settings store (the
  curated POSIX rule + the observer city the moon viewport tilts with); an
  out-of-table zone (`Etc/UTC`, a raw POSIX string) is applied raw through the
  bake leg's `MOON_CLOCK_TZ_RAW` seam — the correct time, but the north-up
  viewport, since no observer city exists for it. `--tz` (or the session's
  `MOON_CLOCK_TZ`) overrides the system zone for a sitting, in-table or raw.
- **Wifi tracking**: the live app tracks the box's real wifi connection — every
  10 s one probe command feeds the connection seam:
  `wifi_manager_is_connected()` drives the wifi screen's indicator and the real
  SSID leads the settings list, and every transition is logged
  (`[wifi] connected: <SSID>` / `[wifi] disconnected` — the kiosk log is the
  tracking feed). The default probe tries the wifi stacks in order — nmcli's AP
  table, iw's link state, `wpa_cli status` (networkd + wpa_supplicant boxes
  whose ctrl socket the kiosk user may read), then a permission-free sysfs read
  of each `wl*` carrier (state only, no SSID) — and `MOON_CLOCK_WIFI_CMD`
  overrides the whole thing for the bench. On a box whose wpa ctrl socket
  denies the kiosk user (the bench's), the indicator is real (sysfs carrier)
  and the scan LIST is the box's real one: live.c runs `sudo -n wpa_cli scan`
  - `scan_results` under the bench's passwordless sudo and feeds the parsed
    list into the stub seam — one entry per SSID (a dual-band router answers
    with two rows per network, 2.4 + 5 GHz; the stronger band's signal wins,
    the list shows networks, not radios); the canned five stay snapshot-only,
    and a scan that cannot run shows the screen's NO APS FOUND placeholder
    rather than dummies. `--scan` runs one scan at boot as the bench/test
    affordance. The transient wifi screen stays machine-only.
- **Alarm audio**: the device streams its five baked loops through the I2S
  codec; the host mirrors the synthesis (`audio_host.c`, hand-kept in sync with
  `components/ui/alarm_audio.c`) into a WAV and spawns a player — `aplay` on
  the first non-USB ALSA card (the bench's speakers hang off the onboard analog
  out, while a USB adapter claims card 0), `paplay`/`pw-play` as fallbacks,
  `MOON_CLOCK_SOUND_CMD` overriding the whole command. The settings screen's
  preview plays one sound; the stub's stored fixed rule fires the ring on its
  minute (a 5-minute WAV — the host's approximation of the device's
  ring-until-dismissed) and a tap on the glass dismisses. The pomodoro's `*/N`
  interval grid fires on the same path (every minute that is a multiple of N —
  the device's 00:00-restarting grid, no per-arm state). The hourly church bell
  (`0 * * * *`) fires at the top of every hour and rings the church-bell loop
  through `sim_audio_ring_start_for` — the bell option IS the sound, the
  device's fire path picks the loop the same way off
  `clock_alarm_next_rule_kind()`. Live-only: the snapshots never set the live
  flag and stay silent. `--sound N` plays one sound at boot as the bench/test
  affordance.
- **Hourly moon re-bake**: the glass re-bakes the moon on every hour boundary
  (`moon_ui_bake_now` -> the stubs' bake leg), the host shape of the device's
  TF hour cache — a 24/7 glass no longer freezes on the boot-time phase. One
  bake costs a few hundred ms on the bench box, once an hour.
- **Body switch**: the sky page's BODY roller repaints the glass on its commit
  — `moon_ui_set_body` re-bakes at the boot epoch through the same bake leg
  (the store is the seam), the host shape of the device's commit-on-show
  switch. MOON ↔ MARS is a live choice on the kiosk, not a restart-time one;
  `--body` only seeds what the first bake shows.
- **Idle ladder**: the device's `clock_idle.c` compiles verbatim into the app
  and `idle_host.c` supplies the host legs — no touch for the stored idle
  timeout (60–1800 s) enters the light-sleep screen (the dimmed clock), the
  stored deep-sleep countdown (a software deadline for the device's RTC alarm)
  then enters the deep-sleep screen and blanks the glass with
  `xset dpms force off`; a tap wakes to the home screen and forces DPMS back
  on. Tilt wake is N/A (no IMU on the box).
- **Settings persistence**: with `MOON_CLOCK_SETTINGS_FILE` set (the session
  exports `~/.moon-clock-settings.ini`), every settings setter writes the set
  back and startup loads it, so a restarted kiosk keeps the user's choices;
  snapshots never set it and keep the canned state. The timezone is the one
  exception: the box's system zone re-applies at every startup (above), so the
  on-glass timezone picker is a per-sitting choice on the Linux app.
- **Presentation**: LVGL's FULL-render front buffer (RGB565 — the device's
  one-atomic-whole-panel frame) is converted to the visual's packing (+
  bilinearly scaled when the window is larger than the panel) and `XPutImage`'d
  on every flush: one present per rendered frame. The window carries a blank
  cursor and `_NET_WM_STATE_FULLSCREEN` under `--fill` (openbox honors it).
- **Moon bake**: `stubs.c` bakes the current phase once at screen-create;
  `live.c` overrides the epoch with the boot time via `MOON_CLOCK_EPOCH` (the
  snapshots keep their pinned 2026-10-28 epoch) and silences the per-second
  stub log via `MOON_CLOCK_QUIET`. The hourly re-bake lands in the tick loop
  (the bullet above).

Run it by hand (any X display):

```bash
app/build.sh live            # 466 panel (the family default)
app/build.sh live --panel 720   # the P4 variant (needs the p4 bake)
./app/build/moon-clock-live                    # 1:1 panel window, the system zone
./app/build/moon-clock-live --fill             # kiosk: fit + letterbox
./app/build/moon-clock-live --tz Europe/London # override the system zone
```

`--scale K` forces the panel->window scale factor; `--body moon|mars` seeds the
rendered body before the bake. Escape/`q`, the WM close button, SIGTERM and
SIGINT all exit cleanly.

## The bench deployment (a private-network box)

`bench-box` in the commands below is a placeholder for the bench machine's
private hostname or IP — kept out of the repo on purpose; see local notes.

Facts about the bench box that the setup depends on:

- **The panel**: a 12.1" 4:3 SVGA touch display — **800x600 native**, 246x184
  mm image area, on the HDMI port X calls `HDMI-2`. The kernel's sysfs HPD
  labels are misleading here (they name a different connector as "connected");
  trust `xrandr`, not `/sys/class/drm/*/status`. The EDID reads fine from X —
  the panel's mode list is its own (800x600 preferred, 640x480, 720x400); no
  forced mode, no `video=` kernel param.
- **Touch**: an IRTOUCH infrared frame (USB `6615:0012`) enumerating as a
  pointer — libinput hands X core pointer events, which is exactly what
  `live.c` reads. No keyboard is attached: Escape-to-quit exists for the bench
  laptop, not for the glass.
- **Network**: Wi-Fi (`wlp1s0`) is the box's only uplink and the whole setup is
  careful with it — the install below adds packages and never touches
  netplan/NetworkManager/wpa_supplicant, and nothing here restarts networking.
  Docker containers run on the box: the X install does not disturb them.
- **No display manager, no systemd unit**: the kiosk is the getty autologin +
  `startx` pattern (below) — the one that makes a USER X server work on Ubuntu.
  A bare `xinit` unit dies with
  `parse_vt_settings: Cannot open /dev/tty0 (Permission denied)`: `/dev/tty0`
  is `0620 root:tty`, and Xorg only gets the active VT from the controlling
  terminal or that file; `startx` inside a real login session passes
  `vt1 -keeptty` + an xauth cookie and works.

### One-time box setup

```bash
# the X stack (Ubuntu 24.04: modesetting_drv.so ships INSIDE
# xserver-xorg-core -- there is no separate modesetting package on noble)
sudo apt-get install -y --no-install-recommends \
    xserver-xorg-core xserver-xorg-input-libinput xinit openbox \
    x11-xserver-utils xfonts-base alsa-utils
```

(`alsa-utils` is the alarm audio's player — `aplay`; the kiosk picks the first
non-USB ALSA card, the bench's analog out.)

### Build inputs on a fresh checkout

The app compile set needs three gitignored inputs (the component manager's
LVGL + the baked asset C arrays). From the dev machine:

```bash
cd <repo>
ssh bench-box 'mkdir -p managed_components/lvgl__lvgl \
    assets/images/moon/out/s3 assets/images/moon/out/mars/s3'   # in /home/matthias/moon-phase
rsync -az managed_components/lvgl__lvgl/include managed_components/lvgl__lvgl/src \
    bench-box:/home/matthias/moon-phase/managed_components/lvgl__lvgl/
rsync -az assets/images/moon/out/s3/moon_assets_gen.c \
    bench-box:/home/matthias/moon-phase/assets/images/moon/out/s3/
rsync -az assets/images/moon/out/mars/s3/mars_assets_gen.c \
    bench-box:/home/matthias/moon-phase/assets/images/moon/out/mars/s3/
```

(Only `include/` + `src/` of LVGL are compiled — the other ~170 MB of the
managed component are docs/tests. The baked `.bin` files are NOT needed:
`moon_host_assets.c` links the generated C arrays. On a machine without a
dev-machine sibling, the full regeneration path is the one-shot
`python3 assets/images/moon/get_assets.py --refs --fonts` (needs git-lfs for
the committed SVS sources) + the Mars bake — CI's `bake the Mars assets` step
is the reference.)

### Build + install the kiosk

```bash
ssh bench-box
cd /home/matthias/moon-phase/app
./build.sh live                          # -> build/moon-clock-live (4-core Atom: minutes)
chmod +x session.sh

# 1. getty@tty1 autologs the kiosk user (the console login prompt yields
#    to the clock)
sudo mkdir -p /etc/systemd/system/getty@tty1.service.d
sudo cp getty-tty1-autologin.conf /etc/systemd/system/getty@tty1.service.d/
sudo systemctl daemon-reload
sudo systemctl restart getty@tty1.service

# 2. the shell profile starts the session on tty1 (append once)
cat >> ~/.bash_profile <<'EOF'

# The moon-clock kiosk (experimental Linux port): tty1 is the glass.
if [ -z "${DISPLAY:-}" ] && [ "${XDG_VTNR:-}" = "1" ]; then
    exec startx /home/matthias/moon-phase/app/session.sh -- -nolisten tcp
fi
EOF
```

Wi-Fi, Docker and SSH are untouched throughout. The self-heal is the getty
loop: when the app exits or crashes, the session ends, getty respawns the login
and the whole stack comes back. The app's stdout lands in
`/tmp/moon-clock-live.log` (the session runs behind X; the journal sees nothing
of the app).

### Verify

```bash
tail /tmp/moon-clock-live.log                 # the app's boot lines + any crash
XAUTH=$(ls -t /tmp/serverauth.* | head -1)    # the session's xauth cookie
DISPLAY=:0 XAUTHORITY=$XAUTH xrandr           # HDMI-2 connected 800x600
DISPLAY=:0 XAUTHORITY=$XAUTH import -window root /tmp/kiosk.png   # a screenshot
DISPLAY=:0 XAUTHORITY=$XAUTH xwininfo -name "Moon Clock" | head -6  # mapped + fullscreen
DISPLAY=:0 XAUTHORITY=$XAUTH xinput list      # the IRTOUCH device + its id
DISPLAY=:0 XAUTHORITY=$XAUTH xinput test <id> # tap the glass: ButtonPress events
```

On the glass: the clock face (home) shows the system time + today's moon phase;
a tap on the settings-hub icon opens the real settings UI (rollers, the WiFi
list — all the stubbed device screens). Escape quits (no keyboard on the glass
— restart the unit instead).

### Recovery / teardown

```bash
sudo rm -r /etc/systemd/system/getty@tty1.service.d  # drop the autologin
# remove the four profile lines from ~/.bash_profile
sudo systemctl restart getty@tty1.service            # the console prompt comes back
```

### Panel-size choice on the 800x600 glass

- `--fill` (the session default): the 466 panel bilinearly scaled to 600x600,
  centered, 100 px black bars left/right — the clock fills the panel height;
  ~1.29x upscale softens small text slightly.
- no `--fill`: the 466 panel 1:1 (466x466 centered) — pixel-crisp, wider black
  surround (the "bezel" look).
- the 720 (P4) build scaled down to 600 is a supersampling option (sharper text
  than the 466 upscale) — it needs the p4 bake synced (`out/p4/`,
  `out/mars/p4/`) and builds into `build-720/`.

## Known gaps (the experiment's edges)

- **No real WiFi/NTP** — the WiFi screens are the stub's canned AP list; the
  time is the host's system clock (the box's own NTP keeps it right; the
  clock's SNTP sync machine is not ported).
- **No real power states** — the idle ladder's deep-sleep rung blanks the glass
  through X's DPMS; the box itself never suspends, and the backlight / PSRAM
  legs of a device sleep entry have no host meaning.
- **Single-pointer input** — multi-touch is not mapped (the UI is
  tap/drag-driven; one pointer indev covers it).
