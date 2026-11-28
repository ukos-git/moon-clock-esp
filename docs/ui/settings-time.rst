Manual time entry (P4 + knob)
=============================

.. brief:
   Reader: a developer working on the manual time screen or the no-RTC time bases.
   They already know: C, the settings store and the crystal time base.
   After this page they can: find the two rollers, the commit path and why the screen is absent on the S3.
   Page type: reference.

Manual time entry exists on the P4 and the knob. The S3's PCF85063A
is its time base and needs no manual entry; the P4 and the knob keep
time with the crystal RTC timer and SNTP (the knob runs the clock's
software path, no RTC chip), and their hub rings (8 icons) carry the
clock icon first to reach this screen.

The screen has two rows:

- the time, HH:MM, in the 96 px clock font at the position of the home
  clock label. There are no seconds: the home label shows none, so
  adjusting them here would have no visible effect;
- the date, DD.MM.YY, in the 48 px font below.

Releasing any one roller commits the whole value. The exit button's
click commits it too (``event_handler_cb_settings_time_exit``).

The screen compiles unconditionally. Only the hub icon is gated on
``#if defined(CONFIG_BOARD_P4) || defined(CONFIG_BOARD_KNOB)``, so the
uisim renders the screen on every panel. The S3 shot below documents
the geometry: it is the shared layout at 466 px. On real hardware only
the P4 and the knob can open the screen.

.. drift-check:allow-panel settings-time_s3.png

.. figure:: ../img/screens/annot/settings-time_s3.png
   :alt: The manual time entry screen on the S3 panel (466 px), annotated with numbered badges.
   :align: center

   Manual time entry on the S3, 466×466: the shared layout at the S3's
   scale. The badges are the numbers in the element table. No S3 icon
   reaches this screen.

.. figure:: ../img/screens/annot/settings-time_p4.png
   :alt: The manual time entry screen on the P4 panel (720 px), annotated with numbered badges.
   :align: center

   Manual time entry on the P4, 720×720: the same ``UI_PX`` layout,
   scaled.

.. figure:: ../img/screens/knob/settings_time.png
   :alt: The manual time entry screen on the knob's 360 px panel.
   :align: center

   Knob, 360×360: the same ``UI_PX`` layout at the knob's scale,
   reached by the ring's clock icon (the knob's 8-icon ring).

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
     - Caption (SET TIME / DATE)
     - The 32 px SSID font (this screen shows a value the clock label would not).
     - :cfunc:`create_screen_settings_time`

   * - 2
     - Time row HH:MM
     - The hour roller at −75, the minute at +75, the colon at centre (the 140 px boxes, 96 px numbers font, at the home clock's position).
     - ``event_handler_cb_settings_time_commit`` (RELEASED)

   * - 3
     - Date row DD.MM.YY
     - Day −75, month 0, year +75, the dots at ±37. The rollers are 70 px wide in the 48 px font. The two-digit year 00–99 means 2000+YY. The row sits below the time row and clear of the exit band.
     - ``event_handler_cb_settings_time_commit`` (RELEASED)

   * - 4
     - Exit → hub
     - The shared bottom-centre exit back to the hub. Its click also commits the entered value.
     - ``event_handler_cb_settings_time_exit``
