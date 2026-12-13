.. NOTE: shared fragment — see kconfig-board-choice.inc for the conventions
   (no top-level headings, ../<section>/<page> :doc: targets).

The knob (16 MB, third board)
------------------------------
.. image:: ../_graphs/partition-knob.svg
   :alt: knob partition layout
   :align: center

.. list-table::
   :header-rows: 1
   :widths: 18 14 12 56

   * - Name
     - Type
     - Size
     - Contents
   * - ``nvs``
     - data/nvs
     - 24 K (0x6000)
     - NVS key-value store
   * - ``phy_init``
     - data/phy
     - 4 K (0x1000)
     - Wi-Fi PHY calibration
   * - ``factory``
     - app/factory
     - **4096 K**
     - The application binary (moon display on the shared clock
       components; measured 1,485,824 B (0x16cb60) on 2026-11-28 —
       ~36 % used;
       the knob build's own app —
       :doc:`the binary-size chronology <../verification/binary>`)
   * - ``storage``
     - data/spiffs
     - 512 K
     - SPIFFS: ``wifi_credentials.txt`` (gitignored — the clock's
       filename, read by the shared ``components/wifi``) + the
       tracked ``alarm.txt`` rules file the shared alarm scheduler
       mounts + the **runtime-owned** ``moon_frame.bin`` (the
       persisted last moon frame, 259,224 B: raw RGB565 square + 24 B
       header, written by ``KNOB_UI_LAST_FRAME`` only when the
       (day, signature) pair changes, shown first on the next wake —
       :doc:`the knob display <../implementation/knob-display>`)
       — :doc:`the SPIFFS store <../reference/spiffs-store>`
   * - ``moon_assets``
     - data/undefined
     - **2560 K**
     - The generated equirect albedo + int8 relief DEM blob
       (864×432 albedo + 1024×512 DEM = 897,536 B). 2560 K is sized
       for the proven 2048×1024-DEM bake too, so the table never has
       to change — a partition change means a full flash on the bench
       unit — :doc:`the Python API <../reference/python-api>`
   * - ``coredump``
     - data/coredump
     - 64 K
     - The field-crash witness ring: a panic writes an ELF
       core dump here, read back on the bench next to the RTC_NOINIT
       gasp marker — :doc:`the knob display
       <../implementation/knob-display>`. Auto-placed after
       ``moon_assets`` at 0x710000 — the former ``moon_movie`` row
       (the boot-movie leftover, 2026-11-25) sat between them and
       retired 2026-11-28 with the boot movie, moving the ring's
       offset (0xE00000 → 0x710000); consumers find every partition
       by label, so the move was free (a table change still means a
       full flash on the bench unit).
   * - ``mars_assets``
     - data/undefined
     - **2560 K**
     - The Mars equirect albedo + int8 relief DEM blob (the multi-body
       Phase 2 bake: 864×432 albedo + 1024×512 DEM = 897,536 B, the
       same size as the Moon blob). Inert for a Moon-only build —
       consumers find it by label; the Mars UI lands behind
       ``UI_MARS_ENABLE`` (Phase 3). Placed last so the coredump ring
       keeps its 0x710000 offset.

Total 16384 K (the 64 K fixed prefix — bootloader at 0x0, partition
table at 0x8000, nvs + phy up to the factory's 0x10000 — plus the
rows): the rows now leave the chip's headroom (6528 K) unallocated —
consumers find every partition by label, so offsets are free to move.
The 4 MB
``factory`` is the board's binding constraint — the binary-size
chronology (:doc:`the binary-size chronology <../verification/binary>`)
tracks it. The table is ``partitions_knob.csv``, selected by
``sdkconfig.defaults.knob`` (``CONFIG_PARTITION_TABLE_CUSTOM=y`` +
filename, passed explicitly with ``-D SDKCONFIG_DEFAULTS`` — the
same mechanism as the clock's, in the knob build's own config).
