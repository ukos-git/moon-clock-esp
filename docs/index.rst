The Moon Phase Clock
====================

The Moon Phase Clock is a small round desk clock that shows the Moon as
it looks right now. It does not use a photo or an icon. A
microcontroller works out where the Sun, the Earth and the Moon are at
this moment and then draws the Moon pixel by pixel, from NASA maps of
the real lunar surface. You get the right phase, crater shadows along
the day/night line, and the slight wobble that lets us see a little
around the Moon's edges over a month.

.. raw:: html

   <video src="_static/img/promo.mp4" controls muted playsinline
          style="display: block; width: 100%; margin: 1em auto;"
          aria-label="The finished clock in its round case, showing every screen in turn"></video>

The film shows the clock in its round case. Every frame comes from the
project's own simulator, which runs the real firmware's screen code on
a PC. The Moon in it is fixed to one moment (1 November 2026,
12:35 UTC, a waning gibbous) so the pictures in these docs are
repeatable.

What the clock does
-------------------

- Shows the real Moon. The phase, the shadows and the Moon's tilt
  are computed for the current time, and for the city of the time
  zone you pick. The picture is refreshed once an hour.
- Keeps time by itself. It sets its clock over Wi-Fi, then turns
  the radio off. One tap opens the settings.
- Wakes you up. A daily alarm with a choice of weekdays, or a
  repeating interval timer (a "pomodoro"), with four alarm sounds.
- Sleeps when nobody is looking. After a minute without touch or
  movement it dims, and later it goes dark. A touch or a tilt wakes it.
- Matches NASA. An automated test compares the clock's Moon with
  NASA's own computer-rendered Moon. On average the two differ by
  about 7 brightness steps out of 255 (:doc:`the image gate
  <verification/image-gate>`).

Three ways to read these docs
-----------------------------

The site is written at three levels. Start at the one that fits you.
Each level stands on its own, and each page links one level up or
down when you want more or less detail. A strip at the top of every
page shows which level you are on. Level 3 splits into two tracks, one
for the firmware and one for the hardware.

.. list-table::
   :header-rows: 1
   :widths: 22 38 40

   * - Level
     - Written for
     - Start with
   * - **1 · The clock**
     - Anyone. School maths and physics are enough: angles, a cosine,
       the Earth going round the Sun.
     - :doc:`How the clock works <how-it-works>`, then
       :doc:`Using the clock <using-the-clock>`. To build one:
       :doc:`Getting started <getting-started>`.
   * - **2 · The science**
     - Readers with a science or engineering background who want the
       model: reference frames, the ephemeris, the reflectance model,
       and how the result is tested against NASA.
     - :doc:`The science <science/index>`. It uses vectors, the dot
       product and some photometry, but no C.
   * - **3 · In depth: firmware**
     - Developers who want to read, port or change the code: tasks,
       buffers, the display path, the sleep machine, the build.
     - :doc:`The firmware <implementation/index>`. It assumes C and
       FreeRTOS, and links into the browsable source.
   * - **3 · In depth: hardware**
     - Electronics hobbyists and makers: the chips and buses on each
       board, power and battery, which wires can wake a sleeping chip,
       the 3D-printed case and a proposed board of our own.
     - :doc:`The hardware <hardware/index>`. It assumes Ohm's law,
       I²C and SPI, and reading a schematic, but no C.

If you have a task in mind rather than a level:

- **Try it without a board.** :doc:`Draw the Moon on your computer
  <try-the-simulator>` runs the clock's Moon code on a Linux PC in
  about 15 minutes.
- **Build one.** :doc:`Getting started <getting-started>` takes you
  from a new board to a working clock: install the tools, build, flash,
  connect to Wi-Fi.
- **Check a claim.** :doc:`Verification <verification/index>` has the
  measurement behind every number on this site.
- **Look something up.** :doc:`The reference <reference/index>` lists
  every setting, constant and API. :doc:`The glossary <glossary>`
  explains the words.

The boards
----------

The same code runs on three boards from Waveshare. You need only one.

.. list-table::
   :header-rows: 1
   :widths: 26 22 52

   * - Board
     - Screen
     - Good to know
   * - :doc:`ESP32-S3-Touch-AMOLED-1.75 <devices/s3>`
     - 466 × 466 round AMOLED
     - The main target and the default build. Has a real-time clock
       chip, a motion sensor and a speaker output.
   * - :doc:`ESP32-P4-WIFI6-Touch-LCD-XC <devices/p4>` ("4C")
     - 720 × 720 round LCD
     - The largest screen and the fastest chip. No clock chip: it keeps
       time with Wi-Fi and its own crystal.
   * - :doc:`ESP32-S3-Knob-Touch-LCD-1.8 <devices/knob>` ("knob")
     - 360 × 360 round LCD
     - Has a turning dial and runs on a battery. No motion sensor,
       clock chip or speaker.

:doc:`The boards <devices/index>` compares them in detail, and
:doc:`Print a case <housing>` describes a 3D-printed stand that fits all
three. :doc:`The hardware track <hardware/index>` opens the boards up:
chips, buses, power and wake wiring.

About these docs
----------------

The three levels share one rule: a page says what it gives you in its
first lines, and it does not depend on a deeper page to make sense.
Level 2 pages keep the code out of the main text. Where a C excerpt
helps a developer, it sits in a closed box marked *Level 3 · for
developers* that you can open or read past.

A few conventions hold throughout:

- Times are in UTC unless a page says otherwise.
- "Gray level" means a brightness from 0 (black) to 255 (white).
- Screenshots come from the simulator, which runs the unchanged
  firmware screen code on a PC (:doc:`the build system
  <reference/build-system>`). Photos of the case are composites of a
  simulator frame and a product photo.
- Every number comes from a named measurement: a benchmark, a serial
  log from a real board, or a size check. :doc:`Performance
  <verification/performance>` gives the commands that produce them.
- Code is referenced by symbol, never by line number: an API symbol
  links into the generated C API reference (:doc:`the core API
  <reference/api-core>`), and a file path such as
  :csrc:`components/moon/core/moon_bake.c` opens the source in the
  repository.

The firmware is licensed under GPL-2.0-or-later (the ``LICENSE`` file
in the repository root). This documentation is licensed under CC BY-SA
4.0 (``docs/LICENSE``). Third-party credits, including the
public-domain NASA imagery and the fonts, are in the ``NOTICE`` file.

.. toctree::
   :hidden:
   :caption: 1 · The clock

   how-it-works
   using-the-clock
   try-the-simulator
   getting-started
   devices/index
   housing

.. toctree::
   :hidden:
   :caption: 2 · The science

   science/index

.. toctree::
   :hidden:
   :caption: 3 · In depth: firmware

   implementation/index
   ui/index
   keyboard
   keyboard-lab
   verification/index

.. toctree::
   :hidden:
   :caption: 3 · In depth: hardware

   hardware/index

.. toctree::
   :hidden:
   :caption: Look it up

   reference/index
   glossary

.. toctree::
   :hidden:
   :caption: About the project

   project/history
   project/style-guide
