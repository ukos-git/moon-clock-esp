The alarm (ringing) screen
==========================

.. brief:
   Reader: a firmware developer working on alarms or audio.
   They already know: C, LVGL basics, FreeRTOS tasks.
   After this page they can: trace a ring from the trigger to the speaker and back to silence.
   Page type: reference.

The alarm screen shows while an alarm rings.
It shows the clock and the alarm indicator, and the speaker plays the chosen alarm sound.

How it behaves
--------------

Any touch dismisses the alarm.
A dedicated input-device callback handles the touch, not the idle-wake path.
The idle-wake path fires only while the clock is idle; a tap while awake would only reset the idle timer.

The sound is one of the five loops in :csrc:`components/ui/alarm_audio.h`, played through the ES8311 codec and chosen on :doc:`settings-alarm-sound <settings-alarm-sound>` — with one exception: the :doc:`church bell <settings-church-bell>` strikes the church-bell loop (``ALARM_SOUND_CHURCH_BELL``) whatever the standing selection is, because the bell option IS the sound — ``alarm_audio_ring_strikes`` passes the loop exactly the strike count derived from the fire time (hour-top fires strike the 12-hour clock number, MM-past-hour fires strike
MM/N), the player closing by itself after the last strike, and the fire's auto-dismiss riding the same count.

An alarm never rings forever.
The ``UI_ALARM_RING_MAX_MIN`` hard cap (default 30 min, range 1–240) stops it, and the cap works in two layers:

- The ``alarm_audio`` play task stops on its own elapsed deadline (``RING_CAP_MS``, defined in :csrc:`components/ui/alarm_audio.c` and checked in the play task ``play_task``).
  This check is unconditional, so the audio stops even if the UI is parked in a sleep state.
- The UI tick auto-dismisses at the same cap (``ui_tick_timer_cb`` in :csrc:`components/ui/actions.c`), with the timestamp set at ring start (``action_alarm_triggered``).
  It silences the ring and clears the alarm-active state.
  Only when someone is at the panel does the alarm screen hand over to the home screen.
  While the clock is idle the cap only silences the ring: no panel lights up for an empty room, and the sleep ladder keeps control.

The stop is idempotent; usually the audio deadline gets there first.
It uses the same stop path as the touch dismiss (the dedicated input-device callback ``alarm_indev_read_cb`` in :csrc:`components/ui/actions.c`; the asleep side goes through ``action_wake_screen``).

Screenshots
-----------

The tabs below show the alarm screen on each family panel: the
S3, the P4 and the knob. On the S3 and P4 captures the numbered badges
match the Elements table; the knob tab is the raw panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/alarm_s3.png
         :alt: The alarm screen on the S3 panel, with numbered callouts on each element.
         :align: center

         S3, 466×466. The numbered badges match the Elements table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/alarm_p4.png
         :alt: The alarm screen on the P4 panel, with numbered callouts on each element.
         :align: center

         P4, 720×720. The same ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/alarm.png
         :alt: The alarm screen on the knob's 360 px panel, without callouts.
         :align: center

         Knob, 360×360: the shared ``screens.c`` compiled under ``CONFIG_BOARD_KNOB``, as a raw panel capture (:doc:`the UI index <index>`).

Elements
--------

.. list-table::
   :header-rows: 1
   :widths: 4 24 44 28

   * - #
     - Element
     - Purpose
     - Code / option

   * - 1
     - Clock HH:MM
     - The shared widget at its normal position. The minute tick keeps it current while the alarm rings.
     - ``create_screen_alarm``

   * - 2
     - Alarm indicator
     - The glyph below the clock at (185, 320): the ``screen-indicator-alarm`` object, in the regular-weight font.
     - ``create_screen_alarm``

   * - 3
     - Any touch dismisses
     - A dedicated input-device callback, not the idle-wake path. It disarms the alarm, fades out the audio and switches back to the current moon screen.
     - ``action_register_alarm_touch`` (:csrc:`components/ui/actions.c`); option: the ``alarm.txt`` rules

Implementation notes
--------------------

The scheduler arms each alarm: the PCF85063A hardware alarm on the S3, a software ``esp_timer`` one-shot on the P4.
A boot with zero rules must disarm any stale armed ALM, or a stale time fires a phantom alarm (:doc:`the clock and sleep machine <../implementation/clock-sleep>`).

The ring chain (ES8311)
~~~~~~~~~~~~~~~~~~~~~~~

The audio side of the ringing state is :csrc:`components/ui/alarm_audio.c`.
It holds five baked loops in PSRAM (the external pseudo-static RAM), starts one short-lived player task per ring or preview, and streams over blocking I2S, which paces its own volume ramp.

The two AMOLED clocks have the codec and a speaker amplifier.
The knob has neither: it answers the same header with silent no-ops (``components/knob_ui/knob_alarm_audio_stub.c``), so the shared :csrc:`actions.c` links on all three boards.
Both init steps (opening the codec, allocating the loops) fail softly, like the IMU: on failure the alarm stays display-only and the sound selection still remembers its choice.

The first figure seals the whole chain.
Boot ``alarm_audio_init`` joins the ES8311 to the I2C bus that the touch, IMU and RTC already use, and bakes the five 1 s loops (220 500 B of PSRAM).
An alarm starts one player task at a time; the fade-out is the task's own job, and the knob's silent stub closes the chain.

.. figure:: ../_graphs/alarm-audio.svg
   :alt: The alarm ring chain: boot init, the five PSRAM loops, a ring starting the player task, the task's own fade, and the knob's silent stub.
   :align: center

   Read top to bottom from boot init to the fade. Grey boxes open in the next two figures; the amber box is the soft-fail branch and the dashed box the knob's silent stub.

The second figure opens the five loops:

- 0 Two-Tone A5/E5 (880/659.26 Hz, 4×250 ms);
- 1 Beep (2 kHz square, 3×200 ms bursts);
- 2 Bell (880 Hz plus 1760/2640/3520 partials, exponential decay τ = 350 ms);
- 3 Arpeggio (C5-E5-G5-C6, 4×250 ms);
- 4 Church Bell (a 196 Hz strike tone plus a seven-partial inharmonic ladder — hum, tierce, quint, nominal and two upper partials — each with its own decay, τ 600 down to 150 ms; the loop the hourly church-bell rule rings).

All are mono s16 at 22 050 Hz with 10 ms attack and release against clicks (the church bell uses a 4 ms attack and a 25 ms release that damps its loop seam).
The knob's stub reports all five names as "Silent".

.. figure:: ../_graphs/alarm-audio-loops.svg
   :alt: The five baked loops: Two-Tone A5/E5, Beep at 2 kHz, Bell with partials, Arpeggio C5-E5-G5-C6, and the Church Bell's inharmonic ladder.
   :align: center

   Read top to bottom: the boot bake, then one box per loop with its id, notes and timing; the amber box is the selection the roller commits.

The player task is 6 KiB at priority 4, with volume 75 and a 2500 ms ramp.
The preview uses the same player for one pass with a 300 ms ramp; ``s_busy`` makes ring and preview mutually exclusive.
The blocking ``esp_codec_dev_write`` of 1024-sample chunks (about 47 ms each) is the task's clock, so the ramp, computed from wall time, can never run ahead of the sound.
The touch dismiss never touches the codec.
It only raises the stop flag; the task then fades itself by −5 every 10 ms (about 150 ms), closes the DAC and deletes itself.
The third figure opens the player task.

.. figure:: ../_graphs/alarm-audio-play.svg
   :alt: The player task: ring or preview into codec open, blocking 1024-sample chunks pacing the ramp, and the dismiss raising only the stop flag.
   :align: center

   Read from the ring or preview start at the top to the self-delete at the bottom. The dashed loop is the next chunk; the amber dismiss enters only through the stop flag, seen at a chunk edge.

Where to go next
----------------

- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: the scheduler that arms the fire (``alarm.txt``, the PCF85063A ALM pin on the S3, the ``esp_timer`` one-shot on the P4). The figures above start at ``action_alarm_triggered``.
- :doc:`settings-alarm-sound`: the selection screen and its saved ``alarm_sound_id=`` line.
- :doc:`Alarm rules <settings-alarm>`: where the user sets the alarms.
