Binary size chronology
======================

.. brief:
   Reader: a developer about to add code or a font subset, who needs to know how much flash is left.
   They already know: what an ESP-IDF partition table and an app binary are.
   After this page they can: read each board's headroom, check a new build against its ceiling, and know what to do when the S3 runs out.
   Page type: reference, with a chronology log.

Every board's app binary must fit its ``factory`` partition, and the S3 is the board where that is tight.
Today the S3 binary is 1,771,088 B against a 2,097,152 B (2048 K) ceiling, which leaves 16 % headroom.
The P4 binary is 1,959,136 B against 9216 K (79 % free), and the knob's is 1,511,008 B against 4096 K (64 % free).
This page is the flash budget log: the current sizes, the partition tables that set the ceilings, the S3's size history, and the policy for when the S3 runs short.

The current binaries
--------------------

The sizes below come from the bench build trees, measured on 2026-12-14.
The three trees are configured at the ``0.2.0`` commitizen checkpoint.
While the now-frame bakes, the boot shows the newest stored TF hour, or black when there is none (:doc:`the compute progress <../implementation/compute-progress>`).
``esp_new_jpeg`` stays linked into the app, because the TF hour cache decodes gray JPEGs with it.

Each binary embeds the calcver ``0.2.0``.
The root ``CMakeLists`` reads the commitizen ``version`` line from ``.cz.toml`` and stamps it into the compile options of every board's build.
That includes the knob, which runs the same file with ``-D KNOB_BOARD=ON``.
In the firmware the calcver is the TF-cache folder prefix, and ``strings`` on any of the three binaries confirms it.
The knob has no TF card, so its ``moon_tfcache.c`` is inert.
Docs-only commits after these builds do not change a size.

The knob builds the same tree with ``-D KNOB_BOARD=ON`` into its own build dir, ``build/knob`` (gitignored like the clock's).
Its binary is therefore ``build/knob/moon-phase.bin``.

.. list-table::
   :header-rows: 1
   :widths: 12 18 14 18 18

   * - Board
     - Binary
     - Size
     - ``factory`` ceiling
     - Headroom
   * - Waveshare ESP32-S3-Touch-AMOLED-1.75 (466)
     - ``build/moon-phase.bin``
     - 1,771,088 B (0x1b0650)
     - 2,097,152 B (2048 K)
     - 326,064 B (16 %)
   * - Waveshare ESP32-P4-WIFI6-Touch-LCD-XC (720)
     - ``build/p4/moon-phase.bin``
     - 1,959,136 B (0x1de4e0)
     - 9,437,184 B (9216 K)
     - 7,478,048 B (79 %)
   * - Waveshare ESP32-S3-Knob-Touch-LCD-1.8 (360)
     - ``build/knob/moon-phase.bin``
     - 1,511,008 B (0x170e60)
     - 4,194,304 B (4096 K)
     - 2,683,296 B (64 %)

The S3's 16 % is the number that matters.
The S3 is the board the app grew into (see `The S3 ceiling's chronology`_).
The project rule is to check the binary size after every build and keep the S3 well under its ceiling.
The S3 is below the old 30 % comfort mark because of the family build: the shared hub, the sky events and the settings stack.
The next large feature will probably need the partition widening in rule 3 of `The headroom policy`_.

The P4's 9216 K ``factory`` partition is generous by design.
The chip has 32 MB, and the DSI stack and LVGL 9 have never brought the P4 app near a wall.
Its header declares the chip's 32 MB -- the per-target flash-size setting tracks the hardware -- so esptool sees no mismatch (:ref:`see below <p4-header-32mb>`).
The knob's 4096 K ceiling is twice the S3's.
The knob links the same components minus the codecs and sensors, and its binary has never come close to that ceiling.

The figure below puts the table and the S3's history side by side.
On the left, the S3 fills 84 % of its partition, against 21 % for the P4 and 36 % for the knob.
On the right, the S3 binary breaks through the original 1392 KiB ceiling, the partition widens to 2048 K, and the family build grows to 84 % under it.

.. figure:: ../_static/figs/binary_budget.png
   :alt: Left, each board's current binary as a bar inside its factory partition. Right, the S3 binary size over time against its old and new ceilings.
   :figclass: align-center

   **Left:** one bar per board; gray is the ``factory`` partition, the filled bar is the app.
   **Right:** the S3 binary size as a step history (bytes, oldest left), with the old and the widened ceiling as horizontal lines.

``docs/tools/gen_binary_figs.py`` draws the left panel from the table above, which it parses from this page.
:doc:`The docs drift check <../reference/build-system>` (``docs/tools/check_docs_drift.py``) compares the same table with the binaries on disk.
The figure, the table and the files on disk form one chain, so a stale size fails the build.

To check a fresh build, compare its size with the table:

.. code-block:: bash

   ls -l build/moon-phase.bin build/p4/moon-phase.bin build/knob/moon-phase.bin
   docs/.venv/bin/python docs/tools/check_docs_drift.py

The partition tables
--------------------

The partition tables set the ceilings, and they also record how the asset pipeline grew.
Each table below is the single-sourced fragment that the device pages include as well, so this page and the per-board pages cannot drift apart.
The partition diagrams come with them.

.. include:: ../reference/_fragments/partitions-s3.inc

The ``moon_assets`` row is the one the device loads.
The relief cache's 4 MB build in :doc:`the C core <../implementation/core-c>` comes from that 2 MB DEM (digital elevation model).
The DEM is why the S3's 16 MB chip is a requirement and not a convenience: the 2048×1024 relief DEM alone is 2,097,152 B.
The 2 MB flash layout in the project's git history could not hold both the DEM and the app.
The comment in ``partitions.csv`` records it:
*"the 2MB layout in git history was a config choice, not a hardware limit — the 2048x1024 relief DEM (2,097,152 B) needed the headroom."*

.. include:: ../reference/_fragments/partitions-p4.inc

.. include:: ../reference/_fragments/partitions-knob.inc

The three ``moon_assets`` rows hold per-board blobs.
The asset pipeline (:doc:`the Python API <../reference/python-api>`) bakes one blob per board from the same LROC/LOLA sources, under ``assets/images/moon/out/{s3,p4,knob}/``.
The S3 and the knob get the 864-wide albedo and the P4 the 2048-wide one (``MOON_ALBEDO_W``, :doc:`the moon constants <../reference/moon-consts>`).
The knob's DEM is halved to 1024×512.
The boards differ only in the display pipeline (the bake size and the strip geometry); the source data is the same.

The root ``CMakeLists`` checks the manifest width and the partition fit at configure time, in one guard block that all three boards run.
A blob baked for another board is therefore a build-time ``FATAL_ERROR``, not a surprise at boot (:doc:`the build system <../reference/build-system>`).

This page covers the app side of the flash budget.
The data side is :ref:`the storage ladder <storage-ladder-perf>`: every row's occupancy against its reservation, the shipped blobs, and the what-ifs in the CSV comments.

.. _p4-header-32mb:

The P4's flash-size header
--------------------------

The P4 binary's header declares the flash size the per-target defaults set, and ``sdkconfig.defaults.esp32p4`` pins ``CONFIG_ESPTOOLPY_FLASHSIZE_32MB`` -- matching the chip -- so esptool sees no size mismatch on this board.
The table ends at 0x1920000 (25 344 K), inside the 32 MB the header declares.
(An earlier revision of this page recorded the opposite: the header used to declare the family's 16 MB while the chip and the table grew to 32 MB, and esptool's size-mismatch warning on those builds was expected. The setting caught up; the warning is gone with it.)
The knob needs no such note: its chip has 16 MB, and header and hardware agree.

The S3 ceiling's chronology
---------------------------

The S3 ``factory`` size is the ceiling that has moved, and its history is the app's growth history.
Each line is a measured binary or a ceiling change, oldest first:

.. code-block:: text
   :caption: The S3 factory partition, 2026

   ceiling   1,425,408 B  (1392 KiB)  the original layout's app ceiling — the
                                              "old 1,425,408 B" figure recorded in
                                              the project's invariants (CLAUDE.md,
                                              the partitions.csv comment)
   binary    1,451,472 B  (0x1625d0)  the production build that outgrew the
                                              1,425,408 B ceiling (coredump/trace
                                              facility restore) — the ceiling
                                              had to be widened
   ceiling   2,097,152 B  (2048 K)   the widened factory partition (the 16 MB
                                              chip makes the widening free;
                                              consumers find every partition by
                                              label, not offset)
   binary    1,462,320 B  (0x165030)  the wheel v2 build (the circular
                                              keyboard's widened font + code)
   binary    1,462,560 B  (0x165120)  the 2026-11-02 take — +240 B over
                                              wheel v2; 30% under the ceiling
   binary    1,511,280 B  (0x170f70)  the 2026-11-04 M4-era take — 72% of the
                                              widened ceiling; the same day's P4
                                              sibling measured 1,605,984 B
                                              (0x188160), docs/devices/p4.rst
   binary    1,706,992 B  (0x1a0bf0)  the 2026-11-15 take, built at
                                              HEAD b0b9e68 + that pass's two
                                              comment-only C edits — the
                                              three-board family build
                                              (shared hub + sky events + the
                                              settings stack over the 11-02
                                              base); 19% under the ceiling
   binary    1,714,384 B  (0x1a28d0)  the 2026-11-16 take — the 17th screen
                                              (settings-display) + the ring
                                              cap over the 11-15 base
   binary    1,714,832 B  (0x1a2a90)  the 2026-11-16 take — the wifi-screen
                                              switch-frame pass (the traffic
                                              hold no longer eats the
                                              screen-switch's atomic frame)
                                              over the 17th-screen base
   binary    1,714,848 B  (0x1a2aa0)  the draw_wait io-error tally plus
                                              the storm-pressure no-mem
                                              ride-out (``ESP_ERR_NO_MEM``
                                              strips retry while the panel
                                              watchdog stands down) over the
                                              switch-frame-pass base
   binary    1,721,968 B  (0x1a4670)  (measured 2026-11-17) — the
                                              timezone rework over the
                                              io-tally base: 67 curated
                                              IANA zones persisted by name
                                              (clock_tz), the observer-view
                                              gather in every ``s_rgb``
                                              build leg
                                              (``moon_viewport_rot_deg`` +
                                              ``moon_rotate``) and the
                                              tz-change re-gather seam; 18%
                                              under the ceiling — rule 3
                                              below is now the next expected
                                              step, not a last resort
   binary    1,722,272 B  (0x1a47a0)  the 2026-11-20 take — the 0.2.0
                                              commitizen checkpoint (the
                                              first ``cz bump``): the
                                              calcver string moves 0.1.0 →
                                              0.2.0 — the commitizen version
                                              line replaces the pre-bump
                                              git-describe key as the
                                              TF-cache folder prefix — and
                                              the key is one same-length
                                              string, so the size stands at
                                              the table's number above
   binary    1,721,472 B  (0x1a4480)  the 2026-11-24 take — the
                                              compute-progress repurpose:
                                              the strip-by-strip bake
                                              reveal and the hourly
                                              fade-to-black retired (their
                                              state machine, pacing and
                                              Kconfig options deleted),
                                              replaced by the rows-
                                              completed watermark the
                                              seconds arc reads (−800 B
                                              net — the seam + the quick
                                              phase disc against the
                                              retired reveal path); 18%
                                              under the ceiling
   binary    1,722,896 B  (0x1a4a10)  the 2026-11-25 take (M2) — the
                                              boot-movie reader module
                                              (the ``moon_movie``
                                              partition's flash-resident
                                              synodic cycle: header probe
                                              + calcver check + q90 gray
                                              JPEG decode, ``esp_new_jpeg``
                                              linked into the app)
                                              compiled in ahead of the
                                              boot re-source; the movie's
                                              10 MB lives in its own
                                              partition row, not here
                                              (+1,424 B net — the reader
                                              + the codec); 18% under
                                              the ceiling
   binary    1,726,912 B  (0x1a59c0)  the 2026-11-25 take (M3) — the
                                              boot re-source: the
                                              presentation's source ladder
                                              (flash movie first, card the
                                              fallback), the movie's
                                              loop + catch-up play, and the
                                              final live bake split out
                                              into its own core-1 task
                                              that runs IN PARALLEL with
                                              the looping movie (+4,016 B
                                              net — the bake task + the
                                              ladder/loop logic against the
                                              single-task replay); 18%
                                              under the ceiling
   binary    1,734,304 B  (0x1a76a0)  the 2026-11-25 take — the sleep-timer
                                              kill switches: the two
                                              ``*_enable`` store keys, the
                                              live rung gates (``clock_idle.c``
                                              idle check, the countdown arm,
                                              the knob's supervisor), the
                                              power-off glyph into the three
                                              solid font tiers, and the
                                              power-off toggle + locked
                                              roller on both sleep screens
                                              (+7,392 B net — the glyph's
                                              three raster tiers dominate);
                                              17% under the ceiling
   binary    1,728,000 B  (0x1a5e00)  the 2026-11-28 take — the
                                              boot-movie retirement: the
                                              ``moon_movie`` reader module,
                                              the flash-resident movie's
                                              source ladder and the
                                              black-and-white quick phase
                                              disc deleted; the boot's one
                                              core-1 producer replaces the
                                              two-task presentation (newest
                                              stored hour as the old frame,
                                              the now-bake in parallel, ONE
                                              atomic flush); −6,304 B net
                                              — the reader + ladder + disc
                                              against the single producer;
                                              18% under the ceiling
   binary    1,728,448 B  (0x1a5fc0)  the 2026-11-29 take — the
                                              seconds-arc fast-forward (user
                                              2026-11-29): a seconds-arc value
                                              jump of more than one position
                                              (a time re-latch or the
                                              seconds ↔ bake-progress
                                              hand-off) eases forward at 5 ms
                                              per position instead of
                                              snapping (``UI_ARC_SLEW_ENABLE``);
                                              +448 B net; 18% under the ceiling
   binary    1,728,208 B  (0x1a5ed0)  the 2026-11-29 take — no seconds
                                              arc during the WiFi sync (user
                                              2026-11-28): the transient WiFi
                                              screen drops the arc widget
                                              (``arc_clock_seconds_wifi``) and
                                              its ``arc_seconds_tick`` caller,
                                              leaving moon + clock + indicator;
                                              the home arc and its fast-forward
                                              are untouched; −240 B net; 18%
                                              under the ceiling
   binary    1,732,832 B  (0x1a70e0)  the 2026-11-30 take — the
                                              S3's manual time entry (user
                                              2026-11-28): the hub ring's clock
                                              entry ungated so the 8-icon ring
                                              is live on every board (the S3's
                                              ring radius 140 → 162) + the S3
                                              regular-icon font re-baked with
                                              the clock U+F017; +4,624 B net;
                                              17% under the ceiling
   binary    1,734,560 B  (0x1a77a0)  the 2026-11-30 take — the
                                              QMI8658C Wake-on-Motion interrupt
                                              (user 2026-11-30): the
                                              dark-sleep tilt wake is the
                                              chip's own WoM mode (128 Hz
                                              in-chip detection, INT2 → GPIO21
                                              CHANGE + pull-up, the 50 ms
                                              consumer ``moon_wom_event_cb``,
                                              the arm at the dark-sleep
                                              transition + the disarms at the
                                              wake tail and the alarm screen;
                                              ``UI_IMU_WOM_*``); +1,728 B net;
                                              17% under the ceiling
   binary    1,734,688 B  (0x1a7820)  the 2026-12-01 DHCP take — the
                                              Wi-Fi sync re-arms the DHCP client
                                              that the radio teardown stopped;
                                              +128 B net; 17% under the ceiling
   binary    1,734,352 B  (0x1a76d0)  the 2026-12-01 take — the
                                              two legacy settings.txt keys
                                              dropped (issue #5); −336 B net;
                                              17% under the ceiling
   binary    1,737,280 B  (0x1a8240)  the 2026-12-02 take — the
                                              moon component built at -O2
                                              (issue #7, flash only, nothing
                                              in IRAM), the bracketed lunation
                                              searches, the 8-row flush
                                              chunks (issue #8) and the boot
                                              sync skip; +2,928 B net; 17%
                                              under the ceiling
   binary    1,737,264 B  (0x1a8230)  the 2026-12-03 take (measured
                                              2026-12-03, a clean build
                                              against the committed
                                              dependencies.lock, matching
                                              CI) — the transient WiFi
                                              screen hides the time;
                                              −16 B against the row above;
                                              17% under the ceiling
   binary    1,765,424 B  (0x1af030)  the 2026-12-24 take (measured
                                              2026-12-24) — the
                                              church-bell pass: the fifth
                                              alarm loop (the deep
                                              inharmonic strike the hourly
                                              rule rings), the bell glyph
                                              U+F0F3 into the three solid
                                              font tiers, the hourly
                                              "0 * * * *" rule kind in the
                                              scheduler and its toggle
                                              entry on the alarm rules
                                              screen (+5,488 B net over the
                                              table's 12-2x row — the glyph's
                                              S3 raster and the loop/rule
                                              code); 16% under the ceiling
   binary    1,769,792 B  (0x1b0140)  (measured 2026-12-25) — the
                                              auto-dismiss pass: the
                                              settings-alarm-auto screen
                                              (the hourglass entry + the
                                              duration roller), its store
                                              key, the derived clock-widget
                                              bases and the host's dismiss
                                              fixes; +4,368 B net over the
                                              church-bell take; 16% under
                                              the ceiling
   binary    1,770,144 B  (0x1b02a0)  (measured 2026-12-25) — the
                                              app-sync pass: the alarm-loop
                                              synthesis and the alarm-display
                                              maths moved into SHARED units
                                              (components/ui/alarm_audio_loops.c
                                              and
                                              components/clock/clock_alarm_display.c)
                                              that the firmware and the
                                              native app both compile, so
                                              neither side can drift in the
                                              loops or the next-fire maths
                                              (+352 B net over the
                                              auto-dismiss take); 16% under
                                              the ceiling
   binary    1,771,056 B  (0x1b0630)  (measured 2026-12-25) — the
                                              church-bell strike pass: the
                                              period roller + arm flag +
                                              strike-count ring passes
                                              (the 19th screen), the hourly
                                              rule kind retired for the
                                              grid+flag model; +912 B net
                                              over the app-sync take; 16%
                                              under the ceiling
   binary    1,771,072 B  (0x1b0640)  (measured 2026-12-26) — the
                                              strike-ring ramp fix: a
                                              strike-count ring skips the
                                              global volume ramp (the bell
                                              loop's own attack is the
                                              envelope; a 2-strike ring
                                              lived inside the 2.5 s ramp
                                              and its first strikes played
                                              at a fraction of the level --
                                              the bench heard one dong for
                                              two); +16 B net; 16% under
                                              the ceiling
   binary    1,771,088 B  (0x1b0650)  current (measured 2026-12-26) — the
                                              settings-store log fix: the
                                              not-found branch's varargs were
                                              missing the two church-bell
                                              fields (it printed stack garbage
                                              for them); +16 B net; 16% under
                                              the ceiling

The widening is the lesson of this log.
The production build at 1,451,472 B exceeded the 1,425,408 B ceiling by about 26 KB.
The fix was not to shrink the app, because the coredump/trace facility could not shrink.
The fix was to widen the partition, which the 16 MB chip made free.
The other partitions (``moon_assets`` 2560 K, ``storage`` 64 K, and the fixed 64 K prefix) leave about 11 MB of the chip unallocated.

The invariant in CLAUDE.md records the ceiling (S3 factory 2,097,152 B / 2048 K) and the rule to check the binary size after every build.
The ceiling is a recorded number, not a hardware limit, and only the check after every build keeps the S3 under it.

The headroom policy
-------------------

The S3 is the binding budget, and the project follows four rules for it:

1. Check after every build.
   The binary size is a measured number (``ls -l build/moon-phase.bin``), recorded in the commit that produced it.
   A build that grows the S3 binary by more than a few KB without a recorded reason is a regression to investigate, not a fact to accept.
2. Treat 30 % headroom as a trend alarm, and record it when a build misses the mark.
   The family build landed at 390,160 B (19 %) on 2026-11-15, under the comfort mark.
   The chronology above records how it got there; the number is not there to be sandbagged.
   A build at 90 % of the ceiling signals that the next feature will hit the ceiling, as the 1,451,472 B production build did.
   That feature might be a new screen, a new font subset or a new animation; :ref:`the glyph ladder <glyph-ladder-perf>` prices the fonts glyph by glyph.
   The answer then is rule 3, not a reluctant code shrink.
3. Widen the partition, not the chip.
   The S3 table leaves about 11 MB of the chip unallocated, so the ``factory`` ceiling is a configuration choice.
   If the app outgrows it again, edit ``partitions.csv`` in a reviewed commit and widen ``factory`` into the unallocated space above ``moon_assets``.
   Shrinking code is the last resort; the coredump/trace facility, the font subsets and the animation code are not optional.
4. The P4 and the knob are not the budget.
   The P4's 9216 K ceiling is generous by design, and the knob's ceiling is 4096 K.
   Both binaries are checked, because the rule is "check after every build", not "check the S3 after every build".
   Neither is the binding constraint: the S3 is the board the app has to fit, and the P4 and the knob are boards the app fits into.

Where to go next
----------------

Flash is the last of the four budgets the product runs on.
The others are the compute budget (:doc:`performance <performance>`) and the panel-write budget (:doc:`the display pipeline <../implementation/display>`).

- :doc:`The build system <../reference/build-system>` covers the build and Kconfig that keep the board family buildable: the three boards from one tree, the knob an esp32s3 target selected by ``-D KNOB_BOARD=ON``.
- The reference section holds the rest of the material: the input-method research behind the circular keyboard (:doc:`the round keyboard <../keyboard>`), the APIs (:doc:`the Python API <../reference/python-api>` and :doc:`the C API <../reference/c-api>`), and :doc:`the glossary <../glossary>`.
