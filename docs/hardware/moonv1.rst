Moon v1, a board of our own
===========================

.. brief:
   Reader: an electronics hobbyist interested in the proposed custom board, or in why the vendor boards sleep the way they do.
   They already know: deep sleep and wake pins on a microcontroller, what an ADC and a charger IC do, and the board comparison on the electronics page.
   After this page they can: say which vendor-board problems Moon v1 fixes, what is already in the repository, and which checks the design must pass.
   Page type: explanation (a design proposal).

Moon v1 is a proposed circuit board made for the clock, instead of a vendor development board.
It is **not built yet**.
The repository holds only the script that fetches the vendor reference data, and a placeholder seat in the case.
The KiCad project is not in the tree yet.

Why a board of our own
----------------------

The three vendor boards each fail the clock in a different place (:doc:`What's on each board <electronics>`).
Moon v1 is planned around an ESP32-S3, the PCF85063A RTC and a vendor round panel on a flat cable, and it fixes three wiring choices.

.. list-table::
   :header-rows: 1
   :widths: 30 35 35

   * - Problem on the vendor boards
     - What it costs the clock
     - The Moon v1 fix
   * - The RTC alarm output (ALM) ends on an I²C IO expander (S3 AMOLED), or there is no RTC chip at all (P4, knob)
     - The S3 cannot use a true deep sleep; its "deep sleep" keeps the CPU running to poll for the alarm
     - Wire the PCF85063A's ALM line straight to an S3 GPIO that can wake the chip from deep sleep (an EXT1 input)
   * - The battery gauge on the knob may measure the USB supply instead of the cell
     - The battery percentage cannot be trusted
     - A separate USB-presence (VBUS) sense line and a gauge divider on the cell itself, both on ADC1
   * - No charger status reaches the processor
     - The clock can only guess whether it is charging
     - The charger's status output wired to a GPIO interrupt

With those three changes the clock can sleep for real.
The CPU would be off between alarms and the RTC chip would wake it, instead of the CPU staying awake to poll.

What is in the repository
-------------------------

- ``hardware/moonv1/parts/get_vendor.py`` fetches the Waveshare schematics, 3D models and dimension drawings that the design and the case are measured from.
  Each download is pinned by size and SHA-256.
  The files themselves are not committed.
  Run ``python3 hardware/moonv1/parts/get_vendor.py --extract`` to get them.
- ``hardware/moonv1/parts/README.md`` lists each vendor file and the measurements taken from it.
- The case has a placeholder seat, ``cart_moonv1.stl``, sized for a round board up to 55 mm across with a LiPo connector (:doc:`the housing in depth <housing>`).

The checks the design must pass
-------------------------------

When the KiCad project lands, it is checked from the command line with ``kicad-cli``, like the rest of the project's gates.

- The schematic passes the electrical rules check (ERC) with zero errors.
- A netlist script confirms the three fixes: the ALM net reaches a deep-sleep wake GPIO, the VBUS sense and the charger interrupt exist, and both analog senses sit on ADC1 pins.
- The display connector's pinout matches the vendor datasheet pin for pin.
- The board layout passes the design rules check (DRC) with zero violations, and exports clean Gerber and STEP files.

The exported STEP outline then feeds the case: the Moon v1 seat is rebuilt from the real board shape, and both case audits run again.

Where to go next
----------------

- :doc:`What's on each board <electronics>`: the vendor boards' wake wiring in detail.
- :doc:`The housing in depth <housing>`: how the seat will be regenerated from the board outline.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: how the firmware sleeps today.
