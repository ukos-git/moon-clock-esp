Compute progress: the watermark and the arc
===========================================

.. brief:
   Reader: a firmware developer working on the moon pipeline or the home screen.
   They already know: C, FreeRTOS tasks, LVGL objects, the atomic-frame rule.
   After this page they can: say what the panel shows while a bake runs, and change the progress seam without breaking the frame rule.
   Page type: explanation.

While the clock computes a new moon frame (a *bake*, about 1.3 s on the S3), the panel never shows a half-finished image.
It keeps the last complete frame on the panel, and the home screen's seconds arc turns into a progress bar (the transient Wi-Fi screen carries no arc — no arc during the sync, user decision 2026-11-28 — so a bake landing while it is up shows no progress bar).
At boot that frame is the newest stored hour, or the knob's saved frame.
When the bake finishes, the new frame lands in one atomic whole-panel flush.
This page explains the two pieces that make this work, the watermark and the arc.
The watermark is a counter: after each strip, the producer records how many rows are done.
The page also covers what the panel shows meanwhile and what the design costs.

Every image that reaches the panel (the old frame, the finished bake) is one atomic ``lv_refr_now`` under ``s_rgb_mtx``.
The only thing that moves during a bake is the arc, and the arc is an ordinary LVGL object, not a panel write.
That leaves one sanctioned exception to the atomic-frame rule: the screen-switch brightness ramp (register 0x51), which writes no pixels.
The strip-by-strip bake reveal and the black-and-white flat phase disc that came before this design are described in :doc:`/project/history`.

The two pieces
--------------

The watermark and the arc
.........................................

The producer is the strip loop ``moon_bake_progress`` in :csrc:`components/ui/moon_ui.c`.
It calls :c:func:`moon_bake_rows` once per ``MOON_COMPUTE_ROWS``-row chunk into the PSRAM bounce buffer.
The chunk is 10 rows on the S3 (**40 watermark steps**) and 13 rows on the P4 (**50**); a ``#error`` on ``MOON_PX`` pins the divisibility against ``MOON_COMPUTE_ROWS``.
After every chunk the producer raises the watermark (``s_compute_pub``, the number of rows done) under ``s_rgb_mtx``.
It calls ``vTaskDelay(1)`` per strip so the IDLE1 task can feed the task watchdog (TWDT).
The owner flag (``s_compute_owner``: ``COMPUTE_HOURLY`` or ``COMPUTE_REPLAY_FINAL``) is cleared last, under the same mutex.
Nothing on the display side converts the watermark; the screens read it through the seam:

.. code-block:: c
   :caption: components/ui/moon_ui.h: the seam (the knob's seam answers the same pair; the uisim stubs it)

   bool    moon_ui_compute_active(void);   /* a compute bake is in flight */
   int32_t moon_ui_compute_progress(void); /* 0..100 (pub*100/MOON_PX) */

The tick of the home screen, ``arc_seconds_tick`` in :csrc:`components/ui/screens.c`, drives its seconds arc from the seam.
The arc is ``objects.arc_clock_seconds_modem``, with a range of 0 to 60.
The transient Wi-Fi screen carries no arc (no arc during the sync, user decision 2026-11-28), so ``arc_seconds_tick`` has a single caller — ``tick_screen_modem_sleep``.
While a compute is active the arc value is ``progress * 60 / 100``.
The watermark advances per strip, so the arc sweeps in 40 steps on the S3 and 50 on the P4 over the final bake.
On the first tick after the compute completes, the arc shows the real seconds again.
The two source changes are state transitions, so the arc never snaps between them (:doc:`the seconds arc fast-forward <animations>`): when the compute starts, it fast-forwards from the real seconds to the head of the progress sweep, and on completion it fast-forwards from the end of the sweep (the full ring) to the real seconds.

The arc update is a plain LVGL invalidate, with no whole-panel flush and no drain witness.
It rides the normal LVGL refresh, which is why it can move per strip while the frame rule stays intact.
The readers need no lock.
The watermark only rises within one bake, and the owner flips back to ``COMPUTE_NONE`` under ``s_rgb_mtx`` after the last strip.
A tick therefore sees either (active, rising) or (inactive, ignored), never a torn pair.

The hourly refresh keeps the old frame up
.........................................

The once-per-hour refresh sends no brightness (0x51) traffic.
The probe's gates are in ``moon_hourly_probe``; when they pass, the tick's start leg spawns the producer.
The old frame stays on the panel for the whole bake.
The finished frame then lands as one atomic whole-panel flush in the bright panel (the done leg of ``moon_hourly_finish``).
On a TF (microSD) cache hit, the cached frame also lands atomically over the old frame, with no fade and no black.
The arc sweeps during a cold bake; on a cache hit there is no compute, so the arc keeps showing seconds.

Every exit path is simple because the old frame is always a consistent whole-panel state:

* A blown deadline or a failed producer leaves the old frame up, so there is nothing to restore.
* A sleep entry mid-bake sets ``s_compute_stop`` (in :c:func:`moon_ui_pause`), and the producer deletes itself before the publish. The partial bounce is never shown, and the wake re-bakes on its next cycle.
* The boot producer's final leg watches ``s_replay_abort`` the same way.

There is no heal path, because the partial rows of an in-flight bake are never displayed.

What the panel shows while it computes
--------------------------------------

The watermark design works because the panel always holds a complete frame or a caption, so the old frame can stay up.
This is the compute-progress posture of 2026-11-24; at boot the old frame comes from the newest stored hour.
The table lists each case:

.. list-table::
   :header-rows: 1
   :widths: 26 34 40

   * - Window
     - On the panel while it computes
     - Notes
   * - Clock boot, TF hour cache on and a card holding stored hours
     - the newest stored hour (``moon_boot_bake_task`` publishes it via ``boot_publish``, the boot-bake section)
     - a q90 decode into the shared ``s_hourly_gray`` bounce, no bake (the 2026-11-14 old-frame-then-atomic posture); shown by the ordinary tick as one atomic flush; moves no ``s_baked_day``/``s_baked_hour`` bookkeeping (set from the real epoch); the finished now-bake replaces it atomically; the arc sweeps the final bake
   * - Clock boot, no card / no stored hours / cache off
     - boot black
     - the card-less boot pays the ~1 s SD probe once; the finished now-bake lands as the first image; the day-tick re-bake is the backstop past ``BOOT_CLOCK_WAIT_MS``
   * - Hourly cold bake / boot final bake
     - the old frame (at boot: the newest stored hour) stays up
     - a complete frame is present, so the panel stays on it; the arc sweeps the watermark
   * - Knob boot, saved frame on glass (``KNOB_UI_LAST_FRAME``)
     - the saved frame (≤ 2 days old, crc intact) stays up
     - the fresh bake swaps over it, old frame first and then one atomic swap; the arc sweeps
   * - Knob boot, no saved frame (first boot after a fresh flash)
     - the disk stays hidden under the pre-frame caption (``moon unavailable``, :csrc:`components/knob_ui/knob_ui.c`)
     - the finished bake unhides the disk through the ordinary ``s_pub``/swap machinery; the arc sweeps the per-row watermark over the 360 rows

The watermark contract
----------------------

One rule carries the whole design: **the producer writes the PSRAM bounce strip by strip, and never writes a display buffer strip by strip.**
Everything the panel can show (the old frame, the newest stored hour, the knob's saved frame) is a complete frame that lands through the existing atomic publish and show paths.
The only strip-wise artifact is the watermark, a counter the screens read for the arc.
That has three consequences:

* No half-old, half-new composite is possible, because there is nothing to composite.
* No heal path is needed. An abort (sleep entry, screen switch, sleep entry mid-boot) leaves a complete frame on the panel by construction, because the producer does not publish. A degraded boot exit (no trustworthy clock inside ``BOOT_CLOCK_WAIT_MS``) marks ``s_frame_stale`` and leaves the last complete frame up, and the day tick re-bakes.
* ``s_frame`` (the 8-bit truth) is written whole. The image gate's byte-identity proof still holds: the finished bounce is exactly what ``moon_bake`` would produce (the same ``moon_bake_rows`` calls, the same ``dark_zero=1, dk_sup=0.0f``).

Cost
----

The arc costs one ``lv_arc_set_value`` per tick while a compute is active.
That is an ordinary LVGL invalidate, the same cost the seconds tick already pays.
There is no 0x51 traffic, no extra flush and no churn on the drain witness.
A probe that follows a multi-strip flush loses its own completion (see :doc:`display`), but that does not apply here.
The bake is still one atomic whole-panel show at the end, so the clock pays the ~53 ms witness once per completed flush, not once per strip.

The hourly cycle has no fade legs (the earlier design spent 2 × 240 ms of 0x51 traffic on them).
The dark window on the hourly refresh is zero, because the old frame is up the whole cycle.

The knob's boot bake runs at its ~991 ms plain baseline.
With a per-band display, the knob measured 2028–2059 ms, because the swap task's per-band ``lv_refr_now`` (priority 7) preempted the producer (priority 5).

No memory is added.
The watermark uses three flags: owner, pub and stop.
The boot's old frame rides the hourly refresh's existing ``s_hourly_gray`` bounce (no extra buffer).

Configuration
-------------

There are no Kconfig keys for this behaviour.
It is unconditional on every board, with no option to fall back to black windows or a strip reveal.
Outside demo mode, ``moon_ui_start`` always hands the first frame to the boot producer.
:doc:`/project/history` lists the keys that controlled the earlier reveal and hourly fade.

Measured bake cost
------------------

The bench numbers below were taken with the earlier reveal firmware.
They remain the accepted bake-cost measurements, because the producer (the strip loop with the watermark) is the same.
On the clocks, its internals do not depend on the display.
The knob's numbers include the band-flush tax of the reveal display; :doc:`on-device verification <../verification/device-verify>` re-measures them on the current firmware.

.. list-table::
   :header-rows: 1
   :widths: 40 28 32

   * - Flow (reveal-era bench)
     - Measured
     - Today
   * - S3 boot final bake, strip loop
     - **2009–2615 ms** (400/400 rows), 40 one-strip watermark states
       at ~80 ms cadence (re-measured)
     - same producer; the watermark drives the arc, not a band display;
       the newest stored hour (or boot black) is up the whole bake instead
   * - S3 hourly cold bake
     - **2687 ms** internals, whole cycle **3083 ms** (inside the 5 s
       budget)
     - same internals; the cycle owes no fade legs (no 0x51
       traffic), so the whole cycle is the bake + one atomic show
   * - S3 hourly warm TF hit
     - **185–235 ms** frame land (+ two 240 ms fade legs)
     - the hit lands atomically over the old frame in the bright panel;
       no fade
   * - P4 boot final bake
     - **2662 ms** (650/650 rows, 50 one-strip states)
     - same producer, 50 watermark steps
   * - Knob boot bake
     - 991 ms hidden baseline / **2028–2059 ms** revealed (the band tax)
     - the ~991 ms baseline (no disc leg); the arc
       sweeps the per-row watermark over 360 rows

The P4 (4C) bench of this design (hourly refresh with no fade, plus the arc) is still open, with the rest of the bench list.

Where to go next
----------------

* :doc:`architecture`: the atomic-frame invariant and its one sanctioned exception.
* :doc:`animations`: the boot first frame and the hourly refresh, with the arc.
* :doc:`knob-display`: the knob's boot posture (the saved-frame path, the hidden-disk pre-frame caption) and its seam.

Other pages this one depends on: :doc:`display` (the drain witness, and why the design avoids a band display) and :doc:`../verification/performance` (the ladders; the pacing figure's tick row is the watermark's tick, and the hourly ladder owes no fade legs).
The authoritative sources are :csrc:`components/ui/moon_ui.c` (the compute section, the boot-bake section and the seam), :csrc:`components/ui/screens.c` (``arc_seconds_tick``), and the knob's ``knob_ui.c`` / ``knob_moon.c``.
