System architecture
===================

.. brief:
   Reader: a firmware developer about to change components/ui or components/moon.
   They already know: C, what an RTOS task and a mutex are, the science section's idea of a bake.
   After this page they can: say which task and core runs a piece of work, which buffer it may write under which lock, and which rules a change must not break.
   Page type: explanation.

This page is the map of the firmware.
It names the tasks and the CPU core each one runs on.
It names the buffers that hold a moon image and the two locks that guard them.
It lists the rules every change must keep.
The other pages of this section refer back to it, so read it first.

The C4 model of the project
---------------------------

The project's C4 model (:doc:`the architecture model <../reference/architecture-model>`)
draws the two outer views of this machine before the firmware's interior.
The system context says who uses the clock and what is external to it;
the container view says what one source tree builds.
The device firmware's layers open further down, as the model's component view.

The system context below has only two kinds of thing outside the clock: the person at the desk and two external systems.
The clock syncs its time from the NTP time service once over Wi-Fi and then turns the radio off.
The NASA lunar dataset is committed to the repository; it is not a live feed.

.. figure:: ../_graphs/c4/syscontext.svg
   :alt: The system context: the owner reads the phase and sets the alarm by touch or dial; the clock syncs its time from the NTP service; the NASA lunar dataset feeds the pipeline.
   :align: center

   The system context (the C4 ``syscontext`` view, D2 source under ``docs/model/c4/``). The middle box is the clock; the person and the external systems sit around it, and each arrow names what crosses the boundary.

The container view below opens the clock's source tree.
One tree builds the device firmware three ways (S3, P4 and knob), and the moon core compiles unchanged into the host simulator.
The asset bake feeds the firmware, the image gate and the docs site.
The gate drives the simulator and scores the same bytes the device boots.

.. figure:: ../_graphs/c4/containers.svg
   :alt: The containers: the device firmware, the asset bake, the image gate, the host simulator, the docs site and the housing pipeline, plus the external NASA dataset and NTP service.
   :align: center

   The containers (the C4 ``containers`` view). Each box is one thing the tree builds or runs; an arrow says which container feeds or drives which, and the external systems sit outside the boundary.

The map in one screen
---------------------

The device has one screen, and a complete moon image takes over a second to compute.
The whole design follows from one demand: the viewer never sees a frame that is half computed or half drawn.

Tasks and cores
   The ESP32 has two CPU cores.
   Core 0 runs the LVGL task (the painter): it draws the screens, reads touch, updates the clock and runs the 50 ms moon tick.
   Core 0 also runs the panel watchdog.
   Core 1 runs every moon bake (about 2 s on the S3), each as its own task.
   A bake never shares a core with the painter, so it cannot stall the screen.
   The network sync task is unpinned.
   See `The tasks and their cores`_.

Buffers
   A producer bakes into the bounce buffer ``s_hourly_gray`` without holding any lock.
   It then publishes in one guarded block: a copy into ``s_frame`` (the complete gray frame) and a colour conversion into ``s_rgb`` (RGB565).
   ``s_rgb`` is the only buffer the screen reads.
   The 4 MB relief gradient cache, built once at boot, feeds every bake.
   See `The buffers and who touches them`_.

Locks
   ``s_rgb_mtx`` (the image key) guards ``s_frame`` and ``s_rgb``.
   ``s_panel_mtx`` (the panel key) guards every transaction on the panel bus.
   See `The guards in one picture`_.

These are the rules a change must keep.
``CLAUDE.md`` in the repository root is the authoritative list; this is the part that concerns the firmware.

1. Every moon-pipeline frame reaches the panel as one atomic whole-panel ``lv_refr_now`` under ``s_rgb_mtx`` (:c:func:`moon_ui_screen_switched`).
   The only exception is the hardware brightness ramp (CO5300 command 0x51, or the P4 backlight), which writes no pixels.
   Two flows use it: the fade-to-black screen switch (``UI_SCREEN_SWITCH_FADE``) and the light-sleep dim.
   See `The atomic-frame invariant`_.
2. A frame that is being computed never rides the ramp.
   The old frame stays up for the whole bake.
   At boot the old frame is the newest stored TF hour, or boot black when the card has none.
   After each strip, the core-1 producer records how many rows are done, and the seconds arc on the home screen shows that count as a progress bar.
   The finished frame lands in one flush in the bright panel (:doc:`the compute progress <compute-progress>`).
3. ``s_frame`` is never written partly.
   Only the bounce buffer is filled strip by strip, so every resting state of the panel is a complete frame, and an aborted bake leaves nothing to repair.
4. The S3's PSRAM (pseudo-static RAM, the large external RAM chip) cannot feed the SPI DMA engine.
   Flush strips are staged through internal RAM, so the BSP ``buffer_height`` stays at 25 and the flush queue depth at 1 (:doc:`the display pipeline <display>`).
5. AMOLED burn-in is an accepted trade-off.
   The S3 shows the moon statically, and a faint burned-in moon is expected.
   Do not add anti-burn-in machinery (rotation, pixel shift) without a new product decision (:doc:`the animation pipelines <animations>`).
6. A Kconfig option set to ``n`` leaves its macro undefined.
   Runtime values go through ``#ifndef``-seeded fallbacks, never through ``#define`` redefinitions of a Kconfig macro.
7. ``managed_components/`` is vendored code: use its public API only and never edit the files.

Two more properties shape the code.
The physics is portable.
The moon core (ephemeris, bake, relief, rotation, the colour table) is a C library with no dependencies.
It compiles unchanged into the device and the host simulator (:doc:`the C core <core-c>`).
Everything specific to a board sits above it: the board shim, the LVGL screens, the panel write path.
The display is also the sleep surface.
Light sleep shows the same frame, dimmed by the same ramp, so a sleep transition is a brightness change and not a separate animation.

Vocabulary
----------

These terms appear throughout the section.
The display terms also have entries in the :doc:`glossary <../glossary>`.

- **Task**: one independently running program.
  The real-time OS (FreeRTOS) switches between tasks so fast that they appear to run at once.
- **Core / pinning**: a core is one physical CPU; the ESP32-S3 has two.
  Pinning binds a task to one named core, which is how the design keeps bakes and the painter apart.
- **Mutex (lock) / critical section**: a key with one holder at a time; everyone else waits.
  The critical section is the code that runs while holding the key.
- **Atomic**: the viewer sees all of a change or none of it, with no visible half-state (glossary: *atomic frame*).
- **Flush / strip**: a flush copies a patch of pixels from RAM to the panel.
  Flushes travel as horizontal strips (25 rows on the S3).
  LVGL's default drain repaints a screen strip by strip, top to bottom, over about a second.
  The atomic rule exists to hide that drain.
- **DMA**: direct memory access, a copy engine that moves bytes without the CPU.
  The S3's SPI DMA carries at most 32 KiB per descriptor and reads only internal RAM, so flush strips are staged there.
- **PSRAM**: the large RAM chip beside the ESP32.
  It holds the frame buffers, but the panel DMA cannot read it directly.
- **LVGL**: the graphics library that keeps the tree of screens, labels and arcs and turns it into pixel writes.
- **Bake / producer**: a bake is the computation of one complete moon frame from the ephemeris and the textures (about 1.3 s).
  The tasks that run bakes (orbit, rebake, hourly, the parallel boot bake) are the producers; they publish into the shared buffers.
- **LUT convert**: the last pipeline step.
  A 256-entry look-up table (LUT) turns each 8-bit gray pixel into a 16-bit RGB565 colour in one pass over the frame (a gather).
  With the observer view on, the same gather is turned by the Moon's parallactic angle for the time zone's reference city (``moon_rotate``).
  The bake stays north-up and the tilt is applied only in this step (:doc:`the observer view <observer-view>`).
- **Relief gradient cache**: the 4 MB array of precomputed terrain slopes, built once at boot and read by every bake.
- **BSP / board shim**: the BSP (board support package) is the vendor's low-level driver for the panel chip.
  The shim (``components/board``) is the project's thin layer that makes the S3 and the P4 look like one machine to the code above it.
- **Panel watchdog (``panel_wdg``)**: the guard task.
  If the panel key is not handed back within 3 s (a wedged bus), it restarts the device instead of leaving a frozen screen (glossary: *panel-io watchdog*).
- **0x51 brightness ramp**: the panel command (CO5300 ``0x51``, or the P4 backlight PWM) that dims or brightens the display without writing pixels.
  That is why the fades fit inside the atomic rule.

How the layers depend on each other
-----------------------------------

Each layer may call only the layers below it, and each owns one kind of knowledge.
``moon`` knows moon pixels, ``ui`` knows screens, ``clock`` knows minutes, ``board`` knows the silicon, and the vendored BSPs know the exact panel chips.
The moon core has no dependencies at all, which is what lets the same source compile into the device and the host simulator.
The shim is the one place where the S3 and the P4 differ; above it, every call site says ``board_panel()``.

The component view below draws these layers.
``main`` brings the board up and starts ``clock``, ``wifi`` and ``ui``.
``ui`` bakes and publishes frames through the ``moon`` core, and ``clock``, ``wifi`` and ``ui`` all write through the ``board`` shim, which drives the vendored BSPs.
The knob is the third build of the same tree (``-D KNOB_BOARD=ON``).
Its ``knob_*`` sibling components answer the board-coupled REQUIREs, while the shared ``clock``, ``wifi``, ``moon`` and ``ui`` compile unchanged (:doc:`the knob display <knob-display>`).

.. figure:: ../_graphs/c4/firmware-components.svg
   :alt: The device firmware component view: main calls clock, wifi and ui; ui bakes frames through the moon core; clock, wifi and ui write through the board shim, which drives the vendored BSPs.
   :align: center

   The device firmware (the C4 ``firmware-components`` view). Each box is one ESP-IDF component; an arrow points from a caller to the component it calls, so calls only ever run downward.

Read the stack top-down: each box calls the boxes below it.
The ``components/moon`` core calls nothing; :doc:`the C core <core-c>` walks it.
The pages that own each layer have the per-file detail:

- the clock files: :doc:`the clock and sleep machine <clock-sleep>`;
- the UI files: :doc:`the animation pipelines <animations>` and :doc:`the clock and sleep machine <clock-sleep>`;
- the core: :doc:`the C core <core-c>`;
- the shim and BSPs: :doc:`the display pipeline <display>` and :doc:`the P4 port <p4-port>`.

The board shim is where the S3 (the Waveshare ESP32-S3-Touch-AMOLED-1.75) and the P4 (the Waveshare ESP32-P4-WIFI6-Touch-LCD-XC, "4C") stop being two codebases.
Every call site sees ``board_panel()`` and ``board_display()``, and only the shim's two implementations know which silicon is underneath.

The tasks and their cores
-------------------------

The device always runs about five tasks on FreeRTOS.
The table lists who runs, on which core, and what each owns.
The design rests on one constraint: the LVGL painter must answer every 50 ms.
So every CPU-bound bake is pinned to core 1 and runs as its own task.
A 2 s bake then cannot stall the tick that shows the previous frame.

On the S3 the BSP pins the painter to core 0 itself (it sets ``task_core_id = 0``).
On the P4 the painter keeps the adapter default of no affinity, and the split rests on the producers' pinning alone.
:ref:`The crew sketch <task-roster-arch>` draws both.

.. list-table::
   :header-rows: 1
   :widths: 18 10 40 32

   * - Task
     - Core
     - Pinned?
     - Owns
   * - ``main`` (app_main)
     - 0
     - no
     - the boot sequence (through ``moon_ui_start`` it starts the core-1 boot producer ``moon_boot``; if that spawn fails, the current phase bakes inline),
       deep-sleep entry
   * - ``LVGL`` (adapter)
     - 0 on the S3; either on the P4
     - S3 yes (the BSP sets ``task_core_id = 0``); P4 no (the
       adapter default ``-1``, "no affinity", passes through)
     - the screen tree, the 50 ms ``moon_tick`` lv_timer, the
       minute-driven clock update, the fade and dim ramps
   * - bake tasks (orbit / rebake / hourly / boot bake)
     - 1
     - yes (pinned; internal-RAM stacks, because ``pvPortMalloc`` is
       ``heap_caps_malloc(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)``;
       only the classify worker ``moon_event`` has a PSRAM stack, via
       ``xTaskCreatePinnedToCoreWithCaps``)
     - ``moon_bake`` per frame into the shared PSRAM buffers.
       ``moon_rebake`` re-bakes the static frame off the LVGL task.
       ``moon_hourly`` produces the hourly frame (a bake or a TF hour-cache fetch).
       ``moon_boot`` (the boot-bake producer, ``moon_boot_bake_task``) owns the whole first frame (:doc:`the compute progress <compute-progress>`).
       It publishes the newest stored TF hour as the old frame (a q90 decode; boot black when the card has none) and waits for the clock sync.
       It then bakes the live now-frame into the shared ``s_hourly_gray`` bounce, which lands as one atomic whole-panel flush over the old frame.
       The tick shows each published frame atomically.
   * - ``panel_wdg``
     - 0
     - yes
     - the panel-io watchdog (:doc:`the display pipeline <display>`): a test take of the
       panel mutex bounded at 3 s, ``esp_restart()`` on overrun
   * - ``wifi_sync`` (background)
     - none
     - no
     - ``wifi_manager_init`` and the SNTP sync, off the LVGL task (this keeps the wake from freezing for 1.7 s, :doc:`the clock and sleep machine <clock-sleep>`)

The Core column splits the crew.
The painter and its watchdog sit on core 0 (on the P4 the painter may run on either core), and every bake producer sits on core 1.
``wifi_sync`` is pinned to neither, because its only job is slow network work out of everyone's way.
The Pinned column says yes exactly where timing matters.
``panel_wdg`` owns a watchdog whose only job is to notice when a task never hands back the panel key.

The bake producers (orbit, rebake, hourly) are pinned to core 1 because a bake is CPU-bound.
The LVGL task (with touch, the minute update and the fade ramps) must never share a core with a bake or a gather.
The S3 BSP enforces the painter's half of that split.
Its comment states the failure mode: "The adapter default (core -1, no affinity) lets FreeRTOS park it on core 1, where the moon bake producer (pinned core 1, priority ``configMAX_PRIORITIES - 3``) starves it" (``components/esp32_s3_touch_amoled_1_75/esp32_s3_touch_amoled_1_75.c``).
The P4's ``main.cpp`` passes ``ESP_LV_ADAPTER_DEFAULT_CONFIG()`` through and overrides only ``task_stack_size = 12288``.
Its painter therefore keeps the adapter default ``ESP_LV_ADAPTER_DEFAULT_TASK_CORE_ID`` (``-1``, no affinity), and the producers' pinning carries the split there.

The pipelines also run as tasks, not on the LVGL task, for a second reason.
A 2 s bake must not block the 50 ms tick; the tick's only pipeline job is to show what the producers publish.

This roster leaves the priorities out.
The full priority ladder, with the knob rows, the band the ``esp_timer`` daemon shares with the producers and each producer's task-watchdog setting, is in :ref:`the scheduler ladder <scheduler-ladder-perf>`.

.. _task-roster-arch:

The crew in one picture
-----------------------

The crew is drawn in the bring-up style: one overview with every box sealed, then one detail sketch per box.
The detail sketches cover the clocks' resident tasks, the on-demand tasks, the knob's tasks, and the silicon they all query.
The arrow legend is the same on every sketch.
Blue is an ``xTaskCreate*`` spawn, dashed grey is a hand-back (a done flag, a published frame, a watermark), and amber is a periodic query to a chip.

The overview below holds three claims.
First, the painter's affinity is per board: the S3 BSP pins it to core 0 (its comment is quoted above), and the P4 passes the adapter default through.
Second, every task stack is internal RAM by definition.
``pvPortMalloc`` is ``heap_caps_malloc(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)`` (``components/freertos/heap_idf.c`` in ESP-IDF).
The one exception is ``moon_event``, created with ``xTaskCreatePinnedToCoreWithCaps`` on ``MALLOC_CAP_SPIRAM``.
``knob_bake`` asks for ``MALLOC_CAP_INTERNAL`` on the same call, because a task that can write flash must not keep its stack in PSRAM, which the flash write disables (:commit:`d7edb36f`, :doc:`/implementation/knob-display`).
Third, the static tasks never exit and every dynamic task deletes itself.
Their priorities are :ref:`the scheduler ladder <scheduler-ladder-perf>`, their resident bytes the :ref:`static footprint <static-footprint-perf>`, and the cadences on the amber arrows :ref:`the silicon ladder <silicon-ladder-perf>`.

.. figure:: ../_graphs/task-roster.svg
   :alt: An overview of the tasks as five sealed boxes (app_main, the painter, the core-1 bakes, the on-demand one-shots, the knob tasks), each joined to a silicon box by cadence arrows.
   :align: center

   The tasks in sealed boxes. Blue arrows are spawns, dashed grey arrows are hand-backs (done flags, published frames), and amber arrows are periodic chip queries labelled with their cadence.

The clocks' sketch below opens the S3 and P4 tasks, which share one source.
At boot, ``bsp_display_start`` runs the adapter's LVGL task (the P4 branch of ``main.cpp``; the S3 falls through ``bsp_display_start``).
``moon_ui_init`` spawns ``panel_wdg`` (stack 4096, priority 3, core 0: "Low priority on core 0: it sleeps 3 s at a time").
It also spawns the classify worker ``moon_event`` (12288, ``MAX_PRIORITIES-4``, core 1, ``MALLOC_CAP_SPIRAM``: "IDLE1 is not WDT-watched, so its ... scan can never trip the watchdog").
``moon_ui_start`` spawns the boot producer ``moon_boot`` (``moon_boot_bake_task``, 12288, MAX-3, core 1) under ``#if !CONFIG_UI_DEMO_MODE``.
This one task owns the whole first frame (:doc:`the compute progress <compute-progress>`).
It publishes the newest stored TF hour as the old frame (a q90 decode into the shared ``s_hourly_gray`` bounce; boot black when the card has none).
It then waits for the clock sync, bakes the live now-frame and lands it as one atomic whole-panel flush over the old frame.
If the producer fails to start, the code falls through to "baking the current phase inline", the synchronous boot bake.

The tick spawns the other two producers.
``moon_hourly_service`` at the tick head spawns ``moon_hourly`` at the hour centre ``hour*3600+1800``; its probe gates on ``hour != s_baked_hour`` or ``CONFIG_TEST_HOURLY_FORCE_S``.
``moon_rebake_request`` spawns ``moon_rebake`` from three tick callers.
They are:

- the degraded hourly probe, when the PSRAM bounce was never allocated;
- ``moon_ui_day_tick``, on a new day or a changed sky-event signature;
- the wake path, when a frame was mid-bake at sleep.

The P4 branch overrides only ``task_stack_size = 12288``, so the P4 painter keeps ``ESP_LV_ADAPTER_DEFAULT_TASK_CORE_ID`` (-1, "no affinity", from the vendored ``esp_lv_adapter.h``).
The hand-backs are not calls.
The producers publish into the shared PSRAM buffers, and the tick's done leg shows the frame as one atomic whole-panel flush.
The classify worker warms the day that the tick reads later.
Two tasks are ghosts.
``moon_orbit`` runs only with ``CONFIG_UI_MOON_ORBIT_ENABLE``, unset in both ``sdkconfig`` and ``sdkconfig.p4``.
``hang_watch`` (``main.cpp``, 6144, priority 5) sits under ``CONFIG_TEST_HANG_WATCH`` and is never shipped.

.. figure:: ../_graphs/task-roster-clocks.svg
   :alt: The clocks' tasks opened: app_main and the LVGL task spawn panel_wdg, moon_event, moon_boot, moon_hourly and moon_rebake; dashed hand-backs return to the painter, and two disabled tasks hang off it in grey.
   :align: center

   The clocks' tasks (S3 and P4). Each box is one task, coloured by its role; blue arrows are spawns, dashed grey arrows hand frames or flags back to the painter, and the dashed grey boxes are tasks compiled out of the shipped configs. ``moon_boot`` exists only without ``CONFIG_UI_DEMO_MODE``; with no card, its old frame is boot black.

The on-demand tasks in the next sketch are one-shots.
Loading the Wi-Fi screen (``action_start_wifi_sync`` in ``components/ui/actions.c``) arms the panel traffic hold first.
Then ``wifi_sync_kickoff`` spawns ``wifi_sync`` (6144, priority 10, unpinned: "6144: wifi_manager_init + the SNTP stack run here").
``wifi_scan_begin`` in ``wifi.c`` spawns ``wifi_scan`` (6144, priority 5).
``alarm_audio.c`` spawns ``play_task`` (6144, priority 4) from the ring start and from the settings preview, one at a time.
All of them delete themselves with ``vTaskDelete(NULL)``.
``wifi_sync`` sets the done flag that "the wake handler (action_wake_screen) consumes (clears)".

.. figure:: ../_graphs/task-roster-ondemand.svg
   :alt: The on-demand tasks opened: loading the Wi-Fi screen starts wifi_sync and the Wi-Fi scan, an alarm ring or preview starts play_task, and each one-shot returns a done flag before it deletes itself.
   :align: center

   The on-demand tasks. Grey boxes are the triggers, teal boxes the one-shot tasks; blue arrows are spawns and the dashed grey arrow is the done flag handed back.

On the knob, the sketch below shows that the renderer has the highest priority (10 > 7 > 5).
``knob_lvgl`` (priority 10, 8 KiB, unpinned) runs the painter, the input device and the 1300 ms software clock tick in one task.
``start_tasks`` spawns ``knob_bake`` (priority 5, core 1, 12 KiB internal RAM, "unregistered from TWDT", ``knob_ui.c``) and ``knob_swap`` (priority 7, 8 KiB, registered: "a watchdog on it is a feature").
``encoder_init`` spawns ``knob_enc`` (priority 5, 3 KiB).
It polls the dial every ``ENC_POLL_MS`` (3 ms, ``knob_board_encoder.c``).
With ``CONFIG_FREERTOS_HZ=100``, ``pdMS_TO_TICKS(3)`` is 0, so the clamp ``poll < 1 ? 1 : poll`` makes it one tick, 10 ms in effect.
``dial_start`` spawns ``knob_dial`` (priority 5, 4 KiB, a 20 ms step plus the dim consumer).
``power_init`` spawns ``power`` (priority 4, 8 KiB).
It runs the 500 ms sleep ladder, the EXT0 dial wake and the EXT1 tap wake on GPIO 9.
The shared-UI rungs load the family sleep screens from this task.
The one-shot ``knob_boot`` (priority 6, 12 KiB) runs the NTP window and arms the screen loads' whole-panel flush.
Its create is checked, because it must fit under the internal-RAM ceiling, and the task logs its own stack high-water mark.
The knob has no IMU (the ``imu`` component's stub ``imu_stub.c`` answers ``ready=false``) and no RTC.
Its 1300 ms tick is synthesized in software ("RTC_POLL_INTERVAL_MS on the clocks is 1300", ``main/main_knob.c``).

.. figure:: ../_graphs/task-roster-knob.svg
   :alt: The knob's tasks opened: app_main spawns the painter knob_lvgl plus the boot, encoder, dial, power, moon and swap tasks; the producer's back buffer flows through the swapper into the painter, and the encoder feeds the dial.
   :align: center

   The knob's tasks. Blue arrows are spawns from ``app_main``, labelled with the spawning call where it is not ``app_main`` itself; dashed grey arrows are lock-free hand-offs (the back buffer and its watermark, the published frame, the encoder count).

The silicon sketch below gives every periodic query its cadence on the wire; :ref:`the silicon ladder <silicon-ladder-perf>` numbers them.
The LVGL input layer reads the touch chip every ``LV_DEF_REFR_PERIOD`` = 33 ms (``read_timer`` in ``lv_indev.c``; 33 in all three ``sdkconfig`` files).
The 1 Hz ``lv_timer`` tilt monitor queries the QMI8658C, which streams at a 1000 Hz output rate, so one query reads one sample in 1000.
While the panel is dark the monitor skips.
The chip then sits in its own Wake-on-Motion mode (in-chip 128 Hz, no host I²C).
The tilt wake is the INT2 toggle on GPIO21 (:doc:`the clock and sleep machine <clock-sleep>`).
The clock tick reads the PCF85063A at 0x51 and the TCA9554's INT pin (``EXIO_RTC_INT_PIN`` = ``PIN_NUM_3``) every ``RTC_POLL_INTERVAL_MS`` 1300 (``main.cpp``).
The P4 leg is compiled out by ``CONFIG_CLOCK_USE_PCF85063A=n``.
The hourly and boot producers (the sketch's "replay") read the microSD card (S3 GPSPI3 sdspi, P4 4-bit SDMMC).
``play_task`` streams to the ES8311 (I²C control and I²S, only while ringing).
The P4's boot and on-demand sync crosses SDIO to the remote C6.
``CO5300``, ``SH8601`` and ``JD9365`` are the three panels of the family.
The knob's CST816S INT line (GPIO 9) is wired but not polled: it is the EXT1 tap wake.
The battery ``lv_timer`` reads ADC1_CH0 (GPIO 1) every 60 s (``battery_ui.c``).

.. figure:: ../_graphs/task-roster-chips.svg
   :alt: The silicon opened: the painter queries the panels and touch chips every 33 ms, the IMU once a second, the RTC every 1.3 s; the bake tasks read the card, wifi_sync talks to the remote C6 over SDIO, play_task drives the codec, and the knob tasks read the dial and the battery ADC.
   :align: center

   The silicon. Task boxes sit on the left and chip boxes on the right; each amber arrow is one periodic query, labelled with its cadence, and the dashed arrow is the P4-only SDIO link.

The buffers and who touches them
--------------------------------

Four pieces of shared memory and two keys carry a frame.
A producer bakes the moon in gray into the PSRAM bounce ``s_hourly_gray`` (8-bit, 160 KB), which no key guards.
It then publishes in one guarded block: a copy into ``s_frame`` (the complete gray frame) and a colour conversion into ``s_rgb`` (RGB565, 320 KB).
``s_rgb`` is the only buffer the screen reads.
The relief gradient cache is the 4 MB array of terrain slopes that every bake reads.

All moon-pipeline buffers are in PSRAM (``MALLOC_CAP_SPIRAM``):

.. list-table::
   :header-rows: 1
   :widths: 16 14 70

   * - Buffer
     - Size (S3, 400 px disk)
     - Writers / readers
   * - ``s_hourly_gray`` (bounce)
     - 400×400 × 1 B = 160 KB
     - the producers write it (TF hour fetch or the bake) outside both
       locks; the publish block copies it into ``s_frame``
   * - ``s_frame``
     - 400×400 × 1 B = 160 KB
     - written only by the whole-frame boot or day-tick bake (inside the image key)
       and by the producers' publish ``memcpy``; read by the LUT convert
       (``moon_fill_rgb_from_frame``, also used by the observer re-gather on a zone change)
   * - ``s_rgb``
     - 400×400 × 2 B = 320 KB
     - the LUT convert writes it (RGB565, one gather from
       ``s_frame``); LVGL reads it as the moon image
       (``s_dsc.data``)
   * - relief gradient cache
     - 2048×1024 × 2 B = 4 MB
     - built once at boot (``moon_relief``), read by every bake

Two locks order all of it:

.. list-table::
   :header-rows: 1
   :widths: 16 30 54

   * - Lock
     - Serializes
     - Held for
   * - ``s_rgb_mtx``
     - every reader and writer of ``s_rgb`` and ``s_frame`` (the
       whole-frame boot bake, the publish block, the orbit row sweep,
       the static LUT convert, the atomic ``lv_refr_now``)
     - one guarded block: a boot bake, a publish memcpy and gather, a
       LUT gather, or the whole-panel flush
   * - ``s_panel_mtx``
     - every QSPI or DSI panel transaction: LVGL flushes (through the
       ``draw_bitmap`` wrapper), the 0x51 brightness writes (fade,
       dim, backlight)
     - one strip (~10 ms) or one 0x51 ramp step

``s_rgb_mtx`` answers "who may read the image"; ``s_panel_mtx`` answers "who may touch the panel bus".
They guard different resources on purpose, and the producers use the split.
The expensive leg (the TF hour fetch or the ~1.5 s bake) runs into the bounce with no key held.
A producer takes ``s_rgb_mtx`` only for the short publish block (the ``memcpy`` and the RGB565 gather) that replaces ``s_frame`` and ``s_rgb``.
The publish comment in the code states the contract: "s_rgb_mtx held; no flush here (the tick shows it)".
The tick then holds the image key for its one atomic ``lv_refr_now`` and takes the panel key strip by strip.
Because the expensive leg needs neither key, the next bake and the current flush run at the same time.

The boot and day-tick bake is the one shape that holds the image key across the whole bake.
It writes ``s_frame`` directly, and at boot no frame is in flight whose painter could be kept waiting.

How a frame is handed over
--------------------------

The two sketches in this section draw the hand-over from bake to screen.
Every quote in them is read from ``components/ui/moon_ui.c``, and for the relief builder from ``components/moon/esp/moon_esp_assets.c``.
In the first sketch, the core-1 producers bake into the bounce without a lock ("12 KB stack (the bake's era chain …), core 1 (IDLE1 unwatched), same shape as moon_rebake_task").
Their expensive leg is the TF hour fetch or the ~1.5 s bake, with the write-through to the card on store.
``s_hourly_gray``, the code's "fetch/bake bounce", is the buffer no key guards.
The boot producer (``moon_boot``) reuses it for both its legs: the newest stored hour it publishes as the old frame, and the now-bake that lands over it.
``s_frame`` is "NEVER the partial side".
Only the publish ``memcpy`` writes it: the hourly task, and the boot producer's old frame and final now-frame through ``boot_publish``.

The ghost box is the other shape.
The day-tick, orbit and time-zone re-gather bakes run the whole bake inside the image key (``moon_bake_epoch``, ``moon_convert_to_rgb``).
Their synchronous boot leg (demo mode, or the task-create fallback) runs on the 3.5 KB main task.
A synchronous whole-panel ``lv_refr_now`` would overflow that stack ("the 3.5 KB stack rule"), so the LVGL task paints it instead.

The relief cache feeds the bake one packed cell per bake pixel.
It is built once at boot from one 2 MB ``esp_partition_read`` ("vs ~4 s for 1024 row reads").
The transient buffer is then freed: "steady-state relief memory is the one 4 MB packed array alone".
``s_rgb`` is the only buffer the screen reads, through ``s_dsc.data``.
The publish contract in one line: "``s_rgb_mtx`` held; no flush here (the tick shows it)".
The strip staging and the witnesses are in ``docs/_graphs/flush-path.d2`` (:doc:`the display pipeline <display>`).
The core's data flow into the bounce is ``docs/_graphs/moon-core-flow.d2`` (:doc:`the C core <core-c>`).
The same buffers counted in pixels (bake square, panel square, one DMA transaction) are :ref:`the pixel ladder <pixel-ladder-perf>`.

.. figure:: ../_graphs/buffers-relay.svg
   :alt: The hand-over in sealed boxes: the core-1 bake writing the bounce without a lock, one publish block under the image key, the atomic show, and every panel write passing the panel key through the wrapper.
   :align: center

   The hand-over from bake to screen, read top to bottom. Each box is a buffer or a stage; an edge label names the step and the key it holds. The dashed box is the whole-bake-under-the-key shape.

The second sketch opens the painter's side: the 50 ms tick (``MOON_TICK_MS``).
The done legs read their flags at the tick head: ``moon_hourly_finish``, the boot producer's show of the old frame and the final now-frame, and the deferred re-bake.
Each calls ``moon_invalidate_all``, then one atomic whole-panel ``lv_refr_now`` inside the image key, then the drain witness.
There are 8 call sites with 9 site names: "re-bake", "boot now-frame" / "boot old frame", "rebake", "orbit batch", "tz re-gather", "hourly", "switch fade-in" and "screen switch".
The legs commit on show: ``s_baked_hour`` and the event are set only after the flush landed.

The compute watermark (``moon_bake_progress``) publishes ``s_compute_pub`` under the image key once per ``MOON_COMPUTE_ROWS`` strip, 13 rows on the P4 and 10 on the S3.
The code says why: "the mutex orders the watermark against the screens' reads".
The screens read it through ``moon_ui_compute_active`` and ``moon_ui_compute_progress``, plain flag reads that drive the seconds arc with no key and no flush.
The producer "NEVER touches the panel".
The old frame (or the boot black) stays up for the whole bake, and the finished frame lands as the done leg's one atomic flush.

The no-pixel leg is the 0x51 ramp.
In the screen-switch fade-in (``moon_ui_screen_switched``), the flush lands while the panel is still black and the ramp brings it back afterwards.
The ramp gives the panel key back before the flush.
The code warns why: "the flush strips take the panel mutex in the draw_bitmap wrapper (per strip — taking it here as well would self-deadlock: the mutex is non-reentrant and the wrapper IS the flush's panel path)".

The knob builds none of this.
Component ``ui``'s ``CMakeLists.txt`` empties ``UI_BOARD_SRCS`` under ``KNOB_BOARD``, so ``moon_ui.c`` is excluded wholesale.
The knob's seam has its own double buffer ``s_buf[2]``, 2×360²×2 B (``knob_moon_render.c``).

.. figure:: ../_graphs/buffers-relay-painter.svg
   :alt: The painter's side opened: the done legs with the drain witness and commit-on-show, the lock-free compute watermark driving the seconds arc, and the 0x51 ramp that writes no pixels while the panel is black.
   :align: center

   The painter's side. The three upper boxes are the tick's legs and the two lower boxes the keys; a solid edge takes a key, and the dashed edges mark a read that needs no key and a ramp that writes no pixels. Each done leg reads its flag and calls ``moon_invalidate_all`` before the flush. The watermark moves once per ``MOON_COMPUTE_ROWS`` strip (13 rows on the P4, 10 on the S3).

.. _guards-arch:

The guards in one picture
-------------------------

The hand-over above says who may hold which key, and when.
This set of figures counts the keys.
Every synchronization object the app owns is a node, every take or wait site is an edge labelled with its timeout, and every lock-free hand-off is a dashed edge.
``docs/tools/gen_perf_locks.py`` re-checks the whole census when it draws the figures, and fails if any count changes.
The census is three mutex creations, two event groups, one task-notify pair, four SEQ_CST fences, and zero ``xQueueCreate`` calls in app code.

The overview below puts that census at the head and three ownership stories under it: the clocks' two keys, the knob's one key, and the hand-offs that need no key.
Every edge was read from the live source with comment-stripped greps, as for the crew sketch.
The same census as bars is :ref:`the guard ladder <guard-ladder-perf>`, and the tasks that hold the keys are :ref:`the crew sketch <task-roster-arch>`.

.. figure:: ../_graphs/guards.svg
   :alt: The synchronization census at the top, feeding three sealed boxes: the clocks' two keys, the knob's one wrapped key, and the lock-free hand-offs.
   :align: center

   The guards in sealed boxes. The top box is the census; each arrow is labelled with the number of keys its box owns, and each box opens into one of the sketches below.

``moon_ui_init`` creates the clocks' two keys together (S3 and P4, one ``moon_ui.c``) and installs the ``draw_bitmap`` wrapper right after.
All eighteen image-key takes are ``portMAX_DELAY`` ("a publish block never fails": a publish block is a memcpy and a gather, never a bus wait).
The nine panel-key takes are the app's whole timeout policy:

- the wrapper waits forever;
- the two 0x51 legs ``fade_ramp`` and ``brightness_set`` wait forever (the wrapper's BSP delegate is the panel's own ``s_orig_draw``);
- the traffic-hold quiesce is bounded at 500 ms;
- ``moon_flush_wait_cb`` is bounded at 2 s ("observed quiescence only"), and the witness arm (``moon_panel_witness_arm``) takes the key;
- the drain verify waits forever;
- the watchdog probe is bounded at 3 s.

The S3 builds all nine; the P4 builds eight, because ``drain_verify`` is ``#if !defined(CONFIG_BOARD_P4)``.
The keys have a one-way order: no panel-key take ever nests an image-key take.
``moon_ui_screen_switched``, the one function that needs both, takes them one after the other: panel, give, then rgb.

The drain verify holds the panel key across the whole submit-and-witness window ("no drain call site holds it").
The hold measures about 50 ms: one 30 ms grace, then the immediate heal, which is the normal path behind a multi-strip flush.
A completion that was accepted but never signalled heals in place through ``tx_param(io, -1)`` ("runs the driver's own drain loop over ALL").
The watchdog is the last resort.
It is created in ``moon_ui_init`` (priority 3, core 0: "Low priority on core 0: it sleeps 3 s at a time"), and its take is "the ONLY work".
On a timeout it names the holder through ``xSemaphoreGetMutexHolder`` and restarts with "PANEL IO STUCK".
The strip staging and the witnesses are in ``docs/_graphs/flush-path.d2`` (:doc:`the display pipeline <display>`).

.. figure:: ../_graphs/guards-keys.svg
   :alt: The clocks' two keys opened: nine asking sites with their timeouts on the edges to the image key and the panel key, a one-way dashed order between the keys, and the watchdog probe in red.
   :align: center

   The clocks' two keys. Grey boxes are the asking sites and the two purple boxes the keys; each edge carries its timeout, the dashed grey edge is the one-way key order, and the red box is the watchdog probe.

The knob has one key.
``s_lvgl_mux`` is created in the knob's ``main/main_knob.c`` and handed into the seam (``knob_ui_set_lvgl_lock``).
The power ladder gets the same reentrant lock and unlock pair through ``power_set_lvgl_lock``.
The component cycle forbids a direct ``REQUIRES``, so the pair is passed as functions.
``knob_ui.c`` owns the only physical take (``portMAX_DELAY``) inside a holder-and-depth wrapper, because "a FreeRTOS mutex is NOT recursively takable by its owner".
A re-entry from the same task is ``s_lvgl_depth++``, and an unlock from a task that does not hold the key logs and is ignored.
The eighteen entries sit in five files:

- 7 inside ``knob_ui.c``: the last-frame lander's flush, the swap task's apply, ``invalidate_all``, the [BF] probe, ``show_no_time`` and ``show_moon``'s caption;
- five in ``main/main_knob.c``: the painter's park loop (held across ``lv_timer_handler`` for 10–20 ms), the transient Wi-Fi arm, the two modem-sleep swaps and the alarm wake;
- the dial commit in ``knob_dial.c``;
- the seam's two legs in ``knob_moon_render.c`` (refresh and home dim);
- the ladder's three rung legs in ``power.c`` (deep arm, un-dim, dim).

The knob has no panel key.
``moon_ui.c`` is excluded wholesale: component ``ui``'s CMakeLists empties ``UI_BOARD_SRCS`` under ``KNOB_BOARD``.
The seam that implements ``moon_ui.h`` has no mutex at all, and its ``moon_ui_init`` is a shim (``knob_moon_render.c``).

.. figure:: ../_graphs/guards-knob.svg
   :alt: The knob's single key opened: eighteen wrapper entries in four grouped nodes funnel into a holder-and-depth wrapper and its one physical take on s_lvgl_mux, with a depth self-loop.
   :align: center

   The knob's one key. The grey boxes group the entry sites by file; every entry arrow ends at the wrapper, whose self-loop is the depth count, and one arrow from the wrapper is the single physical take.

The last sketch shows the hand-offs that need no key.
``s_sntp_event_group`` (``clock_sntp.c``) sets ``SNTP_SYNC_BIT`` and waits for a time the caller chooses.
The clocks' boot fix and wake fix both pass ``CONFIG_CLOCK_NTP_TIMEOUT_MS`` 10000 (``clock.c`` and ``actions.c``); the knob's boot fix passes 20000 with a 2 s retry (``main/main_knob.c``).
``s_wifi_event_group`` (``wifi.c``) sets CONNECTED or FAIL and waits for 8 s (``WIFI_CONNECTION_TIMEOUT_MS``).

The four SEQ_CST fences are the knob's lock-free publish, all in ``knob_ui.c``:

- the producer's ``s_pub`` fence ("publish/acquire ordering across cores … the buffer/caption writes must be visible before the counter move");
- the same fence before ``s_pub++`` on the observer re-gather publish (the ``moon_regather`` path);
- the swap reader's fence ("pair with the producer's publish fence");
- the watermark owner-clear fence (the seam's torn-pair rule: the owner flag clears after the last watermark read can land).

The per-row watermark needs no fence of its own.
The seam reads only the completed-row count, never a partial prefix.
The ``s_pub`` fence orders the finished buffer ahead of the publish counter.

The app's one task-notify pair is the day-scan doorbell: ``moon_event_classify_here`` rings ``xTaskNotifyGive(s_event_task)``, and ``moon_event_task`` blocks on ``ulTaskNotifyTake(pdTRUE, portMAX_DELAY)``.
App code calls ``xQueueCreate`` zero times.
The vendored BSP's transaction queue is not ours: ``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH`` = 1 (S3 header, used in the BSP's flush; the 32 KiB SPI DMA rule).
The adapter's LVGL mutex is vendored too, and the app takes it exactly once, ``bsp_display_lock(-1)`` in ``main.cpp``.
``main.cpp`` takes it before the boot backlight write, because ``moon_ui_init`` has not armed ``s_panel_mtx`` yet.
A backlight write racing the adapter's first flush on the one QSPI device aborted in ``spi_device_release_bus`` ("polling can't get buslock").

.. figure:: ../_graphs/guards-flags.svg
   :alt: The lock-free hand-offs opened: the SNTP and Wi-Fi event groups with their bounded waits, the four SEQ_CST fences, the one task-notify doorbell, the zero-queue check and the two vendored locks.
   :align: center

   The hand-offs that need no key. Blue boxes are the two event groups with their bounded waits; the grey boxes are the fences, the task-notify doorbell and the zero-queue check, and the dashed box holds the two vendored locks. The knob's 20 s SNTP wait also retries every 2 s.

The atomic-frame invariant
--------------------------

The screen never shows work in progress.
A frame is either not yet shown or fully shown, never half drained.
LVGL's default behaviour is the danger.
It repaints asynchronously in 25-row strips, top to bottom, over about a second, so any moment inside a screen switch would show a mix of old and new.
The fix is one synchronous burst: a single ``lv_refr_now`` while holding the image lock.

Every moon-pipeline frame reaches the panel as one atomic whole-panel display.
On the LVGL path that means one ``lv_refr_now`` under ``s_rgb_mtx`` (:c:func:`moon_ui_screen_switched`).
LVGL renders the new screen (moon image, labels, seconds arc) into its draw buffer and flushes it to the panel in one synchronous burst.
A strip from the old screen and a strip from the new one never coexist.
Without the rule, a screen switch would wipe down the panel over a second; with it, a switch looks like a switch.

There is one exception, and it is a property of the panel, not of LVGL: the hardware brightness ramp (CO5300 ``0x51``, or the P4 backlight PWM), which writes no pixels.
Two flows use it:

1. The fade-to-black screen switch (``UI_SCREEN_SWITCH_FADE``).
   The switch ramps the panel's hardware brightness (CO5300 command 0x51) to 0, writing no pixels during the dim.
   It then runs the one atomic flush while the panel is black and ramps the brightness back.
   The atomic flush still happens; it happens while nothing is visible (:doc:`the animation pipelines <animations>`).
2. The light-sleep dim (the same ramp to the sleep floor and back).
   Entry ramps the panel down to ``UI_LIGHT_SLEEP_DIM_PCT`` with the static dim frame up, and a wake or an alarm ring ramps it back.
   Neither leg writes pixels (:doc:`the clock and sleep machine <clock-sleep>`).

A frame being computed is not an exception.
The panel keeps the image it already has.
That is the old frame (at boot the newest stored hour, or the knob's saved frame), or boot black or the pre-frame caption where nothing is up yet.
The seconds arc shows the bake's progress, the count of rows done, as a progress bar.
Every image that lands is one atomic whole-panel flush (:doc:`the compute progress <compute-progress>`).

Everything else that shows moon content obeys the rule.
At boot the newest stored hour (the boot producer's old frame) lands in one atomic flush, and the finished current-phase bake lands in one atomic flush over it.
The boot producer reads the stored hour off-panel on core 1 and uses the same atomic show path as the hourly refresh.
The orbit re-bake, when enabled, lands its whole converted frame in one atomic flush.
The home moon is plain LVGL, shown static; every moon frame takes the atomic ``lv_refr_now`` path.
Earlier pipelines that wrote to the panel in other ways are recorded in :doc:`/project/history`.

Why the invariant is worth two locks
------------------------------------

A torn frame does not crash anything, which is what makes it dangerous.
The result would be the top 200 rows of one phase over the bottom 200 rows of the previous one.
Both halves are real moon pixels, so the image looks plausible and nothing in the logs complains.
On a moon-phase clock, showing the wrong moon is a broken product.
The locks turn "the screen shows a consistent image" from a race into a guarantee.

The rule costs little while the pipeline is idle.
Its price is two mutexes and a ``draw_bitmap`` wrapper on the panel (:doc:`the display pipeline <display>`).
A watchdog task adds the last part: it restarts the device if a panel transaction ever waits forever on the QSPI bus lock (:doc:`the display pipeline <display>`).

Where to go next
----------------

- :doc:`The C core <core-c>`: what a bake computes, and why the same code runs on the host.
- :doc:`The display pipeline <display>`: how a frame crosses the 32 KiB DMA path, and the guards on the panel bus.
- :doc:`The animation pipelines <animations>`: the hourly refresh, the boot presentation and the fade, built on these rules.
