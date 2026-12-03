Manual time entry
=================

.. brief:
   Reader: a developer working on the manual time screen or the board time bases.
   They already know: C, the settings store and the crystal time base.
   After this page they can: find the two rollers, the commit path and what the commit writes on each board.
   Page type: reference.

Manual time entry exists on all three boards: the hub ring's clock icon
(the first ring entry, about 1:30) opens it on every panel. It is the
offline fallback for when WiFi sync is unavailable. The commit writes
the PCF85063A on the S3 — the same register write its NTP sync performs —
and the host clock on the P4 and the knob (the crystal RTC timer time
base; the knob runs the clock's software path, no RTC chip).

The screen has two rows:

- the time, HH:MM, in the 96 px clock font at the position of the home
  clock label. There are no seconds: the home label shows none, so
  adjusting them here would have no visible effect;
- the date, DD.MM.YY, in the 48 px font below.

Releasing any one roller commits the whole value. The exit button's
click commits it too (``event_handler_cb_settings_time_exit``).

The screen compiles unconditionally and the ring entry is unconditional
too, so every board's uisim set shows the shared layout at its panel's
scale.

The tabs below show the manual time entry screen on each
family panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-time_s3.png
         :alt: The manual time entry screen on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         Manual time entry on the S3, 466×466: the shared layout at the S3's
         scale. The badges are the numbers in the element table. The commit
         writes the PCF85063A.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-time_p4.png
         :alt: The manual time entry screen on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         Manual time entry on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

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
     - ``create_screen_settings_time``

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

Where to go next
----------------

- :doc:`The timezone <settings-tz>`: the zone the entered time is read in.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: the time bases the commit writes to.
- :doc:`The transient WiFi screen <wifi>`: the NTP sync that sets the time without manual entry.
