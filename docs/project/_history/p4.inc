P4 port milestones (M0–M4)
   The P4 port was gated by five milestones, each verified on the device before the next started.
   M0, board bring-up: rev v1.3 read; PSRAM 200 MHz; JD9365 + GT911 + 32 MB OK.
   M1, board plumbing: the shim, the Kconfig, the 3-file sdkconfig split, ``partitions_p4.csv``, ``EXCLUDE_COMPONENTS`` and the per-target lock.
   M2, app Wi-Fi: the C6 over SDIO (``esp_hosted``): association, SNTP and scan.
   M3, the moon at 720: ``MOON_PX``/``MOON_R`` board-conditional (no new Kconfig); the spin's direct-write strips at 103 rows (the DPI-FIFO underrun at 206, X16 + XIP PSRAM); identity byte-swap; ``uisim --panel 720``.
   M4, the UI upscale: ``ui_px.h`` ``UI_PX`` panel-scales ``screens.c`` (~70 literals, the S3 byte-identical at 466, checked against a stash control); ``fonts_p4/`` 148/74/50 with identical ``lv_font_t`` symbols; keep-mask 315/357 finalized on the upscaled arc; ``uisim --wheel`` panel-scaled.
   The disk grew from 618 to 650 px after M3/M4.
   These were recorded with the migration of the P4 chapters to this site, :commit:`47c4e41d`.
   See :doc:`/implementation/p4-port`.

P4 on-device acceptance (M3 and M4)
   The P4 port's acceptance ran on the real board in two milestones, before the motion pipelines were retired.
   M3 (the moon at 618 px): the boot sweep ran **336/336** frames with 0 WDT/panic; the sweep's final full-resolution bake was **599 ms @ 618 px / 959 ms @ 650 px**; the dusk ran ~43 s; the direct-write path settled at **103 rows** (6 strips, 127 KB) per burst (the DPI-FIFO underrun at 206 rows: X16 + XIP), and the panel's async-DMA throughput floor showed **~3,900 rejects, 0 dropped strips** over a long session.
   M4 (the disk upscaled to 650 px, the UI upscaled): re-verified with the quadrupled sweep — **1344/1344** frames, 0 WDT/panic, ~40.5 min wall, bake median **1543 ms @ 650 px** (the 2048-albedo era's 1138–2083 ms spread); the direct-write burst was **65 rows** (10 strips, 84.5 KB).
   The binary was **1,575,152 B** at the TZ-land time (the full chronology is in :doc:`the binary-size page <../verification/binary>`).
   The C6 Wi-Fi link was verified over SDIO (association, SNTP and scan) at M2, before the moon port (M3) and the UI upscale (M4) started.
   These numbers were recorded with the migration of the P4 chapters to this site, :commit:`47c4e41d`; the motion pipelines they measured are gone, and the strip pitch survives as the pacing constant of the atomic displays' invalidations.
   See :doc:`/implementation/p4-port`.

P4 flash header at 32 MB for the boot movie
   The P4 binary's header declared 16 MB until :commit:`1703e278`.
   On 2026-11-25 it went to 32 MB for the ``moon_movie`` row, which started at 14464 K and read back correctly on the real chip (bench-verified).
   It returned to 16 MB when that row was removed with the boot movie on 2026-11-28.
   See :doc:`/verification/binary`.
