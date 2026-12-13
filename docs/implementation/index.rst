The firmware
============

.. brief:
   Reader: a developer who wants to read, port or change the firmware.
   They already know: C, FreeRTOS tasks and mutexes, the basics of LVGL and ESP-IDF; the science section's idea of a bake helps.
   After this page they can: find the page for the part they will change, and name the rules a change must not break.
   Page type: explanation (section index).

This is the entry to level 3, the code. It explains which code runs
where, how a computed Moon reaches the screen, and how the clock
decides when to sleep. For the model the code implements, see
:doc:`the science <../science/index>`. For the same story without
code, see :doc:`How the clock works <../how-it-works>`.

Start with :doc:`architecture`. It is the map of tasks, buffers and
locks that every other page refers back to. Then read the page for the
part you want to change.

Rules a change must keep
------------------------

Four rules carry most of the design. Breaking one ships a visible bug,
so each is stated here once and explained on the page linked.

- **A frame reaches the panel whole.** Every Moon frame is flushed in
  one atomic whole-panel refresh. A half-computed or half-drawn Moon
  never shows. The only flow that touches the panel brightness around
  a switch is the fade to black (:doc:`architecture`,
  :doc:`display`).
- **The S3's PSRAM cannot feed SPI DMA.** Flush strips are staged
  through internal RAM in 25-row slices, one in flight at a time
  (:doc:`display`).
- **The binary has a hard ceiling.** Each board's ``factory``
  partition caps the firmware size. Check it after every build
  (:doc:`../verification/binary`, :doc:`../reference/partitions`).
- **A Kconfig option set to n is undefined, not 0.** Runtime values go
  through getters seeded with ``#ifndef``, never through a redefined
  ``CONFIG_`` macro (:doc:`../reference/build-system`).

The pages in this section
-------------------------

.. list-table::
   :header-rows: 1
   :widths: 28 72

   * - Page
     - What it covers
   * - :doc:`architecture`
     - The tasks, the two CPU cores, the buffers, and the rules that
       keep frames from tearing.
   * - :doc:`core-c`
     - The portable C library that turns a time into a square Moon
       image (400 × 400 on the S3). The same code runs on the boards and on a PC.
   * - :doc:`rotate-lut`
     - Rotating the Moon in the screen plane, and converting gray
       levels to the panel's colour format.
   * - :doc:`display`
     - How a finished frame gets to the panel in one piece.
   * - :doc:`animations`
     - What still moves: the re-bake when the clock is tilted, the
       hourly refresh, the boot's first frame and the screen fades.
   * - :doc:`compute-progress`
     - What the screen shows while a new Moon is being computed, and
       the boot first frame (the newest stored hour or the knob's
       saved frame) that lands before it.
   * - :doc:`observer-view`
     - Tilting the Moon to match the view from the chosen time zone's
       city.
   * - :doc:`clock-sleep`
     - The minute tick, the alarm, and the sleep and wake state machine.
   * - :doc:`p4-port`
     - What changed to run the same product on the 720 × 720 4C board.
   * - :doc:`knob-display`
     - How the knob board shares the screens and adds its dial, battery
       gauge and real deep sleep.
   * - :doc:`multi-body`
     - The body seam: one renderer, two bodies -- the Mars ephemeris and
       assets, the daily cadence and day cache, the runtime switch, and
       why the selector is not a hub icon.

The rest of level 3
-------------------

- :doc:`The screens <../ui/index>`: one page per screen, with the
  element-by-element link to the code and the settings that drive it.
- :doc:`Verification <../verification/index>`: the image gate, device
  checks from serial logs, timings and binary sizes.
- :doc:`The reference <../reference/index>`: the build system, every
  Kconfig option, the constants, the flash layout and the APIs.

.. toctree::
   :hidden:

   architecture
   core-c
   rotate-lut
   display
   animations
   compute-progress
   observer-view
   clock-sleep
   p4-port
   knob-display
   multi-body
