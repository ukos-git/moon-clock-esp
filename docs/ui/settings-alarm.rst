Alarm rules
===========

.. brief:
   Reader: a firmware developer working on alarms.
   They already know: C, LVGL basics, the settings hub.
   After this page they can: say what each alarm-rules glyph does and how a deactivation reaches the home screen.
   Page type: reference.

The alarm rules screen turns alarms off, leads to the three kinds of alarm (a repeating pomodoro interval, the church bell that strikes like a tower clock, a real alarm at a fixed time) and opens the auto-dismiss duration picker.
The hub's alarm icon opens it.

How it behaves
--------------

The large central alarm clock is the master toggle.
It is white while any rule is loaded (``clock_alarm_rule_types() != 0``) and moon grey when everything is off.
A tap on it deactivates all rules.

The deactivation reloads the scheduler, which disarms the RTC (real-time clock) alarm.
The reload drops the cached next-alarm time on every board and fires the same alarm-update callback that a rule write fires.
The home screen's alarm row therefore reads ``--:--`` at once, not at the next minute tick.

The left stopwatch (pomodoro), the top-left bell (church bell) and the right alarm clock (real alarm) are the mutually exclusive entries.
Activating one replaces the others' rule, so only one kind of rule ever exists.

The bell entry opens its screen (:doc:`church bell <settings-church-bell>`): the period roller's release arms the bell at that period (the store's ``church_bell`` flag + the star-slash-N grid rule), and the master deactivates.
The glyph is white while the flag is set -- and the pomodoro glyph yields to it while the flag owns the interval grid.
When the rule fires the bell strikes a count from the fire time (hour-top fires strike the 12-hour clock number, MM-past-hour fires strike MM/N) through the church-bell loop (``ALARM_SOUND_CHURCH_BELL``, ``alarm_audio_ring_strikes``) instead of the selected alarm sound -- the bell option IS the sound -- and the fire's auto-dismiss rides the strike count.
The loop is also the fifth name in the :doc:`alarm sound picker <settings-alarm-sound>` for the other two kinds of alarm.

Screenshots
-----------

The tabs below show the alarm rules screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-alarm_s3.png
         :alt: The alarm rules screen on the S3 panel, with numbered callouts on the five glyphs and the exit.
         :align: center

         S3, 466×466. The numbered badges match the Elements table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-alarm_p4.png
         :alt: The alarm rules screen on the P4 panel, with numbered callouts on the five glyphs and the exit.
         :align: center

         P4, 720×720. The same ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_alarm.png
         :alt: The alarm rules screen on the knob's 360 px panel, without callouts.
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
     - Master (tap deactivates all)
     - The central 96 px regular alarm glyph. White means at least one rule is armed, grey means everything is off. A tap on the grey glyph does nothing; re-arming goes through the three entries.
     - ``event_handler_cb_settings_alarm_master``, ``settings_alarm_screen_refresh``

   * - 2
     - Pomodoro (stopwatch, solid)
     - The interval entry (``clock_alarm_rule_types()`` bit 0). Entering it replaces any real-alarm rule.
     - :doc:`settings-pomodoro <settings-pomodoro>` via ``event_handler_cb_settings_alarm_entry``

   * - 3
     - Real alarm (clock, regular)
     - The fixed-time and day-range entry (bit 1). Entering it replaces any pomodoro or church-bell rule.
     - :doc:`settings-alarm-time <settings-alarm-time>` via ``event_handler_cb_settings_alarm_entry``

   * - 4
     - Church bell (bell, solid)
     - The bell's entry: white while the store's ``church_bell`` flag is set (the pomodoro glyph yields to it while the flag owns the interval grid); the screen behind it sets the period and arms the bell.
     - :doc:`settings-church-bell <settings-church-bell>` via ``event_handler_cb_settings_alarm_entry``

   * - 5
     - Auto-dismiss (hourglass, solid)
     - The duration picker's entry -- a setting, not a rule kind, so the glyph stays white whatever the rules do.
     - :doc:`settings-alarm-auto <settings-alarm-auto>` via ``event_handler_cb_settings_alarm_entry``

   * - 6
     - Exit → hub
     - The shared bottom-centre exit (the 96 px circle-xmark), back to the calling level: the hub here.
     - ``settings_sub_screen_prepare``

Implementation notes
--------------------

The screen sets its glyph colours on entry and after each save.
The tick must not set styles every frame, because each style set invalidates the object.

The triangle layout is one of the computed menu figures.
The middle row of :ref:`menu-geometry` (``docs/tools/gen_menu_geom.py``) draws this screen per panel.
The master sits at (0, −``UI_PX(30)``), the pomodoro and real-alarm entries at (±``UI_PX(130)``, +``UI_PX(130)``), the church bell above the pomodoro at (−``UI_PX(130)``, −``UI_PX(130)``) and the hourglass above the alarm clock at (+``UI_PX(130)``, −``UI_PX(130)``); the disks take the size of the tier's FA icon face (96/148/74 px).

Where to go next
----------------

- :doc:`The pomodoro interval <settings-pomodoro>`: the stopwatch entry and the rule arithmetic behind the entries.
- :doc:`The real alarm <settings-alarm-time>`: the fixed-time entry.
- :doc:`The alarm sound <settings-alarm-sound>`: the five loops, the church bell among them.
- :doc:`Alarm auto-dismiss <settings-alarm-auto>`: how long a fired alarm rings before it hands the screen back.
- :doc:`The alarm screen <alarm>`: what happens when a rule fires.
