Build system and Kconfig
========================

.. brief:
   Reader: a developer building, flashing or reconfiguring any of the three boards.
   They already know: the project layout, ``idf.py`` basics.
   After this page they can: build all three targets and keep the config split clean.
   Page type: reference (how-to).

One source tree builds three boards.
The S3 build (the Waveshare ESP32-S3-Touch-AMOLED-1.75) is the default target.
The P4 build (the Waveshare ESP32-P4-WIFI6-Touch-LCD-XC) is a sibling build.
It has its own partition table and its own dependency lock.
A board-select Kconfig gates the app's board-specific code.
The knob (the Waveshare ESP32-S3-Knob-Touch-LCD-1.8) is a third build of the same tree, on the esp32s3 target like the S3.
The ``-D KNOB_BOARD=ON`` flag selects it, on top of ``IDF_TARGET=esp32s3``.

The root ``CMakeLists`` uses the knob flag for three things:

- it excludes the vendored S3 BSP;
- it picks the knob's dependency lock (``dependencies.lock.knob``);
- it promotes ``KNOB_BOARD`` into the component manager's early requirements pass.

The promotion makes the knob-gated parts build only on the knob:

- the knob-only components ``knob_board`` (panel, touch and dial bring-up), ``knob_ui`` (the dial and UI glue), ``battery`` (the gauge) and ``power`` (the sleep ladder);
- the knob's app entry point ``main_knob.c``, where the clocks compile ``main.cpp``.

The knob's row in the shared ``choice BOARD`` Kconfig gates the app-side behaviour.
That row lives in ``components/board/Kconfig.projbuild``, and ``sdkconfig.defaults.knob`` sets ``CONFIG_BOARD_KNOB=y``.
``partitions_knob.csv`` sets its flash layout (:doc:`the Knob board <../devices/knob>`).

This page covers the build layer:

- the ``sdkconfig.defaults`` split: one shared file, one file per target, and the knob's explicitly passed file;
- the P4 and knob target blocks in the root CMakeLists;
- the two flash-data partitions, SPIFFS and the moon assets blob;
- the Kconfig conventions the project follows;
- the docs' C API reference: the Doxygen + Breathe pipeline that renders the moon-core and device-header symbols.

The sdkconfig defaults split
----------------------------

ESP-IDF loads ``sdkconfig.defaults``, then appends ``sdkconfig.defaults.<target>`` when that file exists, and the later file wins.
The project uses this hook to keep one shared file and one file per target, all curated by hand.
The knob is an esp32s3 target, so the auto-append would give it the S3's file.
So every knob command passes its defaults file ``sdkconfig.defaults.knob`` explicitly.
The flag is ``-D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob"`` (see the commands below).

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - File
     - Contents
   * - ``sdkconfig.defaults``
     - the shared values: the LVGL 9.6 setup, the component-manager
       manifest, ``CONFIG_PARTITION_TABLE_CUSTOM=y``, and the clock and
       Kconfig defaults (everything that is the same on all boards)
   * - ``sdkconfig.defaults.esp32s3``
     - the S3-only values: the 16 MB flash header, octal PSRAM at
       80 MHz, 240 MHz core clock, CPU1 idle-WDT off, and flush queue
       depth 1 (``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH=1``, the display
       pipeline's NO_MEM fix).
       It carries no ``CONFIG_BOARD_S3=y``, because the S3 is the board
       ``choice``'s default. The P4 file does carry its board line, and
       :doc:`the S3 board <../devices/s3>` documents the asymmetry.
       The buffer height of 25 lives in the vendored-BSP wrapper, not in
       this file
   * - ``sdkconfig.defaults.esp32p4``
     - the P4's values:

       - the board line (``CONFIG_BOARD_P4=y``);
       - the partition file
         (``CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions_p4.csv"``);
       - the rev v1.3 silicon (``CONFIG_ESP32P4_REV_MIN_100=y``);
       - ``CONFIG_SPIRAM_SPEED_200M=y``;
       - XIP from PSRAM with the 256 KB L2 cache (the 128 B-line M0
         values);
       - the taller main stack.

       The PSRAM speed needs the experimental flag. Without it the PSRAM
       silently falls back to 20 MHz and the DSI underruns
       (:doc:`the P4 port <../implementation/p4-port>`)
   * - ``sdkconfig.defaults.knob``
     - the knob's values:

       - the board line (``CONFIG_BOARD_KNOB=y``; the choice default is
         ``BOARD_S3``);
       - the partition file
         (``CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions_knob.csv"``);
       - the 16 MB flash header, octal PSRAM at 80 MHz and the 240 MHz
         core;
       - the 100 Hz systick, the S3 clock's value (the 1 kHz systimer
         tick crashed the knob's bench builds,
         :doc:`the Knob board <../devices/knob>`);
       - the taller main stack (16384, because the shared home screen is
         built on the main task there);
       - the CPU1 idle-WDT check with panic, which suits a producer that
         yields everything.

       The file is not auto-appended, because the knob is an esp32s3
       target. It is passed with ``-D SDKCONFIG_DEFAULTS`` (above)

The knob's live config is ``sdkconfig.knob``, gitignored like the clocks' ``sdkconfig`` and ``sdkconfig.p4``.
Every knob command passes it with ``-D SDKCONFIG=sdkconfig.knob``, and the knob's ``CONFIG_BOARD_KNOB=y`` line lives in it.

Do not run ``idf.py save-defconfig`` (the project's Kconfig rule #1).
It writes the shared file only, so with the split it would clobber the board-specific lines.
A P4 run would delete the S3's ``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH=1``; an S3 run would delete the P4's ``SPIRAM_SPEED_200M``.
The four files are therefore kept by hand.
A stray board line in the wrong file is a build-time error, not a runtime one.
The root CMakeLists' guard (below) raises ``FATAL_ERROR`` on a target/board mismatch.

The build commands
------------------

.. code-block:: bash
   :caption: The three builds (``<port>`` = the board you identified; see
             :doc:`build and flash any board <../devices/build-and-flash>`)

   source ~/esp/esp-idf/export.sh

   # S3 (466) — the default target
   idf.py build
   idf.py flash -p <port>

   # P4 4C (720) — own build dir + own dependencies.lock.p4 + own live
   # sdkconfig.p4 (-D SDKCONFIG is required while the root sdkconfig
   # pins IDF_TARGET=esp32s3 — see the P4 board page)
   idf.py -D IDF_TARGET=esp32p4 -B build/p4 -D SDKCONFIG=sdkconfig.p4 build
   idf.py -D IDF_TARGET=esp32p4 -B build/p4 -D SDKCONFIG=sdkconfig.p4 flash -p <port>

   # knob (360) — the same tree on the esp32s3 target: -D KNOB_BOARD=ON
   # (the root CMakeLists excludes the S3 BSP + selects dependencies.lock.knob),
   # own build dir + own live sdkconfig.knob; app-flash preserves its
   # SPIFFS credentials
   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob build
   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob app-flash -p <port>

The commands encode three constraints.

**The P4 build has its own build dir, dependency lock and live config.**
These are ``build/p4``, ``dependencies.lock.p4`` (gitignored) and ``sdkconfig.p4`` (gitignored).
The component manager rewrites its lock on every configure.
The two targets resolve different dependency sets (different BSPs and driver stacks), so a shared lock would oscillate.
For the P4 build, the root CMakeLists sets ``DEPENDENCIES_LOCK`` before ``project()``, the call that runs the component manager.

The lock alone does not settle the config.
Without ``-D SDKCONFIG=sdkconfig.p4``, the P4 configure reads the root ``sdkconfig``.
Its ``IDF_TARGET=esp32s3`` pin makes ``targets.cmake`` abort with "Target … does not match currently selected IDF_TARGET".
On a fresh clone the flag creates ``sdkconfig.p4`` from the defaults split.
After the first configure it matches the cache entry, and every P4 command keeps carrying it.

**The knob builds the same tree with a flag.**
The flag is ``-D KNOB_BOARD=ON``.
The knob is an esp32s3 target, so the flag, not the target, distinguishes its build.
The root ``CMakeLists`` uses the flag in three ways:

- it excludes the vendored S3 BSP;
- it selects the knob's own dependency lock (``dependencies.lock.knob``, gitignored);
- it promotes ``KNOB_BOARD`` into the component manager's early requirements pass, so the knob-gated components compile.

The flag is also a guard.
A knob ``sdkconfig`` (``CONFIG_BOARD_KNOB=y``) built without it fails with ``FATAL_ERROR``.
Without the guard, the build would silently resolve the S3 BSP and misdrive the knob's hardware.
The knob's live config is ``sdkconfig.knob`` (gitignored like the clock's).
Its defaults file is passed explicitly (``-D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob"``), because the auto-append would give it the S3's per-target file.
By convention the knob is flashed with ``app-flash``, not a full flash, so its SPIFFS Wi-Fi credentials survive.
The first flash of a new knob is the exception: it must be a full ``flash``, which writes the partition table and the ``moon_assets`` blob that ``app-flash`` skips.

**Do not run two builds in parallel.**
This project rule applies to every ``idf.py`` build.
The builds share the component manager's cache, and parallel configures corrupt each other's lock resolution.
Build sequentially.

.. _target-blocks:

The P4, S3-clock and knob target blocks
---------------------------------------

The blocks before ``project()`` sit at the top of the root ``CMakeLists``, ahead of the ``project(moon-phase)`` call that runs the component manager.

.. code-block:: cmake
   :caption: Root CMakeLists.txt: the esp32p4, S3-clock and KNOB_BOARD blocks (abridged)

   # P4 block. The vendored S3 BSP is S3-only (its manifest
   # declares targets: [esp32s3]); EXCLUDE_COMPONENTS keeps it out of
   # the P4 build AND of the component manager's local-manifest list
   # (which would otherwise FATAL_ERROR on the target mismatch). The
   # knob component joins the exclusion: EXCLUDE_COMPONENTS also keeps
   # it out of the local-manifest list, so its yml (the knob-only
   # managed deps) is never evaluated on the P4 build.
   if(IDF_TARGET STREQUAL "esp32p4")
       set(EXCLUDE_COMPONENTS "esp32_s3_touch_amoled_1_75;knob_board")
       idf_build_set_property(DEPENDENCIES_LOCK
           "${CMAKE_CURRENT_SOURCE_DIR}/dependencies.lock.p4")
   endif()

   # S3 clock block. The knob component is an esp32s3 TARGET
   # with a manifest that resolves the knob-only managed deps on that
   # target; the S3 clock shares the target, so the manifest cannot
   # discriminate by target alone — the exclusion does.
   if(NOT KNOB_BOARD AND NOT IDF_TARGET STREQUAL "esp32p4")
       set(EXCLUDE_COMPONENTS "knob_board")
   endif()

   # Knob block. The knob IS an esp32s3 (same target as the
   # S3 clock), so it is selected by -D KNOB_BOARD=ON rather than a
   # different IDF_TARGET.
   if(KNOB_BOARD)
       set(EXCLUDE_COMPONENTS "esp32_s3_touch_amoled_1_75")
       idf_build_set_property(DEPENDENCIES_LOCK
           "${CMAKE_CURRENT_SOURCE_DIR}/dependencies.lock.knob")
       idf_build_set_property(KNOB_BOARD ON)
   endif()

   project(moon-phase)

   # Target/board mismatch guards
   if((IDF_TARGET STREQUAL "esp32p4" AND NOT CONFIG_BOARD_P4) OR
           (IDF_TARGET STREQUAL "esp32s3" AND NOT CONFIG_BOARD_S3
            AND NOT CONFIG_BOARD_KNOB))
       message(FATAL_ERROR "Board mismatch: IDF_TARGET=...")
   endif()

The blocks hide two gotchas.

1. **The partition table is not set in CMake.**
   The ``partition_table`` component's project hook re-derives ``PARTITION_CSV_PATH`` from the Kconfig values.
   So the hook overwrites a plain ``set()`` before ``project()``.
   The selection lives in the per-target defaults files.
   The shared defaults enable ``CONFIG_PARTITION_TABLE_CUSTOM=y``.
   The P4 file sets the ``partitions_p4.csv`` filename, and the knob's ``sdkconfig.defaults.knob`` sets ``partitions_knob.csv``.
   The S3 keeps the default ``partitions.csv``.
2. **Two names are excluded, for two reasons.**

   - The S3 BSP is target-specific (``targets: [esp32s3]``).
     Left in the P4 build, it makes the component manager's local-manifest check raise ``FATAL_ERROR`` on the target mismatch.
     That happens before the app builds.
     On the knob it is excluded for a different reason.
     Its 466 px ``bsp/display.h`` would scale the knob's 360 px round layout wrong, and its public ``esp_codec_dev`` dependency would leak in.
     The knob answers that name with the real driver, declared in ``components/knob_board/idf_component.yml``.

   - The ``knob_board`` component is excluded from both clock builds, in the P4 and S3-clock blocks.
     It is an esp32s3 target.
     Its manifest resolves the knob-only managed dependencies (``esp_lcd_sh8601`` and ``esp_codec_dev``) under a ``target == "esp32s3"`` rule.
     That rule is also true on the S3 clock, which shares the target.
     So a target rule cannot tell the two apart; the exclusion does.
     ``EXCLUDE_COMPONENTS`` keeps the component out of the component manager's local-manifest list.
     Its yml is then never evaluated on the clock builds, and its dependencies never enter the S3 and P4 locks.
     The gate uses ``target == "esp32s3"`` rather than ``$CONFIG{BOARD_KNOB}`` on purpose.
     The component manager's ``prepare_dependencies`` step runs before kconfig.
     A fresh knob build therefore has no ``sdkconfig.json`` at that point, and a ``$CONFIG{…}`` rule could not resolve there.

The knob block's third line is the subtle one.
``idf_build_set_property`` promotes ``KNOB_BOARD`` into the component manager's early requirements pass.
A plain ``-D`` cache variable would not reach that pass.
The pass is a ``cmake -P`` subprocess that sees only the four ``-D`` arguments it is given, plus the dump of build properties.
With the promotion, the ``if(KNOB_BOARD)`` branches resolve in both the early pass and the target pass, the way ``IDF_TARGET`` itself resolves.
Those are the ``SRCS``/``REQUIRES`` branches of ``board``, ``imu`` and the knob-only components.

.. _flash-data-partitions:

The flash-data partitions
-------------------------

The root CMakeLists flashes two data partitions.
The ``factory`` app is the third partition (:doc:`the binary-size chronology <../verification/binary>`).

.. code-block:: cmake
   :caption: The two data-partition flashes (abridged)

   # SPIFFS: the runtime-owned files (wifi_credentials.txt + alarm.txt)
   spiffs_create_partition_image(storage spiffs FLASH_IN_PROJECT)

   # The moon assets: the per-board pre-baked blob (gitignored), the
   # out/<target>/ dir picked by the board (s3 by default, p4 on the
   # P4 target, knob on CONFIG_BOARD_KNOB — the knob build runs the
   # same file and the same guards).
   set(MOON_ASSET_DIR ${CMAKE_CURRENT_SOURCE_DIR}/assets/images/moon/out/${MOON_ASSET_TARGET})
   set(MOON_ASSETS_BIN ${MOON_ASSET_DIR}/moon_assets.bin)
   # Guards before the flash, all FATAL_ERROR: MOON_ALBEDO_W must be an
   # even equirect width, the manifest's alb_w must equal it, and the
   # combined blob must fit the moon_assets row of the partition CSV the
   # build actually uses.
   if(EXISTS ${MOON_ASSETS_BIN})
       esptool_py_flash_to_partition(flash "moon_assets" ${MOON_ASSETS_BIN})
   else()
       message(WARNING "moon assets not found ...")
   endif()

The two are different kinds of flash data.

The ``storage`` partition (SPIFFS) is built from the source tree's ``spiffs/`` directory on every build (``FLASH_IN_PROJECT``), on all three boards.
The knob uses the clocks' files too: ``spiffs/alarm.txt`` and ``spiffs/wifi_credentials.txt``.
The shared ``components/wifi`` reads the clocks' filename.
The partition is runtime-owned: the app writes ``alarm.txt`` and ``wifi_credentials.txt`` back to it.
A full flash therefore overwrites the runtime state, which is accepted.
``spiffs/`` must not contain ``settings.txt``, because the app owns that file at runtime.

The ``moon_assets`` partition holds a generated blob, local-only and gitignored.
On a fresh clone ``python3 assets/images/moon/get_assets.py`` bakes it from the NASA ground truth that ships with the repo.
That ground truth is the SVS 4720 kit TIFs (committed via LFS), the 36 SVS 5415 gate/quarter frames and ``mooninfo_2025.json``.
It is static, sha256-pinned and public domain.
The script bootstraps its ``.venv`` and then runs the bake, one blob per board under ``out/<target>/`` (:doc:`the Python API <python-api>`).
The bake alone is
``cd assets/images/moon && .venv/bin/python -m moon.assets --target s3 p4 knob``.

The build warns, and does not fail, when the blob is missing.
The app then boots without the moon, so learn to recognise that failure mode.
When the blob is there, the build enforces three consistencies as ``FATAL_ERROR``:

- ``MOON_ALBEDO_W`` is even;
- the manifest's baked width equals it;
- the combined blob fits the ``moon_assets`` row of the partition CSV the build uses: ``partitions.csv`` on the S3, ``partitions_p4.csv`` on the P4, ``partitions_knob.csv`` on the knob.

The knob runs the same file and the same guards.
Only the albedo-width cross-check is skipped for the knob target, which has no ``MOON_ALBEDO_W`` Kconfig mirror.
The blob's layout is the ``moon_assets.h`` contract: albedo at 0, then the int8 DEM, read with ``esp_partition_read`` at boot.

The figure below draws the whole chain from sources to flashed partition, as the project's C4 model draws it (:doc:`the architecture model <architecture-model>`).
One dataset and one constants source run through the bake CLI.
The result passes the three ``FATAL_ERROR`` guards and lands in the flashed ``moon_assets`` row, and the image gate grades the same bytes.
Beginners meet this branch as the optional amber box of the bring-up (:ref:`the first bring-up, behind the scenes <bringup-behind>`).

The bake side starts from one dataset for all three boards: the LROC albedo, loaded 16-bit through ``tifffile``, and the LOLA DEM.
Only the per-board bake resolution differs.
``moon/constants.py`` is the single source of the widths and the DEM quantisation range.
It also generates the tracked ``components/moon/generated/<t>/moon_consts.h`` that the firmware compiles (:doc:`the constants reference <moon-consts>`).
The CLI's gitignored ``out/<target>/`` holds three products:

- the blob: the albedo as u8 at offset 0, then the int8 DEM;
- the manifest (``alb_w``, ``combined_bytes``, the DEM geometry), which is the guards' input and witness;
- the compiled-in fallback ``moon_assets_gen.c``, a moonmedia staleness input.

The referee side checks the Kconfig widths (864 on the S3 and the knob, 2048 on the P4, the ``default … if BOARD_P4`` pattern) against the manifest.
The partition-fit guard reads the partition CSV the build actually uses (``PARTITION_TABLE_CUSTOM_FILENAME`` when set, else ``partitions.csv``).
Only then does ``idf.py flash`` land the row.
The host image gate grades the same bytes the device boots (``check_gate --target s3|p4|knob``, exit 2 on a sim built against the other board's texture).

.. figure:: ../_graphs/c4/build-verification.svg
   :alt: The build and verification chain: the NASA albedo and DEM and constants.py feed the moon.assets CLI; its blob and manifest pass the three FATAL_ERROR guards before the moon_assets partition is flashed, and the host image gate grades the same bytes.
   :align: center

   The ``build-verification`` view of the C4 model (``docs/model/c4/``). Each box is a C4 element with its type in brackets; arrows read as data flow, labelled with what passes, and amber marks the configure guards.

:ref:`The storage ladder <storage-ladder-perf>` counts the same rows in bytes: every data row's occupancy, the shipped blobs against their ceilings, and the what-ifs that the CSV comments keep, re-derived at figure time.

.. _bringup-behind:

The first bring-up, behind the scenes
-------------------------------------

This section shows what the steps of :doc:`the getting-started
tutorial <../getting-started>` do inside the firmware, and how the
Moon maps are made.

The first figure seals the bring-up into six boxes, each labelled with its tutorial step.
The asset box is optional.
Three other places open the boxes in detail:

- :doc:`Build and flash any board <../devices/build-and-flash>` draws the build and flash commands (``build-flash.d2``).
- The build-and-verification figure under :ref:`the flash-data partitions <flash-data-partitions>` draws the asset branch: the pipeline, the configure-time ``FATAL_ERROR`` checks, the warning for a missing blob and the image gate.
- :ref:`The target blocks <target-blocks>` describe the target/board guard.

Look for the blue loop at the end: provisioning ends at the credential file that the next boot's sync reads.

.. figure:: ../_graphs/bringup-overview.svg
   :alt: The bring-up as a black-box overview: the host, the optional asset branch, the chip_id gate, the per-target build and flash, the first boot resolving before the panel, and provisioning, closed by one loop into the credential file.
   :align: center

   Each box is one tutorial step, numbered as in the tutorial. Blue edges are the main path. The amber box is the optional asset branch: ``get_assets.py`` bakes the blob, manifest and generated header from the NASA sources that ship in the repo, and you re-bake only after a pipeline or ``MOON_ALBEDO_W`` change. The dashed edge closes the loop into the next boot.

The first boot's sync runs synchronously in ``app_main`` (``main.cpp``), before the panel exists.
It has three steps:

1. ``wifi_manager_init()`` reads ``/spiffs/wifi_credentials.txt`` and connects, waiting up to 8 s (``WIFI_CONNECTION_TIMEOUT_MS`` in ``wifi.c``).
   On a new board the file is missing, so ``wifi.c`` logs "WiFi credentials not configured. Please set valid credentials."
2. ``clock_init`` runs NTP only when the connection came up.
   ``CONFIG_CLOCK_NTP_TIMEOUT_MS`` bounds it (10 s by default).
3. ``wifi_manager_deinit()`` follows straight away, so the radio is off before the panel wakes.
   This stops the modem's DTIM beacon wake-ups, which steal QSPI DMA completions on the S3.

The outcome decides the first screen:

- **NTP succeeded.** ``main.cpp`` calls ``action_boot_clock_fresh`` before the boot wake.
  ``action_wake_screen`` consumes that flag and goes straight to the home screen.
  No second sync runs, and the WiFi screen never appears.
- **No credentials, no connection or no NTP fix.** ``action_wake_screen`` calls ``action_start_wifi_sync`` (``actions.c``).
  It loads the transient WiFi screen and starts the background sync task.
  The screen shows the moon but no time, because the clock may be wrong until the sync lands (``create_screen_wifi`` in ``screens.c`` hides the ``wifi_clock`` container).
  The task retries the connection (up to ~8 s) and NTP (up to 10 s).
  On a new board the missing file fails the retry at once.

``ui_tick_timer_cb`` drops the WiFi screen to the home screen on either outcome, so a failure cannot strand the device there.
The sync task itself is ``wifi-sync.d2`` on :doc:`the WiFi screen <../ui/wifi>` page.

.. figure:: ../_graphs/bringup-boot-sync.svg
   :alt: First boot: the boot sync runs before the panel; a successful NTP fix goes straight to the home screen, and a failure shows the transient WiFi screen until the UI tick hands off to the home screen.
   :align: center

   Read top to bottom. The boot sync splits into the success branch and the failure branch (amber). The success branch is flagged by ``action_boot_clock_fresh``. The failure branch runs ``action_start_wifi_sync``: the WiFi screen, with its time hidden, hosts the ~8 s connect plus 10 s NTP handshake. ``ui_tick_timer_cb`` claims the sync task's done flag and hands off to the home screen.

Provisioning starts with a tap.
The home and the transient WiFi screen share one root touch handler (``screens.c``).
A wake tap never opens the hub; only a second, deliberate tap does.
The hub ring's ``GLYPH_WIFI`` entry opens the settings WiFi screen.
The entry carries that screen as its ``user_data``, in the same table that the tap ladder walks breadth-first.
That screen arms the panel hold first and then starts the scan with ``wifi_scan_begin()`` (``screens.c``, ``wifi.c``).
Until the rows arrive, the roller shows a centred "SCANNING" or "NO APS FOUND" placeholder.
Tapping a network row opens the round wheel keyboard with the SSID filled in.
The keyboard starts on letters and has four registers.
The check mark refuses an empty password.
Otherwise ``wifi_credentials_write`` writes both lines to ``/spiffs/wifi_credentials.txt`` (``wifi.c``), and the same handshake runs again.
The next boot's sync then finds the file, and the board lands on the home screen with its moon.
That file is gitignored and must not be committed.
``idf.py flash`` rewrites the partition from ``spiffs/``, so the image carries only the tracked example file.

.. figure:: ../_graphs/bringup-provisioning.svg
   :alt: The provisioning chain: a tap opens the hub, the WiFi ring entry starts the scan when its screen opens, a network row opens the prefilled wheel keyboard, and the check mark writes both credential lines and re-runs the handshake.
   :align: center

   Read top to bottom: each blue box is one user action and what the firmware does with it. The dashed side branch is the credential file's rule: it is gitignored, and ``idf.py flash`` rewrites the partition from ``spiffs/``.

Where the Moon maps come from
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The ``moon_assets`` partition holds two pre-baked maps per board: the
brightness map (albedo, equirectangular) and the relief height map
(DEM). The S3 gets an 864 × 432 albedo and a 2048 × 1024 DEM, which fit
its 2560 K partition. The P4 gets a 2048 × 1024 pair in its 5120 K
partition (:doc:`the partition tables <partitions>`).

The NASA source data ships with the repository:

- the CGI Moon Kit from SVS 4720 (``moon-kit/``). It holds the
  4096 × 2048 16-bit LROC albedo, read as 16-bit with tifffile and
  carrying a 180° longitude offset, and the LOLA relief DEM;
- the 36 SVS 5415 reference frames used by the image gate and the
  quarter figures (``moon_phases_2025/``);
- ``mooninfo_2025.json``, the 8760-hour table of Moon data, as plain
  JSON.

The image files are stored with Git LFS. All of it is public domain and
pinned by sha256 and size. The data is static (the archive digest has
not changed from 2020 to 2026), so a fresh clone needs no download from
NASA. Only the *derived* files are gitignored and rebuilt: the
``out/<target>/`` bakes, the ``final_400x400/`` answer-key crops,
``tone_lut.bin`` and the ``.venv``.

``get_assets.py`` (stdlib only) does the whole job and is safe to run
again: it checks what already exists and builds only what is missing.
In order, it:

1. creates the local ``.venv`` (with ``uv`` if present, otherwise
   ``venv`` and pip) from the tracked ``requirements.txt``;
2. checks the committed sources against their **sha256 and size pins**.
   A file that fails is downloaded again from the primary source. SVS
   retired its ``/vis/`` tree on 2026-11-26, so the fallback is the
   Internet Archive copy. A file that has moved is refused, not baked;
3. regenerates ``tone_lut.bin`` from the table in ``moon/constants.py``;
4. bakes each target's blob, its manifest and the tracked generated
   header (``components/moon/generated/<target>/``) into
   ``out/<target>/``;
5. with ``--refs``, crops the committed SVS 5415 frames into
   ``final_400x400/`` for the image gate and the NASA figures in these
   docs.

``mooninfo`` is already committed; the dialamoon download behind it is
only needed to acquire fresh data. Every URL and pin is listed in
``assets/images/moon/README.md``.

The texture width is the Kconfig option ``MOON_ALBEDO_W``. The height is
half the width, and the value must be even. Its default is the largest
size each board's flash and PSRAM allow: 864 on the S3 and 2048 on the
P4. The first-match-wins line ``default 2048 if BOARD_P4`` in
:csrc:`components/moon/Kconfig` sets the P4 value.

The knob (:doc:`its page <../devices/knob>`) has no Kconfig mirror. Its
sizes are albedo 864 and the relief DEM halved to 1024 × 512 to fit its
PSRAM. They live only in the pipeline's ``TARGETS["knob"]`` row. The
pipeline writes that row into the knob's generated header, and the
knob's CMake guard checks it against the knob's own partition table.

Rebake only after you change the pipeline or ``MOON_ALBEDO_W``. The
sources stay cached under ``moon-kit/``, so this needs no network. The
root ``CMakeLists`` stops the configure step (``FATAL_ERROR``) if the
width, the manifest and the partition do not match:

.. code-block:: bash

   cd assets/images/moon && .venv/bin/python -m moon.assets --target s3 p4 knob

Then run the image gate for all three board textures. It compares the
result with NASA's reference renders. Each target has its own simulator
build (``build/``, ``build-p4/``, ``build-knob/``), each configured with
``-DMOON_ASSETS_TARGET=<t>``:

.. code-block:: bash

   python3 assets/images/moon/get_assets.py --refs    # the reference crops, once
   verify/.venv/bin/python verify/check_gate.py --target s3
   verify/.venv/bin/python verify/check_gate.py --target p4
   verify/.venv/bin/python verify/check_gate.py --target knob

The whole asset branch (sources, per-board blobs, the three
configure-time checks, the missing-blob warning and the gate) is drawn
in the pipeline figure under :ref:`the flash-data partitions
<flash-data-partitions>`.

The Kconfig conventions
-----------------------

The project's Kconfig rules are among CLAUDE.md's hard invariants.
A specific bug stands behind each one.

1. **A Kconfig n leaves the macro undefined.**
   ``CONFIG_FOO=n`` does not define ``CONFIG_FOO`` at all.
   The rule prevents a ``#define CONFIG_FOO 0`` fallback that redefines the macro when it is set.
   All runtime values go through ``#ifndef``-seeded getters:

   .. code-block:: c

      static int foo_get(void)
      {
          #ifndef CONFIG_FOO
          static const int v = FOO_DEFAULT;
          #else
          static const int v = CONFIG_FOO;
          #endif
          return v;
      }

   Do not redefine a Kconfig macro with ``#define``.
   The settings store is the main user of the pattern (:doc:`the clock and sleep machine <../implementation/clock-sleep>`).
   Every runtime-tunable value there is an ``#ifndef``-seeded getter: the idle timeout, the sleep countdowns, the animation flags.

2. **Do not clang-format a Kconfig file.**
   The pre-commit hook runs clang-format on C/H only, and the hook's own filter keeps it safe.
   A manual ``clang-format Kconfig`` mangles the file, because the ``menuconfig`` syntax is not C.
   Do not run clang-format on extensionless files.

   The pre-commit framework is installed at the commit-msg stage (``pre-commit install -t commit-msg``).
   Its file-format hooks see no files there and skip.
   Two local commit-msg hooks check the message itself.

   The first, ``.githooks/cz-commit-msg`` (``stages: [commit-msg]``), runs the commitizen checker (``cz check --commit-msg-file $1 -l 100``).
   Every message must match the ``cz_conventional_commits`` schema:

   - a ``type`` with an optional ``(scope)`` and a colon;
   - a subject of ≤100 characters;
   - a blank line before any body.

   The whole history follows this style, and ``git-cz`` / ``cz commit`` give the matching interactive prompt.
   The limit is passed with ``-l``, because this commitizen version ignores the ``message_length_limit`` config key without the flag.

   The second, ``.githooks/commit-msg``, rejects any commit message that carries a co-authorship attribution line (case-insensitive, in any position).
   The history carries no such trailers, and new commits must stay the same.
   A hook at the pre-commit stage cannot see the message.
   Installing the pre-commit stage (clang-format and the other hooks on staged files) is a separate, deliberate decision.

3. **Board-conditional code gates on the board, not the target.**
   It uses ``CONFIG_BOARD_P4`` / ``CONFIG_BOARD_S3`` from the board-select Kconfig in ``components/board/Kconfig.projbuild``, not ``CONFIG_IDF_TARGET``.
   The board is the app's concept; the target is the build's.
   The mismatch guard (above) makes the two agree at build time.
   So the app can gate on the board and never see a split between target and board.
   The P4's moon-geometry choices are the main consumers (:doc:`the P4 port <../implementation/p4-port>`): ``MOON_PX`` 400/650, ``MOON_R`` 200/325, and the 25/130-row display strip pitch.

4. **The vendor tree is gitignored.**
   The component manager owns ``managed_components/``.
   The app depends only on its public API, never on modified vendor files.
   A fix that needs a vendor change goes to the vendor or into a local wrapper, not into a vendored edit.
   ``dependencies.lock`` is the only tracked record of the vendor versions.
   For this reason, the vendored-BSP fixes in the project's history live in tracked local BSP wrappers and shims, not in ``managed_components/``.
   They are ``buffer_height`` 50→25 and the 8-row ``max_transfer_sz`` chunk of 7,456 B.

The component layout
--------------------

.. list-table::
   :header-rows: 1
   :widths: 24 44 32

   * - Component
     - Responsibility
     - Key files
   * - ``main``
     - the boot sequence (assets, clock, WiFi, UI)
     - ``main.cpp``
   * - ``moon``
     - the portable core + the board display pipeline
     - ``core/`` (portable), ``moon_ui.c`` (the pipeline)
   * - ``clock``
     - the RTC (PCF85063A), the SNTP sync, the alarm scheduler,
       the settings store, the timezone table
     - ``clock.c``, ``clock_alarm_scheduler.c``,
       ``settings_store.c``, ``clock_tz.c``
   * - ``wifi``
     - the WiFi manager (STA + scan) + the credentials store
     - ``wifi.c`` (one API on both clocks; on the P4 the remote C6
       radio is initialized once and then only stopped and started)
   * - ``ui``
     - the LVGL screens, the fonts, the settings hub, the wheel
     - ``screens.c``, ``moon_ui.c``, ``ui_px.h``, ``Kconfig``
   * - ``board``
     - the board shim (the display init, the touch, the IMU, the
       RTC-i2c mux) + the board-select Kconfig
     - ``board_display.c``, ``Kconfig.projbuild``

Dependencies point strictly downward: main → ui/clock/wifi → board → BSP.
The portable core sits at the bottom with no upward edges.
That is why the host simulator can link it and the gate can run it (:doc:`the architecture <../implementation/architecture>` and :doc:`the image gate <../verification/image-gate>`).

The knob's build compiles the same ``moon``, ``clock``, ``wifi`` and ``ui`` components from the same ``components/`` tree.
The knob is an esp32s3 target of this project, not a second ``components/`` tree.
It adds its own knob-only components (:doc:`the Knob board <../devices/knob>`):

- ``knob_board``: the SH8601 panel, the touch and the dial encoder;
- ``knob_ui``: the dial, the battery widget and the render seam (``knob_moon_render.c``);
- ``battery``: the gauge;
- ``power``: the wake and sleep ladder.

The ``battery`` and ``power`` components carry device-neutral names but register sources only on ``KNOB_BOARD``.

Where the shared requirements name something board-specific, the shared components answer the knob with their own ``KNOB_BOARD`` row:

- ``board`` dispatches to the ``knob_board`` component (SH8601, touch and dial);
- ``imu`` compiles its absent-IMU stub;
- the knob declares the real ``esp_codec_dev`` managed dependency, under a ``target == "esp32s3"`` rule in ``knob_board``'s manifest.
  The clock locks stay clean through their ``EXCLUDE_COMPONENTS knob_board``.

The knob branch keys on ``KNOB_BOARD``, promoted into the early pass.
Only ``SRCS``/``INCLUDES`` branch on it, because the component manager's early requirements pass sees neither project variables nor ``CONFIG_`` symbols.

The seam, in pictures
---------------------

The sections above describe the machine in prose: one project, three boards, two CMake passes, literal requirements.
This section draws it as a sealed overview plus four detail sketches.
Every quoted line was read out of ``CMakeLists.txt`` and the shared components' ``CMakeLists`` when the sketches were drawn.

The overview shows one project building three boards.
The blue edge from the knob build is the seam itself.
It is the same ``components/`` tree compiled with the knob-gated pieces added: the knob-only components and the board/imu knob rows.
It is not a second tree.
The two-pass band is the reason for every rule the detail sketches carry.

.. figure:: ../_graphs/build-seam.svg
   :alt: The build seam: one project building three boards. The knob build, an esp32s3 target selected by -D KNOB_BOARD=ON, compiles the four shared components alongside its own components and the board/imu knob rows. Its KNOB_BOARD branches stay in SRCS, because the early requirements pass sees neither project variables nor CONFIG_ symbols.
   :align: center

   Each box is sealed; the four detail sketches below open them. The blue edge is the knob build compiling the shared tree, and amber marks the passes and guards.

The first detail opens the three builds.

- The P4 is a sibling target (``-D IDF_TARGET=esp32p4 -B build/p4``).
  Its target block's ``EXCLUDE_COMPONENTS`` keeps two components "out of the P4 build AND of the component manager's local-manifest list": the vendored S3 BSP and the ``knob_board`` component (manifest targets: ``[esp32s3]``).
  It pins ``DEPENDENCIES_LOCK dependencies.lock.p4`` before ``project()`` ("which runs the component manager").
  The tracked root ``dependencies.lock`` stays the S3's.
- The S3 clock block excludes ``knob_board``, so its knob-only managed dependencies never enter the S3 lock.
- The knob is a third build of the same tree on the esp32s3 target (``-D KNOB_BOARD=ON -B build/knob``, inside the repo).
  Its block excludes the vendored S3 BSP and pins ``DEPENDENCIES_LOCK dependencies.lock.knob``.
  It promotes ``KNOB_BOARD`` into the component manager's early requirements pass via ``idf_build_set_property``.
  The reason, in the source comment: "a plain ``-D`` cache variable does NOT [reach that pass]".

.. figure:: ../_graphs/build-seam-projects.svg
   :alt: One project, three builds opened. The P4 target excludes the vendored S3 BSP and the knob_board component and pins its own lock before project(). The S3 clock excludes knob_board. The knob build promotes its KNOB_BOARD flag into the early pass before project(), because the component manager runs there, before Kconfig.
   :align: center

   Each column is one build, read top to bottom to the component manager that all three feed. Amber marks the steps that must run before ``project()``.

The second detail opens the two CMake passes.
The early pass (``cmake -P component_get_requirements.cmake``) evaluates every component ``CMakeLists`` with neither project variables nor ``CONFIG_`` symbols.
So ``REQUIRES``/``PRIV_REQUIRES`` are spelled out unconditionally on purpose, and every name must resolve in all three board builds (the ``ui`` comment).
That pass cannot see an ``if()`` hiding a missing component.
So the knob answers ``ui``'s ``esp_codec_dev`` requirement with a real managed dependency.
``knob_board``'s manifest declares it under a ``target == "esp32s3"`` rule.
A ``$CONFIG{…}`` rule could not resolve there, because that step runs before kconfig.
The root CMakeLists promotes the knob branch key ``KNOB_BOARD`` into this pass.

The ``KNOB_BOARD`` branches live in the target pass, and only in ``SRCS``/``INCLUDES``.
The ``ui`` comment gives the reason: ``CONFIG_BOARD_P4`` "reads false in that pass (harmless: SRCS are only consumed by the second, target-owning pass)".
The branches drop four ui translation units (``alarm_audio.c``, ``demo.c``, ``moon_ui.c``, ``moon_tfcache.c``) and flip to ``fonts_knob``.
The three font tiers are fonts/ 96-48-32, fonts_p4/ 148-74-50 and fonts_knob/ 74-37-25.
They share identical ``lv_font_t`` symbol names, "so fonts.h and every consumer are unchanged".

.. figure:: ../_graphs/build-seam-passes.svg
   :alt: The two CMake passes opened. The early requirements pass sees neither project variables nor CONFIG_ symbols and forces literal REQUIRES. The target pass holds the KNOB_BOARD branches: the four dropped ui translation units and the fonts_knob flip.
   :align: center

   Read top to bottom: the early pass first, then the target pass. Amber marks the rule each pass forces, and blue the knob branch inside the target pass.

The third detail shows who names what.
``clock`` REQUIRES board, and ``ui`` REQUIRES imu, board and ``esp_codec_dev``, unconditionally.
So every name must resolve in every board build.
``moon`` and ``wifi`` name neither board nor imu, because the portable core sits below the board.
The knob answers with its own rows in the shared components, not with a second tree:

- ``board``: the ``KNOB_BOARD`` branch of ``components/board`` dispatches to the ``knob_board`` component (SH8601 display, touch and dial).
  It also adds the ``knob_include`` directory.
  The shared ``choice BOARD`` carries the ``BOARD_KNOB`` row, with ``BOARD_S3`` as its default.
  ``BOARD_S3`` and ``BOARD_P4`` stay selectable but unused on the knob, so the shared Kconfig's ``if BOARD_P4`` clauses still parse.
- ``imu``: ``imu_stub.c`` on ``KNOB_BOARD``, a fixed upright with no chip.
  The clocks compile the QMI8658 driver (``imu_qmi8658.c``).
- ``esp_codec_dev``: a real managed dependency declared in ``knob_board``'s manifest under a ``target == "esp32s3"`` rule.
  The component manager's ``prepare_dependencies`` step runs before kconfig, so a ``$CONFIG{…}`` rule could not resolve on a fresh knob build.
  The clock locks stay clean through their ``EXCLUDE_COMPONENTS knob_board``.
  The knob has no codec, so it never links the dependency's objects.

.. figure:: ../_graphs/build-seam-shims.svg
   :alt: The knob's rows opened: the shared board component dispatching to knob_board, the shared imu component compiling its absent-IMU stub, and the real esp_codec_dev managed dependency in knob_board's manifest.
   :align: center

   The top box is the reason: one shared tree, so the shared ``REQUIRES`` names resolve to the knob's rows, not to same-named shims. Each box below it is one required name and the knob row that answers it. The ``esp_codec_dev`` row sits under a ``target == "esp32s3"`` rule and stays out of the clock locks through their ``EXCLUDE_COMPONENTS knob_board``.

The last detail opens the guards.
One guard block in the root ``CMakeLists`` runs for all three boards.
It holds the ``FATAL_ERROR`` trio: even width, manifest width and partition fit.
The source comment gives the reason: "All three mismatches have historically surfaced as obscure build/boot failures … so they are FATAL_ERRORs here".
The fit message names the KiB, "they need >= X K".
A missing blob is only a warning for every board, and the app boots without the moon.
The knob runs the same block on its esp32s3 target, with one difference: the manifest-width cross-check is skipped.
The knob has no ``MOON_ALBEDO_W`` Kconfig mirror, and its code reads the width from the generated header and the manifest.

``CONFIG_`` symbols come from the ``sdkconfig.defaults`` files.
``sdkconfig.defaults.esp32p4`` and ``sdkconfig.defaults.knob`` pin their board row and partition CSV.
The knob's file is passed explicitly via ``-D SDKCONFIG_DEFAULTS``.
The root's target/board mismatch guard and the knob-flag guard are the referees.

.. figure:: ../_graphs/build-seam-guards.svg
   :alt: The configure guards opened: one FATAL_ERROR trio in the root CMakeLists run by all three boards (even width, manifest width, partition fit), the missing blob as a warning only, the knob running the same block with only the width check skipped, and the sdkconfig.defaults files as the source of CONFIG_ symbols.
   :align: center

   The guard block fans out to the three checks, read in order; the dashed boxes are the missing-blob warning, the knob's skip and the Kconfig source.

The seam's runtime side is :doc:`the knob display implementation <../implementation/knob-display>`.
It covers ``knob_moon_render.c`` implementing ``moon_ui.h``, the reentrant mutex and the deep-sleep ladder.
The blob that the fit guard prices is the asset-pipeline figure in *"The flash-data partitions"* above.
:ref:`The storage ladder <storage-ladder-perf>` counts it in bytes.

Three ledgers count the seam.

- :ref:`The build census <census-ladder-perf>` counts it in parts.
  It shows how many parts each image is assembled from: the shared four under every bar, and the registry set each lock resolves.
  It sets what the knob side drops against what answers its three board-side names.
  The knob drops the four ``UI_BOARD_SRCS`` translation units (5,178 lines).
  The ``knob_board`` dispatch, the ``imu_stub`` and the real ``esp_codec_dev`` managed dependency answer the names.
  It also shows which four ``REQUIRES`` literals make the early pass necessary at all.
- :ref:`The configuration ladder <config-ladder-perf>` counts it in choices.
  The three menus define 69/57/85 menuconfig entries, and 29 inherited options stay silent in the knob build.
  It also lists the dead letters and the guards that only act at configure time.
  It ends with the seven keys of ``settings.txt``.
- :ref:`The sharing ladder <sharing-ladder-perf>` transposes the table: how many of the twelve link images compile each source.
  The 17 portable-core TUs alone reach 12/12, and the 412-TU vendored LVGL stops at 6.
  The three screenshot rigs cost 1,236 vendored compiles that the gate and the bench never pay.
  The four dropped ``UI_BOARD_SRCS`` sit at 2, and the knob's fifteen own files at exactly 1 each.
  Its parser fails if the three core source lists ever disagree name for name.

The host-side tooling
---------------------

The non-IDF build lives in ``verify/`` (CMake, the same core).
The tools run in two Python venvs, bootstrapped from the tracked pin files.
``docs/.venv`` comes from ``docs/requirements.txt``.
``verify/.venv`` (for the gate and the NASA legs) comes from the moon pipeline's ``assets/images/moon/requirements.txt``::

   python3 -m venv docs/.venv && docs/.venv/bin/pip install -r docs/requirements.txt
   uv venv verify/.venv && uv pip install --python verify/.venv/bin/python \
       -r assets/images/moon/requirements.txt

.. code-block:: bash
   :caption: The host tools (all in the project venv where Python is involved)

   cd verify && cmake -B build -S . && cmake --build build -j
   # build/moon_sim     the C-sim (the gate's C frames; --neutral for the
   #                    gate's physics config)
   # build/moon_bench   the performance bench (:doc:`performance <../verification/performance>`)
   python3 assets/images/moon/get_assets.py --refs   # the image-gate refs
   #  (crops the committed SVS 5415 frames — the kit TIFs + frames +
   #  mooninfo_2025.json ship with the repo, LFS-pinned, no NASA fetch;
   #  runs the bake too — --target narrows it)
   python3 assets/images/moon/get_assets.py --fonts  # the four foundry faces
   #  (assets/fonts/: Montserrat Regular/Bold from the designer's repo at a
   #  pinned commit + Font Awesome 7 Free from the 7.3.1 release zip — all
   #  sha256-pinned; gen_perf_glyphs.py refuses to run without them)
   verify/.venv/bin/python verify/check_gate.py --target s3    # the image
   verify/.venv/bin/python verify/check_gate.py --target p4    # gate — all
   verify/.venv/bin/python verify/check_gate.py --target knob  # three boards
   # (the gate exits 2 on a stale sim binary built against the other
   #  target's texture — the --target must match the build it checks)
   app/build.sh run                          # the UI simulator
   # (renders the real screens to PNG; --wheel for the keyboard,
   #  --dial <screen> for the knob's dial-cursor shot, --tour for
   #  the S3 promo film's frames (out/tour_*.png, 15 fps — moon
   #  screens first, the settings ring walk last; gen_media.py
   #  composites every frame into the round product case),
   #  --panel 466/720/360 for the three family panels)
   docs/.venv/bin/sphinx-build -b media docs docs/_build/media
   # (THE media builder — regenerates the site's ENTIRE binary media set:
   #  the scripted figures (every docs/tools/gen_*.py + the node
   #  isomorphic pipeline gen_figures.js -> assemble_figures.py and
   #  gen_bake_intermediates.js -> gen_bake_strip.py), all three boards'
   #  app screenshots + the --wheel/--dial/--tour captures, the annotated
   #  callouts (enclose.py over docs/ui/labels/*.json), the device
   #  composites; MEDIA_VIDEOS=1 adds the films (fade.mp4 + the
   #  promo tour, docs/gen_media.py) and
   #  MEDIA_NASA=1 the NASA answer-key art (a gate run + nasa_figs.py +
   #  gen_nasa_quarters.py — needs the gitignored final_400x400 key).
   #  The media is gitignored BUILD OUTPUT — the generators are the
   #  sources of truth, never the pixels — so -b html's 0-warning gate
   #  presumes a media run on the tree. The vendor-leg figures
   #  (perf_bus, perf_silicon) parse managed_components/, which holds
   #  the LAST-resolved target's set — reconfigure the P4 build for the
   #  gt911 leg. The glyph census (gen_perf_glyphs.py) needs the four
   #  foundry faces under assets/fonts/ — one-time
   #  ``get_assets.py --fonts``.)
   python3 docs/gen_media.py                            # the docs films
   # (fade.mp4 + the promo tour film, from the S3 466 out/ set)
   docs/.venv/bin/sphinx-build -b html docs docs/_build/html
   # (the site build — 0 warnings is the gate, the standing rule; the
   #  moonmedia staleness check warns when any generated media is
   #  missing or older than its render inputs)
   make -C docs serve                             # browse it over http
   # (one origin, so furo's theme toggle survives navigation — under
   #  file:// Firefox partitions storage per document, see the section
   #  below)

The ``app`` is the one host tool that runs the device's UI code, not only the core.
It links the real ``screens.c`` / ``moon_ui.c`` against an LVGL build and re-drives the indev with simulated timestamps.
That is how the wheel's long-press state machine (:doc:`the round keyboard <../keyboard>`) and every screen's layout are verified without the panel.

The live X11 app (experimental)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``build.sh live`` builds the same compile set as a windowed application instead of a snapshot tool: ``live.c`` takes ``main.c``'s place, the link adds ``-lX11``, and the binary lands in ``build/moon-clock-live`` — the snapshot binary (the media pipeline's input) is never clobbered, and the object cache is shared between the two modes.
The app drives the device's own tick path from the system clock: ``action_clock_widget_label`` (the HH:MM var), ``set_var_clock_seconds`` (the arc), ``tick_user_widget_clock`` via ``OBJECTS_CLOCK_WIDGET_SLOT`` (the real odometer roll — never a hand-pinned index) and ``ui_tick``, once a second.
Input is the X core pointer — a libinput touchscreen's taps arrive as ButtonPress/Motion/ButtonRelease — through one LVGL pointer indev read with the ``--wheel`` manual-``lv_indev_read`` pattern and the real monotonic stamp, so a long press ages like the device's.
Presentation is LVGL's FULL-render front buffer converted to the visual's packing (bilinearly scaled when the window outgrows the panel, ``--fill``/``--scale``) and ``XPutImage``'d on every flush: one whole panel per rendered frame, the host shape of the atomic-frame rule.
The moon bakes once at the boot epoch (``MOON_CLOCK_EPOCH`` in ``stubs.c``; the snapshots keep their pinned epoch, and ``MOON_CLOCK_QUIET`` silences the per-second stub log).
The app also tracks the host's real wifi connection: a ten-second probe seam (``MOON_CLOCK_WIFI_CMD`` overrides the probe for the bench) feeds ``wifi_manager_is_connected()`` — the wifi screen's indicator — and leads the real SSID through the settings list, logging every transition; on the live port the scan list is the box's real one (``sudo -n wpa_cli scan_results`` under the bench's passwordless sudo — the canned five stay snapshot-only, and a scan that cannot run shows the NO APS FOUND placeholder rather than dummies).
The glass re-bakes the moon on every hour boundary (``moon_ui_bake_now`` into the stubs' bake leg — the host shape of the device's TF hour cache), the sky page's BODY roller re-bakes on its commit through the same leg at the boot epoch (``moon_ui_set_body`` — the host shape of the device's commit-on-show body switch, so MOON ↔ MARS is a live choice on the glass and not a restart-time one), and with ``MOON_CLOCK_SETTINGS_FILE`` set by the session the settings setters persist across restarts; the seams are env-gated where they could touch a capture, so the snapshots stay byte-identical.
The clock's timezone follows the box's own default zone: ``live.c`` resolves it at every startup (``$TZ``, then the ``/etc/localtime`` symlink) and applies it over anything a previous session persisted — an in-table zone through the settings store (the device's curated ``clock_tz`` POSIX rule + the observer city the moon viewport tilts with), an out-of-table zone (``Etc/UTC``, a raw POSIX string) through a raw seam in the stubs' bake leg (the correct time, the north-up viewport); ``--tz`` / ``MOON_CLOCK_TZ`` overrides it, and the on-glass timezone picker is a per-sitting choice on the Linux app.
The idle ladder runs on the port too (:doc:`the sleep machine <../implementation/clock-sleep>`): the device's ``clock_idle.c`` compiles verbatim and ``app/idle_host.c`` supplies the host legs — idle timeout → the light-sleep screen, the stored countdown (a software deadline for the device's RTC alarm) → the deep-sleep screen plus ``xset dpms force off``, touch wake.

Its kiosk deployment lives under ``app/`` — the runbook is that directory.s ``README.md`` (the kiosk session + the getty autologin).
``session.sh`` is the whole session (anti-blank ``xset`` + openbox + the app, nothing else), started by ``startx`` from the tty1 login: getty@tty1 autologs the kiosk user (``linux/getty-tty1-autologin.conf``) and the shell profile starts the session — the pattern that makes a USER X server work on Ubuntu, because a bare ``xinit`` unit dies with ``parse_vt_settings: Cannot open /dev/tty0`` (``/dev/tty0`` is 0620 root:tty) while ``startx`` inside a real login session passes Xorg ``vt1 -keeptty`` + an xauth cookie.
The bench target is a private-network box: a 12.1" 800x600 IRTOUCH panel whose EDID the kernel mislabels but X reads fine; the box's Wi-Fi (its only uplink) and Docker containers are untouched by the install.
The alarm audio is ported too: ``audio_host.c`` mirrors the device's four-loop synthesis into a WAV and plays it through the first non-USB ALSA card (the bench's analog out), the ring firing on the stub's stored rule minute and the pomodoro's ``*/N`` interval grid firing on the same path, a tap on the glass dismissing; the snapshots never set the live flag and stay silent.
Known gaps — no real WiFi/NTP, no sleep machine — are listed in the README.

The app <-> firmware sync contract
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The native app must not drift from the firmware it reimplements, and hand-kept mirrors proved fragile (the app silently played silence for an alarm loop the device had gained; the home alarm line shipped a canned time while the device computed). The pure logic therefore lives in SHARED sources both builds compile, and ``verify/check_sync.py`` fails the tree when the sharing stops being real:

.. list-table:: The shared units
   :header-rows: 1

   * - Shared source
     - Device side
     - App side
   * - ``components/ui/alarm_audio_loops.c`` — the baked loop synthesis + the sound-name table
     - ``alarm_audio.c`` streams the loops through the I2S codec
     - ``audio_host.c`` fills the same array and mirrors it into a WAV for a player
   * - ``components/clock/clock_alarm_display.c`` — the alarm line's label/prefix rules + both next-fire models (pomodoro grid, masked-weekday search)
     - ``actions.c``'s ``refresh_alarm_display`` formats the scheduler's next fire through it
     - ``stubs.c``'s ``action_update_alarm_display`` feeds it the same two models
   * - ``components/clock/clock_tz.c`` — the curated zone table + apply
     - the clock component itself
     - compiled verbatim (the app's zone seam rides its POSIX strings)

The gate checks three families: every shared source appears in BOTH compile lists (the device component's ``CMakeLists.txt`` and ``app/build.sh``); ``app/`` no longer re-declares a shared table or synthesis literal (the single-source guard); and the shared entry points are still declared/defined/called on both sides (a rename fails here, not at one side's link). Run it with the other gates: ``verify/.venv/bin/python verify/check_sync.py``.

The reader's theme under ``file://``
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Opened straight from the filesystem, the site loses the reader's theme between pages in Firefox.
``docs/_static/theme_sync.js`` fixes that.
The site uses furo.
The reader's Light/Dark/Auto pick lives in ``localStorage``, and furo's reader at the top of the body re-reads it on every page.
Over http all pages share one origin, and that works.

Firefox's stock default (``privacy.file_unique_origin``) gives every ``file://`` document its own storage partition.
So a page under ``docs/_build/html/…html`` starts each navigation back at ``auto`` and follows the OS.
The reported symptom: "some pages auto-switch to bright, the same the other way around".
Headless automation profiles flip that preference, so the loss looks unreproducible under a test driver.

``theme_sync.js`` carries the choice in the URL as ``?m=`` and stamps it onto every in-site link the reader follows.
It seeds the choice back into ``localStorage`` before furo's reader runs.
It also re-stamps the address bar when the toggle is clicked, so the storage partition cannot lose the state.

The script is injected in the head through an ``extrahead`` override in ``docs/_templates/page.html``.
furo's page.html extends base.html directly, and every other furo template extends page.html.
Its layout.html is a decoy.
furo renders every ``html_js_files`` entry at the end of the body, which is too late for the seed.

A reader who prefers to skip the mechanism can browse through ``make -C docs serve``.
That serves one http origin at ``127.0.0.1:8123`` (``DOCS_PORT=`` moves it), with storage shared as designed.
The script then only re-affirms what the storage already knows.

The same ``extrahead`` hook renders the search metadata the ``seometa``
extension puts in the page context (``docs/extensions/seometa.py``).
Every page gets a ``<meta name="description">`` from its first body
paragraph, Open Graph tags (the image is the committed hero photo, so a
shared link renders with the clock's home screen), and a self-referencing
canonical pointing at the GitHub Pages URL.
The homepage also gets a JSON-LD block (``WebSite`` plus an ``FAQPage``
whose three questions the site already answers: does the clock need the
internet, which boards it runs on, and how accurate the moon picture is).
Once per build the extension writes four static files into the output
directory: ``sitemap.xml`` (every generated page except the developer tools
under ``_static/``), ``robots.txt`` (allow crawling, disallow
``/_static/``, point at the sitemap), ``favicon.ico`` (a 48 × 48 centre
crop of the hero photo) and ``404.html`` (the GitHub Pages custom 404,
served with a real 404 status and ``noindex``).
They land with the Pages deploy because the workflow uploads the output
directory itself, so no workflow step is needed.

GitHub Pages (the CI build + deploy)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``.github/workflows/docs.yml`` builds the site on every push to ``main`` and deploys it to GitHub Pages.
A fresh clone carries none of the gitignored media that the pages reference: the screenshots, the figures, the NASA art and the films.
So the CI build is the canonical media pipeline, not a shortcut.

The job runs ``sphinx-build -b media`` with both opt-in legs:

- ``MEDIA_NASA=1`` for the five ``.. figure::`` answer-key refs;
- ``MEDIA_VIDEOS=1`` for the two raw ``<video>`` embeds.

It then runs the ``-W`` html build, so a missing media file is a warning and a warning is a failure.

The job caches (``actions/cache``) the ESP-IDF toolchain (~1.5 GB) and the three device build trees.
The cache also holds the resolved vendor components, the two gitignored P4/knob dependency locks and the three live configs (``sdkconfig``, ``sdkconfig.p4``, ``sdkconfig.knob``), which the config, locks and writes figs read at the repo root.
The build-tree key is a content hash of the whole firmware input: ``main/``, ``components/``, the root ``CMakeLists.txt``, the ``sdkconfig`` defaults and the locks.
The knob's inputs are inside ``components/``, since it is the third build of the same tree.

A push that does not change the firmware restores the previous run's tree and skips the device builds entirely.
A canary step then asserts that the restored tree holds the three ``.bin`` files, the generated ``sdkconfig.h``, the three live configs and the vendor headers the figs parse.
Those headers are the CI union: the S3 co5300 and pcf85063a, the P4-only gt911 and the knob-only sh8601.
A failure there means the key's input globs need widening.
A firmware change rebuilds everything and saves the fresh tree for the next identical push.
A restored tree would not be a reliable incremental ninja build anyway, because runners are ephemeral and the fresh checkout resets source mtimes.

The perf figs parse the live build trees: ``build/config``, ``build/esp-idf/``, ``build/moon-phase.bin``, and the root and knob ``managed_components/``.
The root ``managed_components/`` holds only the set of the last-resolved target.
The component manager prunes it to its own lock on every re-resolve.
So the job runs the P4 and knob builds first and the S3 build last.
That leaves the S3 set, from which ``gen_perf_bus.py`` reads its panel driver (``co5300``).

The knob leg is a full ``idf.py build``, not only a reconfigure.
``gen_perf_storage.py`` measures the size of ``build/knob/moon-phase.bin`` alongside the two clock ``moon-phase.bin`` binaries.
A reconfigure alone leaves no binary.
``gen_perf_silicon.py`` needs a P4-only touch driver (``gt911``) that the S3 set lacks, and no single target's lock carries both.
So after the S3 build the job makes the union.
It stashes the ``gt911`` dir through a P4 reconfigure and copies it back over the S3 set.
The Media step runs no ``idf.py``, so the copied package survives to figure time.

The NASA legs need no network.
The ground truth ships with the repo: the kit TIFs and the 36 SVS 5415 gate/quarter frames via LFS, plus ``mooninfo_2025.json``.
So the job only crops the answer key with ``get_assets.py --refs``.
The committed copies re-verify against their sha256/size pins, and the Internet Archive fallback covers a ``--force``.

The perf figs also parse the live sources (``BOOT_CLOCK_WAIT_MS``, the Kconfig wait constants, the partition tables), so no second bake is needed.
The asset step's ``moon.assets`` bake of all three boards drives the gate and the per-board host sim.
So the job builds all three sims first (``verify/build``, ``verify/build-p4``, ``verify/build-knob``).
Each is configured with its board's ``MOON_ASSETS_TARGET``.

The repo needs one first-time setting: Pages → Source → **GitHub Actions**.
After that, each green ``main`` push republishes the site.
Every build also uploads the site as a browsable Actions artifact, with no branch involved.
The deploy job consumes the artifact the build job produces.

The standing rule (the doc)
---------------------------

The project's standing rule (CLAUDE.md) closes the loop on this page: after every change, update the documentation.
That covers changes to code, Kconfig, screens, timings, hardware facts, the test system and the build steps.
Fix the affected RST pages.
If screens, UI geometry or a figure changed, regenerate them with ``sphinx-build -b media``.
That run covers all three panels' screenshots, the annotated callouts and the figures.
Every embedded bitmap is a gitignored build output and is never committed.
The per-screen pages live in :doc:`the user interface <../ui/index>`.
Commit the doc change with the code change; the media itself is never committed.
A change that does not update the doc is a half-finished change.

The docs drift check
~~~~~~~~~~~~~~~~~~~~

``docs/tools/check_docs_drift.py`` automates the part of the standing rule that keeps the reference tables accurate.
Run it with the docs venv: ``docs/.venv/bin/python docs/tools/check_docs_drift.py``.
Exit 0 means green; exit 1 prints one ``DRIFT:`` line per disagreement.
The reference fragments have no generator.
They are kept in sync by hand, which is exactly the situation that drifts silently.
So the checker parses both sides and compares:

1. the ``kconfig-*.inc`` fragments against the live Kconfig sources.
   Every documented key must exist, and every documented default must be one of the source's first-match-wins ``default`` lines.
   The reverse coverage pass catches undocumented symbols;
2. ``moon-consts.inc`` against the generated ``moon_consts.h`` header plus the core's numeric ``#define``/``const`` homes;
3. the ``partitions-*.inc`` fragments against the three CSVs, where the decimal and the hex spelling must both agree with the CSV;
4. the :doc:`UI reachability matrix <../ui/index>` against the ``SCREEN_ID_*`` enum, the page files, and the screenshots each page embeds.
   Rows marked ✓ need their annotated figures, and rows marked — must not embed the panel they claim unreachable;
5. the ``binary.rst`` current-size rows against the binaries on disk;
6. every committed figure is embedded on at least one RST page.
   That covers ``docs/_graphs``, the C4 views (the ``docs/model/c4`` sources and their rendered ``docs/_graphs/c4`` SVGs) and ``docs/_static/figs``.
   A figure nobody includes is a file with a ``.d2`` extension, not documentation;
7. no RST markup inside a ``.. raw:: html`` block.
   The block ships its content verbatim, so a ``:doc:`` role or ``literal`` typed inside it would leak to the page;
8. the prose-pinned pipeline constants against their source homes.
   These are the backlit constant ``K`` and the soft-terminator width (``moon_bake.c``), the warm tint's R/B multipliers (``moon_render.c``), the tone LUT's bin-1 shadow floor (``moon_consts.h``) and the cheap ephemeris's max errors (``moon.h``).
   This is the fragment twin of check 2, for the numbers that six pages carry in prose: the :doc:`dark-side page <../science/darkside>`, the :doc:`art pass <../science/art-pass>`, the :doc:`geometry page <../science/geometry>`, the :doc:`image gate <../verification/image-gate>`, the :doc:`C API <c-api>` and the :doc:`glossary <../glossary>`.

The figure on :doc:`the binary-size page <../verification/binary>` closes the chain in the other direction.
It parses that same table (``docs/tools/gen_binary_figs.py``), so checker, page and figure can never disagree about the flash budget.

Check 9 of that same script enforces the :doc:`style guide's <../project/style-guide>` no-line-ref rule across every RST page and ``_graphs`` figure.
A ``:NNN`` or ``file.c:NNN`` is a drift hit unless it is a time, a CSS value, a USB id, a format spec or part of a URL.
Code is referenced by symbol, never by line number.

Check 10 enforces the page brief.
Every page that shows a reading-level strip must open with a ``.. brief:`` comment that has a *They already know* line, because the strip prints that line to the reader.
The ``moonlevel`` extension's ``level_of`` decides which pages show the strip.

The C API reference (Doxygen + Breathe)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The reference pages :doc:`api-core <api-core>` and :doc:`api-device <api-device>` render the firmware's C symbols from Doxygen, so the docs and the signatures cannot drift apart.
The pipeline is two tools and one XML tree:

1. ``doxygen`` (1.9.8) runs the repo-root ``Doxyfile``.
   It parses the moon core (``components/moon/include``, ``components/moon/core``) and the device headers (``moon_ui.h``, ``alarm_audio.h``, the ``clock/`` includes, ``wifi.h``, ``knob_ui.h``).
   It writes XML only (``GENERATE_XML=YES``, everything else off) to ``docs/_build/doxygen``, which is gitignored like the other ``_build`` output.
   Vendored (``erfa``) and generated (``ui_font_*.c``, ``components/moon/generated``) sources are excluded.
2. ``breathe`` (5.1.0, pinned in ``docs/requirements.txt``) reads that XML at source-read time.
   It renders the ``doxygen-symbols`` / ``doxygen-function`` directives in the two API pages.
   The project name ``MoonPhaseClock`` (``PROJECT_NAME`` in the ``Doxyfile``) must match ``breathe_default_project`` in ``docs/conf.py``.

The ``make -C docs doxygen`` target runs step 1, and the ``html`` and ``media`` targets depend on it.
So a ``make -C docs html`` always re-reads a fresh XML.
The CI docs job installs ``doxygen`` alongside ImageMagick and ffmpeg and runs the same step before the media and ``-W`` html builds.

The doc comments are the source of the rendered text.
Every function in scope carries a ``/**`` block in its header: the moon core's 25 exported functions and the device headers' surfaces.
A signature change is a comment change in the same commit.
That makes the API pages single-sourced: there is no hand-typed function table to re-edit.
The no-line-ref rule above keeps the rest of the site on the same footing.

Where to go next
----------------

- :doc:`The glossary <../glossary>`: the terms the text uses.
- :doc:`Sources and references <sources>`: where the facts come from.
- :doc:`The Knob board <../devices/knob>`: the third build in detail.
