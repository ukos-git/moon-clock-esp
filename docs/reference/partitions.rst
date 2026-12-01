Partition tables
================

.. brief:
   Reader: a developer flashing or resizing one of the boards.
   They already know: what a flash partition table is.
   After this page they can: read each board's partition rows and know which partitions the build flashes and what a full flash overwrites.
   Page type: reference.

Each board has its own flash partition table:

- the S3: ``partitions.csv`` (16 MB chip);
- the P4: ``partitions_p4.csv`` (32 MB chip);
- the knob: ``partitions_knob.csv`` (16 MB chip).

Consumers find every partition by label, not by offset, so the three tables are free to differ in size.

How the build picks a table
---------------------------

The per-target defaults files select the table, not CMake.
The shared ``sdkconfig.defaults`` enables ``CONFIG_PARTITION_TABLE_CUSTOM=y``.
The P4 file sets ``CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions_p4.csv"``.
The knob's ``sdkconfig.defaults.knob`` sets it to ``partitions_knob.csv``.
The knob is an esp32s3 target, so its defaults file is passed explicitly with ``-D SDKCONFIG_DEFAULTS``.
The S3 keeps the default ``partitions.csv``.
The ``partition_table`` component's project hook re-derives ``PARTITION_CSV_PATH`` from the Kconfig values.
It overwrites any plain ``set()`` in CMake (:doc:`the build system <build-system>`).

Each table below appears twice.
The row listing is what :doc:`the drift gate <build-system>` checks against its CSV; the layout strip shows the rows in flash order.

S3: ``partitions.csv``
----------------------

.. include:: _fragments/partitions-s3.inc

In the strip below, the ``factory`` 2048 K row is the tightest limit of the three boards.
The ``moon_assets`` 2560 K row holds the 864×432 albedo and the 2048×1024 DEM (2,470,400 B combined) and is the last row.
The chip's leftover 11648 K stays unallocated.

.. figure:: ../_graphs/partition-s3.svg
   :alt: The S3 partitions in flash order: bootloader and table, factory 2048 K, storage 64 K, moon_assets 2560 K, then unallocated headroom.
   :align: center

   The S3 table in flash order, low addresses at the top. Each block is one row, labelled with its name and size; the last block is the unallocated rest of the chip.

P4: ``partitions_p4.csv``
-------------------------

.. include:: _fragments/partitions-p4.inc

On the P4, ``factory`` is 9216 K.
``moon_assets`` 5120 K holds the 2048×1024 albedo and the 2048×1024 DEM (4096 K combined) and is the last row; the rows end at 0xE30000 (14464 K).
The chip's leftover 18304 K stays unallocated.
The binary header is the family's 16 MB, smaller than the 32 MB chip, so esptool's size-mismatch warning is expected on this board (:doc:`the binary budget <../verification/binary>`).

.. figure:: ../_graphs/partition-p4.svg
   :alt: The P4 partitions in flash order: bootloader and table, factory 9216 K, storage 64 K, moon_assets 5120 K, then unallocated headroom.
   :align: center

   The P4 table in flash order, read the same way as the S3 strip.

Knob: ``partitions_knob.csv``
-----------------------------

.. include:: _fragments/partitions-knob.inc

On the knob, ``factory`` is 4096 K and ``storage`` is a larger 512 K.
``moon_assets`` 2560 K holds the 864×432 albedo and the 1024×512 DEM (876 K combined).
The last row is the 64 K ``coredump`` partition, auto-placed at 0x710000 right after ``moon_assets``.
The chip's leftover 9088 K stays unallocated.

.. figure:: ../_graphs/partition-knob.svg
   :alt: The knob partitions in flash order: bootloader and table, factory 4096 K, storage 512 K, moon_assets 2560 K, coredump 64 K, then unallocated headroom.
   :align: center

   The knob table in flash order, read the same way as the S3 strip.

To read the knob's ``coredump`` partition, run ``esptool read_flash`` at the partition's data offset, then decode the dump with ``espcoredump.py``.

The data partitions the build flashes
-------------------------------------

The root ``CMakeLists`` flashes the data partitions together with the ``factory`` app (:doc:`the build system <build-system>`).

``storage`` (SPIFFS)
   The build creates it from the source tree's ``spiffs/`` directory on every build (``FLASH_IN_PROJECT``).
   The app owns it at runtime and writes ``alarm.txt`` and ``wifi_credentials.txt`` back to it.
   A full flash therefore overwrites the runtime state; the settings screens re-create the files.

``moon_assets``
   A generated blob (gitignored, local only).
   The build warns, and does not fail, when it is missing.
   The app then boots without the moon, so learn to recognise that symptom.

``moon_assets`` is the only generated blob.
While the now-frame bakes, the boot shows the newest stored TF hour, or black when there is none (:doc:`the compute progress <../implementation/compute-progress>`).

The knob build runs through the same root ``CMakeLists``, so the guards above cover it with no knob-side copy:

- ``storage`` comes from the shared ``spiffs/`` and holds ``wifi_credentials.txt``.
  It keeps the clock's filename because the shared ``components/wifi`` reads it.
- A missing ``moon_assets`` blob warns.
  A malformed manifest, or a blob that does not fit its row, is a configure-time ``FATAL_ERROR`` from the root CMakeLists.
  The knob's table is ``partitions_knob.csv``, read through ``CONFIG_PARTITION_TABLE_CUSTOM_FILENAME``.
  A knob that boots without the moon is therefore a bench mistake, not a shipping failure mode.
- The albedo-width cross-check is skipped for the knob target, because it has no ``MOON_ALBEDO_W`` Kconfig mirror.
  The manifest's ``alb_w`` and the partition fit are its guards.
- The root CMake derives ``MOON_CALC_VER`` and stamps it into the knob's firmware.
  There it keys the TF hour cache's folder, but the knob has no SD socket, so it never uses the key.

Where to go next
----------------

- :doc:`the SPIFFS store <spiffs-store>`: the files on the ``storage`` partition.
- :doc:`the binary budget <../verification/binary>`: how close each ``factory`` app is to its row.
- :doc:`the compute progress <../implementation/compute-progress>`: what the boot's first frame shows (the newest stored hour or black, until the now-frame lands).
