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
8-row transfer chunks, the panel mutex and the watchdog.

The panel and the numbers that constrain it
-------------------------------------------

The S3 board's panel is the CO5300: 466×466, RGB565, driven over QSPI.
The driver is the ESP32-S3's **SPI2_HOST** peripheral, which the IDF
calls the "GPSPI" bus. The board is the Waveshare ESP32-S3-Touch-AMOLED-1.75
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
     - the LVGL flush strip size, double-buffered in PSRAM
   * - One chunk (BSP ``max_transfer_sz``)
     - 466×8×2 = **7,456 B**
     - the io driver's transaction size; a strip streams as four
       chunks (3 × 7,456 B + 932 B)
   * - S3 SPI DMA cap
     - **32 KiB per descriptor**
     - a single transfer may not exceed 32,768 B
   * - Largest DMA-capable internal-RAM block
     - ~31 KiB at boot, ~19–23 KiB after a Wi-Fi session
     - each chunk's DMA staging copy must fit in *internal* RAM
   * - PSRAM
     - 8 MB octal, **not SPI-DMA-capable**
     - every PSRAM strip is **staged through
       internal RAM** before the DMA runs

The last three rows explain the design. ``esp_lcd_panel_io_spi`` cannot
DMA from PSRAM on this silicon. For every chunk it copies the data into
an internal-RAM descriptor buffer and then starts the DMA. Two limits
follow:

1. **A chunk must be ≤ 32 KiB**, the DMA descriptor's transfer size.
   The BSP's original ``buffer_height 50`` strip (46,600 B) did not fit.
2. **Each in-flight chunk needs a contiguous internal block for its
   staging copy.** With PSRAM enabled, the S3's internal heap is
   a few hundred KB of a 512 KB SRAM. Stacks, the heap allocator's
   metadata, the LVGL task and the Wi-Fi driver share it.

The chunk, not the strip, sets that block size.
The io driver splits each write into chunks of at most ``max_transfer_sz``.
It sends one CASET/RASET and holds CS across the chunks. The panel
therefore sees one continuous pixel stream.

Why strips are 25 rows
----------------------

The strip height is 25 rows because 50 rows ran out of memory. The
vendored BSP (``components/esp32_s3_touch_amoled_1_75``) shipped with
``buffer_height = 50``. With it, a whole-panel flush of 19 strips of
46,600 B returned ``ESP_ERR_NO_MEM`` partway through. The io driver
could not find a contiguous internal block for the staging copy. With
one strip in flight and the queue full, the next strip's allocation
failed. The fix is two settings in the vendored BSP:

.. code-block:: c
   :caption: components/esp32_s3_touch_amoled_1_75: display init (the two constraints)

   /* bsp_display_lcd_init: the per-transaction CHUNK, not the strip. */
   .max_transfer_sz = BSP_LCD_H_RES * 8 * BSP_LCD_BITS_PER_PIXEL / 8,  /* 7,456 B */
   /* bsp_display_start: the LVGL flush strip. */
   .buffer_height = 25,                                                 /* 23,300 B */

The chunk was the whole 25-row strip until issue #8.
That 23,300 B staging copy failed whenever the largest free DMA block
fell below it.
It did so during ``esp_wifi_init`` (20,480 B) and after every Wi-Fi session (19,456 B).
A clock-label flush during a cold hourly bake then rode out ``ESP_ERR_NO_MEM`` for ~1.8 s (:doc:`/project/history`).
An 8-row chunk stays far under both floors. The extra queue round
trips cost microseconds per strip.

Only the last chunk of a write raises ``on_color_trans_done``.
So the flush-ready hand and the trans-done witness still see one completion per write.
The bench run of 2026-12-02 logged no NO_MEM in 260 s of forced
hourly cycles and Wi-Fi syncs.

The defaults also set ``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH = 1``. With 25
rows and queue depth 1, a whole-panel flush is 19 sequential strips of
four chunks each, one internal-RAM staging copy per chunk. The flush
completes in ~175 ms.

The rule: **keep** ``buffer_height`` **at 25 and the flush queue depth
at 1.** Raising either to go faster brings the NO_MEM back, and it fails
in the worst way. It fails partway through a screen switch. The
screen then shows a half-updated image, and LVGL is left with a failed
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
``s_panel_mtx``, the same mutex the 0x51 brightness writes take. It
holds the mutex through ``moon_panel_draw_wait`` (the accept/reject
retry, below). The panel io's own bus lock serializes the actual transfers.
The mutex keeps this project's code from queueing a 0x51 write behind a
strip that might never complete (the freeze, below).

The atomic whole-panel flush (``moon_ui_screen_switched``) uses the
same path. The synchronous ``lv_refr_now`` drains all 19 strips back to
back through the wrapper. The moon image is stable under ``s_rgb_mtx``,
so no strip can show a mixed frame.

The figure below compares the strip pacing and the staging buffers on
both boards. The S3 uses 25-row strips because its 16 MB board's PSRAM
is not SPI-DMA-capable. Every strip is staged through internal RAM, and
a 466-wide 25-row buffer is 23,300 B. With queue depth 1, one strip is
one buffer and one CS-held write of four 8-row chunks. Each chunk is
far under the 32 KiB SPI-DMA cap. On the P4
the 130-row pacing is a choice. MIPI-DSI has no SPI-DMA ceiling, and the
flush uses the XC BSP's 50-row DPI-DMA buffer. In both panels, only the
moon disk's rows are staged. The black surround never enters a strip.
``docs/tools/gen_strip_staging.py`` draws the figure from the same
constants the code uses.

.. figure:: ../_static/figs/strip_staging.png
   :alt: Two panels side by side: the S3's 400 px moon disk cut into 16 strips of 25 rows, and the P4's 650 px disk cut into 5 strips of 130 rows, each with its stack of staging buffers.
   :align: center
   :width: 100%

   Left the S3, right the P4. The blue box is the moon disk and the thin
   blue lines are the strip boundaries; the two cyan rows are strips
   being staged. The stack to the right is the draw buffers (cyan in
   flight, grey waiting). Amber text gives the size limit.

:doc:`The performance page <../verification/performance>` charts what
these transactions cost on each bus as the bus ladder. It shows the
bytes per refresh against the 32 KiB SPI-DMA cap. It also shows the
raw wire time of one full panel on the QSPI x4 wire against the 33 ms
beat.

Three figures below draw the whole flush path from the code: an
overview, one strip, and the witnesses that guard the bus.

The overview shows who may produce a panel state. Every moon-pipeline
frame reaches the panel as one atomic whole-panel ``lv_refr_now`` under
``s_rgb_mtx`` (``moon_ui_screen_switched``). It is never a composite
of old and new. The one exception is the 0x51 hardware brightness
ramp, which writes no pixels. It drives the fade-to-black screen
switch ``UI_SCREEN_SWITCH_FADE`` and the light-sleep dim and wake
ramp. The
hourly refresh does not use the ramp (:commit:`ee4e3efd`). The old
frame stays up the whole cycle, and the new frame lands atomically in
the bright panel. A computing frame keeps the old frame up for the
whole bake. After each strip the producer records how many rows are
done, and that count drives the seconds-arc progress bar. Recording it
never writes to the panel
(:doc:`the compute progress <../implementation/compute-progress>`).

.. figure:: ../_graphs/flush-path.svg
   :alt: The flush path overview: the atomic rule and the no-pixel brightness exception feed the LVGL draw path, which feeds the BSP strips and the panel, watched by three witnesses.
   :align: center

   Read top to bottom; arrows run the way pixels travel. Blue boxes and
   thick blue edges are the sanctioned pixel path; amber boxes are the
   exception and the witnesses; the grey box is the LVGL draw path. The
   dashed edge is supervision, not data.

The second figure follows one strip from its PSRAM draw buffer to the
panel. The buffer is octal PSRAM (``esp_ptr_dma_capable`` is false
below ``SOC_DMA_LOW``), so every strip is staged. The
``ESP_LV_ADAPTER_PANEL_IF_OTHER`` bridge runs
``lv_draw_sw_rgb565_swap`` so bytes arrive in panel order. The vtable
wrapper takes LVGL flushes, drain probes and 0x51 ramp steps alike
under ``s_panel_mtx``. Its accept retry absorbs the P4 DPI panel's
async-DMA2D ``ESP_ERR_INVALID_STATE`` rejects. The S3's QSPI writes
synchronously, so the first attempt wins.

The strip is ``buffer_height`` 25 rows: 466×25×2 = 23.3 KiB. A 50-row
strip's 32 KiB first chunk exceeds the largest DMA-capable internal
block (~31 KiB). Every full-panel flush would then fail
``ESP_ERR_NO_MEM``.
That is a hardware invariant, not tuning. Staging obeys the 32 KiB
``SPI_LL_DMA_MAX_BIT_LEN`` cap, and the vendored BSP pins
``max_transfer_sz`` to an 8-row chunk of 7,456 B. Each chunk stages its
own internal copy, so a strip needs four small blocks in turn, never
one 23.3 KiB block. The queue depth is 1, because the depth-1
``trans_pool[0]`` descriptor carries the per-transaction completion
flag. That is the slot the lost-completion
family recycles under the ISR.

.. figure:: ../_graphs/flush-path-strip.svg
   :alt: One strip's path: the PSRAM draw buffer, the byte swap, the vtable wrapper, the 25-row strip, the 8-row chunks' internal-RAM staging copies, the depth-1 queue and the QSPI DMA to the panel.
   :align: center

   Read top to bottom; each box is one stage a strip passes. Blue boxes
   are the stages this project's code owns or pins; grey boxes are
   driver and buffer facts.

The third figure shows the three witnesses on ``s_panel_mtx``: the 2 s
flush-wait gate, the 3 s watchdog, and the drain verify. A legitimate
hold is a strip (~10 ms) or a whole-panel flush (<500 ms). Only a stuck
bus crosses the 3000 ms watchdog limit, when the bus lock's REQ/PEND
bit is never cleared. A lost DMA completion freezes ``dev_wait`` at
``portMAX_DELAY`` with no mutex holder. The freeze is silent and
invisible to the WDT. The watchdog replaces the dead screen with a logged clean reboot.

The drain verify (S3 and knob, ``#if !P4``) holds ``s_panel_mtx``
across the whole submit and witness window. No call site already holds
it (audited 2026-11-13). It writes the last panel row and waits a
20 ms lead-in (a strip DMAs in ~10 ms). Then it watches
``s_panel_done_cnt``.
Post-flush probes lose their completion every time. The build
therefore grants one 30 ms grace and heals at ~50 ms. That is a fraction of the
watchdog's 3 s + 3 s.

Accepted but silent means the ISR's ``en_trans_done_cb`` flag was
lost. A stale ``ret_queue`` double-post lets the inflight count run
ahead, and the unconditional ``pool[0]`` memset clears the flag. A
no-op ``tx_param(-1)`` then runs the driver's own drain loop and
re-arms the queue in place. Not accepted at all means a wedged queue
and the budgeted restart at the site, ``drain_recovery``.

.. figure:: ../_graphs/flush-path-witness.svg
   :alt: The three witnesses on the panel mutex: the 2 s flush-wait gate, the 3 s watchdog, and the drain verify with its two outcomes, heal in place or budgeted restart.
   :align: center

   The wrapper on the left feeds the three witnesses. Amber boxes are
   the outcomes that recover a stuck bus: the watchdog reboot, the
   in-place heal and the budgeted restart.

The relay in ``docs/_graphs/buffers-relay.d2``
(:doc:`the architecture <architecture>`) shows who hands pixels to this
path. It shows which leg fills which buffer, and under which key,
before a strip reaches the wrapper. The strip staging and its witnesses are covered
here. :ref:`The guard ladder <guard-ladder-perf>` counts the same three
witnesses against every other guard in the app. The app has two keys
on the clocks, one reentrant-wrapped key on the knob, and no queues
anywhere.
:ref:`The guards sketch <guards-arch>` draws the whole guard family as a
node graph.

The lost-DMA-completion freeze and the watchdog
-----------------------------------------------

The worst failure on this panel is a **silent, permanent freeze that no
WDT catches**. It takes a whole-panel LVGL flush in flight while a
second writer races it on the same bus. (The original repro's racer,
the burn-in spin, is gone; see :doc:`/project/history`.) The root cause
runs in five steps:

1. Every QSPI panel write (LVGL flush strip, drain probe, 0x51
   brightness) goes through the panel io's single ``spi_device``. It
   also goes through the GPSPI **bus lock**, a hardware-managed
   background request.
2. A queued DMA transfer's completion is lost. This is a CO5300 +
   QSPI driver failure mode on this board.
3. The bus lock's REQ/PEND bit is never cleared.
4. Every later ``spi_device_acquire_bus`` (LVGL's next flush, a 0x51
   write) **blocks forever** in ``dev_wait`` (``portMAX_DELAY``). The
   panel mutex stays held the whole time.
5. Two tasks park on one bus lock, with no holder and no timeout. The
   Task WDT does not fire, because parked tasks keep the idle tasks
   running. The screen stops. The coredump shows the tell: two tasks
   parked on the same bus-lock semaphore.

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
  honours the same flag. The ramp's 0x51 writes are therefore the only
  brightness traffic on the panel io. The flag makes 0x51 ramps
  mutually exclusive. It also keeps other brightness writers out of
  the ramp's window.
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
So it gets one owner at a time by construction and a bounded hold
time. A watchdog turns the silent failure into a logged reboot. The
user sees a ~3 s pause and a reboot. Without the watchdog the clock
would stop being a clock. The three layers form the witness cluster in the flush-path overview
above, together with the drain verify. The drain verify separates
in-place heals from budgeted restarts.

.. _display-lost-dma:

The wake-sync storm
-------------------

The fourth member of the family is the Wi-Fi init storm on the wake
path. The three layers held for every field stall except one
deterministic repro. A bench hammer (``TEST_AUTO_WAKE_SEC`` auto-wakes
5 s after the DEEP rung) stalled on every tilt wake from deep sleep.
The log showed ``PANEL IO STUCK`` 4.0–6.3 s into the wake, the panel
watchdog, ``rst:0xc`` RTC_SW_CPU_RST, and no panic.

The thief is not a 0x51 ramp. The wake's on-demand Wi-Fi sync runs
``esp_wifi_init`` in the sync task. That is the full Wi-Fi firmware
load into RAM plus RF calibration on the priority-23 driver task. At
the same time the 10 ms LVGL tick flushes are live on the panel bus.
That storm takes the DMA completion. Three observations confirmed it:

- Boot runs the identical storm before LVGL exists, and it never
  stalls.
- The alarm wake with the moon paused stayed clean.
- Applying the Layer-2 rule to every brightness caller (22c87ad)
  changed nothing. So the flush traffic, not the 0x51, was the racing
  writer.

The fix extends the Layer-2 skip from the fade to the whole storm: the
**sync-storm panel-traffic hold** (``moon_ui_panel_traffic_hold``).

- **Arm.** ``action_start_wifi_sync`` arms the hold right before
  ``wifi_sync_kickoff``, with a 15 s self-healing cap. On the LVGL task
  the arm also quiesces the panel. The stub flush callback goes in one
  tick early. The sync screen's own switch flush therefore reaches the
  bus before the storm. One in-flight DMA then drains under the panel
  mutex, because the hold flags cannot drop a strip that is already
  queued.
- **Release.** ``wifi_sync_task_fn`` first takes the radio fully down
  (``wifi_manager_deinit``, see below). Only then does it release the
  hold, on both outcomes. The kickoff's task-create-failure branch releases
  it too. The release only stamps a 4 s radio-tail drain, and the
  UI-tick poll unfreezes the panel when it expires.
- **While held**, every panel write is dropped. The 0x51 brightness API
  is gated in ``moon_ui_panel_brightness_set``. The fade and dim ramps
  are skipped whole. LVGL flushes drop at a **stub flush callback
  swapped into the display** (``moon_ui_panel_repaint_pending``, polled
  on the UI tick). The swap happens on the task that runs the flushes.

The **switch-frame pass** is the one exception to the drop. A bench
report on 2026-11-16 read "cannot enter settings from the wifi screen
with touch". The bench failed 3 out of 3 runs. The tap opened the hub in LVGL in
20 ms, but the panel did not show it until the release repaint, 7 s
later. A screen switch means the user is present. So
``moon_ui_screen_switched`` brackets both atomic ``lv_refr_now`` legs
with ``s_hold_pass_switch``. The switch frame is then exempt at both
drop points. ``hold_flush_cb`` forwards its strips (``flush PASSED (hold)``),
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
trans-done notify. Even its error path blocks in the notify take.
A dropped flush leaves ``disp->flushing`` set, and the LVGL task spins
in ``wait_for_flushing`` forever. The same proof hammer found this:
IDLE0 WDT spam and a frozen screen.

Writers are never blocked. Parking a writer is the wake-freeze
regression that ``0c35dd7`` cured. A dropped writer advances, and LVGL
keeps drawing into its buffers. On release the UI tick restores the
real flush callback and invalidates the active screen. One whole-panel
repaint then brings panel and screen back in step. The wake's
own brightness restore and the Wi-Fi screen's dim ramp run before the
hold arms. The transient screen switch therefore keeps its normal
traffic.

Two more completion thieves
~~~~~~~~~~~~~~~~~~~~~~~~~~~

The hold alone did not fix the wake. The proof hammer caught two more
thieves in the same window, and the teardown itself raced.

**The associated station.** The first fixed build still stalled on its
first cycle, 4 s after the release. ``wifi_manager_init`` returns with
the STA still associated. A connected modem's ~300 ms DTIM beacon wake
takes a DMA completion just as the init storm does. So the
airplane state means the modem is down at the seam. The sync task calls
``wifi_manager_deinit`` itself before it stamps the tail. Boot calls it
right after the boot NTP path, so the panel never wakes up to a live
radio.

**The leaking cycle.** Each init/deinit cycle leaked two handler
records into the default event loop. Only the re-init cleanup branch
unregistered ``wifi_event_handler``. The duplicates fired N stray
``esp_wifi_connect`` calls per STA_START. The largest contiguous DMA
block halved each cycle. By cycle 10 ``esp_wifi_init`` returned
NO_MEM and its ``ESP_ERROR_CHECK`` aborted the board. Deinit now
unregisters on every call, and ``esp_wifi_init`` failures return as
logged errors instead of aborting.

**The racing teardown.** The last panic was a LoadProhibited in
``ieee80211_output_do`` with EXCVADDR 0x18. It was LWIP's DHCP RELEASE,
sent by ``esp_wifi_stop``'s netif-down on the tcpip thread. It was
transmitting through a softmac that the driver task was freeing at the
same moment. Deinit now stops the DHCP client while the radio is still
up. The release goes out over a live ieee80211, and the netif-down
``dhcp_stop`` has nothing left to send. It then lets the tcpip queue drain for one
100 ms beat before ``esp_wifi_deinit`` frees the softmac RAM.
A stopped client stays stopped across the next ``esp_wifi_start``, so
``wifi_manager_init`` re-arms it with ``esp_netif_dhcpc_start``. Without
that, the default connect handler takes the netif for a static-IP one.
It logs ``invalid static ip`` and the join times out
(:doc:`/project/history`).

The final proof ran on 2026-11-12 on the same hammer rig: auto-wake
125 s into DEEP and a connected AP. **Ten consecutive DEEP→wake cycles
produced zero** ``PANEL IO STUCK``, WDT or panic lines. The largest
DMA-capable block settled from 31,744 B at boot to a stable 15,360 B
floor by wake 4 and stayed there. That is well above what the panel's
strip staging needs. The staging is allocated once, and per-strip
allocs do not hit the heap. The Wi-Fi-side allocs fail gracefully. Transient
~7.5 KB dips during a sync were driver buffers that the DEEP window
hands back.

The P4 runs the same code path as a precaution. Its wake storm is the
remote C6's init over SDIO. The knob's render seam stubs both APIs,
because its LEDC backlight has no shared bus lock to wedge.

The settings Wi-Fi scan
~~~~~~~~~~~~~~~~~~~~~~~

The settings Wi-Fi scan is a second completion thief of the same kind,
found the same week. The report on 2026-11-12: "the clock area is blank
white, no digits, after leaving the WiFi password screen". The scan
task's ``esp_wifi_init`` and the active scan steal completions like the
sync does. The bench repro (the ``TEST_SETTINGS_RETURN_SEC`` hook)
logged 400 ``co5300`` write failures in ~3 s. Two strips were silently
dropped over exactly the clock row (y 176..214, y 214..252).

Dropped strips stay dropped there. LVGL receives "ready" for the held
writes, and nothing invalidates those rows again. The clock row keeps
whatever the last full paint left. The password screen made the bug
routine. Leaving it for the AP list restarts the scan. The exit to home then
lands the home switch's atomic flush inside the running storm.

The scan therefore borrows the sync hold through
``moon_ui_panel_traffic_hold_ext``. The hold **follows the scan, not
the screen**:

- ``settings_wifi_screen_refresh`` arms it before ``wifi_scan_begin``.
  Its 45 s cap covers the four-retry worst case with no APs.
- The call is refcounted. Re-entering the list while an older hold is
  live extends the cap instead of guarding twice.
- The generic UI tick polls ``screens_wifi_scan_hold_poll``. The release
  fires only once the scan task is done, wherever the user has gone
  meanwhile. It keeps the sync path's proven 4 s teardown tail.
- The release's whole-screen repaint heals everything the storm ate.

Leaving the screen mid-scan does not cut the guard, on purpose. A
release from the settings screen's own tick or from ``loadScreen``
would re-open the drop exactly on the operator's path. The result is
an atomic flush into the live storm, with no pending repaint to heal
it. The first version of the fix did that.

The bench proof used the same hook with a 2 s dwell, so the home switch
lands mid-scan. The log reads in order: hold ON 45000; ``-> home`` fires while held;
the scan completes unwatched; the release stamps a 4000 ms tail; OFF
with a repaint queued. It showed zero ``co5300`` failures, zero
dropped strips, no WDT and no hang-watch dump. An earlier "LVGL task
wedges" reading came from a uint32 countdown underflow in the test
hook, not from a panel-path fault.

The three figures below draw the lifecycle: first sealed, then opened
at each end. The kickoff arms the hold, the end of the radio session
releases it, and the screen itself touches neither end. In the
overview, the settings screen arms the hold and starts the scan task,
the completion thief. While the hold is live, panel writers are stubbed
and ``flush_cb`` answers ready. The generic UI tick owns the release.

.. figure:: ../_graphs/scan-panel-hold.svg
   :alt: The scan hold lifecycle: the settings screen arms the hold and starts the scan task; the held state stubs the writers; the UI tick releases the hold and repaints the screen.
   :align: center

   Read top to bottom. Blue boxes are the hold and its two owners (the
   screen arms it, the UI tick releases it); grey boxes are the storm,
   the held state and the healing repaint.

The arm side shows why ``settings_wifi_screen_refresh`` calls
``scan_panel_hold_arm()`` before ``wifi_scan_begin``. The storm starts
when the scan task reaches ``esp_wifi_init``, not when the screen
opens. The grey box at the bottom is the bench repro from above.

.. figure:: ../_graphs/scan-panel-hold-arm.svg
   :alt: The arm side of the scan hold: the screen refresh arms the refcounted hold before the scan kickoff, leaving mid-scan keeps the guard, and the scan's Wi-Fi init is the thief that caused the repro.
   :align: center

   Arrows point from a cause to what it arms or triggers. The amber box
   is the deliberate keep-the-guard rule; the grey boxes are the storm
   and its measured damage.

The release side shows the tick's order. ``screens_wifi_scan_hold_poll``
is registered before the repaint poll, so one tick sees the release
stamp. The guard drops only when ``wifi_scan_in_progress`` is false. It
keeps the sync path's proven 4 s ``esp_wifi_stop``/deinit teardown
tail.
The release queues ``moon_ui_panel_repaint_pending`` →
``lv_obj_invalidate(active)``, which heals every strip the storm ate.

.. figure:: ../_graphs/scan-panel-hold-release.svg
   :alt: The release side of the scan hold: the scan task's in-progress flag feeds the UI tick's hold poll, which releases after a 4 s teardown tail and queues a whole-screen repaint.
   :align: center

   Read top to bottom, one step per box. Blue boxes are the UI tick's
   own steps; grey boxes are the radio flag it watches and the repaint
   it queues.

LVGL's flush wait
-----------------

The fifth member sits above the seam, where no hold can reach it:
LVGL's own flush wait. ``wait_for_flushing`` is a non-yielding
``while (disp->flushing);`` spin on whichever task enters it. On the
LVGL task its indev poll dies with the spin, so touch goes dead. The
report was "touch is very unresponsive on the AMOLED".

The spin is normally unreachable, because the adapter keeps up. A
**lost trans-done hand** makes it permanent. ``disp->flushing`` was
already set when the hold swapped its stub in. The sync screen's own
pre-arm switch flush had lost its hand to the very radio session the
hold was armed for. The notify never lands and no mutex is held. The task
WDT only prints, and the panel watchdog cannot see it.

The fix is ``moon_flush_wait_cb``, installed at ``moon_ui_init`` with
``lv_display_set_flush_wait_cb``. It waits on what matters instead of
on the LVGL hand. Every panel writer (adapter flushes, atomic displays,
drain probes) serializes under ``s_panel_mtx``.
``moon_panel_draw_wait`` consumes the trans-done inside it. So a free
mutex means the flush physically landed.

When the callback returns, LVGL clears ``disp->flushing`` itself and the
refresh pass continues into ``flush_cb``. Under a hold that is the stub,
so the screen heals as the hold design intends. The 2 s cap fires only
on a stuck bus, where it logs and lets LVGL proceed. The healthy path
never runs the callback. ``wait_for_flushing`` calls it only while
``flushing`` is still set. The code is shared by the S3 and the
P4. The knob's render seam has no shared bus lock to wedge.

The no-mem squeeze
------------------

The sixth member is neither a stolen hand nor a wedge. The storm
**refuses an allocation**: the strip's own DMA staging. Every PSRAM
chunk's transaction bounces through a contiguous internal-RAM block
(``setup_priv_desc``). The S3's PSRAM is not SPI-DMA-capable. Until
issue #8 the chunk was the whole 23,300 B strip, and ``esp_wifi_init``
could hold the internal heap below that size. The
8-row chunk (7,456 B) closed the squeeze at its source. The ride-out
below stays as the guard for a heap that ever falls under the chunk.

The bench case on 2026-11-17 was "pressing x on the settings crashed
it". The steps were: exit settings into the sync screen, then touch
during the sync. The
switch-frame pass did its job and forwarded the operator's frame under
the hold. But the radio storm had cut the largest free DMA block to
20,480 B. Every submission of every strip was rejected. The
``moon_panel_draw_wait`` tally read ``io errors: 100×0x101``
(``ESP_ERR_NO_MEM``), ``largest-DMA 20480 B``. The bus itself was
provably healthy. Each attempt's small CASET/RASET polling writes
completed, and only the bounce failed. Each strip then spent
~1.5–2 s of the 100-attempt cap holding ``s_panel_mtx``. The watchdog's
test take overran 3 s on top. The board restarted with a false
lost-completion diagnosis.

A wedge and a squeeze are different failures, so the seam tells them
apart by the error code. ``moon_panel_draw_wait`` sets
``s_panel_no_mem`` while all of a rejected strip's attempts are
``ESP_ERR_NO_MEM``. The strip then **rides the storm out** instead of
using up the 100-attempt cap:

- It retries for up to ``PANEL_NO_MEM_RETRY_MS`` (8000). The measured
  window for init, calibrate, connect and teardown runs 5–8 s.
- It logs at most one ``strip bounce no-mem (storm pressure) ...
  riding out`` line per 2 s. The line carries the live largest-DMA
  value.
- The same flag tells the watchdog the holder is healthy. A
  multi-second hold that would end in ``PANEL IO STUCK`` logs
  ``riding out a no-mem strip bounce ... not restarting`` instead. The
  watchdog keeps watching.

The ride-out cannot chain across a whole panel. At most
``PANEL_NO_MEM_GIVEUP_CAP`` (3) strips may spend the 8 s. Any non-NO_MEM
error clears the flag at once. A lost hand stays a lost hand, owned by
the drain witness, the in-place heal and the budgeted
``drain_recovery``. Past either bound the classic cap returns TIMEOUT
and the watchdog takes over again. The fourth NO_MEM give-up therefore
restarts as before. The next accepted strip resets the give-up budget,
so one storm cannot use up a later storm's budget.

The bench run of the fix on 2026-11-17 repeated the repro: wake from
deep sleep into the sync screen, then touch during the sync. The switch
frame met the squeeze at the ride-out, which paced a ~7 s ride
(``strip bounce no-mem (storm pressure): task lvgl (y 0..24),
largest-DMA 18432 B -- riding out``). The watchdog logged ``panel mutex held 3000 ms by
task lvgl riding out a no-mem strip bounce (storm pressure, bus
healthy) -- not restarting``. The same hold had previously ended in
``PANEL IO STUCK`` + ``rst:0xc``. The strip was accepted before any
give-up, and the sync task ran to its end. The release repaint healed
the screen with no restart. The code is shared by the S3 and the P4.

The drain verify
----------------

Every sanctioned atomic whole-panel flush on the S3 is followed by a
**drain verify** that proves the last strip's completion arrived. It
closes the quietest member of the family: a lost completion that waits
for the next writer. The discovery bench on 2026-11-13 read "the S3
AMOLED crashed coming back from light sleep via touch".

The failure works like this. ``lv_refr_now`` returns with the frame's
last strip's DMA still in flight. That one trans-done can be lost (the
same driver failure mode). The depth-1 flush queue then stays
occupied, and nothing shows it. Nothing touches the bus until the next
writer, for example the user's wake flush, runs into the occupied
slot. On the
bench the loss surfaced right after atomic whole-panel displays,
including a scan-hold release repaint. (The other captures ran on
animations that are since removed; see :doc:`/project/history`.)

A capture reads cleanly. The last strip of a display was enqueued, then
came ~700 ms of quiet. Then every wake strip was rejected on attempt 0 with
"spi transmit (queue) color failed". The wrapper's attribution probe
named the task ``lvgl``. Each strip spent ~2 s of the 100-attempt retry
loop. The panel watchdog then restarted the board (``PANEL IO STUCK
... by task lvgl``, ``rst:0xc``). The user saw a ~4.5 s freeze and then a
reboot that looked like a crash.

The drain applies the family's logic one step earlier.
``moon_panel_drain_verify(site)`` waits 20 ms. A strip DMAs in ~10 ms,
so the healthy path is an attempt-0 accept. It then writes one black
**full-width row** at the panel's bottom edge through the real
``s_panel`` handle. The row is ``y 465``, DRAM, 466 px and 932 B: one
DMA chunk, full-width like a strip. The bottom edge lies outside every widget, and
black is invisible on AMOLED black. Passing ``NULL`` instead
dereferences the CO5300 panel struct inside ``s_orig_draw``. That is a
core-0 ``LoadProhibited``, and the first probe build hit it.

The row's shape matters. Consider a single 2-byte pixel from a ``static const``
buffer in flash (DROM). It is the only color write on the bus that
``spi_master`` heap-bounces per write. Its io callback never fired at
any site in any boot (capture 7: strips 19/19 per frame, probe 0/2).
So its accept proved nothing about its own completion. That is why the
witness below demands the probe's own done. It is also why the probe
is a DMA-capable single-chunk row.

The write forces the pending trans-done to be consumed now, at the
flush site. If it does not come back (``moon_panel_draw_wait`` rejects
for ~2 s), the log names the site. The watchdog would run its recovery
seconds later, inside the next writer's freeze. The drain runs it here
instead, while the panel is dark and the user cannot see it.

The captures lost the hand after several different atomic displays, so
the helper runs after every one. The sites in ``moon_ui.c`` are:

- the convert (``re-bake``, which also lands the wake's static
  display);
- the deferred re-bake display;
- the boot producer's two shows;
- the orbit batch;
- the timezone re-gather;
- the hourly refresh's show in the bright panel
  (``drain_verify("hourly")``);
- the screen-switch flush with its fade-in leg.

It runs on every build except the P4, so on the S3 and the knob. The
DPI P4 rejects legitimately and needs no probe.

Proving the probe's own completion
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

An accepted probe proves the previous write finished, because a depth-1
queue accepts only when it is empty. It cannot prove its **own**
completion, and no chain of probes closes that gap. The next writer
that would prove it is itself the frozen victim. A capture hit exactly this.
A probe was accepted ~700 ms before a wake. The wake-join burst then
ate the probe's trans-done. That burst was the deferred re-bake task
starting on core 1 and the cache-invalidation storm around it. The wake flush's strip 1
met the occupied queue. The result was the same 2 s-per-strip freeze
one write later. It was logged as ``last accepted: lvgl y465..466 @
1500 ms ago (the culprit)``, with one signature across three boots.

The proof therefore comes from the driver itself. It uses the
completion whose loss starts the family: the io's
``on_color_trans_done``. It is a
single slot. The ``esp_lvgl_adapter`` bridge (the default branch of
``PANEL_IF_OTHER``) owns it from ``bsp_display_start``. In the S3's
``NONE`` tear-avoid mode that handler is the display's flush-ready
signal. The chain is ``display_bridge_v9_handle_vsync`` →
``display_manager_flush_ready`` → ``lv_display_flush_ready``, with
dummy-draw off and no TE. Replacing it would wedge LVGL's own refresh loop.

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
arm test writes one drain row and requires that row's own increment.
It runs under the same serialized discipline as the drain. Either it
sees no increment and leaves the drain accept-only, or it faults at
boot on the bench. (Capture 6 had shown that the old test, which counted any
ambient increment, proved nothing.)

With the counter the drain can prove its probe's own completion. But
the first witnessed builds (captures 6–9) turned the witness into a
deterministic false positive. Probes were accepted while their counter
stayed dead. That happened at exactly the sites that share the bus
with other writers: the alarm-ring storm, the switch fade-in, the
screen switch.
It never happened at the sites with the queue to themselves (19/19
completions per frame).

Capture 9 settled it with an RTC-FAST mirror and a throttled log on
the ISR side. At a frozen site the **callback side was dead too**.
That ruled out cache blindness in the poller. The mechanism is the io
driver's per-transaction completion flag, ``en_trans_done_cb``. It
lives inside the depth-1 pool *descriptor*. The next writer
``memset``\ s that slot before reuse (``esp_lcd_panel_io_spi.c``). A
concurrent writer can slip in during the probe's ~10 ms flight: a
fade-ramp 0x51 ``tx_param`` or an LVGL strip. It recycles the
descriptor under the ISR and silently clears the flag. The accept stays
genuine, because the recycle path puts the io's ``num_trans_inflight``
count off by one. The probe's own callback never fires, and the
following writer is fine. That resolves the apparent contradiction.
Accept implies the ISR ran, which implies the callback chained and
the counter incremented, yet no increment came.

The three rules of the drain
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The drain enforces three rules, each learned from a capture:

- **Shape.** The probe is a DMA-capable DRAM single-chunk row (above).
- **Hold.** Under a live panel hold the preceding flush was itself
  dropped. ``hold_flush_cb`` or the shortcut in
  ``moon_panel_draw_wait`` never touched the bus. So the drain does
  nothing. Probing anyway would take the shortcut into a phantom accept
  (the capture-8 hold series). The switch-frame pass is the exception
  (amended in :commit:`4d6914f5` together with the pass). A forwarded
  strip sets ``s_hold_pass_pending``; its trans-done hand is real, and
  the witness runs for it. The bench caught the sync screen's own
  pre-arm wedge healing exactly there. Probes that start healthy submit
  **strict**, bypassing the shortcut. A hold that begins mid-drain
  therefore cannot produce a phantom accept.
- **Serialization.** The drain holds ``s_panel_mtx`` across the whole
  submit and witness window, and no drain call site already holds it
  (audited). The probe's transaction is then the only io traffic while
  its completion is pending.

The cost is one probe, one 30 ms grace, then the heal. The measured
hold is ~53 ms (bench 2026-11-15), a fraction of the panel watchdog's
3 s + 3 s. With the queue exclusive, the depth-1 FIFO argument holds.
After the accept only the probe is in flight, so an increment proves its
own completion.

On the bench the increment never comes behind a multi-strip flush.
Every post-flush probe loses its own completion to the recycle race.
The heal is therefore the normal path, and the witness is built around
that. A
completion that is merely late is reaped by the heal's own drain loop.
At worst it logs a false "swallowed".

Serialization does not prevent the loss. It makes the witness
airtight, and that lets the drain treat the two failure shapes
differently:

- **A probe that is not even accepted** means a wedged queue. The drain
  restarts at the site, with the panel still dark, before the next
  writer finds out. A per-boot restart budget in ``RTC_NOINIT``
  (magic-checked, 3 restarts) guards it. A regression that turned the
  witness into a boot loop then degrades to a working clock instead of
  a restart storm.
- **An accepted probe whose counter stays frozen** means the driver
  cleared the completion flag. The GPSPI ISR has no ``host->polling``
  guard. A completion interrupt still enabled from the strip stream can
  deliver a co5300 per-draw polling transaction's pointer. It lands in
  the display device's ret_queue. That puts the io driver's
  ``num_trans_inflight`` off, and its unconditional pool[0] recycle
  clears the in-flight transaction's ``en_trans_done_cb``. The
  verification page's capture-6..10 record has the details. The drain
  heals **in place**. A no-op ``esp_lcd_panel_io_tx_param(io, -1, NULL,
  0)`` runs the driver's own drain loop over all inflight entries. It
  re-arms the flush queue. The drain logs the site and the
  slot-ownership evidence; ``slot MINE`` guards against a stolen single
  callback slot. A truly undelivered completion parks that call in
  ``get_trans_result`` under the panel mutex. The watchdog then
  restarts in 3 s + 3 s, the fallback for a wedge.

The wake's static display carries the normal post-flush probe.

A healthy probe costs one row write and ~10 ms per site. The de-facto
post-flush cost, through the heal, is ~53 ms. The boot-time arm test
(``moon_panel_witness_arm``) demands the arm row's **own** completion
under the same serialized, strict discipline. A failure leaves the
drain accept-only with a log line, never silently. The give-up line in
``moon_panel_draw_wait`` names the last accepted write: task, strip
range and age. The probe row is easy to spot at ``y465..466``. Culprit
and victim therefore appear in one line. The watchdog covers every path
the probes do not.

The decision tree below draws the whole witness. Each branch was
learned from a capture (the shapes and holds above). Every dead end is
either an in-place heal or a bounded restart, never a silent wedge.

.. figure:: ../_graphs/display-drain-verify.svg
   :alt: The drain verify as a decision tree: from an atomic show site through the hold check, the strict probe submit, the accept check and the completion check, to the show, an in-place heal, a budgeted restart or a watchdog restart.
   :align: center

   Read top to bottom; each diamond is one question. The drain runs
   with the panel still dark. A live panel hold with no passed strip
   pending means the preceding flush was itself dropped, so the drain
   does nothing (probing would phantom-accept). Otherwise it submits
   one strict DRAM row with ``s_panel_mtx`` held across submit and
   witness. Blue boxes are the healthy path: the probe's own
   completion arrives in the 30 ms grace (~10 ms). Amber boxes are the
   recoveries. A rejected probe means a wedged queue and a budgeted
   restart at the site (``RTC_NOINIT``, magic-checked, 3 per boot); a
   spent budget degrades to a working clock instead of a restart storm.
   A frozen counter is the normal path behind a multi-strip flush: the
   heal runs the driver's own drain loop and logs ``slot MINE``,
   ~53 ms in total. A heal that parks in ``get_trans_result`` leaves
   the panel watchdog to restart in 3 s + 3 s.

The 0x51 brightness path
------------------------

The CO5300 has its own hardware brightness, command 0x51 (0–100%),
independent of the pixels. The clock uses it in three ways:

- the screen-switch fade (:doc:`the animation pipelines <animations>`);
- the light-sleep dim;
- the deep-sleep backlight off.

The dim ramps the panel to ``UI_LIGHT_SLEEP_DIM_PCT`` = 25% over the fade duration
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
After a light-sleep dim the panel sits at 25%. A hard-coded 100→0
fade-out would flash the screen brighter before dimming it. The dim
ramp does nothing when the panel is already at its target.

Panel byte order
----------------

The QSPI io sends 16-bit pixels **MSB-first**, the byte-swapped form of
LVGL's native RGB565. The adapter's bridge pre-swaps the LVGL flush
path (``lv_draw_sw_rgb565_swap`` fires for this panel interface).
LVGL's strips therefore reach the panel correct.

The P4 board (Waveshare ESP32-P4-WIFI6-Touch-LCD-XC) has a MIPI-DSI
panel that wants LVGL-native order. Its adapter bridge does not swap,
because ``lv_draw_sw_rgb565_swap`` fires only for the "OTHER" panel
interface. The identity is correct there. Getting this wrong is
invisible in the simulator, whose host renderer writes PNGs. On the
panel it swaps every color's red and blue channels. That is the "the
moon looks teal" bug class.

Where to go next
----------------

- :doc:`The animation pipelines <animations>`: how the fade and the
  orbit's atomic displays use these pieces. Removed callers (the dusk,
  the spin, the boot sweep) are in :doc:`/project/history`
  (:commit:`79937e37`).
- :doc:`The compute progress <compute-progress>`: how a bake keeps the
  old frame up and lands the new one atomically.
