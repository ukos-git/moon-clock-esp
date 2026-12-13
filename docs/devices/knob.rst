The Knob board
==============

.. brief:
   Reader: a developer working on the knob firmware or its port to the shared screens.
   They already know: the family's other two boards, the build system.
   After this page they can: build, flash and understand the knob's seams, dial and battery path.
   Page type: reference (board page).

The knob runs the moon-display firmware on the bench, built from the clock's shared components.
The knob build is an esp32s3 target of the same tree, selected by ``-D KNOB_BOARD=ON`` (:doc:`the build system <../reference/build-system>`).
It boots its QSPI panel, loads the pre-baked moon assets into PSRAM and renders the physical moon.
This page records the board's hardware, the bench-observed facts the port started from, and the firmware's seams, dial and battery path.

Status
------

The knob is the third board of the moon-clock family, and it reached the moon display through the K7 milestones:

- K7a: the asset target, with the image gate green;
- K7b: the static frame;
- K7c: the sky-event tint and the day tick;
- K7d: SNTP time, with ``no time`` on glass while the board has no trusted time;
- K7e: the idle ladder and the EXT0 dial wake.

The build compiles the clock's shared ``components/{clock, ui, wifi, moon}`` alongside the knob's own ``knob_*`` components.
The ``board`` and ``imu`` shims resolve to the knob's rows (:commit:`d96fdaff`).
The shared home screen runs over the ``knob_moon_render.c`` seam with the generated ``fonts_knob/`` tier.
It shows the moon image, the split-flap HH:MM, the alarm row and the seconds arc.

The idle ladder dims to the clocks' light-sleep look: LEDC at 25 % and the clock widget at 20 %.
A fixed alarm rule shows across real deep sleep through the internal RTC TIMER wake.
The alarm is silent, because the build drives no codec.

The settings surface works without touch.
The hub ring, the alarm screen, the rollers, the WiFi list and the wheel keyboard each carry one edit cursor that the dial steps.
A tap on the background commits the cursor through the native handlers (:ref:`dial-semantics-knob`).
The WiFi list is an ``lv_roller`` in the 37 px SSID font, so the dial rolls the list; label rows read too small on the 1.8" panel.
The range handles of the weekday arc are dial-stepped too.
So a full rule (hour, minute, start and end day) can be set with dial and tap, and the native handler saves it into ``/spiffs/alarm.txt``.

The battery overlay on the home screen reads GPIO 1 behind the divider, on a placeholder LiPo calibration (:commit:`e9fbd623`).
It is a small status-bar icon at the bottom centre: a capsule, a nub, a fill and a bolt drawn by a docked-USB heuristic.
The multimeter check that would give it real numbers is still open.

The knob has no companion-input role: no code in the repo sends UDP frames to drive the clock's screens, and the clock has no listener (:doc:`the design history <../project/history>`).

What it is
----------

The Waveshare ESP32-S3-Knob-Touch-LCD-1.8 (`product page <https://www.waveshare.com/esp32-s3-knob-touch-lcd-1.8.htm>`__) is a 1.8-inch round LCD with a rotary encoder around it.
It is a dual-MCU board:

.. list-table::
   :header-rows: 1
   :widths: 26 74

   * - Chip
     - Role
   * - ESP32-S3R8
     - the app MCU: panel, touch, rotary encoder
   * - ESP32-U4WDH
     - the knob-side MCU, a programmable ESP32-class SoC (classic-ESP32
       core: Wi-Fi/BT, dual-core 240 MHz), not a plain bridge chip. The
       schematic gives it its own encoder (EC2), its own I2S feed to the
       DAC, and the CH340-family UART bridge that is the board's working
       USB side

The board has one USB-C receptacle, and the plug orientation selects the MCU.
The Waveshare wiki (read 2026-11-07) calls it *"Bidirectional Switchable for ESP32-S3/ESP32"*: *"the two insertion orientations of the Type-C plug connect to different download channels"*.
One plug rotation reaches the U4WDH (the channel the bench confirmed), and the other reaches the ESP32-S3.
The wiki's recovery advice is "if programming fails, flip the Type-C plug".
The S3 side also has a manual download mode: *"press and hold the button, power on again to enter download mode"*.

The wiki's back-side callout list names two user controls: a power button (item 5) and an ESP32-S3R8 BOOT button (item 7).
Both sit on the back of the board, where the download-mode entry ("press and hold the button, power on again") happens.
The front has no button, only the dial.
There are two encoders, one per MCU ("acting on ESP32S3 and ESP32 respectively"), so each chip reads its own encoder, and neither knob is a push-button.

In this project the knob is a family board running the full app (the K7 milestones, then phases P0 to P4).
The shared home screen, the settings hub and the sleep, timezone, WiFi and alarm screens compile in verbatim.
Touch works everywhere natively, and the dial adds a one-cursor edit path: a detent steps the screen's cursor and a tap commits (:ref:`dial-semantics-knob <dial-semantics-knob>`).

The dial has two more jobs, both from K7e:

- On every screen but home, a detent counts as activity for the idle ladder.
  On home the dial is the brightness control, at 5 % per detent and floored at the ladder's dim rung; there a detent is deliberately not activity.
- After deep sleep, the dial is the wake input (EXT0 on its A channel).

A screen press is an ordinary home or hub touch.
The two clock boards and the knob are independent products with no cross-board traffic; they share only the code.

Hardware map (vendor schematic and demo, extracted 2026-11-07)
--------------------------------------------------------------

The facts below come from the vendor's own sources: the five-page schematic and the per-function ESP-IDF demo, downloaded from the wiki on 2026-11-07.
They correct the third-party board sites in two places.
The vendor demo drives the panel with ``esp_lcd_sh8601``, not the "ST77916" those sites name.
The schematic's LEDA/LEDK nets show a backlit LCD, so the "LCD" in the product name is literal; the panel is not an AMOLED.

The overview below draws the app MCU's side as one box per thing it drives.
Two silent parts stay visible in dashed grey: the peripherals the firmware does not touch, and the U4WDH peer across the idle inter-MCU UART.
The four sketches after it open the display chain, the inputs, the untouched block with the peer, and the wake path.
The knob is the family's only board with a real deep sleep.
It has no RTC IC, so the alarm is an internal-RTC TIMER, which can never ring early.
The wake inputs are the dial's A channel (EXT0), the touch INT (EXT1) and that TIMER.

In the overview the app MCU drives five things: the SH8601 over QSPI x4, the GPIO 47 backlight PWM, the I²C touch, the EC1 dial and the battery ADC.
It ignores two: the untouched peripherals and the U4WDH peer.

.. figure:: ../_graphs/knob-wiring.svg
   :alt: The knob board's parts: the app MCU with the five parts it drives, plus the untouched peripherals and the U4WDH peer in dashed grey.
   :align: center

   Read left to right: the app MCU on the left, one box per part it drives. Dashed grey boxes are wired but unused; the green callout is the wake path that the last sketch opens.

The display chain runs QSPI x4 (CLK 13, CS 14, D0–D3 15–18, RST 21) to the SH8601 (RGB565; LEDA on 3V3, TE not wired).
It is a backlit LCD, so the product name's "LCD" is literal.
The backlight PWM on GPIO 47 drives an AO3400A PMOS, and LEDC is the only dimmer; there is no 0x51 register like the S3's CO5300.

.. figure:: ../_graphs/knob-wiring-display.svg
   :alt: The knob's display chain: QSPI to the SH8601 panel and the GPIO 47 backlight PWM.
   :align: center

   Read left to right from the MCU to the panel; edge labels carry the GPIO numbers.

The inputs sketch shows three parts.
The CST816S touch sits at 0x15 on I²C SDA GPIO11 / SCL GPIO12 with 5K1 pull-ups (INT 9, RST 10; polled, the INT otherwise unused).
The EC1 dial uses A GPIO 8 / B GPIO 7 with 10K pull-ups, one channel per detent, decoded by a 3 ms software poll.
The battery "voltage" is on GPIO 1 (ADC1_CH0) behind a 10K/10K divider whose top rail is drawn 5V; its calibration is a placeholder until the multimeter verdict.
The DRV2605 haptics (LRA) also sits on the bus, but the firmware never drives it.

.. figure:: ../_graphs/knob-wiring-io.svg
   :alt: The knob's inputs: the CST816S touch on I²C, the EC1 dial and the battery divider, with the unused haptics driver dashed.
   :align: center

   Read left to right from the MCU to each input; edge labels carry the GPIO numbers, and the dashed box is the unused DRV2605.

Several parts are wired but the firmware does not use them:

- the PDM mic (CLK 45, DATA 46);
- SDMMC (CMD 3, CLK 4, D0–D3 5/6/42/2; pins only, no socket);
- I²S to the CH445P mux and the PCM5100APWR DAC;
- native USB D+/D− 19/20 (the 303a:1001 flash path).

Across the inter-MCU UART (TX 38 / RX 48 ↔ 23 / 18) sits the ESP32-U4WDH, a classic-ESP32 peer at dual 240 MHz with 4 MB flash.
It has its own EC2 (A 19 / B 22), its own I²S (25/26/27) and the CH340-family bridge U10 (1a86:7523) on its UART0, the working USB side in one plug orientation.

.. figure:: ../_graphs/knob-wiring-unused.svg
   :alt: The knob's untouched peripherals and, across the idle inter-MCU UART, the U4WDH peer with its own encoder and USB bridge.
   :align: center

   Everything in dashed grey is wired but unused by this firmware. The dashed UART edge joins the app MCU (left) to the U4WDH peer (right).

The wake sketch shows the inputs of the real ``esp_deep_sleep_start``.
The internal RTC TIMER carries the alarm: with no RTC IC it is a timer and can never ring early.
EXT0 on dial-A GPIO 8, active-LOW, is the primary input.
EXT1 is the CST816S INT on GPIO 9, ANY_LOW (``POWER_TOUCH_WAKE``).
The TIMER is the next fixed alarm rule (``POWER_ALARM_TIMER_WAKE``).
A detent that pulses only B (GPIO 7) does not wake; the next detent does.

.. figure:: ../_graphs/knob-wiring-wake.svg
   :alt: The knob's deep-sleep wake inputs: the dial's A channel on EXT0, the touch INT on EXT1 and the internal RTC timer.
   :align: center

   Read left to right: each wake input on the left feeds the deep-sleep wake on the right. Green edges are live wake paths; the dashed orange edge leads to the caveat that a B-only detent does not wake.

The U4WDH box is drawn as a peer, not a peripheral.
It runs factory firmware and owns its encoder and the CH340-family USB bridge.
The only wire between the chips is the inter-MCU UART, drawn dashed because this firmware never uses it.
The two factory demos talk over it; this firmware does not.

The ESP32-S3 side, confirmed by the vendor demo and cross-checked against the schematic:

.. list-table::
   :header-rows: 1
   :widths: 32 68

   * - Function
     - Pins (S3)
   * - LCD, QSPI x4, 360×360, ``esp_lcd_sh8601``
     - CLK 13, CS 14, D0–3 15–18, RST 21; TE not wired;
       backlight GPIO 47 (PWM through an AO3400A PMOS, LEDA tied
       to 3V3: a backlit LCD panel)
   * - Touch, CST816S at I2C address 0x15
     - SDA 11, SCL 12 (5K1 pull-ups), INT 9 (the vendor demo
       polls, INT unused), RST 10
   * - Encoder EC1, this chip's dial
     - A = GPIO 8, B = GPIO 7, 10K pull-ups; the vendor's encoder
       library is a software-polling debouncer (no PCNT, no IRQ)
   * - Battery "voltage" ADC
     - GPIO 1 (ADC1_CH0) behind a 10K/10K divider whose top rail
       the schematic draws as 5V. A working hypothesis: the
       factory gauge measures VBUS rather than the cell, which
       would explain the impossible 4.6 V read on the bench while
       charging. Verify with a multimeter before trusting the gauge.
       The P4-phase firmware gauge reads this channel behind
       ``BATTERY_GAUGE`` (fuse-calibrated ``adc_oneshot``,
       placeholder divider and LiPo pair until the verdict). The
       docked-VBUS bolt heuristic ``BATTERY_CHARGING_MV`` uses
       the same read
   * - I2S to the DAC mux
     - BCK 39, DIN 41, WS 40. The U4WDH has its own set (BCK 25,
       DIN 26, WS 27); a CH445P analog mux picks one source for
       the PCM5100APWR DAC
   * - PDM mic / SD card / native USB
     - mic CLK 45, DATA 46; SDMMC CMD 3, CLK 4, D0–3 5/6/42/2;
       USB D+/D− 19/20 (the ``303a:1001`` path)

The ESP32-U4WDH side owns its encoder EC2 (A = GPIO 19, B = GPIO 22) and the CH340-family bridge (U10) that the bench found at ``1a86:7523``.
The bridge hangs on the U4's UART0 with an IO0/EN auto-boot circuit driven by RTS/DTR.
That is why this plug orientation flashes the U4 like any normal ESP32 board.

The board has a dedicated inter-MCU UART: S3 TX GPIO 38 / RX GPIO 48 ↔ U4 GPIO 23 / 18.
None of the vendor's per-function demos uses it; the two factory demo firmwares talk to each other over it.
This firmware ignores it.
The knob never talks to the U4, and its Wi-Fi join exists only for SNTP.

The remaining peripherals, for the record:

- Haptics: a DRV2605 on the same I2C bus (SDA 11 / SCL 12), with EN/TRIG lines and an LRA motor.
- Audio: the PCM5100APWR DAC on its own SGM2036 rail.
  The S3 sheet labels the DAC source-mux select net "I2S SWITCH IN" with an impossible "GPIO100" (the S3 has no GPIO100).
  This is a drawing quirk, and it does not matter to the MVP, which has no audio.

USB enumeration behaviour (bench-observed, 2026-11-07)
------------------------------------------------------

With two MCUs, the board has two ways onto the USB bus, and the host sees a different device for each.
That makes the identify-before-you-flash procedure stricter on this board than on the clock boards (:doc:`identifying the boards <build-and-flash>`).

What the bench captured, in order:

1. The U4WDH side works.
   It claims a ``/dev/ttyUSB*`` node through the CH341 kernel driver (``1a86:7523`` "USB Serial").
   That is a CH340-family UART converter on the U4WDH's UART, with DTR/RTS wired to its boot circuit.
   ``esptool`` talks to the U4WDH itself through it: ``ESP32-U4WDH (revision v3.1)``, 4 MB flash, with stub upload and run clean and ``flash_id`` reading the chip.
   It is a normal ESP32-class flashing target, with the factory firmware still present.
2. The S3R8 side did not enumerate at first, but the board was unpowered for most of those tests.
   With the plug rotated 180° in the same socket, the board went completely off the bus: no ``ttyUSB*``, no new ``ttyACM*``, no kernel claim.
   The board carries a built-in battery and runs with no cable at all, so the USB-C doubles as the charge path.
   Its only exposed control is the back-side power button, and most of the "silent orientation" captures came before any deliberate power-on.
   Opening the case made the board boot by itself; the factory demo came up on the panel and died mid-boot, the classic brown-out of a deeply discharged LiPo.
   So the app side ships with the factory demo installed, and a black panel on this board usually means "powered off or flat battery", not "dead".
3. The first session had one transient: the U4 node dropped about 25 s after enumeration.
   It was a clean USB disconnect with no driver error, and the node came back healthy on re-plug.
   It has not reproduced since, and the battery offers a mundane suspect (rail sag).
   Charge the board before trusting any enumeration result.
4. The S3 side enumerates once the board is stable on its rail (see the screw note below).
   The S3 orientation then claimed ``303a:1001`` "USB JTAG/serial debug unit" as a ``ttyACM*`` node.
   ``esptool`` confirmed the silicon: ``ESP32-S3 (QFN56) revision v0.2``, Wi-Fi/BLE, 8 MB embedded PSRAM (the "R8" of ESP32-S3R8), ``USB mode: USB-Serial/JTAG``, stub upload and run clean.
   No BOOT press was needed.
   The S3 side that "never enumerated" had a flat battery and a mechanical rail fault.

The mechanical fault comes from the case screws.
With the CNC case screws tight, the board browned out on boot (the display came up and died mid-boot).
It booted stably the moment they were loosened: overtightened screws flex the PCB or pinch a ground path.
Pressing the display against the housing also resets the device outright.

The factory settings menu's battery gauge read 4.6 V, which is impossible for a single-cell LiPo (4.2 V max).
So either the gauge is wrong or the cell is abused.
A supply that sags under load fits every flaky observation: brown-outs in the middle of a dump, reboots under pressure, and "flat" behaviour at a full gauge.
If a knob board misbehaves erratically, check screw torque, then panel pressure, then the battery connection, before you suspect the silicon.

The factory demo's settings menu also carries "reboot to MSC" and "factory reset".
"Reboot to MSC" re-enumerates the S3 as a USB mass-storage disk.
That is Waveshare's drag-and-drop ``.bin`` flashing path, and therefore the restore path for the stock firmware.
Leave both alone while developing, and remember that MSC exists when the serial path is fighting a weak rail.

The bring-up checklist, in order:

1. Charge. A flat LiPo browns out both the boot and the enumeration.
2. Power on with the back power button.
3. Use a known-good data cable. A charge-only cable reproduces the same total silence.
4. Check the case-screw torque (above).
5. Only then try the manual download-mode sequence: hold the back-side BOOT button while power-cycling.

On this unit the BOOT press was never needed; with stable power, both chips answered esptool on the first attempt.

The bench also surfaced a trap in the other direction.
A ``1a86:55d3`` "USB Single Serial" (CH9102) ``ttyACM`` node appeared alongside and looked like a second bridge from the knob.
It was the P4 4C's own USB-UART bridge.
udev's name identifies a bridge chip, never a board.
Several Waveshare boards carry WCH bridges, so ``ls /dev/serial/by-id`` cannot tell them apart.
The identifying check stays ``esptool.py --port <port> chip_id``.
It reads ``ESP32S3`` on this board's S3 orientation and the ESP32-U4WDH on its U4 path, and it is the same check that catches a stale port guess on the clock boards.

Firmware (the knob build)
-------------------------

The shipping firmware is the moon display, on LVGL 9.6.
The clock's portable moon core bakes one full-panel disk under the family's shared home screen.
The home screen comes from ``create_user_widget_clock`` in ``screens.c``: split-flap HH:MM pair cells, a colon, the alarm row and the seconds arc.
It is laid out at 360 px through ``UI_PX()`` with the generated ``fonts_knob/`` tier.

The ``fonts_knob/`` tier is 74/37/25 px, the S3's 96/48/32 baselines scaled by 360/466.
It has 238 glyphs at the smallest bill, 47 KiB.
The regular icon set carries the clock glyph of the hub ring's first entry, which the knob draws, because manual time entry is live on the knob.
The three tiers are the same glyph set re-baked at their panel ratios (:ref:`the type sketch <type-family-ui>`, :ref:`the glyph ladder <glyph-ladder-perf>`).

The legacy own-screen build (``KNOB_UI_ENABLE=n``) shows a K7 caption row instead ("Nov 8 17:29").
The caption reads local wall time in the clock's zone.
The clock component applies the settings store's timezone at ``clock_init``, and the caption inherits the process TZ, so the knob's caption and the shared home row always agree.
On the family app the shared TIMEZONE screen owns the zone (phase P2); the knob has no zone key of its own (:doc:`/project/history`).

Around the home screen the firmware runs four pieces:

- the sky-event tint, with a 1 Hz day tick that re-bakes once on a change of UTC date or event signature;
- the static current phase on every boot and wake (:commit:`e8efbee3`), so the clock's wake policy is the whole display policy;
- SNTP time over the shared ``components/wifi`` join, with the clock's NVS snapshot of the last known instant (K7d on the shared ``clock_sntp`` path; the board has no RTC);
- an idle ladder that dims the backlight and then deep-sleeps, woken by a dial detent or a screen tap (K7e, ``power``).

The two rungs of the idle ladder read the ``settings.txt`` store (phase P2), so the sleep screens' rollers are the real editors.
The settings hub and its screens work by dial and tap alone (:ref:`dial-semantics-knob <dial-semantics-knob>`).
:doc:`The knob display <../implementation/knob-display>` describes how the pieces run: the frame path, the opening act, the ladder and the dial.

Layout and commands
~~~~~~~~~~~~~~~~~~~

The knob builds the root project with ``-D KNOB_BOARD=ON``.
That build compiles the ``knob_*`` components under the same ``components/``, the app entry point ``main/main_knob.c``, and the clock's shared ``components/{clock, ui, wifi, moon}``.

The knob's rows in the shared shims answer the board-specific symbol surface, the way the P4's BSP does:

- ``components/board`` dispatches to ``knob_board``'s SH8601 bring-up.
- ``components/imu`` compiles the absent-IMU stub, a fixed-upright IMU, because the board has no IMU chip.
- The shared ``choice BOARD`` (``components/board/Kconfig.projbuild``) carries the knob's row, and ``sdkconfig.defaults.knob`` pins ``CONFIG_BOARD_KNOB=y``.
  ``BOARD_S3`` and ``BOARD_P4`` stay selectable but unused, so that the shared Kconfig's ``if BOARD_P4`` clauses parse.
  ESP-IDF 5.5 errors on undefined symbols in ``if`` clauses.

The moon glue lives in ``knob_ui`` only (its ``bake_frame`` core, the observer gather and the producer/swap tasks).
The shared ``components/moon`` compiles the core TUs once and picks ``generated/knob`` through a ``CONFIG_BOARD_KNOB`` branch.
So ``check_gate.py --target knob`` still describes exactly the physics the panel shows.
:doc:`The build system <../reference/build-system>` draws the whole seam: one project, three boards, two CMake passes and literal requirements.

The knob has its own build dir, lock and config, like the P4.
Build it from the repo root; ``dependencies.lock.knob`` and ``sdkconfig.knob`` are gitignored:

.. code-block:: bash

   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" -B build/knob build

Flash with ``app-flash``, which preserves SPIFFS, after ``esptool.py --port <port> chip_id`` identifies the board.
A new knob needs one full ``flash`` (the same flags, ``flash -p <port>``) first: ``app-flash`` writes neither the partition table nor the ``moon_assets`` blob.
While the AMOLED is unplugged, the knob is the bench's only ESP32-S3.

Moon assets and the boot frame
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The knob is the asset pipeline's third target.
``--target s3 p4 knob`` bakes the albedo at 864×432 and the DEM at 1024×512 into the 2560 KiB ``moon_assets`` partition of ``partitions_knob.csv``.
The knob's ``mars_assets`` row ships for family parity but stays inert: the knob defaults pin ``CONFIG_UI_MARS_ENABLE=n``, its render seam carries no body switch, and nothing on the board reads the blob (:doc:`multi-body <../implementation/multi-body>`).
The blob fit is a configure-time ``FATAL_ERROR`` in the root ``CMakeLists``.
All three boards run that one guard block; the knob skips only the manifest-width cross-check.
A missing blob only warns, as the guard's own comment says, so the build succeeds.
With no SD socket, flash is the knob's only moon source, so a knob without its pipeline output has no moon at all.
The generated ``components/moon/generated/knob/moon_consts.h`` is tracked.

The knob ships no pre-baked start-up film.
At boot it shows the saved frame (``KNOB_UI_LAST_FRAME``).
On the very first boot after a fresh flash, it shows the pre-frame caption with the disk hidden.
The fresh opening bake then lands over it as one atomic ``s_buf[2]`` swap, so the boot adds no exception to the one-atomic-whole-panel-flush rule.

The knob's table is not fully allocated.
The 64 K ``coredump`` ring is auto-placed after ``moon_assets`` at 0x710000, and the chip's remaining 9088 K stays unallocated.
Consumers find partitions by label, so the ring's offset is free to move.

Frame threading (K7c)
~~~~~~~~~~~~~~~~~~~~~

The knob's frame threading mirrors the clock's moon pipeline without the AMOLED machinery.
A producer task bakes into a PSRAM double buffer.
A swap task applies each frame as one atomic ``lv_refr_now`` under the LVGL mutex.
The producer reuses a buffer only after the swap task acknowledges it.

The producer is pinned to CPU1 and not registered with the TWDT (``xTaskCreatePinnedToCoreWithCaps``).
That is the clock's posture for its bake producers, the re-bake and hourly tasks.
The core's classify scan runs about 25 s end to end, so every long stretch on the producer yields.
The scan yields on a 20 ms wall-clock budget, and the bake yields by rows.
Therefore ``sdkconfig.defaults.knob`` keeps ``CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1`` on, with ``CONFIG_ESP_TASK_WDT_PANIC``.
This is the 2026-11-11 bench lesson: a stretch that does not yield must die with a backtrace, not a bare reset.

The producer's stack is in internal RAM, not PSRAM (``MALLOC_CAP_INTERNAL``, 12 KiB, on the same ``WithCaps`` call).
The day-tick path writes SPIFFS.
A task whose stack lives in PSRAM must never be the running task while a flash write has the caches disabled.
IDF asserts on that condition, and the 2026-11-16 coredump caught it on this board (:doc:`the knob display <../implementation/knob-display>`).

Every frame bakes crisp at 360 with the event passed.
There is one bake path.
On the S3R8 (bench, 2026-11-08) the crisp bake takes about 0.8 s, with 0 TWDT.
The current-phase frame carries the sky event through the shared tint LUT.
A frozen 2025-03-14 total-lunar-eclipse epoch showed the blood tint on glass.
A pinned 23:59:30Z epoch produced exactly one day-tick re-bake after midnight.

Time (K7d)
~~~~~~~~~~

The knob keeps time on the clock's shared time path (the P0 family seam).
The board has no RTC, so the display arms only on a trusted SNTP answer.
``components/clock`` runs its software path, as on the P4: ``CONFIG_CLOCK_USE_PCF85063A=n`` in ``sdkconfig.defaults.knob``, and the boot log says ``No external RTC IC``.
Its ``clock_sntp`` is the one-shot lwIP POLL over the shared ``components/wifi`` join.
An answer counts only with a plausible epoch (later than 2021-01-01).

This is the clock's rule against phantom alarms, applied to the moon: no phase is ever baked from a guess.
The glass reads ``no time`` when there is no fix and no snapshot.
That happens with a dead AP, no uplink, an implausible answer or a board that has never synced.

Every trusted answer is saved to the P4's NVS pair, namespace ``clock`` and key ``epoch``.
An explicit ``clock_nvs_save_epoch`` also runs before every deep sleep.
If the join and NTP window run long after a wake, the static phase arms at once from the snapshot plus uptime (log ``arming static phase on NVS snapshot``).
The board does not sit dark on an instant it already had, and the late fix re-bakes.
This is the clock's ``clock_sntp`` snapshot rule, with the plausibility floor still enforced on the read.

A wake may find the shared namespace empty but a plausible snapshot under the legacy ``knob_time``/``epoch`` key, written by pre-seam firmware.
It adopts that snapshot once, logs it as *last known, untrusted*, and promotes it into the shared namespace.

A small boot-arm task owns the sequence:

1. Restore the snapshot.
2. Wait up to 15 s for the bounded join.
3. Try for one fix within ``CLOCK_NTP_TIMEOUT_MS`` (the knob pins the family key to 20000 in ``sdkconfig.defaults.knob``).
   A late fix shows the static current phase.
   With no fix, arm on the snapshot if one exists.
4. Keep polling either way; the moon appears the moment time lands.
   The late loop re-kicks ``esp_wifi_connect()``, because the shared join's retries are bounded.
   This loop is the knob's background rejoin (the ``knob_link`` component once did that job).

While awake, the knob gets two fixes: the boot fix and the late fix.
The clocks' hourly on-demand refresh (``clock_sntp_needs_sync``) is app-layer and comes with the shared screens.
A bench board parked awake with ``POWER_SLEEP_ALLOW=n`` runs on its last fix.
The server is the clock's ``CLOCK_NTP_SERVER`` (default ``pool.ntp.org``).
The knob has no NTP key of its own: the fix runs through the clock's ``clock_sntp`` (the P0 seam).
Only the pre-seam NVS-snapshot migration is knob code, a static function in ``main/main_knob.c``.

Bench builds set ``KNOB_TIME_USE_TEST_EPOCH`` to freeze ``KNOB_MOON_TEST_EPOCH`` as "now" without SNTP.
That keeps the K7b and K7c acceptance epochs reproducible.

Bench measurements (2026-11-08; the seam keeps the same behaviour):

- Join to fix took about 4–11 s, and the synced epoch agreed with the host UTC clock within about 2 s.
- A late fix still re-baked the static current phase on the real now: illum 1.7 %, three hours past that week's new moon, with 0 TWDT.
- With a dead server (``ntp.invalid.example``) and an empty NVS, the boot logged ``no NTP fix and no snapshot — 'no time' stays on glass``.
  The glass stayed ``no time`` with zero bake lines, so the refusal never guesses a phase.
  With a snapshot stored, it arms on the last known instant and logs that.

Power and the idle ladder (K7e)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``components/power`` runs an idle-ladder supervisor on a 500 ms poll.
Its first rung dims the backlight to LEDC duty ``POWER_DIM_DUTY``, default 64 (25 %).
That is the P1 dim-parity value, matching the clocks' light-sleep panel.
A registered dim observer drops the shared clock widget to ``UI_CLOCK_ALPHA_PCT`` and hides the seconds arc.
The arc is a sibling of the clock container, so the container's opacity never cascades to it.

The dim rung fires after ``settings_idle_timeout_sec`` (``settings.txt`` ``idle_timeout_sec``, default 60, clamped to 60..1800).
The store owns both rungs (phase P2), live from the sleep screens' rollers.
The Kconfig values ``POWER_DIM_AFTER_S`` (15) and ``POWER_SLEEP_TIMEOUT_S`` (60) are fallback seeds.
The second rung enters ``esp_deep_sleep_start`` one ``deep_sleep_countdown_sec`` (default 60) after the dim.
This additive timing is the clocks' posture; both rungs count from the last touch or dial activity, and any activity un-dims and restarts the ladder.

Activity means touch contacts, which the indev read pushes, and dial detents on non-home screens, where the encoder count is polled.
On home the dial is the brightness control, so a detent there deliberately never un-dims.
Only brightening from a dark panel counts as wake intent.

The boot arm and the boot bake (the static first frame) hold the ladder.
So a presentation is never interrupted, and a board that has not yet presented a frame is never put to sleep.
The hold starts with ``boot_arm_task``, so a slow join and NTP window cannot dim at 60 s and sleep at 120 s over a black panel.
Only a board that will never present leaves the ladder free.

Before deep sleep, the firmware saves the shared ``clock``/``epoch`` snapshot (``clock_nvs_save_epoch``).
It then arms the wake inputs:

- EXT0 on dial-A GPIO 8, active-LOW.
- Under ``POWER_TOUCH_WAKE`` (default ``y``), EXT1 ANY_LOW on the CST816S INT (GPIO 9), so a screen tap wakes like a detent.
  One touch status read before sleeping clears a pending INT pulse; this guards against a boot loop.
  If the pad is rejected, the firmware logs it and stays dial-only.
- Under ``POWER_ALARM_TIMER_WAKE`` (default ``y``), the S3 internal RTC timer for the next fixed alarm rule.
  ``POWER_ALARM_MAX_SLEEP_GAP_S`` 82800 bounds the horizon.
  A rule inside 60 s defers the sleep and leaves the alarm to the awake esp_timer.
  Without a plausible epoch, no timer is armed, so there is no phantom alarm.

The wake logs a cause code: 0 = power-on, 2 = EXT0 dial, 3 = EXT1 tap, 4 = TIMER alarm.
A cause-4 wake within ``POWER_ALARM_GRACE_S`` (300) of the recomputed rule shows the silent alarm visual.
An early wake inside ``POWER_ALARM_LATE_MAX_S`` (900) holds to the rule at 1 Hz, so the alarm never rings early.
Any wake further off behaves like a dial turn.

The S3 RTCIO verdict the plan asked for came back accepted, device-verified on 2026-11-08 on the production build.
That build was from the P1 era, with the ladder still on the Kconfig pair; the store-driven rungs are re-measured in the P2 bench pass.
The results:

- The boot presentation held the ladder whole, with no dim or sleep lines while presenting.
- Dim fired at idle 15.1 s.
- ``EXT0 GPIO 8 accepted, deep sleep now`` logged at idle 60.1 s.
- The USB-JTAG node vanished from the host moments later: a real deep sleep, not a hang.

The first-detent caveat held as predicted.
The EC1 pulses one channel per detent, so a detent that pulses only B (GPIO 7) does not wake the board.
The next detent in either direction pulses A and does.

The back-side power button is a hardware rail switch, not a firmware input, so there is nothing to map; check its feel on the bench.
``POWER_SLEEP_ALLOW=n`` is the sanctioned log-only mode.
The would-be sleep and the EXT0 verdict are logged, and then the board settles stable-dark, with backlight 0 and the ladder frozen.
It looks asleep but stays reachable over USB-JTAG; a touch or brightening the dial wakes it.

The battery gauge
~~~~~~~~~~~~~~~~~

The battery gauge ships on placeholder calibration only.
The schematic's 10K/10K top rail (drawn as 5V) may measure VBUS rather than the cell.
The multimeter check, with a bench operator present, still has to give the ``adc_oneshot`` GPIO 1 gauge real numbers.
It compares the gauge mV with a multimeter at the divider top, both USB-plugged and battery-only.
A gauge that does not agree within about 50 mV needs recalibration, and the VBUS verdict goes on this page.

The charging bolt follows from that ambiguity.
``BATTERY_CHARGING_MV`` reads a cell value far above the 4200 mV ceiling as "on the dock", the docked-USB signature (bench about 4522 mV).
Setting it to 0 disables the bolt.
Until the verdict, the icon reads plausibly but is not verified.

The docked fill takes the theme's moon color, ``theme_colors[active_theme_index][0]``, the ink of the seconds arc (:commit:`3cd836aa`).
The firmware reads it live on every minute tick, so a theme change propagates.
The fill is white normally and red at or below ``BATTERY_LOW_PCT``.

Wi-Fi and the alarm files
~~~~~~~~~~~~~~~~~~~~~~~~~

Wi-Fi credentials come from the shared ``spiffs/wifi_credentials.txt`` (gitignored).
The knob uses the clock's filename because the shared ``components/wifi`` reads it.
The example file is committed.
Only a full ``idf.py flash``, not ``app-flash``, carries a file rename into ``storage``.
The join is connectivity only, with no peer protocol.
It exists for the SNTP fixes and for the settings Wi-Fi screen.

``spiffs/alarm.txt`` is the clock's tracked rules file, which the shared alarm scheduler mounts at ``/spiffs/alarm.txt``.
Without it, boot logs ``ESP_ERR_NOT_FOUND`` and the "Loaded N alarm rules from SPIFFS" path never runs, though the boot stays healthy.
The scheduler loads and parses the rules, and the alarm presents (phase P1).
Awake, the shared esp_timer fires the silent alarm visual; asleep, the TIMER wake above shows it.
The build is codec-less, so the alarm never rings; editing the rule on glass came with phase P3.

The shared clock keeps advancing under the alarm visual, so HH:MM ticks on the alarm screen too.
A missing ``clock_minute_enable_interrupt`` gate once froze it there while ringing; :commit:`2b4b9e6d` fixed it (:doc:`the knob display <../implementation/knob-display>`).

The dial decoder
~~~~~~~~~~~~~~~~

The dial is an UP/DOWN pulse pair, not quadrature.
Each detent pulses one channel (A = GPIO 8, B = GPIO 7, 10K pull-ups), and the pulsed channel is the direction.
The decoder mirrors the vendor's ``bidi_switch_knob`` one to one: a 3 ms poll, a two-tick debounce, A rise = +1 and B rise = −1.
Every decoder shaped for quadrature discarded half the detents (bench, 2026-11-08).
The decoder feeds the settings cursor and the home brightness control described above.

The U4WDH coprocessor still runs factory firmware, and the current build does not use its encoder.

Where to go next
----------------

- :doc:`The knob display <../implementation/knob-display>`: the frame path, the opening act, the ladder and the dial.
- :doc:`The build system <../reference/build-system>`: how one tree builds all three boards.
- :doc:`Build and flash any board <build-and-flash>`: identifying the boards before you flash.
