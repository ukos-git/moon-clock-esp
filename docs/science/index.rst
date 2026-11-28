The science
===========

.. brief:
   Reader: someone with a science or engineering education (physics, astronomy, maths, engineering) who wants the model behind the picture.
   They already know: vectors, the dot and cross product, rotations, and the idea of a reflectance model; no C needed.
   After this page they can: state what the model assumes, how it is validated, and pick the page that answers their question.
   Page type: explanation (section index).

This section is the model behind the clock's Moon, written for readers
with a science background. :doc:`How the clock works <../how-it-works>`
tells the same story with school maths. Here you get the reference
frames, the equations, the approximations and the numbers that test
them.

The model in one paragraph
--------------------------

For a given UTC instant, a low-precision analytic ephemeris gives the
directions from the Moon to the Sun and to the Earth. Both are
expressed in the Moon's body-fixed frame, using the IAU pole and
prime-meridian model. The visible hemisphere is projected
orthographically onto the screen, because the Moon is 220 of its own
radii away. Each pixel's surface point is shaded with Lambert's cosine
law. Its normal is tilted by the local slope of the LOLA elevation
model, and the result is multiplied by an albedo map built from LRO
imagery. A tone curve, fitted once against NASA's renderings, maps
radiance to display gray levels. The night side gets a faint,
deliberately brightened backlight in place of true earthshine.

What the model assumes
----------------------

Each simplification is chosen because its error is smaller than one
pixel or one gray level at the clock's resolution. The pages below
show the size of each one.

.. list-table::
   :header-rows: 1
   :widths: 34 66

   * - Assumption
     - Why it holds here
   * - Orthographic projection (observer at infinity)
     - The Moon's radius is 1,737 km, its distance about 384,400 km.
       The perspective correction is far below one pixel on a
       400-pixel disk (:doc:`lighting`).
   * - Low-precision ephemeris (ERFA ``eraEpv00`` and ``eraMoon98``)
     - The largest subsolar-point error against NASA's geometry is
       about 0.43° over the 32 test frames. A full DE-series
       ephemeris would change nothing visible (:doc:`geometry`).
   * - Lambertian surface with small-slope normals
     - The Moon's slopes are small. The small-slope form of the tilted
       normal is accurate to under 0.5 % (:doc:`lighting`). The tone
       curve absorbs the remaining photometric difference from NASA's
       renderer.
   * - Libration is not modelled separately
     - It falls out of expressing the Earth direction in the
       body-fixed frame. No libration series is evaluated
       (:doc:`geometry`).
   * - Night side is a display choice, not physics
     - True earthshine would be invisible on the panel. The clock
       backlights the night side at a fixed fraction instead, peaking
       at gray level 51 (:doc:`darkside`).

How the model is tested
-----------------------

The claim is checked, not argued. The *image gate* renders 32 moments
spread over 2025 and compares each frame, pixel by pixel, with NASA
Scientific Visualization Studio's rendering for the same hour. The
mean absolute error is 6.68 gray levels out of 255, and the gate fails
above 12 for any frame. The same gate checks that the boards' C code,
compiled for a PC, matches the Python prototype to within 2 gray
levels.
:doc:`The image gate <../verification/image-gate>` has the frames, the
error maps and the method.

Read in this order
------------------

Each page builds on the one before. Every page opens with a short
version in plain words, so you can skim the summaries first.

.. list-table::
   :header-rows: 1
   :widths: 28 72

   * - Page
     - What it answers
   * - :doc:`reference-images`
     - Where the NASA maps and reference frames come from, and two
       loading mistakes that would quietly spoil the picture.
   * - :doc:`geometry`
     - For any moment: where is the Sun, where is the Earth, and how is
       the Moon turned?
   * - :doc:`lighting`
     - How bright is each pixel? The cosine law, the terrain, the
       albedo and the tone curve.
   * - :doc:`darkside`
     - What the night side should look like, and why the clock shows it
       a little brighter than nature.
   * - :doc:`art-pass`
     - A display-only pass that goes beyond NASA's look: more contrast
       on the night side, a soft terminator and a warm tint. The tests
       run without it.
   * - :doc:`interactive`
     - The whole model running in your browser, with its main
       parameters on sliders.

Two related topics sit with the firmware, because they are mostly
code: :doc:`the observer view <../implementation/observer-view>`
(turning the disk to match the sky seen from a city, with topocentric
parallax) and :doc:`the rotation and colour tables
<../implementation/rotate-lut>`.

About the code on these pages
-----------------------------

The equations are the main text. Short Python excerpts from the
prototype (``assets/images/moon/moon/``) stay inline, because they read
like the maths. The C that runs on the boards is in closed boxes
marked *Level 3 · for developers*. Open them if you want to see how a
formula became firmware, or read past them. :doc:`The firmware
<../implementation/index>` covers that side in full.

Where to go next
----------------

- Start the read with :doc:`reference-images` or jump to
  :doc:`geometry`.
- For the evidence first: :doc:`the image gate
  <../verification/image-gate>`.
- For the gentler version: :doc:`How the clock works <../how-it-works>`.

.. toctree::
   :hidden:

   reference-images
   geometry
   lighting
   darkside
   art-pass
   interactive
