The timezone
============

.. brief:
   Reader: a developer working on the timezone screen or the zone table.
   They already know: C, the settings store and the observer view.
   After this page they can: find the zone table, the apply path and the store key.
   Page type: reference.

The timezone screen is one roller over the curated zone table: the 67
named IANA zones in :csrc:`components/clock/clock_tz.c`, shown by
reference city ("Berlin", "Tokyo", "New York", …). The option list
comes from :csrc:`components/clock/clock_tz.h`. You reach the screen
from the hub's globe icon on all three boards.

Only named zones appear. A zone must carry a DST rule and the reference
latitude and longitude that the moon's observer view is computed from.
A fixed UTC±hh:mm offset has neither.

Releasing the roller does four things:

1. It applies the zone with ``clock_tz_apply``. The P4 re-derives its
   local digits from the same epoch through the POSIX TZ environment
   variable and ``tzset``. The S3 rewrites the local digits of the
   PCF85063A before the switch, consistent with the epoch.
2. It re-arms the alarm.
3. It persists the zone name, for example ``timezone = Europe/Berlin``
   in the store. A legacy numeric ``timezone_idx`` file migrates once
   at load.
4. It re-gathers the moon in place for the new city
   (``moon_ui_tz_changed``). There is no re-bake
   (:doc:`observer view <../implementation/observer-view>`).

On the knob the zone applies and persists the same way, and the moon
re-gathers for the new city the same way (``moon_ui_tz_changed`` arms the
re-gather the day tick picks up -- the knob's gray scratch is
producer-owned, so the re-rotation rides the normal atomic swap instead
of an in-place re-fill, :doc:`../implementation/knob-display`).

The tabs below show the timezone screen on each family panel:
the S3, the P4 and the knob. On the S3 and P4 tabs the numbered
badges match the Elements table; the knob tab is the raw panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-tz_s3.png
         :alt: The timezone screen on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The timezone screen on the S3, 466×466. The badges are the numbers
         in the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-tz_p4.png
         :alt: The timezone screen on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The timezone screen on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_tz.png
         :alt: The timezone screen on the knob panel (360 px).
         :align: center

         The timezone screen on the knob, 360×360, as a raw panel capture
         (:doc:`the UI index <index>`). The shared ``screens.c`` is compiled
         under ``CONFIG_BOARD_KNOB``.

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
     - Caption (TIMEZONE)
     - The 32 px SSID font.
     - ``create_screen_settings_tz``

   * - 2
     - City roller
     - The 32 px SSID font, the only font covering letters and spaces. Centred and wide enough for the longest labels (Johannesburg, Buenos Aires). The selected index is the table index: the option strings are generated from the table in order, with no string parsing. Refresh selects ``clock_tz_index_of(settings_timezone())``. It falls back to the default index when the stored name is not in the table (a custom POSIX zone).
     - ``event_handler_cb_settings_tz_commit`` → :c:func:`clock_tz_apply` (:csrc:`components/clock/clock_tz.c`) → ``settings_set_timezone`` + ``settings_store_save`` + :c:func:`moon_ui_tz_changed`. Key ``timezone`` (the store, the zone's IANA name), ``CLOCK_DEFAULT_TIMEZONE`` (the seed).

   * - 3
     - Exit → hub
     - The shared bottom-centre exit back to the hub.
     - ``settings_sub_screen_prepare``

   * - 4
     - Body roller (Moon / Mars)
     - The multi-body selector: a self-labelled one-row roller above the caption, "BODY: MOON / BODY: MARS" -- the display page's "roller *is* the value display" pattern, because the 466 panel has no room for a second caption row plus a multi-row roller. Compiled only under ``CONFIG_UI_MARS_ENABLE``; the knob pins it ``n`` and never shows it. RELEASED persists the ``body`` key and arms the switch.
     - ``event_handler_cb_settings_body_commit`` → ``settings_set_body`` + ``settings_store_save`` + :c:func:`moon_ui_set_body`. Key ``body`` (the store, :doc:`the SPIFFS store <../reference/spiffs-store>`).

Where to go next
----------------

- :doc:`The observer view <../implementation/observer-view>`: how the zone's city turns the moon on screen.
- :doc:`Manual time entry <settings-time>`: the time screen that reads in this zone.
- :doc:`The SPIFFS store <../reference/spiffs-store>`: the ``timezone`` key.
- :doc:`Multi-body <../implementation/multi-body>`: the ``body`` key, the switch pipeline and the Mars day cache.
