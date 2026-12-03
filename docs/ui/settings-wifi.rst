The network list
================

.. brief:
   Reader: a developer working on the network list or the Wi-Fi scan path.
   They already know: C, LVGL rollers and the wifi manager.
   After this page they can: trace the scan, the roller cursor and the hand-off to the wheel.
   Page type: reference.

The network list shows the access points (APs) from a Wi-Fi scan: the
"NETWORKS" header with the WiFi icon, above one ``lv_roller``. All three
boards share this one list widget. A row of selectable labels reads too
small on the knob's 360 px panel, so there is exactly one Wi-Fi
selection UI on the whole family.

How the roller shows the cursor
-------------------------------

The centre of the roller window is the cursor. The selected entry
renders white and its neighbours grey, with no highlight box. This is
the same white-and-grey cursor language the other settings screens use.

Entries are font-safe. The SSID font covers only space, ``-``, ``:``,
digits and upper-case letters. The SSID is therefore upper-cased and
truncated to 14 characters plus ``+``. The strength carries the "DBM"
suffix, because lower-case dBm would render as missing-glyph boxes.

Entries are centre-aligned. A field report found that a left-aligned
column read as "ragged left, not centered". An entry wider than the
roller clips symmetrically at the panel's chord, but entries are
already truncated. The display transform is cosmetic: the raw SSID, in
its original case, still reaches the keyboard.

Tapping the roller's centre entry enters the
:doc:`wheel keyboard <settings-wifi-password>` with that AP's SSID
prefilled. The credential keeps its original case. On the knob, the
dial commit re-sends exactly that ``CLICKED`` event.

How the scan runs
-----------------

A background scan (``wifi_scan_begin``) runs while the screen is open.
The 10 ms tick polls ``wifi_scan_in_progress()``, and the roller's
options render when the scan finishes. A bounded retry (4 attempts,
1 s apart) covers a first scan that returns 0 APs.

While the scan runs, and when it found nothing, the roller is hidden.
A centred placeholder label then carries the line ("SCANNING" or
"NO APS FOUND"). The placeholder is deliberately not a roller option.
A NORMAL-mode roller with one option clamps its scroll at 0 and would
pin the single line to the top of the window. A field report caught
this as "scanning is not centered".

The scan also survives the wifi manager tearing the radio down under
it. Two paths call ``wifi_manager_deinit()`` during a blocking scan:
the airplane hand-off on settings entry and the end of the hourly sync.
On the S3 that call also ``esp_wifi_deinit``\ s the driver. The scan
then takes radio ownership itself on the next attempt and cleans up
when done (S3 only).

The opposite case is guarded too. While a scan is in flight,
``wifi_manager_init()`` returns ``ESP_ERR_INVALID_STATE`` ("AP scan
owns the radio -- WiFi init deferred") instead of aborting on the
already-started radio. The caller (boot, hourly sync or reconnect)
retries on a later pass.

Roller geometry
---------------

Two LVGL geometries matter in ``create_screen_settings_wifi``.

First, the tier face and the border width must be set before
``lv_roller_set_visible_row_count``. The tier face is the ``_48_ssid``
file, baked per tier: 37 px on the knob, 48 px on the S3 and 74 px on
the P4. ``lv_roller_set_visible_row_count`` sizes the roller's height
from the font currently set on the MAIN part (LVGL 9.6
``lv_roller.c``). Setting the fonts afterwards froze the height at
the default font's and clipped the window to about 1.5 rows.

Second, the clocks widen the roller to ``UI_PX(430)``, the round
panel's chord at the list's band. The knob keeps its ``UI_PX(300)``.

The knob shows 4 visible rows and the clocks 3. The clocks have the
bigger face in the same band between the title and the bottom-centre
exit. The bottom row of :doc:`the UI index <index>` lists the computed
geometry per panel: the roller box, the cursor row and the band the
placeholder shares (``docs/tools/gen_roller_screens.py``).

The tabs below show the network list on each family panel: the
S3, the P4 and the knob. On the S3 and P4 captures the numbered badges
match the Elements table; the knob tab is the raw panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-wifi_s3.png
         :alt: The network list on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The network list on the S3, 466×466. The badges are the numbers in
         the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-wifi_p4.png
         :alt: The network list on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The network list on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_wifi.png
         :alt: The network list on the knob panel (360 px).
         :align: center

         The network list on the knob, 360×360. The shared ``screens.c`` is
         compiled under ``CONFIG_BOARD_KNOB``. Here the roller shows four rows
         (three on the clocks) at its narrower 300 px width.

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
     - Header (WiFi icon)
     - The 96 px solid WiFi glyph above the title.
     - ``create_screen_settings_wifi``

   * - 2
     - Title (NETWORKS)
     - The 32 px SSID font.
     - ``create_screen_settings_wifi``

   * - 3
     - Roller: centre tap → the wheel
     - The family ``lv_roller`` in NORMAL mode: it clamps at the ends like a real roller and does not wrap on a finite AP list. The window-centre tap prefills the raw SSID (case kept), loads the wheel screen and refreshes it. The handler's log line names the SSID length.
     - ``event_handler_cb_wifi_roller``, ``settings_wheel_prefill_ssid``. The credentials land in ``spiffs/wifi_credentials.txt`` (gitignored, runtime-owned).

   * - 4
     - Exit → hub
     - The shared bottom-centre exit back to the hub.
     - ``settings_sub_screen_prepare``

Where to go next
----------------

- :doc:`The wheel keyboard <settings-wifi-password>`: where a picked network's password is typed.
- :doc:`The transient WiFi screen <wifi>`: the connection and NTP sync.
- :doc:`The settings hub <settings-hub>`: the ring this screen opens from.
