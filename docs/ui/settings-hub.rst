The settings hub
================

.. brief:
   Reader: a firmware developer working on the settings menu.
   They already know: C, LVGL basics, the ``UI_PX`` scaling macro.
   After this page they can: find each hub icon's target and explain the ring geometry on all three panels.
   Page type: reference.

The settings hub is the root of the settings menu: a black screen with an exit button in the centre and a ring of icons, one per settings screen.
A tap on the home screen opens it.

How it behaves
--------------

A tap on a ring icon opens that settings screen.
A tap on the centre exit returns to the calling level, which is the airplane home screen on the normal path.

The icons sit at equal arc distances, 360/n degrees apart.
Every board has 8, 45° apart.
The rings open with a clock icon for manual time entry — the offline fallback: when WiFi sync is unavailable, the time can still be corrected by hand.

The deep-sleep icon is anchored at the bottom (180°).
The code finds it by target, not by index, so the anchor cannot drift when the ring's count or order changes.
The moon icon's weight tells the two sleep screens apart: regular for light sleep, solid for deep sleep.

On the knob, a dial detent moves a focus cursor round the ring and a tap commits (:ref:`dial-semantics-knob <dial-semantics-knob>`).

Screenshots
-----------

The tabs below show the hub on each family panel: the S3, the P4 and
the knob at rest. On the S3 and P4 captures the numbered badges match
the Elements table. The knob tab also shows the dial cursor after one
detent.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-hub_s3.png
         :alt: The settings hub on the S3 panel, with numbered callouts on the exit and each ring icon.
         :align: center

         S3, 466×466. The numbered badges match the Elements table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-hub_p4.png
         :alt: The settings hub on the P4 panel, with numbered callouts on the exit and each ring icon.
         :align: center

         P4, 720×720. The same ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_hub.png
         :alt: The settings hub on the knob's 360 px panel at rest: eight icons and a white centre exit.
         :align: center

         Knob, 360×360, at rest: the shared ``screens.c`` compiled under ``CONFIG_BOARD_KNOB``.
         Eight icons, like the P4 and the S3; the centre exit is white.

      The knob's EC1 encoder moves a cursor over the same shared handlers
      (:ref:`dial-semantics-knob <dial-semantics-knob>`). The next capture
      is the hub after one clockwise detent (``screens_dial_step(+1)``).

      .. figure:: ../img/screens/knob/settings_hub_dial.png
         :alt: The settings hub on the knob after one clockwise dial detent, with one ring icon white and the others grey.
         :align: center

         The same hub after one clockwise dial detent.
         The focused ring icon is white and the unfocused ones grey; when the centre exit is the cursor, it carries the focus ring.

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
     - Exit (centre circle-xmark)
     - Back to the calling level: the airplane screen on the normal path. The exit loads the home screen only and starts no sync. The sync triggers are the hourly gate, the wake path on the clocks and the keyboard commit (:doc:`the transient WiFi screen <wifi>`).
     - ``event_handler_cb_hub_exit``, ``settings_hub_icon``'s sibling ``settings_create_exit_button``

   * - 2
     - Alarm sound (speaker, solid)
     - The four-loop sound picker. The ES8311 codec is on both clocks; the knob reaches the screen on the shared ring, but its silent ``esp_codec_dev`` shim previews nothing.
     - :doc:`settings-alarm-sound <settings-alarm-sound>`; option ``alarm_sound_id``

   * - 3
     - Alarm (clock, regular)
     - The alarm rules screen (the master toggle and the three entries).
     - :doc:`settings-alarm <settings-alarm>`

   * - 4
     - Light sleep (regular moon)
     - The idle-timeout picker (1–30 min).
     - :doc:`settings-light-sleep <settings-light-sleep>`; option ``idle_timeout_sec``

   * - 5
     - Deep sleep (solid moon)
     - The sleep-countdown picker (1–30 min).
     - :doc:`settings-deep-sleep <settings-deep-sleep>`; option ``deep_sleep_countdown_sec``

   * - 6
     - WiFi
     - The access-point scan list. A background scan runs while the screen is open.
     - :doc:`settings-wifi <settings-wifi>`

   * - 7
     - Timezone (globe, solid)
     - The named-zone picker (67 curated cities).
     - :doc:`settings-tz <settings-tz>`; key ``timezone``

   * - 8
     - Display base angle (rotate, solid)
     - The wall-mount base-angle trim. A 0..359 roller sets the display's zero angle, and the value saves on release (settings.txt ``display_rotation_deg``).
     - :doc:`settings-display <settings-display>`

   * - 9
     - Time (clock, regular)
     - The ring's manual-time-entry icon, the first entry in the ring array on every board — the offline fallback when WiFi sync is unavailable. The commit writes the PCF85063A on the S3 and the host clock on the P4 and the knob.
     - the ``GLYPH_CLOCK`` row of the ring array → :doc:`settings-time <settings-time>`

Implementation notes
--------------------

The centre exit is the fa-circle-xmark glyph itself: the white disk is the 96 px font's ink.
The ``UI_PX(150)`` argument only widens the tap box.
The ring radius is uniform across the family at ``UI_PX(162)`` — 162 px on the S3, 250 on the P4 and 125 on the knob.
The radius is 162 and not 140 because at 140 the 8-icon chord (~107 px) barely clears the 96 px icon ink; at 162 (~124 px) the inner and outer margins (exit disk, panel rim) still clear with headroom.

The wheel keyboard (:doc:`settings-wifi-password <settings-wifi-password>`) has no hub icon.
You reach it by tapping an access-point row on the WiFi screen, and its ways back are the centre long press and the discard key on an empty entry.

The ring, computed per variant
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Every hub dimension is a ``UI_PX()`` literal of the 466 px design (``UI_PX(x) = x · panel / 466``, integer division).
The one exception is the icon ink, which comes from the per-panel pre-baked font tier.
Its sizes, 96, 148 and 74 px, follow the same 466 → 720 → 360 ratio and are baked once into ``fonts{,_p4,_knob}/`` (:doc:`the knob display <../implementation/knob-display>` records the tiers).
So the ring is one design read at three scales, at one radius: ``R = UI_PX(162)`` on every panel.

.. list-table::
   :header-rows: 1
   :widths: 34 22 22 22

   * - Hub quantity (code source)
     - S3 466
     - P4 720
     - knob 360
   * - ring icons ``n`` (ring array; clock icon first, every board)
     - 8
     - 8
     - 8
   * - angle step ``360/n``
     - 45.0°
     - 45.0°
     - 45.0°
   * - ring radius ``R`` (``UI_PX(162)``, uniform)
     - 162
     - 250
     - 125
   * - icon ink ⌀ (icon font tier)
     - 96
     - 148
     - 74
   * - centre exit tap box ``UI_PX(150)``
     - 150
     - 231
     - 115
   * - exit disk ink ⌀ (same glyph tier)
     - 96
     - 148
     - 74
   * - exit rim → icon inner edge ``R − ink``
     - 66
     - 102
     - 51
   * - icon outer edge → panel rim ``panel/2 − R − ink/2``
     - 23
     - 36
     - 18
   * - adjacent chord ``2R·sin(step/2)``
     - 124
     - 191
     - 95
   * - chord clearance ``chord − ink`` (icons never crowd)
     - 28
     - 43
     - 21
   * - sub-screen exit tap box (call passes ``UI_PX(90)``, floored at ``UI_PX(96)``)
     - 96
     - 148
     - 74

The chord clearance is the crowding margin.
Every ring keeps at least 21 px between neighbouring icons; the knob's 8-icon ring is the tightest (21 px, about a quarter of an icon).
Integer division floors each literal separately, so the gaps are exact differences of ``UI_PX`` values, not ``UI_PX`` of a difference: at 720, ``250 − 148 = 102``, while ``UI_PX(44)`` floors to 67.

``docs/tools/gen_hub_ring.py`` draws the figure below from the code's ring arithmetic.
The icon centres are the positions ``create_screen_settings_hub`` computes: θ clockwise from 12 o'clock, ``θ = 180° + step·(i − deep)``, position ``(R·sin θ, −R·cos θ)``.
All three panels show the same 8-icon lattice: the clock icon at 45° (about 1:30), alarm at 3 o'clock, light sleep at 4:30, deep sleep at exactly 6, WiFi at 7:30, timezone at 9, the speaker at 10:30 and rotate at 12.
The deep-sleep anchor holds on every board because the code finds it by target, not index.

.. figure:: ../_static/figs/hub_ring.png
   :alt: The hub ring on the three panels, drawn to scale: panel edge, ring circle, exit disk and icon centres at the computed angles.
   :align: center

   The three rings to scale: panel edge (solid), ring circle at ``R`` (dashed), exit disk (amber, tap box dotted) and icon centres (blue) with the clock position they land on.

Where to go next
----------------

- :doc:`The UI index <index>`: the full navigation graph the hub sits in.
- :doc:`The display trim <settings-display>`: the rotate icon's screen and its roller.
- :ref:`dial-semantics-knob <dial-semantics-knob>`: how the knob's dial drives the same ring.
