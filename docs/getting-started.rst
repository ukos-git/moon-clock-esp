Getting started
===============

.. brief:
   Reader: someone with a new board and no ESP-IDF experience.
   They already know: how to type commands into a Linux terminal.
   After this page they can: build, flash and connect a working clock.
   Page type: tutorial.

This tutorial takes you from a new board to a working clock on your
desk. You install the tools, build the firmware, copy it onto the
board, and connect the clock to Wi-Fi. The commands are for Linux and
have been checked on a fresh copy of the project.

The steps use the **ESP32-S3-Touch-AMOLED-1.75**, the default board.
The 4C and the knob boards need slightly different build commands,
shown in step 5.

What you need
-------------

- one of the three boards (:doc:`the boards <devices/index>`);
- a USB-C cable that carries data, not just power;
- a Linux computer with about 5 GB of free disk space;
- a 2.4 GHz Wi-Fi network and its password;
- about an hour, most of it waiting for downloads.

You do not need to know C. You will type commands into a terminal; if
one fails, the error message usually names the missing piece.

1. Install the ESP-IDF toolchain
--------------------------------

ESP-IDF is Espressif's set of tools for building software for its
chips. The project is built with version 5.5.1.

.. code-block:: bash

   # Debian/Ubuntu: the packages ESP-IDF needs
   sudo apt-get install git git-lfs wget flex bison gperf python3 \
       python3-pip python3-venv cmake ninja-build ccache libffi-dev \
       libssl-dev libusb-1.0-0 dfu-util

   mkdir -p ~/esp && cd ~/esp
   git clone --recursive https://github.com/espressif/esp-idf.git
   cd esp-idf && git checkout v5.5.1
   ./install.sh esp32s3            # add esp32p4 if you have the 4C board

Every new terminal you build in needs this line first. It puts the
tools on your path:

.. code-block:: bash

   source ~/esp/esp-idf/export.sh

Check that it worked: ``idf.py --version`` should print ``5.5.1``.

On other distributions, ESP-IDF's ``install.sh`` prints the package
list it needs.

2. Get the project
------------------

The project stores some large NASA image files with Git LFS, so set
that up before you clone:

.. code-block:: bash

   git lfs install
   git clone https://github.com/ukos-git/moon-clock-esp.git moon-phase
   cd moon-phase

3. Prepare the Moon maps
------------------------

The NASA maps in the repository are too large for the board. One
script checks them, shrinks them to the size each board can hold and
packs them into the form the firmware reads. It sets up its own Python
environment the first time, so it only needs ``python3``:

.. code-block:: bash

   python3 assets/images/moon/get_assets.py

It takes about a minute. The last lines list the three files it made
(``out/s3``, ``out/p4`` and ``out/knob``). A line ending in
``assets/fonts: 0/4 foundry faces: MISSING`` is expected: those fonts
are only needed to build these docs, not the clock.

You can skip this step. The clock then still builds and runs, but it
has no Moon picture. The build prints a warning to remind you.

4. Find the board's port
------------------------

Plug in the board. Linux gives it a device name such as
``/dev/ttyACM0``. To find out which one:

.. code-block:: bash

   ls /dev/ttyACM*          # on some computers /dev/ttyUSB*

If you are unsure, unplug the board, run the command again, and see
which name disappeared. Then check which chip is on that port:

.. code-block:: bash

   esptool.py --port /dev/ttyACM0 chip_id

``ESP32-S3`` means the AMOLED board (or the knob, which uses the same
chip). ``ESP32-P4`` means the 4C board. Do this check every time you
plug in more than one board: the names can change.

Because the AMOLED board and the knob report the same chip, this
check cannot tell them apart. If you have both, plug in only one of
them at a time.

On the knob, the USB-C plug has a right way round. If the check
reports ``ESP32-U4WDH``, or the board appears as ``/dev/ttyUSB*``,
you are talking to the knob's second chip: turn the plug over
(:doc:`the knob page <devices/knob>`).

5. Build and flash
------------------

"Flashing" means copying the firmware into the board's memory. From
the project folder:

.. code-block:: bash

   idf.py build                       # the first build takes several minutes
   idf.py flash -p /dev/ttyACM0       # use the port from step 4
   idf.py monitor -p /dev/ttyACM0     # show the board's log; Ctrl+] quits

The build prints many lines with ``warning`` in them, among them a
repeated ``LV_CONF_MINIMAL has been removed``. These come from the
graphics library and are expected. The build has worked when it ends
with ``Project build complete``.

After the first build, ``git status`` may list ``dependencies.lock``
as changed. That is a side effect of downloading the libraries the
first time: the next build puts the file back. Do not commit it.

For the **4C board**, every command needs three extra settings: the
chip, a separate build folder, and a separate configuration file:

.. code-block:: bash

   idf.py -D IDF_TARGET=esp32p4 -B build/p4 -D SDKCONFIG=sdkconfig.p4 build
   idf.py -D IDF_TARGET=esp32p4 -B build/p4 -D SDKCONFIG=sdkconfig.p4 flash -p /dev/ttyACM0

:doc:`The 4C page <devices/p4>` explains why.

For the **knob board**, the build selects the board with a flag and
two configuration files:

.. code-block:: bash

   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob build
   idf.py -D KNOB_BOARD=ON -D SDKCONFIG=sdkconfig.knob \
     -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.knob" \
     -B build/knob flash -p /dev/ttyACM0

Use ``flash`` for the first time on every board. It writes everything
the clock needs: the program, the partition table, the Moon maps and an
empty settings store.

**Flashing again later.** A full ``flash`` also empties the settings
store, so the clock forgets your Wi-Fi network and alarm. To update
only the program and keep your settings, use ``app-flash`` in place of
``flash`` (same extra settings on the 4C and the knob). Use the full
``flash`` again only after you re-ran step 3.

6. First start
--------------

After flashing, the board restarts on its own. It tries to set its
clock over Wi-Fi, but it does not know your network yet, so this
fails. You see a Wi-Fi screen for a few seconds (at most about
9 seconds), then the home screen with the Moon. The time is wrong until the next step.

If you watch the log (``idf.py monitor``), it shows red error lines
such as ``Failed to open /spiffs/wifi_credentials.txt`` and ``Please
flash SPIFFS with your credentials file``. On a first start they are
expected: the next step gives the clock its Wi-Fi network from the
screen, so you do not need to flash a credentials file.

7. Connect to Wi-Fi
-------------------

1. Tap the screen. The settings open.
2. Tap the Wi-Fi icon and wait for the list of networks.
3. Tap your network and type the password on the round keyboard.
4. Tap the check mark.

The clock connects, sets the time, and returns to the home screen.
:doc:`Using the clock <using-the-clock>` explains the keyboard and the
other settings.

You now have a working clock on your desk. The rest of these docs
explain why its Moon looks right and how to change it.

Where to go next
----------------

- :doc:`Using the clock <using-the-clock>`: every screen and setting.
- :doc:`How the clock works <how-it-works>`: why the Moon looks right.
- :doc:`The boards <devices/index>`: the details of each board, if you
  want to change the build.
- :ref:`The first bring-up, behind the scenes <bringup-behind>`: what
  these steps do inside the firmware and how the Moon maps are made
  (level 3, for developers).
