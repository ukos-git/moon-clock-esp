The dark side
=============

.. brief:
   Reader: a science or engineering reader who has read the geometry and lighting pages.
   They already know: the vectors S and E, the displaced-normal Lambert lns, the tone curve.
   After this page they can: say which night side the tests validate and which one the panel shows, derive the backlit level, and explain why it skips the tone curve.
   Page type: explanation.

The lit half of the Moon has a model that is tested against NASA. The
night half is different: what a small screen should show there is a
design choice, not only physics. This page separates the two. It
describes the physically motivated night side that the tests check, the
brighter one the panel shows, and the reasoning that connects them.

The short version
-----------------

The previous page ended every lit pixel at the tone curve. This page
is about the pixels the Sun does not reach, where the solar Lambert
``lns`` is zero or negative. Three decisions shape them.

1. **There are two night sides, and one parameter picks between
   them.** The image gate checks a *physical* night side: a faint
   earthshine glow fitted to NASA's frames. The panel shows a
   *display* night side: the real surface, lit as if a dim lamp stood
   exactly opposite the Sun. Geometry, terrain and the lit side are
   shared. The display also softens the terminator into a narrow
   blend.
2. **The display night side is computed, not painted.** A flat gray
   half-disk next to a textured crescent looks like a rendering fault,
   not like the Moon.
3. **Its brightness is one linear constant.** A backlit pixel is
   ``albedo × anti-solar Lambert × 0.20``. It skips the tone curve, so
   the brightest night pixel is 255 × 0.20 ≈ 51, and the constant can
   be calibrated with a single measurement.

Terms
-----

The :doc:`glossary <../glossary>` has the full definitions.

- **Night side**: the pixels of the visible disk where the solar
  Lambert ``lns`` is zero or negative.
- **Anti-solar direction**: :math:`-\mathbf{S}`, exactly opposite the
  Sun. The display model's imaginary lamp sits there.
- **Backlit**: the display model. The same surface, albedo and relief,
  lit from the anti-solar direction and dimmed.
- **Earthshine**: sunlight reflected by the Earth onto the Moon's
  night side. Here it is the physical model's faint glow, the cubic
  from :doc:`the lighting page <lighting>`.

Two night sides, one switch
---------------------------

One bake function serves two users. A flag, ``dark_zero``, selects the
night side:

``dark_zero = 0``: earthshine
   The night side is a faint glow that depends only on the distance
   from the terminator. This is what the image gate runs, and it is the
   model NASA's frames are compared against.

``dark_zero = 1``: backlit
   The night side is the real surface, lit from :math:`-\mathbf{S}` at
   a low level. This is what the panel shows, with the terminator
   blended across a narrow band (next section).

Nothing else differs between the two paths. That isolation is the
point: the gate never sees the display's night side, so its error
numbers measure the lit-side physics however the display is tuned.

The soft terminator
-------------------

On the panel, pixels near the terminator get both values, the lit one
and the backlit one, mixed with a smoothstep over
:math:`lns \in [-0.03, +0.03]`. That is about 6 pixels on each side on
a 400-pixel disk. It mimics the slight blur NASA applies at the day–night
boundary. :doc:`The artistic pass <art-pass>` explains the choice. The
hard test, :math:`lns \le 0`, is used only by the gate.

.. for-developers:: The branch in pictures: inputs, blend, night test, backlit colour

   The bake's dark branch as an anatomy picture, then four details.
   The branch every display bake takes is neither hard night branch:
   it computes both sides and blends them, and returns before the
   ``is_night`` test runs (the ``bake_px`` blend in ``moon_bake.c``). The hard test is the
   gate's path.

   .. figure:: ../_graphs/dark-side.svg
      :align: center
      :alt: Six boxes: the per-pixel inputs and the callers' knobs above the shipped branch and the hard night test, with moon_backlit_night and the dashed map-build erosion at the bottom.

      The dark branch. The boxes open below.

   **The per-pixel inputs.** :math:`d = r_{body}\cdot S` drives
   earthshine (``earthshine`` in ``moon_bake.c``). :math:`lns = (d - gs)/\sqrt{1+glon^2+glat^2}`
   is the displaced-normal solar Lambert; negative means the Sun
   does not reach this ground. :math:`L = \mathrm{clip}(lns, 0, 1)`
   is the lit-side brightness. :math:`A` is the nearest-neighbour albedo
   sample, read for every pixel on the disk, because the night
   side needs it as much as the lit side. :math:`es(d)` is
   zero for :math:`d \ge 0`, so adding it on the lit side changes
   nothing. The blood-moon pre-tint acts on the lit side only;
   its classifier is ``docs/_graphs/sky-events.d2``.

   .. figure:: ../_graphs/dark-side-inputs.svg
      :align: center
      :alt: Input boxes d, lns, A and the amber blood and body-frame notes on the left, es and L in the middle, all flowing right into the blue blend box.

      The inputs to the dark branch.

   **The blend** (``bake_px`` in ``moon_bake.c``). ``litv = TONE_LUT[idx] + es(d)``.
   ``darkv = moon_backlit_night(A, lns)``. ``t`` is a smoothstep
   over :math:`lns \in \pm` ``MOON_TERM_SOFT`` (0.03).
   ``out = darkv + (litv - darkv)·t``. All three display bake sites pass
   ``dark_zero=1, dk_sup=0`` and return here: ``moon_hourly_task`` in
   ``moon_ui.c`` (the compute strip loop, used by the hourly bake and the
   replay's final leg), ``moon_bake_epoch`` (the boot and day-tick whole
   bake) and ``moon_orbit_task`` (the orbit re-bake row loop).

   .. figure:: ../_graphs/dark-side-branch.svg
      :align: center
      :alt: The three display sites over litv, darkv and the smoothstep t, all flowing into the out box, whose return skips is_night.

      The shipped blend: both sides, one write, no test.

   **The hard night test** (``bake_px``):
   ``int is_night = c->dark_zero ? (d < c->dk_sup) || (lns <= 0.0f) : (lns <= 0.0f);``.
   Night with ``dark_zero`` is the backlit write; it only runs
   with ``dk_sup > 0``, so it is inert today (see the last box on this
   page). Night without ``dark_zero`` is the earthshine side,
   ``TONE_LUT[0] + es(d)``; it still loads the albedo and does not use
   it, the header's "one dead load". The lit side is
   ``TONE_LUT[idx] + es(d)``. The flag contract is the
   ``moon_bake`` signature in ``moon.h``. The gate runs ``dark_zero = 0, dk_sup = 0``
   (``host_sim/main.c``; ``--darkzero`` opts into the display model).

   .. figure:: ../_graphs/dark-side-night.svg
      :align: center
      :alt: The gate and the dashed dusk boxes feeding the is_night node, which fans out to the dashed backlit write, the earthshine branch and the lit side.

      The hard night test: the gate's path.

   **The backlit colour** (``moon_backlit_night``): the sign
   flip, the clip, and the product with :math:`A` and :math:`K`.

   .. figure:: ../_graphs/dark-side-backlit.svg
      :align: center
      :alt: Four source boxes (the sign-flipped l, the sliver kill, the body-frame note, the why-not-the-LUT note) flowing into the out = A · l · K box.

      The backlit colour: a product of three factors.

Why the night side is computed
------------------------------

The cheapest night side is paint: fill the dark half with one gray
level (the old ``MOON_NIGHT_FLOOR``). It fails in two ways. A flat
floor has no maria, no crater rims and no relief, so the night half
reads as a silhouette. And next to the textured crescent, a featureless
half-disk looks like a bug. The requirement that replaced it is short:
the unlit side is calculated just like the lit side, with no overlay
and no flat floor. :doc:`/project/history` records how the design got
there.

The anti-solar Lambert
----------------------

Every pixel already carries ``lns``, how directly its ground faces the
Sun. On the night side it is negative, by exactly the amount the Sun
misses that ground. Flip the sign and it measures how directly the
same ground faces the anti-solar point:

.. math::

   L_{\text{anti}} = \mathrm{clip}(-lns,\; 0,\; 1)

The clip sets sunlit ground to zero and caps the most anti-sun-facing
ground at one. Because the relief enters through ``lns``, the night
side shows the same craters and ridges as the day side, faintly. That
is what makes it read as the Moon.

The displayed value is a product of three factors:

.. math::

   \text{out} = A \cdot L_{\text{anti}} \cdot K, \qquad K = 0.20

with :math:`A` the albedo on the 0–255 scale. The peak is
:math:`255 K \approx 51`. At that level the maria and the highlands
are clearly visible, and the night side does not compete with the lit
crescent. :doc:`The artistic pass <art-pass>` explains how :math:`K`
was chosen.

.. for-developers:: ``moon_backlit_night`` in ``moon_bake.c``

   .. code-block:: c
      :caption: components/moon/core/moon_bake.c (the backlit night color)

      #define MOON_NIGHT_BACKLIT_K 0.20f

      static inline uint8_t moon_backlit_night(float A, float lns) {
          float l = -lns;
          if (l < 0.0f) l = 0.0f;
          else if (l > 1.0f) l = 1.0f;
          float out = A * l * MOON_NIGHT_BACKLIT_K;
          return (uint8_t)(out < 0.0f ? 0.0f : (out > 255.0f ? 255.0f : out + 0.5f));
      }

   ``l = -lns`` takes the night side's rejection value, and the
   ``if``/``else if`` pair clips it to 0–1. The product has no table
   read. The return line rounds to the nearest byte and clamps.

Why linear gray, not the tone curve
-----------------------------------

The lit side passes its raw brightness through the tone curve, which
is fitted to NASA's sunlit pixels. The backlit side skips it, for two
reasons.

- The curve lifts the shadows: its bin 1 maps to 27, not 1. That suits
  the faint lit pixels at the terminator. Applied to the already faint
  night side, it would make it far too bright.
- The curve is non-linear in the highlights. The backlit model's
  contract is *peak = 255 × K*. A linear mapping keeps :math:`K`
  directly readable, and calibrating it against NASA's night side
  stays a single measurement.

The colour does not depend on the viewer
----------------------------------------

Which half of the disk is dark depends on where the viewer is. The
colour of a night pixel does not: it is a function of the body-frame
surface direction and the epoch's Sun only. The camera decides which
surface points are on screen, never their colour. So the night-side
colours could be computed once into a body-frame map and reprojected
for any view, with each crater keeping its exact value from frame to
frame.

Where each path runs
--------------------

.. list-table::
   :header-rows: 1
   :widths: 40 30 30

   * - Path
     - ``dark_zero``
     - ``dk_sup``
   * - Image gate (``check_gate.py``)
     - 0 (earthshine)
     - 0.0
   * - Display bakes
     - 1 (backlit)
     - 0.0

The gate validates the physics. The display shows a measured design
choice. Neither affects the other.

.. for-developers:: Inert code left from the dusk animation: ``dk_sup`` and the map margin

   A light-sleep animation called the dusk spun the Moon about its pole
   towards a fully dark view. It was removed in :commit:`f7740500`
   (:doc:`the animation pipelines <../implementation/animations>`). Two
   pieces of the bake were built for it. Every caller now passes
   ``dk_sup = 0``, so both are inert, and the gate's night test reduces
   to the plain :math:`lns \le 0`, byte-identical to the bake before the
   backlit model existed (``moon.h``). The display never reaches
   the test, because the blend returns first.

   **The rim sliver.** A pole spin never changes the view latitude. At
   the dusk's end the visible disk could still hold a thin rim of
   geometrically lit points, :math:`0 < d < d_{\max}` with
   :math:`d_{\max} = \sqrt{1 - (\mathbf{E}\cdot\hat{\mathbf{S}})^2}`. Left
   lit, it showed as a bright arc on the dark sleep screen, logged as the
   "white ray". The fix moved the night boundary to :math:`d < dk_sup`.
   A sunlit pixel drawn with the backlit formula has :math:`lns > 0`,
   so :math:`\mathrm{clip}(-lns, 0, 1) = 0`: pure black, with no special
   case.

   .. code-block:: c
      :caption: components/moon/core/moon_bake.c (the dark-side bound)

      /* dk_sup (dusk only, 0.0f everywhere else): the night side is written
       * for d < dk_sup instead of d < 0 -- the dusk's endpoint view still
       * carries a geometrically LIT rim sliver (d up to sqrt(1 - E.S(phi*)^2),
       * the pole spin never changes the view latitude): left lit it lingers
       * on the otherwise-dark sleep screen as a bright arc (the "white ray").
       * Since that sliver is sun-lit (lns > 0), its backlit value clips to
       * pure black. Every other caller passes 0.0f. */
      int is_night = c->dark_zero ? (d < c->dk_sup) || (lns <= 0.0f) : (lns <= 0.0f);

   **The map margin.** The dusk's in-between frames did not re-bake.
   They reprojected the pre-shaded body-frame map, sampled
   nearest-neighbour, so a dark pixel near the boundary could land in a
   lit cell. The worst-case jump in :math:`d` is half a longitude cell
   plus half a latitude cell. With :math:`|\nabla(\hat{\mathbf{r}}\cdot\mathbf{S})| = 1`
   on the unit sphere and the 864×432 map spanning :math:`2\pi` by
   :math:`\pi`, that is :math:`\pi/\text{map}_w + \pi/(2\,\text{map}_h) \approx 0.0073`.
   The map builder therefore wrote the backlit side for
   :math:`d < dk_sup + 0.010`, which makes a lit cell unreachable.

   .. code-block:: c
      :caption: components/moon/core/moon_bake.c (the map-build margin)

      /* The re-project samples the map NEAREST-NEIGHBOR, so a dark pixel
       * (d < dk_sup) near the d = dk_sup boundary rounds to the cell whose
       * CENTER is up to half a theta-cell + half a lat-cell away in d.
       * |grad(r . S)| = 1 on the unit sphere, so that is (pi/map_w + pi/(2*map_h))
       * ~= 0.0073 for the 864x432 map. Write the backlit night side for
       * d < dk_sup + MOON_DK_MARGIN so every cell a dark pixel can round to
       * is backlit (pure black when the cell is sun-lit, lns > 0). */
      #define MOON_DK_MARGIN 0.010f

Where to go next
----------------

- :doc:`How the clock works <../how-it-works>`: the same story in plain words, without the maths.
- :doc:`The artistic pass <art-pass>`: how :math:`K` was calibrated,
  and the soft terminator and warm tint.
- :doc:`The image gate <../verification/image-gate>`: the night side
  the tests check, compared with NASA.
- :doc:`The lighting model <lighting>`: where ``lns`` comes from.
