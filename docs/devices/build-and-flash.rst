Build and flash any board
=========================

.. brief:
   Reader: a developer about to build and flash one of the three boards, or switching between them.
   They already know: the getting-started tutorial, a Linux shell, and what a build target and a serial port are.
   After this page they can: install the toolchain, tell which USB port is which board, build and flash each board, and say which defaults file sets which value.
   Page type: how-to, with the config merge as reference.

This page collects what the three boards share when you build:

- the ESP-IDF toolchain;
- how to tell which USB port is which board;
- the build and flash rules;
- how the default configuration is merged.

The :doc:`getting-started tutorial <../getting-started>` walks the same path once, for the S3 board.
Each board page has its exact commands.

How the boards differ for the firmware
--------------------------------------

The difference that matters most to the firmware is the time base.
The S3 carries a PCF85063A RTC behind a TCA9554 IO expander.
So the deep-sleep countdown and the alarm arm into the PCF's hardware registers.
The 4C has no RTC chip and no IO expander.
It keeps time with the 32 kHz crystal RTC timer and SNTP.
The countdown and the alarm run on a software ``esp_timer`` one-shot.
The knob also has no RTC chip.
It sleeps for real (``esp_deep_sleep_start``) and arms the wake on the SoC's RTC timer.

The S3 is the product's face.
The 4C is a full sibling port with the largest screen and the fastest chip.
The knob is the family's third board.
It is a third build of the same source tree, selected by ``-D KNOB_BOARD=ON``.
It compiles the clock's shared ``clock``, ``wifi``, ``moon`` and ``ui`` components behind its own board shim.
It adds the dial, the battery gauge and real deep sleep (:doc:`the Knob board <knob>`).
:doc:`What's on each board <../hardware/electronics>` compares the chips.

Install the toolchain
---------------------

All three builds use ESP-IDF 5.5.1, with the framework checkout at ``~/esp/esp-idf``.
You install it once:

1. Follow the ESP-IDF install guide for your platform to get the ``esp-idf`` repository and the matching toolchains.
   The ``idf_tools`` installer fetches the Xtensa and RISC-V compilers, OpenOCD and ``esptool`` for the pinned IDF version.
2. In every shell you build in, ``source`` the export script.
   It puts ``idf.py``, ``esptool.py`` and the toolchain on ``PATH``::

       source ~/esp/esp-idf/export.sh

3. Check the install: ``idf.py --version`` reports 5.5.1, and ``idf.py set-target esp32s3`` (or ``esp32p4``) configures without error.

If you build for the 4C, the first ``set-target esp32p4`` pulls more components.
They are the ESP-Hosted / ``esp_wifi_remote`` pair (the remote C6 over SDIO) and the two vendored BSPs.
The component manager fetches them from the ``idf_component.yml`` manifests.
The three ``int`` ``ESP_HOSTED_HOST_USB_*_MANIFEST`` guard keys (:doc:`board selection Kconfig <../reference/kconfig-board>`) keep the component manager's version solver from aborting while it does.
The P4 build uses its own build directory (``build/p4``) and its own dependency lock (``dependencies.lock.p4``).
So the two targets' different BSP and driver sets do not overwrite each other (:doc:`the build system <../reference/build-system>`).

Identify which port is which board
----------------------------------

Do not hard-code which port is which board.
The mapping changes with USB topology: which board is plugged in, the hub order, a re-plug.
The S3 and the P4 each present a serial adapter that the host claims as a ``/dev/ttyACM*`` node.
So does the knob's app MCU, if the Type-C plug sits in the S3 orientation.
If you flip the knob's plug, the receptacle switches to the board's second MCU, the U4WDH.
Its CH340-family bridge then shows up as ``/dev/ttyUSB*`` instead (:doc:`the Knob board <knob>`).

1. Plug in one board at a time and watch which node appears::

       lsusb                        # a QinHeng / Espressif serial adapter
       dmesg | tail                 # the ttyACM node just claimed

   The node that appears when you plug the board in, and disappears when you unplug it, is that board's port.
   Repeat for each board so you learn all of them.
2. Before you flash, confirm which chip sits on the port::

       esptool.py --port <port> chip_id

   ``ESP32-P4`` identifies the 4C.
   ``ESP32S3`` identifies the S3 board or the knob.
   Both are ESP32-S3 with 16 MB flash, so the chip report alone cannot tell them apart.
   Tell them apart by step 1 (which physical board you plugged in) and by label.
   The live partition table also decides it (``esptool.py --port <port> read_flash 0x8000 0xc00 pt.bin``).
   The knob's table has a 4 M ``factory``, a ``coredump`` row and ``storage`` at 0x410000.
   The S3's has a 2 M ``factory``, no ``coredump`` row and ``storage`` at 0x210000.
   On the knob, the plug orientation also decides the answer: the S3 side reports ``ESP32S3``, the U4WDH side ``ESP32-U4WDH``.
   (``esptool.py`` is on ``PATH`` after ``export.sh``.)
   Run this check against the port you are about to flash.
   It is the one check that catches a stale port guess.
3. Keep a scratch note of the mapping for this plug session.
   It does not survive a re-plug, so re-run step 2 if in doubt.

Build and flash
---------------

Before you start, you have sourced ``export.sh`` and identified the board's port.

The figure below is the chain every board goes through.
It starts with ``source ~/esp/esp-idf/export.sh`` and the asset bake.
``python3 assets/images/moon/get_assets.py`` re-verifies the committed NASA kit (LFS, sha256-pinned) and bakes.
The bake alone is ``cd assets/images/moon && .venv/bin/python -m moon.assets``.
Its outputs, the generated header and the board blob, are local and gitignored.
The size check compares the binary with the ``factory`` partition (2048 K S3, the binding constraint; 9216 K P4; 4096 K knob).
Before the flash, the chain identifies the port.
It then flashes the ``chip_id``-verified port, never a remembered one, and opens the serial monitor.

.. figure:: ../_graphs/build-flash.svg
   :alt: The build and flash sequence: export the toolchain, bake the assets, merge the configuration, build, check the size, identify the port, flash and monitor.
   :align: center

   Read top to bottom: each box is one command or check, in the order you run them. The configuration step merges the ``sdkconfig.defaults`` files (the later file wins; see below). The flash writes the app, the ``storage`` SPIFFS and the ``moon_assets`` blob. The port box's partition-table note is the knob/S3 tie-break from step 2 above.

The chain above is one leg of the first bring-up.
:ref:`The first bring-up, behind the scenes <bringup-behind>` draws the whole journey:

- the host shell;
- the optional asset branch behind its configure-time guards;
- the ``chip_id`` gate;
- the two command shapes separated by the target/board check;
- the boot sync;
- the provisioning chain that ends in the credential file.


Each board page has the exact commands.
These rules hold for all three:

1. Run one ``idf.py`` at a time.
   The builds share the component manager's cache, and parallel configures corrupt each other's lock resolution.
2. After every build, check the binary size against the ``factory`` partition: 2048 K on the S3, 9216 K on the P4, 4096 K on the knob (:doc:`the partition tables <../reference/partitions>`).
   The S3's 2 MB ``factory`` is the binding constraint, and :doc:`the binary-size chronology <../verification/binary>` tracks it.
3. Flash the identified port, never a remembered one.
   Re-run the ``chip_id`` check after any re-plug.

``idf.py flash -p <port>`` writes all three images (:doc:`the build system <../reference/build-system>`):

- the ``factory`` app;
- the ``storage`` SPIFFS, baked from ``spiffs/`` on every build;
- the ``moon_assets`` blob.

A full flash resets the runtime SPIFFS state.
The app writes ``alarm.txt``, ``wifi_credentials.txt`` and ``settings.txt`` back at run time.
A re-flash replaces them with the ``spiffs/`` defaults (:doc:`the SPIFFS store <../reference/spiffs-store>`).

If the board is the knob, build and flash it from the same tree.
The knob is an esp32s3 target, so a flag selects it rather than the target.
Its defaults file is passed explicitly:

.. code-block:: bash

   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob build
   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob app-flash -p <port>

``app-flash`` keeps the knob's SPIFFS Wi-Fi credentials, and a full flash resets them (:doc:`the Knob board <knob>`).
``app-flash`` writes only the app, so a new knob, or one that still runs another firmware, needs one full ``flash`` first.
That first flash writes the bootloader, the partition table, the ``storage`` image and the ``moon_assets`` blob.
The same holds after a re-bake of the Moon assets: ``app-flash`` does not carry the new ``moon_assets`` blob.

How the default configuration is merged
---------------------------------------

The build configuration is a ``sdkconfig.defaults`` split.
It has one shared file, plus a per-target file that the build system appends automatically.
The later file wins.
The knob is an esp32s3 target, so the auto-append would give it the S3's file.
Its defaults are passed explicitly instead.
The figure below shows the order.
The live files are the gitignored ``sdkconfig``, ``sdkconfig.p4`` and ``sdkconfig.knob``.
A hand-edited pin in a live file beats every ``default`` line.
So after you change a default, delete the stale pin.
The knob has no auto-appended file of its own.
``-D SDKCONFIG_DEFAULTS`` selects ``sdkconfig.defaults.knob``, and ``-D SDKCONFIG`` the live ``sdkconfig.knob``.

.. figure:: ../_graphs/sdkconfig-merge.svg
   :alt: The sdkconfig merge order for the three boards: the shared file, then the board file, then the live configuration, checked by the board guard.
   :align: center

   Read top to bottom: each file overrides the one above it, and the board guard checks the result. The shared file feeds three lanes: the S3, the P4 and the knob.

``sdkconfig.defaults``
   The shared values: the LVGL 9.6 setup, the component-manager manifest, ``CONFIG_PARTITION_TABLE_CUSTOM=y``, and the clock and UI defaults.
   It also sets target ``esp32s3``, so that a plain build picks the S3.

``sdkconfig.defaults.esp32s3``
   The S3's board values: the 16 MB flash header, octal PSRAM at 80 MHz, the 240 MHz core, the CPU1 idle watchdog off and flush queue depth 1.

``sdkconfig.defaults.esp32p4``
   The P4's values:

   - ``CONFIG_BOARD_P4=y`` and ``partitions_p4.csv``;
   - the 16 MB flash header (the chip has 32 MB, so esptool's size-mismatch warning is expected) and rev v1.3;
   - PSRAM at 200 MHz with the experimental flag, and XIP with a 256 KB L2 cache;
   - PCF85063A off;
   - the C6-over-SDIO settings.

``sdkconfig.defaults.knob``
   The knob's own defaults (``CONFIG_BOARD_KNOB=y``, ``partitions_knob.csv``, the 100 Hz systick, …).
   The knob is an esp32s3 target, so the auto-append gives it the S3's per-target file on top of the shared one.
   This file is added last, explicitly (``-D SDKCONFIG_DEFAULTS``).
   The later file wins, so it sets the knob's values (:doc:`the Knob board <knob>`).
   Its live config ``sdkconfig.knob`` is gitignored like the clock's.

Keep the root files by hand.
``idf.py save-defconfig`` writes only the shared file and would clobber the board lines.
A stray board line in the wrong file stops the build with a ``FATAL_ERROR`` from the root ``CMakeLists`` target/board guard.
Each board page lists its own file and the full compile-time settings.
The Kconfig rules for the whole project are in :doc:`the build system <../reference/build-system>`.

Where to go next
----------------

- :doc:`The S3 board <s3>`: the default board's pin map, defaults and settings.
- :doc:`The build system <../reference/build-system>`: the CMake guards, the Kconfig rules and the knob seam.
- :ref:`The first bring-up, behind the scenes <bringup-behind>`: what the first boot and Wi-Fi setup do inside.
