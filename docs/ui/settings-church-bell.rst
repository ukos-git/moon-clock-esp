Church bell
===========

.. brief:
   Reader: a developer working on the alarm ring path or its settings screen.
   They already know: C, LVGL rollers, the settings store, the alarm rules.
   After this page they can: set the bell's period, predict its strike
   count at any fire time, and know how the bell's dismiss differs.
   Page type: reference.

The church bell is the alarm that strikes like a tower clock: it rings at
its period (the roller's presets: 1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30 and
60 minutes -- the divisors of 60, so every fire lands on a whole strike
count), and each fire strikes a count derived from the fire time:

- at the top of every hour the 12-hour clock number -- 1 strike at
  13:00, 3 at 15:00, 12 at noon and midnight;
- at MM minutes past the hour the count ``MM / N`` -- a 15-minute bell
  strikes 1/2/3 at 15, 30 and 45 past the hour, a 10-minute bell 1..5
  within the hour.

Each strike is one pass of the church-bell loop (the fifth alarm sound,
``ALARM_SOUND_CHURCH_BELL``); the player closes by itself after the last
one, and the fire's auto-dismiss rides the same count -- the bell is the
one rule kind whose dismiss timer depends on the number of sounds played
instead of the configured duration (:doc:`settings-alarm-auto
<settings-alarm-auto>` governs the pomodoro and the fixed alarm).

You reach the screen from the alarm-rules screen's bell glyph on all
three boards; releasing the roller arms the bell at that period (the
pomodoro pattern: the commit is the arm -- the store's ``church_bell``
flag and the star-slash-N grid rule land together), and the master
toggle on the alarm-rules screen disarms it. The bell glyph stays white
while the flag is set; the pomodoro glyph yields to it while the flag
owns the interval grid.

The tabs below show the church-bell screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-church-bell_s3.png
         :alt: The church-bell screen on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The church-bell screen on the S3, 466×466. The badges are the
         numbers in the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-church-bell_p4.png
         :alt: The church-bell screen on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The church-bell screen on the P4, 720×720: the same ``UI_PX``
         layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_church_bell.png
         :alt: The church-bell screen on the knob panel (360 px).
         :align: center

         The church-bell screen on the knob, 360×360. The shared
         ``screens.c`` is compiled under ``CONFIG_BOARD_KNOB``; the bell
         is silent there (no codec), but the grid and the strike count
         still run.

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
     - Caption (CHURCH BELL)
     - The 32 px SSID font.
     - ``create_screen_settings_church_bell``

   * - 2
     - Period roller (12 presets)
     - The divisor-of-60 periods in the 48 px numbers font, centred like the auto-dismiss roller. The selected index IS the period (``s_church_bell_periods``); releasing the roller arms the bell at it.
     - ``event_handler_cb_settings_church_bell_commit`` → ``clock_alarm_set_church_bell``. Options ``church_bell_min`` + ``church_bell`` (the store).

   * - 3
     - Exit → alarm rules
     - The shared bottom-centre exit back to the alarm-rules screen.
     - ``settings_sub_screen_prepare``

Implementation notes
--------------------

A strike-count ring skips the ring's global volume ramp: the bell loop's
own 4 ms attack is the envelope, and a ramped short ring plays its first
strikes at a fraction of the level (a 2-strike ring lived inside the
2.5 s ramp and sounded like one dong -- the bench heard it on
2026-12-26). The looping ring and the preview keep the ramp.

The strike count is a pure function of the fire time and the period,
mirrored in the two places that fire: ``components/ui/actions.c`` on the
boards (which also sets the fire's dismiss to the strike count) and
``app/live.c`` on the Linux port (whose WAV carries exactly that many
passes). The scheduler only owns the grid (the star-slash-N rule) and
the flag's exclusivity: the pomodoro, fixed-alarm and deactivate-all
setters clear it, so exactly one kind of rule ever exists.

Where to go next
----------------

- :doc:`The alarm rules <settings-alarm>`: the entries the bell sits among.
- :doc:`Alarm auto-dismiss <settings-alarm-auto>`: the duration the other kinds keep.
- :doc:`The alarm sound <settings-alarm-sound>`: the church-bell loop among the five.
