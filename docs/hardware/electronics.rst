What's on each board
====================

.. brief:
   Reader: an electronics hobbyist with one of the three boards in hand, or choosing between them.
   They already know: what I²C, SPI, a GPIO and an interrupt line are, and how to read a pin table.
   After this page they can: name every chip the clock uses on their board, the bus it sits on, how the board is powered, and which wires can wake it from sleep.
   Page type: explanation, with a comparison table.

The three boards do the same job with different parts.
This page compares them part by part and then explains the one wiring detail that shapes the clock most: which lines can wake a sleeping chip.
The exact GPIO numbers live on each board's own page (:doc:`S3 <../devices/s3>`, :doc:`P4 <../devices/p4>`, :doc:`knob <../devices/knob>`); this page names the parts and the buses.

The parts side by side
----------------------

Each row is one job from :doc:`the hardware overview <index>`.
"Unused" means the part is on the board but the clock firmware never talks to it.

.. list-table::
   :header-rows: 1
   :widths: 16 28 28 28

   * - Job
     - S3 AMOLED 1.75
     - P4 4C
     - Knob 1.8
   * - Processor
     - ESP32-S3, two Xtensa cores at 240 MHz, with an FPU
     - ESP32-P4, two RISC-V cores at 400 MHz
     - ESP32-S3R8 for the clock, plus an ESP32-U4WDH that runs the
       vendor's firmware (unused)
   * - Memory
     - 16 MB flash, 8 MB octal PSRAM
     - 32 MB flash, in-package PSRAM at 200 MHz
     - 16 MB flash, 8 MB PSRAM
   * - Display
     - 466 × 466 AMOLED, CO5300 controller, QSPI (four data lines)
     - 720 × 720 IPS LCD, JD9365 controller, MIPI-DSI (two lanes at
       1500 Mb/s)
     - 360 × 360 backlit LCD, SH8601 controller, QSPI
   * - Brightness
     - a register in the panel (0x51); an AMOLED has no backlight
     - a backlight on GPIO 26
     - a backlight on GPIO 47, PWM through an AO3400A MOSFET
   * - Touch
     - CST9217, I²C
     - GT911, I²C (reset and interrupt not wired, so it is polled)
     - CST816S at address 0x15, I²C
   * - Other inputs
     - QMI8658C accelerometer and gyro, I²C
     - none
     - a rotary dial: two switch contacts with 10 kΩ pull-ups
   * - Time
     - PCF85063A RTC chip with a 32.768 kHz crystal, I²C
     - no RTC chip: an external 32 kHz crystal feeds the P4's own RTC
       timer
     - no RTC chip: the S3's own RTC timer
   * - Wi-Fi
     - built into the ESP32-S3
     - a separate ESP32-C6 on an SDIO bus
     - built into the ESP32-S3
   * - Audio
     - ES8311 codec, I²S
     - ES8311 codec, I²S
     - PCM5100A DAC behind a CH445P switch (unused: the knob build has
       no sound)
   * - Storage
     - microSD socket on SPI, one data line
     - microSD slot on a 4-bit SDMMC bus
     - SDMMC pins, no socket fitted
   * - Power
     - USB-C; an AXP2101 power-management chip on board, which the
       firmware does not use
     - USB-C; a VBAT battery header that keeps the 32 kHz crystal
       and the RTC timer running
     - USB-C and a built-in LiPo cell; a back-side power switch
   * - Extra chips
     - TCA9554 8-bit IO expander, I²C
     - none
     - DRV2605 haptic driver, I²C (unused); a PDM microphone (unused)

Three things in that table matter most for the clock.

- **The S3's PSRAM cannot be read by the SPI DMA engine.**
  DMA is the hardware that copies a frame to the display without the CPU.
  On the S3 board it can only copy from the chip's small internal RAM, so the firmware sends the picture in 25-row slices (:doc:`the display pipeline <../implementation/display>`).
- **The AMOLED has no backlight.**
  Each pixel makes its own light, and black pixels are off.
  Brightness is a number written to the panel, which makes fades cheap (:doc:`the S3 board <../devices/s3>`).
- **The P4 has no Wi-Fi of its own.**
  Its radio is a second chip, an ESP32-C6, reached over SDIO, the bus SD cards use.

Which wires can wake the chip
-----------------------------

A microcontroller in deep sleep turns almost everything off.
Only its RTC domain stays alive: a timer and a few pins that can raise a wake signal (on the ESP32-S3, the EXT0 and EXT1 inputs).
A wake source works only if its wire ends on one of those pins.
Each board answers that question differently, and the answer decides how the clock sleeps.

The S3 AMOLED
~~~~~~~~~~~~~

The RTC chip has an alarm output (ALM).
On this board it goes to pin 3 of the TCA9554 IO expander, not to the ESP32-S3.
The expander can only be read over I²C by a running CPU.
So the alarm cannot wake the chip from a true deep sleep.

.. figure:: ../_graphs/s3-wiring-wake.svg
   :alt: The S3 alarm path from the RTC's alarm output to the IO expander, ending at software.
   :align: center

   The S3's alarm path: PCF85063A ALM to TCA9554 pin 3, read by a running CPU. No wire reaches an ESP wake input.

The clock works around it.
Its "deep sleep" turns the display off but keeps the CPU running, and the CPU reads the expander every 1.3 s.
The motion sensor shows the other case: its wake-on-motion output (INT2) is wired straight to GPIO 21, so a tilt is a real interrupt (:doc:`the clock and sleep machine <../implementation/clock-sleep>`).

The P4 4C
~~~~~~~~~

The P4 board has no RTC chip and no expander.
The only alarm source is a software timer on the running CPU.
So while an alarm is set, the board stays in light sleep with a dim screen.

.. figure:: ../_graphs/p4-wiring-wake.svg
   :alt: The P4 wake path: with no RTC and no expander, only an esp_timer one-shot can wake the board.
   :align: center

   The P4's wake path. Only a timer on a running CPU can catch the alarm.

The knob
~~~~~~~~

The knob is the only board with a real deep sleep.
It has three wake sources, and all three reach the ESP32-S3's RTC domain:

- the dial's A contact on GPIO 8 (EXT0, active low);
- the touch controller's interrupt on GPIO 9 (EXT1, active low);
- the S3's internal RTC timer, set to the next alarm.

.. figure:: ../_graphs/knob-wiring-wake.svg
   :alt: The knob's deep-sleep wake inputs: the dial's A contact, the touch interrupt and the internal RTC timer, all feeding the wake.
   :align: center

   The knob's wake inputs, read left to right: the dial on EXT0, the touch interrupt on EXT1, and the RTC timer for the alarm.

The dial pulses only one contact per click, A for one direction and B for the other.
Only A is a wake pin, so a click that pulses B does not wake the board; the next click does.

Power and the battery
---------------------

The S3 and the P4 boards run from USB in this project.

The knob runs from a built-in LiPo cell, charged through its USB-C socket.
Its battery gauge reads GPIO 1 (ADC1 channel 0) behind a 10 kΩ / 10 kΩ divider, which halves the voltage into the ADC's range.
The vendor schematic draws the top of that divider on the 5 V rail, not on the cell.
So the gauge may measure the USB supply rather than the battery.
A bench reading of 4.6 V while charging, more than a single LiPo cell can hold (4.2 V), supports that guess.
Until a multimeter check settles it, the firmware's gauge uses placeholder calibration and reads a value far above 4.2 V as "on the charger" (:doc:`the knob board <../devices/knob>`).

A sagging supply makes a board reset itself (a brown-out).
On the knob, a flat cell or overtightened case screws did exactly that on the bench.
If a board resets at random, check the screws, then pressure on the display, then the battery, before you suspect the chip (:doc:`the housing <housing>`).

Where to go next
----------------

- :doc:`The housing <housing>`: how the case holds each board without flexing it.
- :doc:`Moon v1 <moonv1>`: a board that wires the alarm to a wake pin.
- :doc:`The clock and sleep machine <../implementation/clock-sleep>`: how the firmware uses these wake sources.
