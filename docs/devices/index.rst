The boards
==========

.. brief:
   Reader: someone choosing a board for the clock, or wondering what their board can and cannot do.
   They already know: what a touch screen, Wi-Fi and a rechargeable battery are.
   After this page they can: pick the board that fits them and know what each one leaves out.
   Page type: explanation (a comparison).

The clock runs on three round-screen boards from Waveshare.
They run the same clock, but each has its own size, inputs and limits.
This page helps you choose.

.. toctree::
   :maxdepth: 1

   s3
   p4
   knob
   build-and-flash

Choose a board
--------------

If you have no board yet, buy the S3 AMOLED board.
It is the default, the best tested, and the only one with a separate clock chip that keeps time accurately while the screen is off.

.. list-table::
   :header-rows: 1
   :widths: 22 26 26 26

   * -
     - :doc:`S3 AMOLED <s3>` (default)
     - :doc:`P4 4C <p4>`
     - :doc:`Knob <knob>`
   * - Screen
     - 1.75 inch (4.4 cm) across, 466 × 466 pixels; AMOLED, so black
       is truly black
     - 4 inch (10 cm) across, 720 × 720 pixels; the largest and
       sharpest Moon
     - 1.8 inch (4.6 cm) across, 360 × 360 pixels
   * - How you control it
     - touch; tilt the board to wake it
     - touch
     - touch and a turning dial around the screen
   * - Power
     - USB cable
     - USB cable
     - built-in battery, charged over USB
   * - Alarm sound
     - yes
     - yes
     - no; the alarm only shows on screen
   * - Keeps time when the screen is off
     - yes, with its own clock chip
     - yes, with the main chip's own timer
     - yes, with the main chip's own timer; it can switch itself
       fully off and wake for the alarm
   * - Good to know
     - A Moon shown for weeks leaves a faint permanent trace on an
       AMOLED screen. The project accepts this.
     - The biggest board, about 13 cm across.
     - The only board that runs without a cable.

:doc:`What's on each board <../hardware/electronics>` lists the chips behind each row.
:doc:`Print a case <../housing>` describes a 3D-printed stand that fits all three.

If you build or change the firmware
-----------------------------------

Each board's page has its pin map, defaults and compile-time settings.
The shared build steps are on one page:

- :doc:`Build and flash any board <build-and-flash>`: the toolchain, which port is which board, and the build and flash rules.
- :doc:`The build system <../reference/build-system>`: how one tree builds all three boards.

Where to go next
----------------

- :doc:`Getting started <../getting-started>`: from a new board to a working clock.
- :doc:`How the clock works <../how-it-works>`: why the Moon on every board looks right.
- :doc:`What's on each board <../hardware/electronics>`: the chips, buses and wake wiring (level 3, hardware).
