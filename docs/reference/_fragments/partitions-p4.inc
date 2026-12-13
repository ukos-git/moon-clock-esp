.. NOTE: shared fragment — see kconfig-board-choice.inc for the conventions
   (no top-level headings, ../<section>/<page> :doc: targets).

The P4 (32 MB)
---------------
.. image:: ../_graphs/partition-p4.svg
   :alt: P4 partition layout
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
     - Kept even though the PHY runs on the C6 slave (the reference
       merged binary and the esp_hosted host-side examples both carry
       it)
   * - ``factory``
     - app/factory
     - **9216 K**
     - The application binary — huge headroom vs the S3's 2048 K
   * - ``storage``
     - data/spiffs
     - 64 K
     - SPIFFS, as on the S3
   * - ``moon_assets``
     - data/undefined
     - **5120 K**
     - The per-board albedo + DEM blob; the P4's 2048×1024
       albedo + 2048×1024 DEM = 4,194,304 B < 5,242,880 B. (A 2560-wide
       albedo would need ≥ 5248 K — the root ``CMakeLists`` guard
       refuses a blob that overflows this row, naming the KiB it
       needs.)
   * - ``mars_assets``
     - data/undefined
     - **5120 K**
     - The Mars albedo + DEM blob (the multi-body Phase 2 bake:
       2048×1024 albedo + 2048×1024 DEM = 4,194,304 B, the same size as
       the Moon blob). Inert for a Moon-only build — consumers find it
       by label; the Mars UI lands behind ``UI_MARS_ENABLE`` (Phase 3).

Total 32768 K (the same 64 K fixed prefix — bootloader at 0x2000,
partition table at 0x8000 like the S3, nvs + phy up to the factory's
0x10000 — plus the rows). The former ``moon_movie`` row (the
boot-movie leftover, 2026-11-25) retired 2026-11-28 with the boot
movie: the rows now leave the chip's headroom (13184 K) unallocated —
consumers find every partition by label, so offsets are free to move.
Header note: the P4 binary header is the inherited **16 MB** — the
2026-11-25 bump to 32 MB existed only for the ``moon_movie`` row,
which crossed the 16 MB mark (retired 2026-11-28; the table now ends
at 0xE30000). The chip is really 32 MB, so esptool's size-mismatch
warning on this board is expected and harmless.
