The sleep countdown (deep sleep)
================================

.. brief:
   Reader: a developer working on the deep-sleep countdown or its kill switch.
   They already know: C, the sleep state machine and the settings store.
   After this page they can: find the countdown roller, the kill switch and their store keys.
   Page type: reference.

This screen sets the deep-sleep countdown in minutes. It is the twin
of the :doc:`idle-timeout screen <settings-light-sleep>`: the same
parameterized builder, called with ``screen = 1``. The countdown roller
sits centred on its row. The icon-only power-off kill switch sits at
its right edge: a 96 px solid ``power-off`` glyph, in the same "roller
plus icon toggle to the right" layout.

The countdown takes effect at the next light-sleep entry. That entry
arms the RTC one-shot and triggers the deep-sleep transition when it
expires; sleep depth follows the timer
(:doc:`the sleep machine <../implementation/clock-sleep>`). The deep
transition ends on the flat-black disk with the backlight off.

The kill switch
---------------

The kill switch disables the countdown. Its store key is
``deep_sleep_countdown_enable``, default on. Tapping the glyph flips
the flag, saves the store and recolours the glyph:

- white: the countdown is armed;
- grey: the countdown will not be armed, and the roller is locked.

A locked roller neither scrolls nor commits, because the ``RELEASED``
handler refuses. On the knob, the dial layer refuses the dial steps as
well. The selected row dims to moon grey.

With the countdown off, the device stays dimmed in light sleep
indefinitely. The entry logs "not armed, staying in light sleep". The
existing touch and tilt wake paths still bring it home.

The flag is read live at the arming site, when the next light-sleep
entry would arm the one-shot. A re-enable therefore takes effect at
that very entry, and a disable at the next one. Re-entering the screen
re-applies the lock (the per-entry refresh).

The tabs below show the sleep countdown screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/settings-deep-sleep_s3.png
         :alt: The deep-sleep countdown on the S3 panel (466 px), annotated with numbered badges.
         :align: center

         The sleep countdown on the S3, 466×466. The badges are the numbers
         in the element table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/settings-deep-sleep_p4.png
         :alt: The deep-sleep countdown on the P4 panel (720 px), annotated with numbered badges.
         :align: center

         The sleep countdown on the P4, 720×720: the same ``UI_PX`` layout,
         scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/settings_deep_sleep.png
         :alt: The deep-sleep countdown on the knob panel (360 px).
         :align: center

         The sleep countdown on the knob, 360×360. The shared ``screens.c`` is
         compiled under ``CONFIG_BOARD_KNOB``. On the knob the same
         ``deep_sleep_countdown_sec`` key arms its RTC TIMER deep sleep. The
         power-off toggle skips that rung, so the board dims and stays dim.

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
     - Caption (SLEEP COUNTDOWN)
     - The deep-sleep entry's caption (the light-sleep screen reads IDLE TIMEOUT).
     - ``settings_create_sleep_screen`` (``screen = 1``)

   * - 2
     - Sleep countdown (1–30 min)
     - Minutes on the screen, seconds in the store. Takes effect at the next light-sleep entry, which arms the one-shot (:doc:`the sleep machine <../implementation/clock-sleep>`). Locked while the kill switch is off: no scroll or commit, selected row grey.
     - ``event_handler_cb_settings_sleep_roller_released``. Options: ``deep_sleep_countdown_sec`` (the store), ``UI_DEEP_SLEEP_COUNTDOWN_SEC`` (the seed). The lock guard refuses a commit while ``deep_sleep_countdown_enable`` is off.

   * - 3
     - Power-off toggle (the countdown kill switch)
     - 96 px solid ``power-off`` glyph (``GLYPH_POWER_OFF``, U+F011). White: the countdown is armed. Grey: it will not be armed, the device stays dimmed in light sleep and the roller is locked. A tap flips ``deep_sleep_countdown_enable``, saves the store, recolours the glyph and locks or unlocks the roller, the same idiom as the alarm master toggle.
     - ``event_handler_cb_settings_sleep_toggle_clicked``. The live gate (``settings_deep_sleep_countdown_enable()``) wraps the sole arming site in ``action_switch_to_light_sleep_screen``. On the knob the same key skips the ladder's deep-sleep rung.

   * - 4
     - Exit → hub
     - The shared bottom-centre exit back to the hub.
     - ``settings_sub_screen_prepare``

Where to go next
----------------

- :doc:`The idle timeout <settings-light-sleep>`: the twin screen for the light-sleep step.
- :doc:`Deep sleep <deep-sleep>`: the state this countdown leads to.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: the countdown and the sleep ladder.
