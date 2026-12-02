The housing in depth
====================

.. brief:
   Reader: a maker who wants to change the stand, add a seat for another board, or check why a part is the size it is.
   They already know: 3D printing and slicing, millimetre tolerances, and enough Python to read a script; Blender only to rebuild the parts.
   After this page they can: trace every dimension to its source in params.json, rebuild and re-audit the STLs, and add or tune a seat.
   Page type: reference, with the build how-to.

This page is the design reference for the 3D-printed stand.
To print one, :doc:`Print a case <../housing>` is all you need.
Here you get where every dimension comes from, how the parts are generated, and the checks that keep them printable.

What it is
----------

The stand is one chassis plus a swappable seat cartridge for each board.
One script, ``hardware/housing/build_housing.py``, builds all of them.
It is a pure-``bpy`` builder that reads the board and print dimensions from ``params.json`` (units: mm).
It joins the shapes of two part families with boolean unions:

``housing_chassis``
   A base disc (Ø134, sized by the P4), four rubber feet, a backstop strut, and the faceplate disc (r 66).
   The faceplate leans 18° back from vertical.
   A collar recess (r 65.5, 5 mm deep) is cut into the back of the faceplate.
   That recess is the socket the cartridges plug into.

``cart_s3``, ``cart_p4``, ``cart_knob``, ``cart_moonv1``
   Each cartridge is a collar ring, a web annulus and the seat's face ring.
   The collar (r 65.8) is a 0.2 mm press fit into the r 65.5 recess.
   The face ring holds the board pocket: board radius plus 0.20 mm side tolerance, and as deep as the board stack plus a clearance.
   A USB-C channel runs through the wall at the seat's measured angle.
   Every cartridge except the knob's has one anti-flex screw boss with an M2.5 clearance hole (r 2.6).

The chassis radii (faceplate r 66, recess r 65.5, collar r 65.8) and the r 2.6 screw hole are constants in ``build_housing.py``.
Every other dimension comes from ``params.json``.

The script builds all geometry in the faceplate's own coordinate frame, the tilted plane the board sits in.
A cut placed in raw XY misses that plane: at the P4's 45° mounting holes it lands about 1.8 mm off.

Anti-flex mounting rule
-----------------------

This is the highest-priority mechanical rule:

- Exactly one M2.5 screw per seat. The knob seat is a press fit with no screw at all.
- The screw goes into a printed boss with a 0.10 mm clearance thread.
- Tighten to at most **0.5 N·m**.
- The screw lands on a vendor mounting hole on a board corner that carries neither the display nor the battery.
- Never screw through the display or clamp on it.

The rule comes from the knob's field history.
The overtightened screws of its stock CNC case flexed the PCB and pinched a ground, and pressing the display against the case reset the board (:doc:`the knob <../devices/knob>`).

The in-scene audit enforces the keep-outs.
The screw must land on one of the seat's vendor mounting holes, at least 2 mm inside the pocket edge.
On a self-designed board (Moon v1, where we own the layout) it must also sit outside the display circle plus 1 mm.
The vendor boards get no display keep-out.
Their holes are the maker's back-side mounting points, and the display is a separate front module.
A back-side screw at the 0.5 N·m limit is therefore safe even inside the display circle, where all three of the S3's holes sit.

Geometry (single-sourced in ``params.json``)
--------------------------------------------

The table below is the A1 geometry.
Every row carries a provenance tag in ``params.json``:

- ``vendor``: a Waveshare dimension drawing or STEP file.
- ``product-image``: an official product photo.
- ``docs``: the fitted circles in ``docs/tools/fit.json`` and ``fit_p4.json``.
- ``derived``: computed from other fields.
- ``assumed``: a design guess. The A2 test print confirms it, and the value moves to ``measured``.

.. list-table::
   :header-rows: 1
   :widths: 26 22 12 12 12 16

   * - Seat
     - Board / case OD
     - Pocket radius
     - Pocket depth
     - Screw landing
     - USB-C (angle, radial)
   * - S3 AMOLED 1.75
     - Ø48.96 (vendor)
     - 24.68 = 24.48 + tol
     - 10.60 (stack 10.40)
     - (18.0, 0.0) of 3× Ø2.00
     - 270°, r 14 (assumed)
   * - P4 4C
     - Ø126.00 (vendor)
     - 63.20 = 63.00 + tol
     - 12.20 (board 9.00 + connector relief)
     - (37.50, −37.50) of 4× Ø4.00
     - 180°, r 56 (assumed)
   * - Knob 1.8 (stock case)
     - Ø66.00 × 22.00 (product-image)
     - 33.20 = 33.00 + tol
     - 22.20 (case 22.00)
     - none (press fit)
     - 180°, r 30 (assumed)
   * - Moon v1 (stub)
     - ≤ Ø55.00 (assumed)
     - 27.70 = 27.50 + tol
     - 5.20 (stack 5.00)
     - (25.0, 0.0), outside the display keep-out
     - 270°, r 22 (assumed)

The chassis parameters:

- Base OD **134.0**: the P4's 126 plus a 4 mm wall and a 2 mm lip.
- Wall 4.0, lip 2.0.
- Tilt **18°**, inside the 15–20° design band, chosen to keep the stand under the **160 mm** height cap.
- Feet Ø14 × 1.5.

The print profile is FDM with a 0.2 mm nozzle, PETG, 30 % infill and 3 walls.
The side tolerance ``tol_side`` is **0.20 mm**, inside a 0.15–0.25 mm band.
The A2 print records the measured clearance per seat and tunes it.

The knob seat is a well for the stock CNC case, because the knob in use lives in that case.
Its pocket is therefore Ø66.40 × 22.20, and it has no screw: the stock case's own screws are the documented brown-out hazard.

Neither current seat needs a battery bay.
The S3 AMOLED has no on-board cell; its board stack is the PCB plus the display module.
The P4 4C carries its battery on a rear header, and the pocket depth clears it.
The Moon v1 board will keep its LiPo in a bay in the housing, wired to an MX1.25 pad on the board; the bay is sized at A2.

Build and gates
---------------

Everything runs headless from the command line.
The Blender MCP add-on can drive ``build_housing.py`` interactively, but the committed pipeline does not need it.
Blender runs as a flatpak whose sandbox cannot see ``/tmp``, so every output goes under the project tree.

.. code-block:: bash

   # build the scene + export the five STLs (in-scene audit runs; exit
   # 0 = clean, 1 = hard-fail list, 2 = build error)
   flatpak run org.blender.Blender -b -P hardware/housing/build_housing.py \
       -- --out hardware/housing/stl

   # STL dimension audit: re-reads the exported STLs and checks the
   # critical radii / holes / USB-C channels within 0.05 mm of
   # params.json (catches a Blender unit bug or a broken selection)
   python3 -I hardware/housing/audit_stls.py

   # render set -> hardware/housing/renders/ (gitignored; this page
   # embeds the files on disk, like the other generated media)
   flatpak run org.blender.Blender -b -P hardware/housing/render.py

The two audits are the gates.

``build_housing.py`` checks the built scene and returns a hard-fail list for:

- pocket radius against the board outline,
- the screw keep-outs,
- pocket depth against the board stack,
- the chassis fit,
- the height cap.

``audit_stls.py`` re-measures the exported STLs in the faceplate frame:

- the collar (r 65.8), the face and pocket radii, and the r 2.6 screw hole;
- each USB-C channel: cut away at the seat angle, and intact 90° away;
- a unit sanity band of 10–300 mm per axis.

The STL exporter writes world-space millimetres; this was verified against the evaluated scene geometry.
The audit therefore runs on the raw values, and a ×1000 unit bug fails the sanity band.

Renders
-------

The renders below come from ``render.py`` (Blender, headless) and show the printed parts as built from ``params.json``.
The first two show the same chassis with two different seat cartridges; compare the cartridge sizes.
The P4 4C cartridge is as big as the board.
The last shows the bare chassis, with its feet, the backstop strut and the collar recess on the back of the faceplate.

.. figure:: ../../hardware/housing/renders/render_hero_s3.png
   :width: 420
   :alt: The housing chassis with the S3 seat cartridge fitted.
   :align: center

   The chassis with the S3 seat cartridge (render).

.. figure:: ../../hardware/housing/renders/render_hero_p4.png
   :width: 420
   :alt: The housing chassis with the larger P4 4C seat cartridge fitted.
   :align: center

   The chassis with the P4 4C seat cartridge (render).

.. figure:: ../../hardware/housing/renders/render_chassis.png
   :width: 420
   :alt: The bare chassis without a seat cartridge, seen from behind.
   :align: center

   The bare chassis: feet, backstop strut and the collar recess on the faceplate back (render).

``render.py`` writes seven images: the bare chassis, two shots of the chassis with a cartridge (S3 and P4), and one cartridge on its own for each of the four seats.
Like all generated media in this repo, they are gitignored build output.

Prior art, and why none fits
----------------------------

Community cases exist for the S3 and the P4, but none fits all three boards.
None follows the anti-flex rule or has swappable seats.

S3 AMOLED 1.75
   - Printables: the "simple case" (1614880) and custom-fit cases (1878047).
   - MakerWorld: a case with interchangeable stands and a removable rear plate (3399509), and one with a speaker and a 10×40×40 battery (2477655).
   - Some of these target the "-G" GPS variant, so check the SKU.
   - Zion Brock's *Orb*, a 3D-printed desktop instrument with a rotary knob, is the closest prior art to a desk-stand moon clock.

P4 4C
   Printables' 4C desk stand (1520845) and MakerWorld's "Pebble" weather-clock case (3274860).
   Waveshare's own resources page lists both.

Knob 1.8
   No community cases turned up on Printables, Thingiverse or MakerWorld.
   The knob in use sits in the stock CNC case, which the knob seat replaces.

Next: the A2 test print
-----------------------

The A2 step prints the chassis and all four cartridges at the current ``tol_side`` of 0.20 mm.
It fits the three physical boards (and the stock knob case) and records the measured clearance per seat in the ``measured`` fields of ``params.json``.
Then ``tol_side`` is tuned per seat, the STLs regenerate, and both audits run again.

The Moon v1 seat stays a stub until Phase B.
There, ``kicad-cli pcb export step`` feeds the real board outline into the same loop (``params.json``, builder, audits), and the regenerated seat ships in that phase's commit.

Where to go next
----------------

- :doc:`What's on each board <electronics>`: the boards the seats hold, and why a flexed board resets.
- :doc:`Moon v1 <moonv1>`: the board whose seat is still a placeholder.
- :doc:`The build system <../reference/build-system>`: how the docs build renders these parts.
