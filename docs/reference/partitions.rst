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
The knob's ``sdkconfig.defaults.knob`` sets it to ``partitions_knob.csv`` (the knob is an esp32s3 target, so its defaults file is passed explicitly, with ``-D SDKCONFIG_DEFAULTS``).
The S3 keeps the default ``partitions.csv``.
The ``partition_table`` component's project hook re-derives ``PARTITION_CSV_PATH`` from the Kconfig values and overwrites any plain ``set()`` in CMake (:doc:`the build system <build-system>`).

Each table below appears twice: as the row listing, which :doc:`the drift gate <build-system>` checks against its CSV, and as a layout strip in flash order.

S3 — ``partitions.csv``
-----------------------

.. include:: _fragments/partitions-s3.inc

.. graphviz:: ../_graphs/partition-s3.dot
   :alt: The S3 partitions in flash order: bootloader and table, factory 2048 K, storage 64 K, moon_assets 2560 K, then unallocated headroom.
   :caption: The S3 table in flash order. The ``factory`` 2048 K row is the tightest limit of the three boards. The ``moon_assets`` 2560 K row holds the 864×432 albedo and the 2048×1024 DEM (2,470,400 B combined) and is the LAST row. The former ``moon_movie`` 11648 K row retired 2026-11-28 with the boot movie, so the rows leave the chip's leftover (11648 K) unallocated — consumers find every partition by label, not offset.
   :align: center

P4 — ``partitions_p4.csv``
--------------------------

.. include:: _fragments/partitions-p4.inc

.. graphviz:: ../_graphs/partition-p4.dot
   :alt: The P4 partitions in flash order: bootloader and table, factory 9216 K, storage 64 K, moon_assets 5120 K, then unallocated headroom.
   :caption: The P4 table in flash order. ``factory`` is 9216 K. ``moon_assets`` 5120 K holds the 2048×1024 albedo and the 2048×1024 DEM (4096 K combined) and is the LAST row (the rows end at 0xE30000, 14464 K). The former ``moon_movie`` 18304 K row retired 2026-11-28 with the boot movie, so the rows leave the chip's leftover (18304 K) unallocated. The binary header is the family's 16 MB, smaller than the 32 MB chip, so esptool's size-mismatch warning is expected on this board (:doc:`the binary budget <../verification/binary>`).
   :align: center

knob — ``partitions_knob.csv``
------------------------------

.. include:: _fragments/partitions-knob.inc

.. graphviz:: ../_graphs/partition-knob.dot
   :alt: The knob partitions in flash order: bootloader and table, factory 4096 K, storage 512 K, moon_assets 2560 K, coredump 64 K, then unallocated headroom.
   :caption: The knob table in flash order. ``factory`` is 4096 K and ``storage`` is a larger 512 K. ``moon_assets`` 2560 K holds the 864×432 albedo and the 1024×512 DEM (876 K combined). The former ``moon_movie`` 9088 K row retired 2026-11-28 with the boot movie — it sat between ``moon_assets`` and the coredump ring, so the ring's auto-placed offset moved (0xE00000 → 0x710000; the move is free, consumers look partitions up by label) and the rows now leave the chip's leftover (9088 K) unallocated. The last row is the 64 K ``coredump`` partition.
   :align: center

Read the knob's ``coredump`` partition with ``esptool read_flash`` at the partition's data offset, then decode it with ``espcoredump.py``.

The data partitions the build flashes
-------------------------------------

The root ``CMakeLists`` flashes the data partitions alongside the ``factory`` app (:doc:`the build system <build-system>`).

``storage`` (SPIFFS)
   The build creates it from the source tree's ``spiffs/`` directory on every build (``FLASH_IN_PROJECT``).
   The app owns it at runtime: it writes ``alarm.txt`` and ``wifi_credentials.txt`` back to it.
   A full flash therefore overwrites the runtime state; the settings screens re-create the files.

``moon_assets``
   A generated blob (gitignored, local only).
   The build warns, and does not fail, when it is missing.
   The app then boots without the moon; recognise that symptom.

The second generated blob used to be ``moon_movie``: the boot movie's synodic cycle of q90 gray JPEGs.
It and its partition row retired 2026-11-28 with the boot movie (:doc:`the design history <../project/history>`); the tables now leave each chip's leftover unallocated, and the boot's first frame is the newest stored TF hour — or boot black — while the now-frame bakes (:doc:`the compute progress <../implementation/compute-progress>`).

The knob build runs through the **same root** ``CMakeLists``, so it is covered by the very guards described above — no knob-side copy:

- ``storage`` comes from the shared ``spiffs/`` and holds ``wifi_credentials.txt`` (the clock's filename, because the shared ``components/wifi`` reads it).
- A missing ``moon_assets`` blob warns.
  A malformed manifest, or a blob that does not fit its row, is a configure-time ``FATAL_ERROR`` from the root CMakeLists (the knob's table is ``partitions_knob.csv``, read through ``CONFIG_PARTITION_TABLE_CUSTOM_FILENAME``): a knob that boots without the moon is a bench mistake, not a shipping failure mode.
  The albedo-width cross-check is skipped for the knob target (it has no ``MOON_ALBEDO_W`` Kconfig mirror; the manifest's ``alb_w`` and the partition fit are its guards).
- The root CMake's ``MOON_CALC_VER`` derive stamps the knob's firmware, where it keys the TF hour cache's folder (the knob has no SD socket, so it never uses the key).

Where to go next
----------------

- :doc:`the SPIFFS store <spiffs-store>`: the files on the ``storage`` partition.
- :doc:`the binary budget <../verification/binary>`: how close each ``factory`` app is to its row.
- :doc:`the compute progress <../implementation/compute-progress>`: what the boot's first frame shows now (the newest stored hour or boot black, until the now-frame lands).
