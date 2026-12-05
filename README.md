# Moon Phase Clock

<p align="center"><img src="https://img.shields.io/badge/runs-offline-e3a33b" alt="runs offline"><img src="https://img.shields.io/badge/vibecoded-100%25-c2577a" alt="vibecoded: 100 %"><a href="https://github.com/ukos-git/moon-clock-esp/actions/workflows/docs.yml"><img src="https://github.com/ukos-git/moon-clock-esp/actions/workflows/docs.yml/badge.svg" alt="docs"></a><img src="https://img.shields.io/badge/C-92.6%25-237893" alt="C"><img src="https://img.shields.io/badge/Python-5.6%25-3572A5" alt="Python"><img src="https://img.shields.io/badge/Shell-0.2%25-89e051" alt="Shell"></p>

A round desk clock that shows the Moon as it looks right now. A microcontroller
computes where the Sun, the Earth and the Moon are, then draws the Moon pixel
by pixel from NASA maps of the lunar surface: the right phase, the crater
shadows along the day/night line, and the Moon's tilt as seen from your time
zone's city. An automated test checks every change against NASA's own rendered
Moon; on average the two differ by about 7 brightness steps out of 255.

<a href="https://ukos-git.github.io/moon-clock-esp/"><img src="docs/_static/photos/sim_home.webp" alt="The clock's home screen in its round case (simulator render)"></a>

Around the Moon it is a complete clock: Wi-Fi time sync, a daily alarm or
interval timer with four sounds, a round letter-wheel keyboard for the Wi-Fi
password, and two sleep stages (dimmed, then dark) that a touch or a tilt
undoes.

## Start here

The documentation lives at
[ukos-git.github.io/moon-clock-esp](https://ukos-git.github.io/moon-clock-esp/).

The site is written at three levels; start at the one that fits you.

1. **The clock, for everyone.**
   [How the clock works](https://ukos-git.github.io/moon-clock-esp/how-it-works.html)
   explains moon phases and how a small chip draws the Moon. School maths is
   enough.
2. **The science, for science readers.**
   [The science](https://ukos-git.github.io/moon-clock-esp/science/index.html)
   gives the reference frames, the ephemeris, the reflectance model and the
   comparison with NASA, with equations and no C.
3. **The firmware, for developers.**
   [The firmware](https://ukos-git.github.io/moon-clock-esp/implementation/index.html)
   covers the tasks, buffers, display path, sleep machine and build, with links
   into the source.

Or start from a task:

- **Try it without a board:**
  [Draw the Moon on your computer](https://ukos-git.github.io/moon-clock-esp/try-the-simulator.html)
  runs the clock's Moon code on a Linux PC in about 15 minutes.
- **Build one:**
  [Getting started](https://ukos-git.github.io/moon-clock-esp/getting-started.html)
  goes from a new board to a clock on your desk.

It runs on three Waveshare boards. You need one:

| Board                                | Screen                 | Notes                                                            |
| ------------------------------------ | ---------------------- | ---------------------------------------------------------------- |
| ESP32-S3-Touch-AMOLED-1.75           | 466 × 466 round AMOLED | The default target. Real-time clock chip, motion sensor, audio.  |
| ESP32-P4-WIFI6-Touch-LCD-XC ("4C")   | 720 × 720 round LCD    | Largest screen, fastest chip. No clock chip.                     |
| ESP32-S3-Knob-Touch-LCD-1.8 ("knob") | 360 × 360 round LCD    | Turning dial and battery. No motion sensor, clock chip or audio. |

## How it compares

Other published moon-phase clocks typically pick one of three compromises: the
moon data from an online service, pre-baked images for the look, or a bare
display without settings. This clock avoids all three — the moon is computed on
the chip and rendered in real time from NASA maps of the surface (shipped with
the repo, public domain), and every setting lives on the device.

| Project                                                                                                            | Display                                       | Moon data                                               | Moon image                                                                                     | On-device settings                                       |
| ------------------------------------------------------------------------------------------------------------------ | --------------------------------------------- | ------------------------------------------------------- | ---------------------------------------------------------------------------------------------- | -------------------------------------------------------- |
| **Moon Phase Clock (this project)**                                                                                | 466 × 466 / 720 × 720 / 360 × 360 round touch | Local ephemeris — runs offline, no moon API             | Real-time: albedo + DEM crater shadows along the day/night line, the Moon's tilt for your city | Full menu: Wi-Fi, time, time zone, display, alarm, sleep |
| [LazydaysCr/moon-phase-clock](https://github.com/LazydaysCr/moon-phase-clock)                                      | 240 × 240 round                               | NASA Dial-a-Moon API, polled every 15 s at boot         | 30 pre-rendered frames                                                                         | Wi-Fi and layout compiled in                             |
| [WhiteDennis/MoonPhaseClock](https://github.com/WhiteDennis/MoonPhaseClock)                                        | 240 × 240 round                               | NASA Dial-a-Moon API (+ moonrise/set)                   | 30 pre-rendered frames                                                                         | Location and time zone in source                         |
| [travcunn/moon-clock](https://github.com/travcunn/moon-clock)                                                      | 7.5″ e-ink, GPS for the time                  | Local math, no Wi-Fi needed                             | One dithered photo per day                                                                     | None                                                     |
| [pablocabovianco/moon-phase-display](https://github.com/pablocabovianco/moon-phase-display)                        | 13.3″ e-ink                                   | Local (Julian day), one NTP wake a day                  | 29 Blender frames baked from NASA albedo + DEM                                                 | Time zone is a `#define`                                 |
| [480 × 480 moon lamp (mircemk)](https://hackaday.io/project/206579-esp32-moon-lamp-that-shows-the-real-moon-phase) | 480 × 480 round RGB                           | Real-time on the chip: phase, libration, tilt, parallax | The phase on a high-res texture                                                                | Rotary encoder (manual phase)                            |
| [osresearch/moon-watch](https://github.com/osresearch/moon-watch)                                                  | Hybrid watch face (JS)                        | Local (suncalc.js)                                      | Pre-rendered 160 × 160 tiles                                                                   | A button cycles three modes                              |
| [E-ink moon phase display (Tarr)](https://hackaday.io/project/174149-moon-phase-display)                           | 4.2″ 3-color e-ink, battery                   | A year of NASA hourly data shipped on the board         | Pre-baked from that data, one update a day                                                     | None                                                     |
| [an4v/3D-Printed-Lunar-Phase-Clock](https://github.com/an4v/3D-Printed-Lunar-Phase-Clock)                          | 3D-printed moon + OLED                        | Day-of-year mapping                                     | LEDs through the print                                                                         | None                                                     |
| [ofilis/esp32display](https://github.com/ofilis/esp32display)                                                      | 4.2″ e-ink (ESPHome)                          | Home Assistant server entity                            | A moon icon                                                                                    | YAML on a PC                                             |

Notes on the closest comparisons:

- The **LazydaysCr / WhiteDennis** pair is the same form factor (LVGL, round
  display) but the moon data is fetched, not computed: the screen is blank
  until the first Dial-a-Moon fetch succeeds.
- **pablocabovianco** is offline but discrete: 29 dithered stills from the same
  NASA albedo/DEM source family, one per day, no on-device UI.
- The **mircemk lamp** is the closest renderer — it computes phase, libration
  and the observer's position on the chip — but it is a lamp: no time or date,
  no settings, one encoder.
- The **osresearch watch face** does the astronomy locally (suncalc.js), but
  the phase graphic is a crop of a pre-rendered tile sheet and every setting
  lives on the phone.

## Build & flash

Verified end to end on a fresh clone, on Linux. The S3 1.75 is the default
target; the P4 4C differs only in the pinned target/build dir. Full details
(including port identification and per-board defaults) are in the
[getting-started guide](https://ukos-git.github.io/moon-clock-esp/getting-started.html).

```bash
# one-time: install ESP-IDF 5.5.1 (the version this tree builds against)
git clone --recursive https://github.com/espressif/esp-idf.git && cd esp-idf
git checkout v5.5.1 && ./install.sh esp32s3        # add esp32p4 for the 4C

# every session starts here
source ~/esp/esp-idf/export.sh

# find the board's port and confirm the chip on it (never assume the mapping)
ls /dev/ttyACM*                        # /dev/ttyUSB* on some hosts
esptool.py --port <port> chip_id       # ESP32S3 -> the 1.75; ESP32-P4 -> the 4C

# build + flash the S3 (the default target)
git lfs install
git clone https://github.com/ukos-git/moon-clock-esp.git moon-phase && cd moon-phase

# the NASA ground truth (kit TIFs + gate/quarter frames) ships with the
# repo (LFS) — this bakes the per-board blobs from it (writes gitignored
# out/ output, bootstraps its own .venv; --refs adds the answer-key crops):
python3 assets/images/moon/get_assets.py --refs

idf.py build
idf.py flash -p <port>                 # app + SPIFFS + moon assets
idf.py monitor -p <port>               # serial console, 115200
```

For the **P4 4C**, pin the target, build dir and live config on every command:
`idf.py -D IDF_TARGET=esp32p4 -B build/p4 -D SDKCONFIG=sdkconfig.p4 build` …
`flash -p <port>` (the flag gives the P4 its own gitignored `sdkconfig.p4` —
the root `sdkconfig` pins the S3).

On first boot the clock has no network yet: it shows the Wi-Fi screen for about
20 seconds, then the home screen. Tap the screen, tap the Wi-Fi icon, pick your
network and type the password on the round keyboard. The credentials are saved
on the board.

## Notes

- **WiFi credentials (optional, first flash):** two lines — SSID then password
  — in `spiffs/wifi_credentials.txt` (template
  `spiffs/wifi_credentials.example.txt`). The SPIFFS partition re-bakes from
  `spiffs/` on every build. Otherwise just enter them on the round keyboard.
- **Timezone:** `idf.py menuconfig` → _Component config → Clock Component
  Configuration → Default timezone_.
- **Moon assets:** the `moon_assets` partition holds the per-board equirect
  albedo + relief DEM. The **NASA ground truth ships with the repo** (the SVS
  4720 kit TIFs + the 36 SVS 5415 gate/quarter frames via LFS, and
  `mooninfo_2025.json` — proven static, sha256-pinned, public domain); only the
  _derived_ products (the baked `out/<target>/` blobs, the `final_400x400/`
  crops, the venv) are gitignored. One stdlib script bakes and fetches the rest
  (bootstraps its own `.venv`; `--refs` adds the image-gate answer-key crops,
  `--fonts` the four foundry faces the docs glyph figure needs):
  `python3 assets/images/moon/get_assets.py --refs --fonts`. After a pipeline
  change re-bake with
  `assets/images/moon/.venv/bin/python -m moon.assets --target s3 p4 knob`,
  then prove it against NASA's renders with
  `host_sim/.venv/bin/python host_sim/check_gate.py --target s3` (and `p4`,
  `knob`).
- **Moon rendering, host:** `host_sim/moon_sim` builds the exact device core on
  the host and writes PNGs at the real panel size; `host_sim/check_gate.py`
  image-diffs it against NASA reference frames.

## Development

```bash
idf.py save-defconfig
idf.py clang-check --exit-code --run-clang-tidy-options="-header-filter=''" main/main.cpp
```

Headless verification switches (all default off) — `TEST_SETTINGS_DEMO_SEC`,
`TEST_AUTO_WAKE_SEC`, `TEST_BAKE_NO_RELIEF`, and more — are documented in the
Kconfig table in the
[UI Kconfig reference](https://ukos-git.github.io/moon-clock-esp/reference/kconfig-ui.html).

## Where to go next

The hardware and build reference lives in the
[docs](https://ukos-git.github.io/moon-clock-esp/), not here:

- [The S3 board](https://ukos-git.github.io/moon-clock-esp/devices/s3.html) —
  wiring, full pin map, build/flash, pre-configured defaults
- [The P4 4C board](https://ukos-git.github.io/moon-clock-esp/devices/p4.html)
  — the sibling port, C6 over SDIO
- [The knob board](https://ukos-git.github.io/moon-clock-esp/devices/knob.html)
  — the dial sibling project (`knob/`), deep sleep on an RTC timer
- [Getting started](https://ukos-git.github.io/moon-clock-esp/getting-started.html)
  — the minimal verified flash runbook, expanded
- [The user interface](https://ukos-git.github.io/moon-clock-esp/ui/index.html)
  — every screen, element by element
- [Performance](https://ukos-git.github.io/moon-clock-esp/verification/performance.html)
  — how fast everything is, with the exact commands to reproduce the numbers

The source is on [GitHub](https://github.com/ukos-git/moon-clock-esp).

## License

The firmware and all other software in this repository are licensed under the
**GNU General Public License, version 2 or later** (GPL-2.0-or-later,
[LINK](LICENSE)). The documentation
([docs/](https://ukos-git.github.io/moon-clock-esp/)) is licensed under
**Creative Commons Attribution-ShareAlike 4.0 International**
([docs/LICENSE](docs/LICENSE)).

Third-party attributions live in [NOTICE](NOTICE): the Waveshare S3 BSP
(Apache-2.0, modified — LVGL strip height 50→25), the ERFA subset (BSD-style,
NumFOCUS/SOFA), stb_image_write (public domain), and the fonts compiled into
the firmware — Montserrat (SIL OFL 1.1) and Font Awesome 7 Free (glyphs CC BY
4.0). The lunar imagery comes from NASA (SVS 4720 / 5415, dialamoon) — U.S.
government works, public domain, credited at their source URLs.
