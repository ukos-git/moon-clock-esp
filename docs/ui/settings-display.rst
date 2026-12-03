The display trim
================

.. brief:
   Reader: a developer working on the wall-mount trim or the orientation pipeline.
   They already know: C, the orientation base and the settings store.
   After this page they can: find the roller, the preview card and the live-tilt commit path.
   Page type: reference.

The display trim sets the clock's zero angle: the rotation the whole
screen carries when the clock hangs on the wall at an angle that is not
a multiple of 90°. A house roller sets it in degrees clockwise from
12 o'clock, 0..359. You reach it from the hub's rotate-arrow icon on
all three boards. On the knob, the dial steps the same roller in 5°
detents and a tap commits.

The value is persisted as the ``display_rotation_deg`` line of
``settings.txt``. The accessors are :c:func:`settings_display_rotation_deg`
and :c:func:`settings_set_display_rotation_deg`, and the store clamps
the value to 0..359.

The trim is the user half of the orientation base.
``action_orientation_set_user_base_deg`` adds it to the build-time
``UI_ORI_BASE_V10``, a single ``900`` shared by all three panels and
multiplied by ``UI_CLOCK_ROLL_SIGN``. It then re-pushes
``transform_rotation`` to every screen root. The screen under your
finger therefore tilts for real on release, and that live tilt is the
calibration.

The roller is the value display; there is no separate readout. It is
the house single-slot roller that the alarm, time and pomodoro pickers
also use (``settings_create_roller``). A thin handle at the panel rim
would be too small to grab reliably on a touch panel. Scrolling moves
the working angle live: ``LV_EVENT_VALUE_CHANGED`` tips the preview
card. ``LV_EVENT_RELEASED`` persists the value and re-pushes it.

The tabs below show the display trim on each family panel: the
S3, the P4 and the knob. On the S3 and P4 captures the numbered badges
match the Elements table; the knob tab is the raw panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-display_s3.png
         :alt: The display trim on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The display trim on the S3, 466×466. The badges are the numbers in
         the element table. The roller is centred on ``0``, a trim of 0°.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-display_p4.png
         :alt: The display trim on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The display trim on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_display.png
         :alt: The display trim on the knob panel (360 px).
         :align: center

         The display trim on the knob, 360×360. The shared ``screens.c`` is
         compiled under ``CONFIG_BOARD_KNOB``. The dial steps the roller at
         focus 0, one detent is 5°, and a tap commits.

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
     - Caption (ZERO ANGLE)
     - The 32 px SSID font, the theme's grey.
     - ``create_screen_settings_display``

   * - 2
     - Roller (0..359)
     - The house single-slot roller (``settings_create_roller``, ``LV_ROLLER_MODE_NORMAL``, one visible row, the 48 px numbers font) is the value display. The centred white entry is the working angle and the greyed neighbour the next detent. Scrolling moves the angle live; a release commits. On the knob the dial's ``dial_roller_pair`` maps this roller to focus 0 and steps it ±5° per detent.
     - ``settings_create_roller`` + ``event_handler_cb_settings_display_roller`` (VALUE_CHANGED)

   * - 3
     - Preview card + tip
     - A 118 px grey-outlined card, centred on the panel. It is not lower-centre, because at +78 it overlapped the exit disk. A white tip bar marks "up". The bar is a child at top-centre, so the card's transform carries it. The card tips with the trim through the same setter the pipeline uses (``transform_rotation`` in 0.1° units, centre pivot), so the preview and the content agree by construction.
     - ``lv_obj_set_style_transform_rotation`` (the same call ``ori_apply_v10`` makes), driven by ``settings_display_apply``

   * - 4
     - Exit → hub
     - The shared bottom-centre exit back to the hub.
     - ``settings_sub_screen_prepare``

Commit semantics
----------------

Scrolling only moves working state, and the release commits.
``event_handler_cb_settings_display_save`` runs on the roller's
``LV_EVENT_RELEASED`` and does three things:

1. ``settings_set_display_rotation_deg``;
2. ``settings_store_save``, the SPIFFS write, logged as
   ``display base trim N deg saved``;
3. ``action_orientation_set_user_base_deg``, the immediate re-push
   to all roots.

The trim applies before the ``UI_CLOCK_ROLL_SIGN`` flip. It therefore
reads as "degrees clockwise on the wall" on every board, whatever the
sign. The 90° tilt steps from the IMU stack on top: the trim is the base
that the step rotations turn about.

On the knob, the dial steps the same roller (``dial_roller_pair`` focus
0) by ±5° per detent. A click commits through the same release path:
``screens_dial_commit`` sends ``LV_EVENT_RELEASED`` on
``s_display_roller``.

Durability
----------

The value survives power loss, both a plain unplug and a soft reset.
Nothing formats the ``storage`` partition at boot, and
``settings_store_load`` re-reads the line before
``action_orientation_init`` seeds the pipeline from it.

This was bench-verified on the S3 on 2026-11-25. A ``read_flash`` of
the storage partition showed the committed value, plus the SPIFFS
garbage-collect history of every earlier save. The next boot's log
loaded the value and applied it from the first frame.

Only a full ``idf.py flash`` resets the trim to 0. It re-bakes the
partition from the source tree's ``spiffs/``, which carries no
``settings.txt``. This is the documented reset of the whole
runtime-owned store (:doc:`the SPIFFS store <../reference/spiffs-store>`).
If the trim "came back" to its default after what looked like a power
cycle, a firmware flash happened in between.

The knob has one caveat: its boot does not re-apply the stored trim.
Its boot path has no ``action_orientation_init``, and its IMU is the
fixed-upright stub. The knob reads the value back the same way and
applies it live at the next release, but until then the display comes
up untrimmed.

Where to go next
----------------

- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: the orientation pipeline the trim feeds.
- :doc:`The settings hub <settings-hub>`: the ring this screen opens from.
- :doc:`The SPIFFS store <../reference/spiffs-store>`: the key the trim is saved under.
