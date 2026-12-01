The hardware
============

.. brief:
   Reader: an electronics hobbyist or maker who wants to know what is on the boards, how they are wired and powered, how the case holds them, or how a board of our own would look.
   They already know: voltage, current and Ohm's law, what I²C and SPI are, how to read a schematic and a datasheet pin table; no C needed.
   After this page they can: find the page for the part they care about, and name the rules a hardware change must not break.
   Page type: explanation (section index).

This is the hardware track of level 3.
It covers the electronics on the three boards, the 3D-printed case, and the proposed Moon v1 board.
It reads like a schematic review, not like a code review: parts, nets, pins and power, with no C in the main text.
For the same boards from the code's side, see :doc:`the firmware <../implementation/index>`.
For the boards without the electronics, see :doc:`the boards <../devices/index>`.

What a clock board needs
------------------------

Every board in the family has the same five jobs.
Each one maps to a part and a bus.

.. list-table::
   :header-rows: 1
   :widths: 22 30 48

   * - Job
     - Part
     - Why it matters here
   * - Think
     - an ESP32-S3 or ESP32-P4 microcontroller
     - It computes the Moon picture pixel by pixel, so it needs a
       floating-point unit and megabytes of extra RAM (PSRAM).
   * - Show
     - a round display and its controller chip
     - The picture travels over a fast serial bus (QSPI) or a camera-style
       link (MIPI-DSI). The bus decides how fast a frame lands.
   * - Listen
     - a touch controller, a motion sensor, a dial
     - All sit on I²C or plain GPIO lines. One of them must be able
       to wake a sleeping chip.
   * - Keep time
     - a real-time clock (RTC) chip, or the chip's own RTC timer with
       a 32 kHz crystal
     - The time survives sleep. Only a line wired to a wake-capable
       pin can wake the chip for the alarm.
   * - Get power
     - USB-C, and on the knob a LiPo cell with a charger
     - A battery adds a gauge (an ADC reading behind a resistor
       divider) and makes real deep sleep worth having.

:doc:`What's on each board <electronics>` goes through these jobs board by board.

Rules a hardware change must keep
---------------------------------

Three rules come from bench failures.
Each is stated once here and explained on the page linked.

- **One screw, gently, never on the display.**
  Each board is held by exactly one M2.5 screw in a printed boss, at most 0.5 N·m, on a vendor mounting hole away from the display and the battery.
  The knob needs no screw at all.
  Overtightened case screws once flexed the knob's board until a ground pinched and it reset (:doc:`the housing <housing>`).
- **An alarm must reach a wake-capable pin.**
  A chip in deep sleep listens only to a few special pins.
  On the S3 board the RTC's alarm output goes to an IO expander instead, so a true deep sleep could never be woken by the alarm (:doc:`What's on each board <electronics>`).
- **Measure the battery on ADC1.**
  On the ESP32-S3 the second analog converter (ADC2) is shared with the Wi-Fi radio, so a reading taken there can fail while Wi-Fi is on.
  The knob's gauge and the Moon v1 design both use ADC1 (:doc:`Moon v1 <moonv1>`).

The pages in this track
-----------------------

.. list-table::
   :header-rows: 1
   :widths: 28 72

   * - Page
     - What it covers
   * - :doc:`electronics`
     - The chips, buses, power and wake wiring of the three boards,
       side by side, and where each board's full pin table lives.
   * - :doc:`housing`
     - The 3D-printed stand: the geometry, the parameters file, the
       Blender build and the two audits that check the printable parts.
   * - :doc:`moonv1`
     - The proposed board of our own, and the three wiring problems of
       the vendor boards that it fixes.

Where to go next
----------------

- :doc:`What's on each board <electronics>`: start here if you have a board in hand.
- :doc:`The S3 board <../devices/s3>`: the full pin map of the default board.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: what the firmware does with the wake lines.

.. toctree::
   :hidden:

   electronics
   housing
   moonv1
