Print a case
============

.. brief:
   Reader: someone with a 3D printer who wants a stand for their clock.
   They already know: how to slice and print an STL file.
   After this page they can: print the stand and the seat for their board and mount the board without damaging it.
   Page type: how-to.

The clock's case is a 3D-printed desk stand that fits every board in the family.
It has two parts.
The **chassis** is the stand itself: a round base with feet and a front plate tilted 18° back, like a picture frame.
A **seat** presses into the back of that plate and holds one board.
There is one seat for each board, so to change boards you swap the seat.
The picture below shows the stand with the seat for the S3 board.

.. figure:: ../hardware/housing/renders/render_hero_s3.png
   :width: 420
   :alt: The stand with the seat for the S3 board fitted
   :align: center

   The stand seen at an angle from slightly above, with the S3 board's
   seat in place.
   It is a computer drawing, not a photo.

Print one
---------

1. Print the chassis, ``housing_chassis.stl``, and the seat for your board from the ``hardware/housing/stl/`` folder:
   ``cart_s3.stl`` for the S3 AMOLED, ``cart_p4.stl`` for the P4 4C, or ``cart_knob.stl`` for the knob.
   Use 0.2 mm layers, PETG, 30 % infill and 3 walls.
2. Press the seat into the round recess at the back of the front plate.
   It is a tight press fit.
3. Lay the board in the seat's pocket, with its USB-C socket facing the channel cut for the cable.
4. Fix the board with **one** M2.5 screw into the printed post.
   Tighten gently, fingertip-tight on a small screwdriver.
   The knob needs no screw: it stays in its original case, and that case presses into the seat.

Never screw through the display or clamp on it.

Why only one screw
------------------

A circuit board bends more easily than it looks.
If screws pull it out of flat, a trace or a ground connection can crack or short.
That happened to the knob on the bench: with its case screws tight, it reset itself during start-up.
It ran normally the moment the screws were loosened.
So each seat uses one gentle screw in a corner, away from the display and the battery, and the knob uses none.

What is not finished yet
------------------------

The parts are designed but not yet tested on a printer.
The first test print will measure how tightly each seat really fits and adjust the sizes.
If a seat is too tight or too loose for your printer, the design file can be rebuilt with a different clearance (:doc:`the housing in depth <hardware/housing>`).

The fourth seat, ``cart_moonv1.stl``, is a placeholder for a board that does not exist yet (:doc:`Moon v1 <hardware/moonv1>`).

Where to go next
----------------

- :doc:`Using the clock <using-the-clock>`: what the screens do once the board is in its stand.
- :doc:`The housing in depth <hardware/housing>`: every dimension, how the parts are generated, and how to change them.
- :doc:`What's on each board <hardware/electronics>`: the electronics inside.
