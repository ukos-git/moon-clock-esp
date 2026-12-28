Alarm auto-dismiss
==================

.. brief:
   Reader: a developer working on the alarm ring path or its settings screen.
   They already know: C, LVGL rollers, the settings store.
   After this page they can: set how long the alarm rings before it hands
   the screen back, and where that duration is enforced on each board.
   Page type: reference.

The alarm auto-dismiss screen is one roller over the preset ring durations:
10 s, 30 s, 1, 2, 5, 10 and 30 minutes. The fired alarm screen hands over
to the home screen once the stored duration (``alarm_auto_dismiss_sec``)
has elapsed without a press, the ring stopping with it -- the touch dismiss
ends the ring sooner, as always. The ``UI_ALARM_RING_MAX_MIN`` Kconfig cap
bounds the duration from above, and the default (1800 s = the cap's own
duration) is the behaviour that existed before the setting.

You reach the screen from the alarm-rules screen's hourglass glyph on all
three boards; the knob's dial steps the roller and commits it exactly like
every other roller screen. The screen itself has no board gate.

The tabs below show the auto-dismiss screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-alarm-auto_s3.png
         :alt: The alarm auto-dismiss screen on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The alarm auto-dismiss screen on the S3, 466×466. The badges are
         the numbers in the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-alarm-auto_p4.png
         :alt: The alarm auto-dismiss screen on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The alarm auto-dismiss screen on the P4, 720×720: the same
         ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_alarm_auto.png
         :alt: The alarm auto-dismiss screen on the knob panel (360 px).
         :align: center

         The alarm auto-dismiss screen on the knob, 360×360. The shared
         ``screens.c`` is compiled under ``CONFIG_BOARD_KNOB``.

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
     - Caption (AUTO-DISMISS)
     - The 32 px SSID font.
     - ``create_screen_settings_alarm_auto``

   * - 2
     - Duration roller (7 presets)
     - The preset ring durations in the 32 px SSID font, centred like the timezone and sound rollers. The selected index IS the preset (``s_auto_dismiss_secs``); releasing the roller applies, persists and seeds the next entry from the store.
     - ``event_handler_cb_settings_alarm_auto_commit`` → ``settings_set_alarm_auto_dismiss_sec`` + ``settings_store_save``. Option ``alarm_auto_dismiss_sec`` (the store), 10..1800 s.

   * - 3
     - Exit → alarm rules
     - The shared bottom-centre exit back to the alarm-rules screen.
     - ``settings_sub_screen_prepare``

Implementation notes
--------------------

The church bell is the exception: its fires' dismiss rides the strike
count (``alarm_audio_ring_strikes``), not this key -- see
:doc:`the church bell <settings-church-bell>`. The configured duration is
enforced in two places, one per platform, both reading the same store key: on the boards the UI tick's auto-dismiss branch
(``components/ui/actions.c``, the branch that used to fire only at the
Kconfig cap's own duration), and on the Linux port the live tick
(``app/live.c``). Both stop the ring and load the home screen;
the audio deadline inside the player task stays at the Kconfig cap as the
hard upper bound.

The roller's release is the commit (the persist stays off the drag path),
the house pattern every settings roller follows.

The ring is an active state for the sleep ladder: the fire clears a stale
idle episode and parks idle monitoring for the ring's duration
(``clock_idle_mark_awake`` + ``clock_idle_park(true)`` in
``action_alarm_triggered``), and both dismiss paths unpark and re-arm it.
The park is deliberate rather than a plain ``clock_idle_set_enabled(false)``:
the moon bake hold re-arms monitoring on its end leg, which on the bench
landed 15 ms after the fire's own park and would have left a long ring
swallowable by a sleep transition at +60 s.
Without that, an alarm firing from light/deep sleep stayed flagged idle
for the whole ring and the auto-dismiss's screen hand-over -- gated on
``!clock_is_idle()`` -- never ran: the ring stopped and the alarm face
stayed up until a touch (the P4 bench report, 2026-12-28).

Where to go next
----------------

- :doc:`The alarm rules <settings-alarm>`: the entries whose fires this screen bounds.
- :doc:`The alarm screen <alarm>`: the ringing state the duration applies to.
- :doc:`The SPIFFS store <../reference/spiffs-store>`: the key's range and default.
