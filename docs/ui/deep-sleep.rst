Deep sleep
==========

.. brief:
   Reader: a firmware developer working on the sleep states.
   They already know: C, LVGL basics, light sleep.
   After this page they can: say what the dark screen holds and why the CPU keeps running.
   Page type: reference.

Deep sleep is the dark state at the end of the sleep countdown.
The clock is hidden and the panel's backlight is off, so the screen is a flat black disk.

How it behaves
--------------

The deep-sleep countdown, armed at light-sleep entry, starts this state when it expires.
The screen root has no tap handler.
Waking goes through the wake paths of :doc:`the sleep machine <../implementation/clock-sleep>`.

The product's "deep sleep" is app-level: the CPU keeps running.
Neither clock board can wake from a true ``esp_deep_sleep`` on a timer or alarm.
On the S3 the RTC (real-time clock) alarm line lands on pin 3 of the TCA9554 expander, which is polled every 1.3 s and is not a wake input.
The P4 has no RTC chip at all (:doc:`the S3 board <../devices/s3>`, :doc:`the P4 4C <../devices/p4>`).

Screenshots
-----------

The tabs below show the deep-sleep screen on each family
panel: the S3, the P4 and the knob. On the S3 and P4 tabs the
numbered badges match the Elements table; the knob tab is the raw
panel.

.. board-tabs::

   .. board-tab:: S3

      .. figure:: ../img/screens/annot/deep-sleep_s3.png
         :alt: The deep-sleep screen on the S3 panel, with numbered callouts on each element.
         :align: center

         S3, 466×466. The numbered badges match the Elements table.

   .. board-tab:: P4

      .. figure:: ../img/screens/annot/deep-sleep_p4.png
         :alt: The deep-sleep screen on the P4 panel, with numbered callouts on each element.
         :align: center

         P4, 720×720. The same ``UI_PX`` layout, scaled.

   .. board-tab:: Knob

      .. figure:: ../img/screens/knob/deep_sleep.png
         :alt: The deep-sleep screen on the knob's 360 px panel, the ladder's last-lit frame before the real deep sleep.
         :align: center

         Knob, 360×360. The ladder's last-lit frame (``power.c``):
         the clock hidden, the panel RAM still holding this frame when the
         backlight goes off and the real ``esp_deep_sleep_start`` (RTC TIMER
         wake) follows.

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
     - Moon (the parked static frame)
     - The deep transition parks on the same static frame that light sleep holds. With the backlight off nothing shows, but the app layer keeps the image live for the alarm poll's wake.
     - ``create_screen_deep_sleep``; option ``UI_DEEP_SLEEP_COUNTDOWN_SEC`` (the countdown that armed this transition)

   * - 2
     - Clock (hidden at the full deep dim)
     - The widget is attached but the panel is off. The app-level sleep keeps the CPU running, so the alarm's poll still fires from the dark screen.
     - ``create_screen_deep_sleep``; option ``UI_DEEP_SLEEP_COUNTDOWN_SEC`` (the countdown that armed this transition)

   * - 3
     - Sleep indicator
     - The small glyph below the clock at (185, 320), the alarm screen's companion (same position, ``GLYPH`` label).
     - ``create_screen_deep_sleep``

Implementation notes
--------------------

Whenever the shown phase has a dark side, that dark side is a computed, backlit surface, not a texture (:doc:`the dark side <../science/darkside>`).

The knob is the exception the clocks' hardware cannot match: it loads
the same family screen as the last-lit frame of its sleep countdown
(``power.c``), the panel RAM still holds it when the
backlight goes off, and then it runs the real ``esp_deep_sleep_start``
with an RTC TIMER wake (see :doc:`the UI index <index>`,
:doc:`the knob display <../implementation/knob-display>`).

Where to go next
----------------

- :doc:`The sleep-countdown settings <settings-deep-sleep>`: how the user sets or disables the countdown.
- :doc:`The alarm screen <alarm>`: what the alarm poll shows when it fires from here.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: the full sleep ladder.
