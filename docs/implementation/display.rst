The display pipeline
====================

.. brief:
   Reader: a developer working on the panel, the DMA strips or the frame flush.
   They already know: C, FreeRTOS, the S3 board's panel.
   After this page they can: size a DMA transfer, hold the panel mutex and avoid the bus hang.
   Page type: explanation.

Three hardware facts shape the S3 clock's display path. The 466×466
RGB565 QSPI panel is driven by a CPU whose display DMA moves **32 KiB at
a time**. Its PSRAM is **not DMA-capable**. And its panel io can, rarely,
**lose a DMA completion and hang the bus for good**. Every mechanism on
this page follows from those three facts: the 25-row strips, the
23,300-byte transfer cap, the panel mutex and the watchdog.

The panel and the numbers that constrain it
-------------------------------------------

The S3 board's panel is the CO5300: 466×466, RGB565, driven over QSPI
by the ESP32-S3's **SPI2_HOST** peripheral, which the IDF calls the
"GPSPI" bus. The board is the Waveshare ESP32-S3-Touch-AMOLED-1.75
(:doc:`the S3 board <../devices/s3>`). These numbers matter:

.. list-table::
   :header-rows: 1
   :widths: 22 44 34

   * - Quantity
     - Value
     - Consequence
   * - Pixel format
     - RGB565, 2 B/px
     - one 466-px row = 932 B
   * - One strip (BSP ``buffer_height 25``)
     - 466×25×2 = **23,300 B**
     - the LVGL flush strip size, *and* the io driver's
       ``max_transfer_sz``
   * - S3 SPI DMA cap
     - **32 KiB per descriptor**
     - a single transfer may not exceed 32,768 B
   * - Largest DMA-capable internal-RAM block
     - ~31 KiB
     - the DMA staging copy must fit in *internal* RAM
   * - PSRAM
     - 8 MB octal, **not SPI-DMA-capable**
     - every PSRAM strip is **staged through
       internal RAM** before the DMA runs

The last three rows explain the design. ``esp_lcd_panel_io_spi`` cannot
DMA from PSRAM on this silicon. For every strip it copies the data into
an internal-RAM descriptor buffer and then starts the DMA. Two limits
follow:

1. **A strip must be ≤ 32 KiB**, the DMA descriptor's transfer size.
   466×25×2 = 23,300 B fits. The BSP's original ``buffer_height 50``
   (46,600 B) does not.
2. **Each in-flight transfer needs a ~23.3 KB contiguous internal block
   for its staging copy.** With PSRAM enabled, the S3's internal heap is
   a few hundred KB of a 512 KB SRAM. Stacks, the heap allocator's
   metadata and the LVGL task share it.

Why strips are 25 rows
----------------------

The strip height is 25 rows because 50 rows ran out of memory. The
vendored BSP (``components/esp32_s3_touch_amoled_1_75``) shipped with
``buffer_height = 50``. With it, a whole-panel flush of 19 strips of
46,600 B returned ``ESP_ERR_NO_MEM`` partway through. The io driver
could not find a 46.6 KB contiguous internal block for the staging
copy. With one strip in flight and the queue full, the next strip's
allocation failed. The fix is two lines in the vendored BSP:

.. code-block:: c
   :caption: components/esp32_s3_touch_amoled_1_75: display init (the two constraints)

   /* PSRAM is NOT SPI-DMA-capable on the S3: the panel io stages every
    * strip into an internal-RAM copy before the DMA runs. The S3 SPI
    * DMA descriptor caps one transfer at 32 KiB, so a strip must be
    * <= 16384 px (466x25x2 = 23,300 B fits; 466x50x2 = 46,600 B does
    * not -- the original buffer_height 50 NO_MEM'd mid-flush). The
    * staging copy needs a ~23.3 KB contiguous INTERNAL block per
    * in-flight strip, so the queue depth stays 1 (CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH):
    * a 2-deep queue needs two ~23.3 KB blocks at once. */
   cfg.buffer_height = 25;
   io_cfg.max_transfer_sz = 466 * 25 * 2;  /* 23,300 B */

The defaults also set ``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH = 1``. With 25
rows and queue depth 1, a whole-panel flush is 19 sequential 23,300-B
transfers, each with one internal-RAM staging copy. The flush completes
in ~175 ms.

The rule: **keep** ``buffer_height`` **at 25 and the flush queue depth
at 1.** Raising either to go faster brings the NO_MEM back, and it fails
in the worst way. It fails partway through a screen switch, so the
screen shows a half-updated image and LVGL is left with a failed
refresh. That is the "display froze after a settings screen" symptom,
which cost this project a full debug day.

The LVGL path: strips under ``s_rgb_mtx``
------------------------------------------

LVGL renders the invalidated area into draw buffers, and the adapter
flushes them to the panel strip by strip. Every flush strip goes
through ``esp_lcd_panel_draw_bitmap``. At ``moon_ui_init`` the project
wraps the panel vtable's ``draw_bitmap`` member, so every strip passes
through project code:

.. code-block:: c
   :caption: components/ui/moon_ui.c (the draw_bitmap wrapper)

   static esp_err_t moon_panel_draw_bitmap(esp_lcd_panel_t *panel, int x_start, int y_start,
                                           int x_end, int y_end, const void *color_data) {
       /* No hold gate HERE: a vtable caller (the adapter's blit) expects the
        * transaction's trans-done notify, so a drop at this seam breaks its
        * hand. LVGL flushes drop at hold_flush_cb instead; during a hold
        * nothing reaches this wrapper except the switch-frame pass
        * (s_hold_pass_switch -- screen_switched's atomic window). */
       xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
       esp_err_t r = moon_panel_draw_bitmap_locked(panel, x_start, y_start, x_end, y_end,
                                                   color_data, false);
       xSemaphoreGive(s_panel_mtx);
       return r;
   }

The wrapper serializes panel writes. Every LVGL flush strip takes
``s_panel_mtx``, the same mutex the 0x51 brightness writes take, and
holds it through ``moon_panel_draw_wait`` (the accept/reject retry,
below). The panel io's own bus lock serializes the actual transfers.
The mutex keeps this project's code from queueing a 0x51 write behind a
strip that might never complete (the freeze, below). The wrapper once
also refreshed a front mirror for the burn-in spin, removed in
:commit:`79937e37` (:doc:`/project/history`).

The atomic whole-panel flush (``moon_ui_screen_switched``) uses the
same path. The synchronous ``lv_refr_now`` drains all 19 strips back to
back through the wrapper. The moon image is stable under ``s_rgb_mtx``,
so no strip can show a mixed frame.

The figure below compares the strip pacing and the staging queue on
both boards. The S3 uses 25-row strips because its 16 MB board's PSRAM
is not SPI-DMA-capable. Every strip is staged through internal RAM, and
a 466-wide 25-row buffer is 23,300 B, under the 32 KiB SPI-DMA cap. With
queue depth 1, one strip is one buffer and one QSPI transfer. On the P4
the 130-row pacing is a choice. MIPI-DSI has no SPI-DMA ceiling, and the
flush uses the XC BSP's 50-row DPI-DMA buffer.
``docs/tools/gen_strip_staging.py`` draws the figure from the same
constants the code uses.

.. figure:: ../_static/figs/strip_staging.png
   :alt: Strip staging, S3 vs P4: the 400 px disk split into 16 25-row strips with a 25-row in-flight buffer and 2 queued (23.3 KiB under the 32 KiB SPI-DMA cap, queue depth 1), and the 650 px P4 disk into 5 130-row strips riding three 50-row MIPI buffers
   :align: center
   :width: 100%

   Only the moon disk's rows are staged; the black surround never
   enters a strip.

:doc:`The performance page <../verification/performance>` charts what
these transactions cost on each bus as the bus ladder. It shows the
bytes per refresh against the 32 KiB SPI-DMA cap, and the raw wire time
one full panel takes on the QSPI x4 wire against the 33 ms beat.

The three figures below draw the whole flush path from the code. The
first is the sealed overview: who may produce a panel state (the atomic
rule and its one exception). The second follows one strip: PSRAM draw
buffer, byte-order swap, the vtable wrapper and 25-row DMA staging. The
third shows the three witnesses on ``s_panel_mtx``: the 2 s flush-wait
gate, the 3 s watchdog, and the drain verify, which either heals in
place or restarts within a budget.

.. graphviz:: ../_graphs/flush-path.dot
   :alt: The flush path overview: rule, the one no-pixel exception, draw path, BSP, witnesses
   :align: center
   :caption: The overview. The rule: every moon-pipeline frame reaches the panel as one atomic whole-panel ``lv_refr_now`` under ``s_rgb_mtx`` (``moon_ui_screen_switched``), never a composite of old and new. The one exception is the 0x51 hardware brightness ramp, which writes no pixels: the fade-to-black screen switch ``UI_SCREEN_SWITCH_FADE`` and the light-sleep dim and wake ramp. The hourly refresh does not use the ramp (:commit:`ee4e3efd`): the old frame stays up the whole cycle and the new frame lands atomically in the bright panel. A computing frame keeps the old frame up for the whole bake. After each strip the producer records how many rows are done, and that count drives the seconds-arc progress bar; recording it never writes to the panel (:doc:`the compute progress <../implementation/compute-progress>`).

.. graphviz:: ../_graphs/flush-path-strip.dot
   :alt: One strip's journey from PSRAM to panel
   :align: center
   :caption: One strip. The buffer is octal PSRAM (``esp_ptr_dma_capable`` is false below ``SOC_DMA_LOW``), so every strip is staged. The ``ESP_LV_ADAPTER_PANEL_IF_OTHER`` bridge runs ``lv_draw_sw_rgb565_swap`` so bytes arrive in panel order. The vtable wrapper takes LVGL flushes, drain probes and 0x51 ramp steps alike under ``s_panel_mtx``. Its accept retry absorbs the P4 DPI panel's async-DMA2D ``ESP_ERR_INVALID_STATE`` rejects; the S3's QSPI writes synchronously and the first attempt wins. ``buffer_height`` 25 rows = 466×25×2 = 23.3 KiB. A 50-row strip's 32 KiB first chunk exceeds the largest DMA-capable internal block (~31 KiB), so every full-panel flush fails ``ESP_ERR_NO_MEM``: a hardware invariant, not tuning. Staging obeys the 32 KiB ``SPI_LL_DMA_MAX_BIT_LEN`` cap and the vendored BSP's ``max_transfer_sz`` of 23,300 B. The queue depth is 1, because the depth-1 ``trans_pool[0]`` descriptor carries the per-transaction completion flag, the slot that the lost-completion family recycles under the ISR.

.. graphviz:: ../_graphs/flush-path-witness.dot
   :alt: The three witnesses on s_panel_mtx
   :align: center
   :caption: The witnesses. A legitimate hold is a strip (~10 ms) or a whole-panel flush (<500 ms), so only a stuck bus can cross the 3000 ms watchdog limit: the bus lock's REQ/PEND bit was never cleared. A lost DMA completion freezes ``dev_wait`` at ``portMAX_DELAY`` with no mutex holder, silently and invisible to the WDT, and the watchdog replaces the dead screen with a logged clean reboot. The drain verify (S3 and knob, ``#if !P4``) holds ``s_panel_mtx`` across the whole submit and witness window; no call site holds it (audited 2026-11-13). It writes the last panel row, waits a 20 ms lead-in (a strip DMAs in ~10 ms) and watches ``s_panel_done_cnt``. Post-flush probes lose their completion every time, so the build grants one 30 ms grace and heals at ~50 ms, a fraction of the watchdog's 3 s + 3 s. (An earlier ladder with two 300 ms poll windows cost ~640 ms per verified flush.) Accepted but silent means the ISR's ``en_trans_done_cb`` flag was lost: a stale ``ret_queue`` double-post lets the inflight count run ahead, and the unconditional ``pool[0]`` memset clears the flag. A no-op ``tx_param(-1)`` then runs the driver's own drain loop and re-arms the queue in place. Not accepted at all means a wedged queue and the budgeted restart at the site, ``drain_recovery``.

The relay in ``docs/_graphs/buffers-relay.dot``
(:doc:`the architecture <architecture>`) shows who hands pixels to this
path: which leg fills which buffer, and under which key, before a strip
reaches the wrapper. The strip staging and its witnesses are covered
here. :ref:`The guard ladder <guard-ladder-perf>` counts the same three
witnesses against every other guard in the app: two keys on the clocks,
one reentrant-wrapped key on the knob, and no queues anywhere.
:ref:`The guards sketch <guards-arch>` draws the whole guard family as a
node graph.

Two lessons from the direct-write spin
--------------------------------------

The burn-in spin is gone, but two hardware lessons from it still
constrain the panel path. Until :commit:`79937e37` the home moon rotated
at 8 fps through **direct** ``esp_lcd_panel_draw_bitmap`` writes under
``s_panel_mtx``, bypassing LVGL. The LVGL version had cost ~175 ms of
touch-core work per frame. The LVGL task was 100% busy redrawing pixels
95% identical to the previous frame, and the spin fell to ~6 fps with
visible jitter. The direct version kept the clock label and seconds arc
legible over the disk with a per-pixel UI keep-mask (an analytic ring
band plus a full-screen ``lv_snapshot`` with the moon hidden) and a
front mirror ``s_front`` that the wrapper refreshed.
:doc:`/project/history` has the full story.

- **One window, not sixteen.** The spin wrote its 320 KB disk as a
  single ``CASET`` + ``RASET`` + ``0x2C``, holding CS active between the
  io driver's 23,300-B chunks. An earlier variant re-latched the window
  and toggled CS for each of 16 25-row strips. It left a **visible seam
  line at every strip boundary**. The seam was a QSPI artifact of the
  re-latch, not a data error: a run measured 2026-11-01 had zero errors
  and zero WDT resets or reboots over 120 s of sustained spin. Because
  the S3's largest DMA-capable internal block is ~31 KiB, the vendored
  BSP pins ``max_transfer_sz`` to exactly the 23,300-B strip size. A
  32 KiB first chunk would NO_MEM the staging copy. The LVGL flush path
  uses the same cap.
- **The snapshot can starve.** A keep-mask rebuild was a ~434 KB
  full-screen ``lv_snapshot`` from the PSRAM pool. A live TF codec
  scratch (~1.1 MB of gray-JPEG buffers) could squeeze it out. The
  rebuild then kept ``s_mask_dirty`` and retried on the tilt monitor's
  1 s tick, and a stale mirror pasted old clock digits between fresh
  flushes. The fix (:commit:`fcd44274`) made the sweep return the codec
  scratch after its last frame.

The subsystem (keep-mask, mirror, step-rotate, byte-swap helper,
direct writes) was removed in one piece the same day: *"It does more
things worse than good."* The home moon is plain LVGL, shown static,
and every moon frame takes the atomic ``lv_refr_now`` path.

The lost-DMA-completion freeze and the watchdog
-----------------------------------------------

The worst bug this project hit was a **silent, permanent freeze that no
WDT caught**. It had a deterministic repro: a whole-panel LVGL flush in
flight while the spin's strip writes raced it. The root cause runs in
five steps:

1. Every QSPI panel write (LVGL flush strip, drain probe, 0x51
   brightness) goes through the panel io's single ``spi_device`` and
   the GPSPI **bus lock**, a hardware-managed background request.
2. A queued DMA transfer's completion was lost. This is a CO5300 +
   QSPI driver failure mode on this board.
3. The bus lock's REQ/PEND bit was never cleared.
4. Every later ``spi_device_acquire_bus`` (LVGL's next flush, a 0x51
   write) **blocked forever** in ``dev_wait`` (``portMAX_DELAY``), and
   the panel mutex stayed held the whole time.
5. Two tasks were parked on one bus lock, with no holder and no
   timeout. The Task WDT does not fire, because parked tasks keep the
   idle tasks running. The screen stops. The coredump showed the tell:
   ``lvgl`` and ``moon_spin`` both parked on the same bus-lock
   semaphore.

The fix has three layers. The watchdog is the last:

.. code-block:: c
   :caption: components/ui/moon_ui.c (the watchdog, abridged)

   #define PANEL_IO_WATCHDOG_LIMIT_MS 3000
   static void moon_panel_watchdog_task(void *arg) {
       for (;;) {
           vTaskDelay(pdMS_TO_TICKS(PANEL_IO_WATCHDOG_LIMIT_MS));
           if (!s_panel_watchdog_armed)
               continue;
           TickType_t t0 = xTaskGetTickCount();
           BaseType_t r = xSemaphoreTake(s_panel_mtx, pdMS_TO_TICKS(PANEL_IO_WATCHDOG_LIMIT_MS));
           if (r == pdTRUE) {
               xSemaphoreGive(s_panel_mtx);
               continue;
           }
           /* Still held after 3 s of waiting, on top of 3 s of idle.
            * First ask the holder what it waits for: a strip riding
            * out the storm's internal-RAM squeeze (every rejected
            * attempt was NO_MEM -- see the sixth member below) is NOT
            * a wedged bus; LOG and keep watching. Anything else -- the
            * holder parked inside spi_device_acquire_bus on a bus lock
            * that will never clear -- restarts: a clean reboot
            * instead of a dead screen. */
           if (s_panel_no_mem) {
               ESP_LOGW(TAG, "panel mutex held ... riding out a no-mem strip "
                            "bounce (storm pressure, bus healthy) -- not restarting");
               continue;
           }
           ESP_LOGE(TAG, "PANEL IO STUCK: ... restarting");
           vTaskDelay(pdMS_TO_TICKS(100));
           esp_restart();
       }
   }

- **Layer 1, serialization.** ``s_panel_mtx`` (the wrapper above)
  ensures no 0x51 write is queued behind a strip that might never
  complete. A 0x51 write queued behind a lost-completion DMA would park
  the ramp's writer forever. The mutex rules out that interleave.
- **Layer 2, the fade hold.** ``s_fade_busy`` makes every other
  brightness writer stand down while a 0x51 ramp runs. The ramp takes
  the panel mutex step by step, and ``moon_ui_panel_brightness_set``
  honours the same flag, so the ramp's 0x51 writes are the only
  brightness traffic on the panel io. The flag makes 0x51 ramps
  mutually exclusive and keeps other brightness writers out of the
  ramp's window. (While the spin existed, the flag also paused the
  spin's panel write for the ramp's ~240 ms.)
- **Layer 3, the watchdog.** ``s_panel_mtx`` is held only for a strip
  (~10 ms), a 0x51 ramp step, or a whole-panel flush (< 500 ms). No
  legitimate path waits longer, so a test take that overruns 3 s means
  the bus is stuck, and the watchdog restarts the device. It runs at
  priority 3, above every UI task. The take is its only work, so it
  starves nothing. It has one exception, the sixth member below. While
  the holder is a flush strip riding out a storm-pressure
  ``ESP_ERR_NO_MEM`` (``s_panel_no_mem``), the bus is provably healthy,
  and the watchdog logs instead of restarting.

The bus lock is a shared hardware resource with a known failure mode.
So it gets one owner at a time by construction, a bounded hold time,
and a watchdog that turns the silent failure into a logged reboot. The
user sees a ~3 s pause and a reboot. Without the watchdog the clock
would stop being a clock. The three layers, plus the drain verify that
later closed this family by separating in-place heals from budgeted
restarts, form the witness cluster in the whole-path picture above
(``docs/_graphs/flush-path.dot``).

.. _display-lost-dma:

The wake-sync storm
-------------------

The fourth member of the family is the Wi-Fi init storm on the wake
path. The three layers held for every field stall except one
deterministic repro. A bench hammer (``TEST_AUTO_WAKE_SEC`` auto-wakes
5 s after the DEEP rung) stalled on every tilt wake from deep sleep:
``PANEL IO STUCK`` 4.0–6.3 s into the wake, the panel watchdog,
``rst:0xc`` RTC_SW_CPU_RST, and no panic.

The concurrent writer was neither the spin alone nor a 0x51 ramp. The
wake's on-demand Wi-Fi sync runs ``esp_wifi_init`` in the sync task.
That is the full Wi-Fi firmware load into RAM plus RF calibration on
the priority-23 driver task. At the same time the resumed spin and the
10 ms LVGL tick flushes were live on the panel bus. That storm took the
DMA completion. Three observations confirmed it:

- Boot runs the identical storm before LVGL exists, and it never
  stalls.
- The alarm wake with the moon paused stayed clean.
- Applying the Layer-2 rule to every brightness caller (22c87ad)
  changed nothing, so the flush traffic, not the 0x51, was the racing
  writer.

The fix extends the Layer-2 skip from the fade to the whole storm: the
**sync-storm panel-traffic hold** (``moon_ui_panel_traffic_hold``).

- **Arm.** ``action_start_wifi_sync`` arms the hold right before
  ``wifi_sync_kickoff``, with a 15 s self-healing cap. On the LVGL task
  the arm also quiesces the panel. The stub flush callback goes in one
  tick early, so the sync screen's own switch flush reaches the bus
  before the storm. One in-flight DMA then drains under the panel
  mutex, because the hold flags cannot drop a strip that is already
  queued.
- **Release.** ``wifi_sync_task_fn`` first takes the radio fully down
  (``wifi_manager_deinit``, see below) and only then releases the hold,
  on both outcomes. The kickoff's task-create-failure branch releases
  it too. The release only stamps a 4 s radio-tail drain, and the
  UI-tick poll unfreezes the panel when it expires.
- **While held**, every panel write is dropped. The 0x51 brightness API
  is gated in ``moon_ui_panel_brightness_set``, and the fade and dim
  ramps are skipped whole. LVGL flushes drop at a **stub flush callback
  swapped into the display** (``moon_ui_panel_repaint_pending``, polled
  on the UI tick). The swap happens on the task that runs the flushes.

The **switch-frame pass** is the one exception to the drop. A bench
report on 2026-11-16 read "cannot enter settings from the wifi screen
with touch". The bench was RED 3/3: the tap opened the hub in LVGL in
20 ms, but the panel did not show it until the release repaint, 7 s
later. A screen switch means the user is present. So
``moon_ui_screen_switched`` brackets both atomic ``lv_refr_now`` legs
with ``s_hold_pass_switch``, and the switch frame is exempt at both drop
points. ``hold_flush_cb`` forwards its strips (``flush PASSED (hold)``),
and ``moon_panel_draw_wait`` submits them through the live hold.

The periodic repaints (seconds arc, clock row) stay dropped and heal at
the release repaint, by design. The passed frame shares the storm bus
the way the 0x51 ramp steps do. The drain witness and panel watchdog
handle a lost completion. The watchdog's no-mem exception (the sixth
member below) handles the storm's memory squeeze on that same frame.

Where LVGL flushes drop is the one hard-learned constraint of this
design. Dropping a flush inside the panel ``draw_bitmap`` wrapper
instead wedges the board. The esp_lvgl_adapter's ``double_direct``
flush completes its LVGL hand only through the real transaction's
trans-done notify, and even its error path blocks in the notify take.
A dropped flush leaves ``disp->flushing`` set, and the LVGL task spins
in ``wait_for_flushing`` forever. The same proof hammer found this:
IDLE0 WDT spam and a frozen screen.

Writers are never blocked. Parking a writer is the wake-freeze
regression that ``0c35dd7`` cured. A dropped writer advances, and LVGL
keeps drawing into its buffers. On release the UI tick restores the
real flush callback and invalidates the active screen, and one
whole-panel repaint brings panel and screen back in step. The wake's
own brightness restore and the Wi-Fi screen's dim ramp run before the
hold arms, so the transient screen switch keeps its normal traffic.

Two more completion thieves
~~~~~~~~~~~~~~~~~~~~~~~~~~~

The hold alone did not fix the wake. The proof hammer caught two more
thieves in the same window, and the teardown itself raced.

**The associated station.** The first fixed build still stalled on its
first cycle, 4 s after the release. ``wifi_manager_init`` returns with
the STA still associated, and a connected modem's ~300 ms DTIM beacon
wake takes a DMA completion just as the init storm does. So the
airplane state means the modem is down at the seam. The sync task calls
``wifi_manager_deinit`` itself before it stamps the tail. Boot calls it
right after the boot NTP path, so the panel never wakes up to a live
radio.

**The leaking cycle.** Each init/deinit cycle leaked two handler
records into the default event loop, because only the re-init cleanup
branch unregistered ``wifi_event_handler``. The duplicates fired N stray
``esp_wifi_connect`` calls per STA_START, and the largest contiguous
DMA block halved each cycle. By cycle 10 ``esp_wifi_init`` returned
NO_MEM and its ``ESP_ERROR_CHECK`` aborted the board. Deinit now
unregisters on every call, and ``esp_wifi_init`` failures return as
logged errors instead of aborting.

**The racing teardown.** The last panic was a LoadProhibited in
``ieee80211_output_do`` with EXCVADDR 0x18. It was LWIP's DHCP RELEASE,
sent by ``esp_wifi_stop``'s netif-down on the tcpip thread, transmitting
through a softmac the driver task was freeing at the same moment.
Deinit stops the DHCP client while the radio is still up, so the
release goes out over a live ieee80211 and the netif-down ``dhcp_stop``
has nothing left to send. It then lets the tcpip queue drain for one
100 ms beat before ``esp_wifi_deinit`` frees the softmac RAM.

The final proof ran on 2026-11-12 on the same hammer rig: auto-wake
125 s into DEEP, a 5-frame sweep, a connected AP. **Ten consecutive
DEEP→wake cycles produced zero** ``PANEL IO STUCK``, WDT or panic
lines. The largest DMA-capable block settled from 31,744 B at boot to a
stable 15,360 B floor by wake 4 and stayed there. That is well above
what the panel's strip staging needs, since it is allocated once and
per-strip allocs do not hit the heap. The Wi-Fi-side allocs that once
starved now fail gracefully. Transient ~7.5 KB dips during a sync were
driver buffers that the DEEP window hands back.

The P4 runs the same code path as a precaution: its wake storm is the
remote C6's init over SDIO. The knob's render seam stubs both APIs,
because its LEDC backlight has no shared bus lock to wedge.

The settings Wi-Fi scan
~~~~~~~~~~~~~~~~~~~~~~~

The settings Wi-Fi scan is a second completion thief of the same kind,
found the same week. The report on 2026-11-12: "the clock area is blank
white, no digits, after leaving the WiFi password screen". The scan
task's ``esp_wifi_init`` and the active scan steal completions like the
sync does. The bench repro (the ``TEST_SETTINGS_RETURN_SEC`` hook)
logged 400 ``co5300`` write failures in ~3 s, with two strips silently
dropped over exactly the clock row (y 176..214, y 214..252).

Dropped strips stay dropped there. LVGL received "ready" for the held
writes, and nothing invalidated those rows again. (At the time the
spin's direct write covered only the moon window.) The clock row keeps
whatever the last full paint left. The password screen made the bug
routine. Leaving it for the AP list restarts the scan, and the exit to
home then lands the home switch's atomic flush inside the running
storm.

The scan therefore borrows the sync hold through
``moon_ui_panel_traffic_hold_ext``. The hold **follows the scan, not
the screen**:

- ``settings_wifi_screen_refresh`` arms it before ``wifi_scan_begin``,
  with a 45 s cap that covers the four-retry worst case with no APs.
- The call is refcounted. Re-entering the list while an older hold is
  live extends the cap instead of guarding twice.
- The generic UI tick polls ``screens_wifi_scan_hold_poll``. The release
  fires, with the sync path's proven 4 s teardown tail, only once the
  scan task is done, wherever the user has gone meanwhile.
- The release's whole-screen repaint heals everything the storm ate.

Leaving the screen mid-scan does not cut the guard, on purpose. The
first version of the fix released from the settings screen's own tick
and from ``loadScreen``. That re-opened the drop exactly on the
operator's path: an atomic flush into the live storm, with no pending
repaint to heal it.

The bench proof used the same hook with a 2 s dwell, so the home switch
lands mid-scan. The log reads: hold ON 45000, ``-> home`` fires while
held, the scan completes unwatched, the release stamps a 4000 ms tail,
OFF with a repaint queued. It showed zero ``co5300`` failures, zero
dropped strips, no WDT and no hang-watch dump. An earlier "LVGL task
wedges" reading from the hook was a uint32 countdown underflow in the
test hook, not a panel-path fault.

The three figures below draw the lifecycle: first sealed, then opened
at each end. The kickoff arms the hold, the end of the radio session
releases it, and the screen itself touches neither end.

.. graphviz:: ../_graphs/scan-panel-hold.dot
   :alt: The scan hold lifecycle overview
   :align: center
   :caption: The overview. The settings screen arms the refcounted hold (45 s cap; re-entry extends it rather than guarding twice) and starts the scan task, the completion thief. While the hold is live, panel writers are stubbed and ``flush_cb`` answers READY. The generic UI tick owns the release, and the release repaints the whole screen wherever the user went meanwhile.

.. graphviz:: ../_graphs/scan-panel-hold-arm.dot
   :alt: The scan hold arm side
   :align: center
   :caption: Arming. ``settings_wifi_screen_refresh`` calls ``scan_panel_hold_arm()`` before ``wifi_scan_begin``, because the storm starts when the scan task reaches ``esp_wifi_init``. Leaving mid-scan does not cut the guard, on purpose: the operator's path lands the home switch's atomic flush inside the running storm. (The first version of the fix released from the screen's own tick and from ``loadScreen``, which re-opened the drop exactly there.) Bench repro 2026-11-12: ~400 ``co5300`` write failures plus 2 silently dropped strips over the clock row (y 176..214 / 214..252) in ~3 s.

.. graphviz:: ../_graphs/scan-panel-hold-release.dot
   :alt: The scan hold release side
   :align: center
   :caption: Releasing. ``screens_wifi_scan_hold_poll`` is registered before the repaint poll, so one tick sees the release stamp. The guard drops only when ``wifi_scan_in_progress`` is false, with the sync path's proven 4 s ``esp_wifi_stop``/deinit teardown tail. The release queues ``moon_ui_panel_repaint_pending`` → ``lv_obj_invalidate(active)``, which heals every strip the storm ate.

LVGL's flush wait
-----------------

The fifth member sits above the seam, where no hold can reach it:
LVGL's own flush wait. ``wait_for_flushing`` is a non-yielding
``while (disp->flushing);`` spin on whichever task enters it. On the
LVGL task its indev poll dies with the spin, so touch goes dead; the
report was "touch is very unresponsive on the AMOLED". (The boot sweep
task, since removed, also entered it at ``lv_refr_now``.)

The spin is normally unreachable, because the adapter keeps up. A
**lost trans-done hand** makes it permanent. ``disp->flushing`` was
already set when the hold swapped its stub in: the sync screen's own
pre-arm switch flush lost its hand to the very radio session the hold
was armed for. The notify never lands and no mutex is held. The task
WDT only prints, and the panel watchdog cannot see it.

The fix is ``moon_flush_wait_cb``, installed at ``moon_ui_init`` with
``lv_display_set_flush_wait_cb``. It waits on what matters instead of
on the LVGL hand. Every panel writer (adapter flushes, atomic displays,
drain probes) serializes under ``s_panel_mtx``, and
``moon_panel_draw_wait`` consumes the trans-done inside it. So a free
mutex means the flush physically landed.

When the callback returns, LVGL clears ``disp->flushing`` itself and the
refresh pass continues into ``flush_cb``. Under a hold that is the stub,
so the screen heals as the hold design intends. The 2 s cap fires only
on a stuck bus, where it logs and lets LVGL proceed. The healthy path
never runs the callback, because ``wait_for_flushing`` calls it only
while ``flushing`` is still set. The code is shared by the S3 and the
P4. The knob's render seam has no shared bus lock to wedge.

The no-mem squeeze
------------------

The sixth member is neither a stolen hand nor a wedge. The storm
**refuses an allocation**: the strip's own DMA staging. Every PSRAM
strip's transaction bounces through a contiguous 23,300 B internal-RAM
block (``setup_priv_desc``), because the S3's PSRAM is not
SPI-DMA-capable. ``esp_wifi_init`` can hold the internal heap below that
size.

The bench case on 2026-11-17 was "pressing x on the settings crashed
it": exit settings into the sync screen, then touch during the sync. The
switch-frame pass did its job and forwarded the operator's frame under
the hold. But the radio storm had cut the largest free DMA block to
20,480 B, so every submission of every strip was rejected. The
``moon_panel_draw_wait`` tally read ``io errors: 100×0x101``
(``ESP_ERR_NO_MEM``), ``largest-DMA 20480 B``. The bus itself was
provably healthy: each attempt's small CASET/RASET polling writes
completed, and only the bounce failed. Each strip then spent
~1.5–2 s of the 100-attempt cap holding ``s_panel_mtx``. The watchdog's
test take overran 3 s on top, and the board restarted with a false
lost-completion diagnosis.

A wedge and a squeeze are different failures, so the seam tells them
apart by the error code. ``moon_panel_draw_wait`` sets
``s_panel_no_mem`` while all of a rejected strip's attempts are
``ESP_ERR_NO_MEM``. The strip then **rides the storm out** instead of
using up the 100-attempt cap:

- It retries for up to ``PANEL_NO_MEM_RETRY_MS`` (8000). The measured
  init, calibrate, connect and teardown window runs 5–8 s.
- It logs at most one ``strip bounce no-mem (storm pressure) ...
  riding out`` line per 2 s, with the live largest-DMA value.
- The same flag tells the watchdog the holder is healthy. A
  multi-second hold that would end in ``PANEL IO STUCK`` logs
  ``riding out a no-mem strip bounce ... not restarting`` instead, and
  the watchdog keeps watching.

The ride-out cannot chain across a whole panel. At most
``PANEL_NO_MEM_GIVEUP_CAP`` (3) strips may spend the 8 s. Any non-NO_MEM
error clears the flag at once: a lost hand stays a lost hand, owned by
the drain witness, the in-place heal and the budgeted
``drain_recovery``. Past either bound the classic cap returns TIMEOUT
and the watchdog takes over again, so the fourth NO_MEM give-up
restarts as before. The next accepted strip resets the give-up budget,
so one storm cannot use up a later storm's budget.

The bench run of the fix on 2026-11-17 repeated the repro: wake from
deep sleep into the sync screen, then touch during the sync. The switch
frame met the squeeze at the ride-out (``strip bounce no-mem (storm
pressure): task lvgl (y 0..24), largest-DMA 18432 B -- riding out``,
pacing a ~7 s ride). The watchdog logged ``panel mutex held 3000 ms by
task lvgl riding out a no-mem strip bounce (storm pressure, bus
healthy) -- not restarting``. The same hold had previously ended in
``PANEL IO STUCK`` + ``rst:0xc``. The strip was accepted before any
give-up, the sync task ran to its end, and the release repaint healed
the screen with no restart. The code is shared by the S3 and the P4.

The drain verify
----------------

Every sanctioned atomic whole-panel flush on the S3 is followed by a
**drain verify** that proves the last strip's completion arrived. The
member it closes was found on the light-sleep dusk replay, which has
since been removed (:commit:`f7740500`). The discovery bench on
2026-11-13 read "the S3 AMOLED crashed coming back from light sleep via
touch".

The failure works like this. ``moon_tick_cb`` showed each published
dusk frame with the tick's atomic ``lv_refr_now``, while the dusk task
baked the next frame on core 1. ``lv_refr_now`` returns with the
frame's last strip's DMA still in flight. When that one trans-done is
lost (the same driver failure mode), the depth-1 flush queue stays
occupied, and nothing shows it. Nothing touches the bus until the
user's wake runs its atomic pose flush into the occupied slot. On the
bench the loss surfaced right after an atomic whole-panel display: a
dusk frame in the first two ``TEST_AUTO_WAKE_SEC`` hammer captures,
later a boot-sweep last frame and a scan-hold release repaint.

The capture reads cleanly. The last dusk strip was enqueued, then came
~700 ms of quiet. Then every wake strip was rejected on attempt 0
("spi transmit (queue) color failed", task ``lvgl`` per the wrapper's
attribution probe). Each strip spent ~2 s of the 100-attempt retry
loop, and the panel watchdog restarted the board (``PANEL IO STUCK ...
by task lvgl``, ``rst:0xc``). The user saw a ~4.5 s freeze and then a
reboot that looked like a crash.

The fix applies the family's logic one step earlier.
``moon_panel_drain_verify(site)`` waits 20 ms (a strip DMAs in ~10 ms,
so the healthy path is an attempt-0 accept). It then writes one black
**full-width row** at the panel's bottom edge through the real
``s_panel`` handle: ``y 465``, DRAM, 466 px, 932 B, one DMA chunk, the
exact shape of a strip. The bottom edge lies outside every widget, and
black is invisible on AMOLED black. Passing ``NULL`` instead
dereferences the CO5300 panel struct inside ``s_orig_draw``, a core-0
``LoadProhibited`` that the first probe build hit.

The row's shape matters. The original probe was one 2-byte pixel from a
``static const`` buffer in flash (DROM). It was the only color write on
the bus that ``spi_master`` heap-bounces per write, and the only write
whose io callback never fired at any site in any boot (capture 7:
strips 19/19 per frame, probe 0/2). Every earlier "probe accepted" was
real, but its own completion never existed. That is why the witness
below demands the probe's own done, and why the probe first had to
become a DMA-capable single-chunk row.

The write forces the pending trans-done to be consumed now, at the
flush site. If it does not come back (``moon_panel_draw_wait`` rejects
for ~2 s), the log names the site. The recovery the watchdog would run
seconds later, inside the next writer's freeze, runs here instead,
while the panel is dark and the user cannot see it.

The bench showed the probe has to run on every path. The next capture's
first boot lost the boot sweep's last-frame hand: the spin's first
window write was rejected on attempt 0, 120 ms after ``sweep 5/5
shown``. It then lost another after the scan-hold release repaint, with
the watchdog naming task ``moon_spin``. (Those captures predate the
removal of the spin, the sweep and the dusk.) So the helper runs after
every atomic display. The sites in ``moon_ui.c`` are the orbit batch,
the wake's static pose display, the convert and the deferred re-bake
display, the timezone re-gather, the hourly refresh's show in the
bright panel (``drain_verify("hourly")``), and the screen-switch flush
with its fade-in leg. It runs on every build except the P4 (the S3 and the knob); the DPI P4 rejects
legitimately and needs no probe.

Proving the probe's own completion
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

An accepted probe proves the previous write finished, because a depth-1
queue accepts only when it is empty. It cannot prove its **own**
completion, and no chain of probes closes that gap: the next writer that
would prove it is itself the frozen victim. The next capture hit exactly
this. The dusk-replay probe was accepted ~700 ms before the wake. The
wake-join burst then ate the probe pixel's trans-done: the deferred
re-bake task starting on core 1 and the cache-invalidation storm around
it. The wake flush's strip 1 met the occupied queue. The result was the
same 2 s-per-strip freeze one write later, logged as ``last accepted:
lvgl y465..466 @ 1500 ms ago (the culprit)``, with one signature across
three boots.

The proof therefore comes from the driver itself, from the completion
whose loss starts the family: the io's ``on_color_trans_done``. It is a
single slot. The ``esp_lvgl_adapter`` bridge (the default branch of
``PANEL_IF_OTHER``) owns it from ``bsp_display_start``. In the S3's
``NONE`` tear-avoid mode that handler is the display's flush-ready
signal (``display_bridge_v9_handle_vsync`` →
``display_manager_flush_ready`` → ``lv_display_flush_ready``; dummy-draw
off, no TE). Replacing it would wedge LVGL's own refresh loop.

``moon_ui_init`` runs after the adapter, so the witness **chains**
(``moon_panel_witness_arm``):

1. It reads the bridge's ``{fn, ctx}`` from the io's private struct.
   Those two callback fields are pinned to the IDF v5.5.1
   ``esp_lcd_panel_io_spi.c`` layout.
2. It registers its own counting callback through the official
   single-slot API.
3. It forwards every completion unchanged into the bridge's handler.

The witness counts every color completion on the single QSPI
spi_device. Layout drift shows up loudly, never silently. The boot-time
arm test writes one drain row and requires that row's own increment,
under the same serialized discipline as the drain. Either it sees no
increment and leaves the drain accept-only, or it faults at boot on the
bench. (Capture 6 had shown that the old test, which counted any
ambient increment, proved nothing.)

With the counter the drain can prove its probe's own completion. But
the first witnessed builds (captures 6–9) turned the witness into a
deterministic false positive. Probes were accepted while their counter
stayed dead, at exactly the sites that share the bus with other
writers: the spin park during the alarm-ring storm, the switch fade-in,
the screen switch. It never happened at the sites with the queue to
themselves (the sweep frames, 19/19 completions per frame).

Capture 9 settled it with an RTC-FAST mirror and a throttled log on
the ISR side. At a frozen site the **callback side was dead too**, which
ruled out cache blindness in the poller. The mechanism is the io
driver's per-transaction completion flag, ``en_trans_done_cb``. It
lives inside the depth-1 pool *descriptor*, and the next writer
``memset``\ s that slot before reuse (``esp_lcd_panel_io_spi.c``). A
concurrent writer that slips in during the probe's ~10 ms flight (a
fade-ramp 0x51 ``tx_param``, an LVGL strip, a spin strip) recycles the
descriptor under the ISR and silently clears the flag. The accept stays
genuine, because the recycle path puts the io's ``num_trans_inflight``
count off by one. The probe's own callback never fires, and the
following writer is fine. That resolves the apparent contradiction:
accept implies the ISR ran, which implies the callback chained and the
counter incremented, yet no increment came.

The three rules of the drain
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The drain enforces three rules, each learned from a capture:

- **Shape.** The probe is a DMA-capable DRAM single-chunk row (above).
- **Hold.** Under a live panel hold the preceding flush was itself
  dropped: ``hold_flush_cb`` or the shortcut in
  ``moon_panel_draw_wait`` never touched the bus. So the drain does
  nothing. Probing anyway would take the shortcut into a phantom accept
  (the capture-8 hold series). The switch-frame pass is the exception
  (amended in :commit:`4d6914f5` together with the pass). A forwarded
  strip sets ``s_hold_pass_pending``; its trans-done hand is real, and
  the witness runs for it. The bench caught the sync screen's own
  pre-arm wedge healing exactly there. Probes that start healthy submit
  **strict**, bypassing the shortcut, so a hold that begins mid-drain
  cannot produce a phantom accept.
- **Serialization.** The drain holds ``s_panel_mtx`` across the whole
  submit and witness window, and no drain call site already holds it
  (audited). The probe's transaction is then the only io traffic while
  its completion is pending.

The cost is one probe, one 30 ms grace, then the heal: a measured
~53 ms hold (bench 2026-11-15), a fraction of the panel watchdog's
3 s + 3 s. With the queue exclusive, the depth-1 FIFO argument holds.
After the accept only the probe is in flight, so an increment proves its
own completion.

On the bench the increment never comes behind a multi-strip flush.
Every post-flush probe loses its own completion to the recycle race, so
the heal is the normal path, and the witness is built around that. An
earlier two-probe ladder with two 300 ms poll windows cost ~641 ms per
verified flush. The 2026-11-15 trace that exposed it ran on the band
flushes of the bake reveal, since replaced
(:doc:`the compute progress <compute-progress>`). A completion that is
merely late is reaped by the heal's own drain loop, at worst logging a
false "swallowed".

Serialization does not prevent the loss. It makes the witness
airtight, and that lets the drain treat the two failure shapes
differently:

- **A probe that is not even accepted** means a wedged queue. The drain
  restarts at the site, with the panel still dark, before the next
  writer finds out. A per-boot restart budget in ``RTC_NOINIT``
  (magic-checked, 3 restarts) guards it: a regression that turned the
  witness into a boot loop degrades to a working clock instead of a
  restart storm.
- **An accepted probe whose counter stays frozen** means the driver
  cleared the completion flag. The GPSPI ISR has no ``host->polling``
  guard. A completion interrupt still enabled from the strip stream can
  deliver a co5300 per-draw polling transaction's pointer into the
  display device's ret_queue. That puts the io driver's
  ``num_trans_inflight`` off, and its unconditional pool[0] recycle
  clears the in-flight transaction's ``en_trans_done_cb``. The
  verification page's capture-6..10 record has the details. The drain
  heals **in place**: a no-op ``esp_lcd_panel_io_tx_param(io, -1, NULL,
  0)`` runs the driver's own drain loop over all inflight entries and
  re-arms the flush queue. It logs the site and the slot-ownership
  evidence; ``slot MINE`` guards against a stolen single callback slot.
  A truly undelivered completion parks that call in
  ``get_trans_result`` under the panel mutex, and the watchdog restarts
  in 3 s + 3 s, the fallback for a wedge.

While the dusk existed, its wake branch also probed before starting the
pose flush (``wake preflush``), so a loss surfaced at the flush site in
the dark rather than as a freeze and crash in front of the user. The
static wake display today carries the normal post-flush probe.

A healthy probe costs one row write and ~10 ms per site. The de-facto
post-flush cost, through the heal, is ~53 ms. The boot-time arm test
(``moon_panel_witness_arm``) demands the arm row's **own** completion
under the same serialized, strict discipline, and a failure leaves the
drain accept-only with a log line, never silently. The give-up line in
``moon_panel_draw_wait`` names the last accepted write (task, strip
range and age; the probe row is easy to spot at ``y465..466``), so
culprit and victim appear in one line. The watchdog covers every path
the probes do not.

The decision tree below draws the whole witness. Each branch was
learned from a capture (the shapes and holds above), and every dead end
is either an in-place heal or a bounded restart, never a silent wedge:

.. raw:: html

   <pre class="mermaid">
   flowchart TB
     SITE["atomic show site — panel still dark, drain called"] --> HOLDQ{"live panel hold AND no passed strip pending?"}
     HOLDQ -- "yes — preceding flush was itself dropped" --> NOOP["drain no-ops entirely (probing would phantom-accept)"]
     HOLDQ -- "no / switch frame passed, real hand to consume" --> SUBMIT["submit probe strict — single DRAM row, s_panel_mtx held across submit + witness"]
     SUBMIT --> ACC{"probe accepted by the io queue?"}
     ACC -- "rejected — WEDGED queue" --> RST["restart AT THE SITE, budgeted — RTC_NOINIT magic, 3 per boot"]
     RST --> DEGRADE["budget spent — degrade to a working clock instead of a restart storm"]
     ACC -- "accepted" --> INC{"probe's own completion incremented the counter?"}
     INC -- "yes — witnessed in the 30 ms grace, ~10 ms" --> DONE["show proceeds — the frame is provably on the panel"]
     INC -- "frozen — driver ate the flag (the NORMAL path behind a multi-strip flush)" --> HEAL["heal IN PLACE — no-op tx_param(-1) runs the driver's own drain loop, slot MINE logged, ~53 ms total"]
     HEAL --> PARK{"heal parks in get_trans_result — truly undelivered completion?"}
     PARK -- "no — queue re-armed" --> DONE
     PARK -- "yes" --> WDG["panel watchdog restarts in 3 s + 3 s — the honest fallback"]
   </pre>

The 0x51 brightness path
------------------------

The CO5300 has its own hardware brightness, command 0x51 (0–100%),
independent of the pixels. The clock uses it three ways: the
screen-switch fade (:doc:`the animation pipelines <animations>`), the
light-sleep dim, and the deep-sleep backlight off. The dim ramps the
panel to ``UI_LIGHT_SLEEP_DIM_PCT`` = 25% over the fade duration
(:doc:`the clock and sleep machine <clock-sleep>`). Every write goes
through one serialized entry point:

.. code-block:: c
   :caption: components/ui/moon_ui.c (moon_ui_panel_brightness_set)

   esp_err_t moon_ui_panel_brightness_set(int pct) {
       esp_err_t r;
       if (s_ready && panel_hold_live())
           return ESP_OK; /* storm: the 0x51 would ride the same bus; the wake
                           * restored the level BEFORE the hold arms, so nothing
                           * is owed -- and s_panel_pct stays truthful */
       if (s_ready && s_panel_mtx) {
           bool held = s_fade_busy;
           if (!held)
               s_fade_busy = true; /* the 0x51 rides alone (the fade's rule) */
           xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
           r = bsp_display_brightness_set(pct);
           xSemaphoreGive(s_panel_mtx);
           if (!held)
               s_fade_busy = false;
       } else {
           r = bsp_display_brightness_set(pct);
       }
       if (r == ESP_OK)
           s_panel_pct = pct; /* the fade/dim ramps start from the ACTUAL level */
       return r;
   }

``s_panel_pct`` records the actual level, so the ramps start from it.
After a light-sleep dim the panel sits at 25%, and a hard-coded 100→0
fade-out would flash the screen brighter before dimming it. The dim
ramp does nothing when the panel is already at its target.

Panel byte order
----------------

The QSPI io sends 16-bit pixels **MSB-first**, the byte-swapped form of
LVGL's native RGB565. The adapter's bridge pre-swaps the LVGL flush
path (``lv_draw_sw_rgb565_swap`` fires for this panel interface), so
LVGL's strips reach the panel correct. (The spin's direct write
bypassed the adapter and swapped every pixel itself.)

The P4 board (Waveshare ESP32-P4-WIFI6-Touch-LCD-XC) has a MIPI-DSI
panel that wants LVGL-native order. Its adapter bridge does not swap,
because ``lv_draw_sw_rgb565_swap`` fires only for the "OTHER" panel
interface, so the identity is correct there. Getting this wrong is
invisible in the simulator, whose host renderer writes PNGs. On the
panel it swaps every color's red and blue channels: the "the moon looks
teal" bug class.

Where to go next
----------------

- :doc:`The animation pipelines <animations>`: how the fade and the
  orbit's atomic displays use these pieces. The dusk, the free spin and
  the boot sweep were callers until their removal (:commit:`79937e37`).
- :doc:`The compute progress <compute-progress>`: how a bake keeps the
  old frame up and lands the new one atomically.
