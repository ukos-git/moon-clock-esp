The wheel keyboard (WiFi password)
==================================

.. brief:
   Reader: a developer working on the wheel keyboard or the credential hand-off.
   They already know: C, LVGL arcs and the Wi-Fi screen pair.
   After this page they can: trace a press from sector hit-test to the credential write.
   Page type: reference.

The wheel keyboard is the circular password entry for Wi-Fi: version 2,
the 12-sector hybrid. You reach it by tapping the centre entry of the
network list's roller, which prefills the SSID with its case kept. The
design record is :doc:`the round keyboard <../keyboard>`.

Sectors and layout
------------------

The sectors are proportional. The 26 slots of the active mode tile the
ring in equal shares (``SHARE = 360/26``). The 12 sectors group letters
by frequency (``[ab][cd][ef][gh][il][jkq][mn][op][rs][tu][vxz][wy]``)
and each spans n·SHARE. The grouping is the same in all four registers,
so the sector boundaries never move when the register changes. The
press position your hand has learnt therefore survives a switch from
abc to 123.

At rest the ring shows the 26 letters at r 168 and the 12 hairline
sector dividers (r 150..226).

The register arc holds four 60° keys (abc, ABC, 123, #\$) on the top
240° (LVGL 150..390, r 84..144, midline r 114). The bottom 120° holds
two keys, both at r 114:

- the house circle-check key commits (LVGL ~31.5..88.5);
- the circle-xmark key discards (~91.5..148.5).

How a press works
-----------------

Every press commits on release only. The reveal and the preview show
exactly what the release will commit.

The reveal
   On touch-down in the ring band (r 140..233), only the pressed
   sector's boxes appear. Each letter gets one thick, non-rounded arc
   box, and the boxes tile the sector edge to edge. The lit box inverts
   (white fill, near-black letter). The reveal stays on the sector you
   pressed first.

The hit-test
   The finger selects the exact box under it. Its angle names the
   sector, and its offset inside the sector names the box.

The centre preview
   This works like a DTMF phone keypad. While you press, the lit letter
   shows in the centre with "release commits". On release the character
   commits and the running entry re-appears (its last 6 characters plus
   an ellipsis).

The centre
   A plain tap on the centre backspaces. A 400 ms long press on the
   centre returns to the WiFi list, and so does the discard key on an
   empty entry. Version 2 has no exit inside the ring: the wheel uses
   the circle-xmark glyph for discard, so the standard circle-xmark
   exit button is deliberately left out.

The tabs below show the wheel keyboard on each family panel:
the S3, the P4 and the knob. On the S3 and P4 tabs the numbered
badges match the Elements table; the knob tab is the raw panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-wifi-password_s3.png
         :alt: The wheel keyboard for the WiFi password on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The wheel keyboard on the S3, 466×466. The badges are the numbers in
         the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-wifi-password_p4.png
         :alt: The wheel keyboard for the WiFi password on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The wheel keyboard on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_wifi_password.png
         :alt: The wheel keyboard for the WiFi password on the knob panel (360 px).
         :align: center

         The wheel keyboard on the knob, 360×360. The shared ``screens.c`` is
         compiled under ``CONFIG_BOARD_KNOB``. At 360 px the press partition
         of the character catch keeps the ring from stealing presses meant
         for the mode arc. :doc:`The knob display <../implementation/knob-display>`
         has the details.

:doc:`The round keyboard <../keyboard>` is the wheel's own design
record: the geometry, the functionality and the operable 1:1 widget.
:doc:`The round keyboard lab <../keyboard-lab>` is the full study of
alternatives. It covers the 13 methods considered, each in its own
operable 1:1 widget with its pros and cons. This page's annotated view
is built from the four raw shots of the register and press variants.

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
     - Letter ring (12 sectors)
     - The 26 letters of the active mode at r 168 (the reveal's letters at r 209). The transparent press band r 140..233 catches the touch-down. The inverse-transform idiom keeps the hit-test correct under the 90° orientation roll.
     - ``wheel_point_to_slot`` (the ``WHEEL_*`` geometry in :csrc:`components/ui/screens.c`)

   * - 2
     - Register key (abc)
     - The four 60° keys at r 114 (LVGL 150/210/270/330). The active mode's key is the lit INDICATOR part over the 240° MAIN track. Both parts are styled: a MAIN-only style leaves the indicator at the theme's vivid blue.
     - ``s_wheel_mode_keys`` (the four-key arc)

   * - 3
     - Commit (house circle-check)
     - Saves the credentials (``wifi_credentials_write``) and starts the WiFi sync (``action_start_wifi_sync``). The shot's "committed" variant lands on the transient WiFi screen. House circle-check at r 114 (LVGL ~31.5..88.5).
     - ``event_handler_cb_wheel_commit``. The credentials land in ``spiffs/wifi_credentials.txt``.

   * - 4
     - Discard (circle-xmark)
     - Clears the running entry without saving; on an empty entry it returns to the WiFi list. The circle-xmark key at r 114 (LVGL ~91.5..148.5). The icon is built from rotated bars, not a font glyph.
     - ``event_handler_cb_wheel_discard``

   * - 5
     - Centre: tap backspaces, hold returns
     - The centre tap box (r ~55) never overlaps the sweep band r 140..233. A plain tap backspaces. A 400 ms long press returns to the WiFi list.
     - the ``s_wheel_center`` box + ``wheel_hold`` (the sim's long-press re-drive)

   * - 6
     - SSID preview
     - The prefilled SSID, or "SELECT A NETWORK" when there is none (the plain-run shot). After a commit, the last 6 characters of the running entry plus an ellipsis. While pressed, the lit letter and "release commits".
     - ``settings_wheel_prefill_ssid``, the ``s_wheel_ssid_label`` object

Where to go next
----------------

- :doc:`The round keyboard <../keyboard>`: the design behind the wheel, for readers.
- :doc:`The network list <settings-wifi>`: the screen that hands the SSID to the wheel.
- :doc:`The transient WiFi screen <wifi>`: what runs after the credentials are saved.
