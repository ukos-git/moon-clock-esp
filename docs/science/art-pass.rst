The artistic pass
=================

.. brief:
   Reader: a science or engineering reader who has read the lighting and dark-side pages.
   They already know: the lighting model, the backlit night side and its constant K, what the image gate measures.
   After this page they can: name the three display-only changes, say how each was calibrated, and explain why the gate cannot see them.
   Page type: explanation.

The physics pages aim to match NASA. This page is where the project
deliberately departs from that. The product goal was a Moon that looks
better than the reference, "not realistically better, but better from
an artistic point of view". The result is three small changes to what
the panel shows. None of them touches the model that the image gate
tests.

The three changes
-----------------

.. list-table::
   :header-rows: 1
   :widths: 24 38 38

   * - Change
     - What moves
     - How it was set
   * - Brighter night side
     - The backlit constant ``K``: 0.10 → 0.20 (peak gray 25 → about 51)
     - Matched to the mean level of NASA's night side at four phases
   * - Soft terminator
     - A smoothstep blend over :math:`lns \in [-0.03, +0.03]`, about 6
       pixels each side on a 400-pixel disk
     - Matched to the few-pixel ramp in the reference frames
   * - Warm tint
     - The gray-to-colour table: red × 1.038, blue × 0.933
     - Matched to the red/blue balance of the reference's lit regions,
       about 1.07

All three live in the display path. The gate runs in ``--neutral``
mode, which switches every one of them off, and its output is
byte-identical to the run before the pass existed (see the end of this
page). The rule the design follows: physics is validated, art is
measured.

Why the night side was too dark
-------------------------------

The backlit night side from :doc:`the dark side <darkside>` was
correct in form but too faint. At :math:`K = 0.10` the unlit surface
peaked at gray 25, with a mean of about 4.4 in a waxing-crescent
frame. NASA's rendering of the same geometry has a night-side mean of
about 8–9, roughly twice as visible. At half the reference level the
night side reads as a silhouette. At the reference level it reads as a
Moon in shadow.

The comparison uses one number, the mean gray of the unlit half, at
matched gate frames with the neutral colour table. With
:math:`K = 0.20`:

.. list-table::
   :header-rows: 1
   :widths: 22 22 22 22

   * - Gate frame
     - Phase (illuminated fraction)
     - Clock night-side mean
     - NASA night-side mean
   * - 715
     - ~0.08 (crescent)
     - 8.0
     - 8.9
   * - 2259
     - ~0.25
     - 4.1
     - 4.9
   * - 4420
     - ~0.50
     - 2.9
     - 3.5
   * - 1817
     - ~0.90
     - 1.0
     - 1.5

The clock now sits at about 90 % of the reference's night-side level
across the phase range.

The figure below shows why ``K`` = 0.20 was chosen.
At 0.05 the night side is a silhouette, and 0.10 was the earlier value.
At 0.20, the display value, the maria and highlands resolve; at 0.35 the night side starts to compete with the crescent.

.. figure:: ../_static/figs/k_ab.png
   :alt: Four versions of a waxing crescent with the night side at K = 0.05, 0.10, 0.20 and 0.35
   :figclass: align-center

   The simulator's own bake of a waxing crescent, warm tint, with only ``K`` changed: 0.05 top left, 0.10 top right, 0.20 bottom left, 0.35 bottom right.

The soft terminator
-------------------

In the hard model the terminator is a step. At :math:`lns = 0` the
value jumps from the backlit night level to the tone curve's lowest
lit value, which looks like a cut-out edge. In the reference frames the
terminator is a ramp a few pixels wide: the Sun's finite angular size,
the rendering pipeline and the relief all spread it out.

The display bake therefore computes both values for pixels near the
terminator and mixes them:

.. math::

   t = \mathrm{smoothstep}\!\left(\frac{lns + w}{2w}\right),
   \qquad
   \text{out} = \text{dark} + (\text{lit} - \text{dark})\,t,
   \qquad w = 0.03

with :math:`\mathrm{smoothstep}(x) = 3x^2 - 2x^3` on :math:`[0, 1]`.
Outside the band, the result is exactly the unmodified lit or night
value. Only the display bake (``dark_zero = 1`` and ``dk_sup = 0``)
takes this path. The gate falls through to the hard step.

.. for-developers:: The blend in ``moon_bake.c``

   .. code-block:: c
      :caption: components/moon/core/moon_bake.c (the soft-terminator blend)

      /* Soft terminator (display only: dark_zero = 1, dk_sup = 0). Blend
       * the lit value and the backlit night value across a narrow
       * smoothstep band at lns = 0. Far lit (lns >= band) and far dark
       * (lns <= -band) reduce to the unmodified values; the dusk
       * (dk_sup > 0) and the gate (dark_zero = 0) fall through to the
       * original path. */
      if (c->dark_zero && c->dk_sup == 0.0f) {
          int idx = (int)(A * L + 0.5f);
          if (idx < 0) idx = 0; else if (idx > 255) idx = 255;
          float litv  = MOON_TONE_LUT[idx] + earthshine(d);
          float darkv = (float)moon_backlit_night(A, lns);
          float t = lns <= -MOON_TERM_SOFT  ? 0.0f
                    : lns >= MOON_TERM_SOFT ? 1.0f
                                            : (lns + MOON_TERM_SOFT) / (2.0f * MOON_TERM_SOFT);
          t = t * t * (3.0f - 2.0f * t);          /* smoothstep */
          float out = darkv + (litv - darkv) * t;
          c->row[x] = (uint8_t)(out < 0.0f ? 0.0f : (out > 255.0f ? 255.0f : out + 0.5f));
          return;
      }

   The opening ``if`` limits the blend to the display bake. ``litv`` is
   what a lit pixel would show (tone curve plus earthshine), ``darkv``
   what a night pixel would show. ``t`` runs from 0 on the far night
   side to 1 on the far lit side and is bent into the S-curve. The
   ``return`` skips the hard path. The ``dk_sup > 0`` case belonged to
   the removed dusk animation (:commit:`f7740500`); the parameter
   stays in the portable core for the host tools. :doc:`The dark side <darkside>` draws the
   whole branch around this blend.

The warm tint
-------------

NASA's frames are not neutral gray. Their lit regions are measurably
warm: red above green above blue, with a red/blue ratio of about 1.07.
The real lunar surface is a dark gray whose reflectance rises slowly
towards the red, so some warmth is physical. How warm a rendering
looks, though, depends mostly on its colour processing. The clock's
renderer works in gray throughout, so it adds the warmth at the very
last step, where each gray level becomes a panel colour, and leaves
the lighting alone.

The panel takes 16-bit RGB565 colour: 5 bits red, 6 green, 5 blue. The
gray-to-RGB565 table (:doc:`rotation and the LUT
<../implementation/rotate-lut>`) scales red by 1.038 and blue by
0.933, capped at the 5-bit maximum. Measured through this table on a
nearly full frame, the lit-region red/blue balance is 1.104 (R − G
+4.2, G − B +7.9). That brackets the reference's 1.07: warm enough to
look like NASA's Moon, not so warm that it looks lit by a tungsten
bulb.

.. for-developers:: ``g565_build`` in ``moon_render.c``

   .. code-block:: c
      :caption: components/moon/core/moon_render.c (the warm gray->565 LUT)

      static void g565_build(void) {
          for (int g = 0; g < 256; g++) {
              int r5 = (g * 31 + 127) / 255;      /* neutral: 5 bits */
              int g6 = (g * 63 + 127) / 255;      /* 6 bits          */
              int b5 = r5;
              if (g565_warm) {
                  r5 = (g * 32 + 127) / 255;      /* R x1.038, capped at 5 bits */
                  if (r5 > 31) r5 = 31;
                  b5 = (g * 29 + 127) / 255;      /* B x0.933, capped at 5 bits */
                  if (b5 > 31) b5 = 31;
              }
              g565[g] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
          }
          g565_init = 1;
      }

      void moon_gray565_set_warm(int on) {
          if (on != g565_warm) { g565_warm = on; g565_build(); }
      }

   The table is built once and read once per pixel. ``+ 127`` before
   ``/ 255`` rounds to nearest. Green uses all six of its bits; writing
   the 5-bit value into the 6-bit field would cap green at about half
   and turn every gray pink, which a comment in ``moon_render.c`` warns
   about. The warm branch changes the red multiplier from 31 to 32
   (× 1.038) and blue from 31 to 29 (× 0.933). ``moon_gray565_set_warm(0)``
   restores the neutral table, which is what ``--neutral`` calls. A
   third build, the sky-event tint composed over the warm base, is on
   :doc:`rotation and the LUT <../implementation/rotate-lut>`, in "The
   last mile in one picture".

The figure below compares the two tables on a nearly full Moon: the warm one shifts the whole disk toward NASA's colour without changing its brightness.

.. figure:: ../_static/figs/tint_ab.png
   :alt: The same nearly full Moon with the neutral colour table on the left and the warm one on the right
   :figclass: align-center

   The same bake through the gray-to-RGB565 table. Left: neutral, the gate's choice. Right: warm, the display's choice.

The last figure puts the whole pass together.
Each step is one isolated constant on top of the same bake, and the bottom-right panel is the look the panel ships.

.. figure:: ../_static/figs/art_ab.png
   :alt: Four versions of a waxing crescent: earthshine neutral, earthshine warm, backlit neutral, and backlit with soft terminator and warm tint
   :figclass: align-center

   One waxing crescent, four builds. Top row: earthshine night side, neutral (left, the gate-validated look) and warm (right). Bottom row: backlit night side, neutral (left) and with soft terminator and warm table (right).

The gate cannot see the pass
----------------------------

Every artistic constant sits behind a switch that the gate does not
flip. Run with ``--neutral``, the gate produces the same bytes as
before the pass, with the same result line:

.. code-block:: text
   :caption: Host image gate, post art pass (--neutral, dark_zero = 0)

   == C-simulator gate (32-frame set) ==
     C vs NASA  : mean MAE 6.68 (max 8.90, 0 frames > 12)  mean SSIM 0.908
     C vs Python: mean MAE 1.03 (max 1.31, 0 frames > 2)
     gate: C-NASA per-frame MAE <= 12  AND  C-Python per-frame MAE <= 2
     ->  PASS

So the gate certifies the lighting physics, and the "better than NASA"
look is a display decision that it neither certifies nor rules out.

What the pass is not
--------------------

- **Not a new lighting model.** The displaced-normal Lambert, the
  relief and the albedo are the validated ones.
- **Not a post-processing filter.** The constants sit inside the bake
  (night level and terminator) and inside the final colour table
  (tint). The device produces the look directly.
- **Not invisible on the panel.** The soft band does move a few pixels
  across the tone curve's lowest lit value (gray 27) at the edge. That
  happens only on the display path; the gated path stays
  byte-identical.

Where to go next
----------------

- :doc:`How the clock works <../how-it-works>`: the same story in plain words, without the maths.
- :doc:`The interactive simulator <interactive>`: drive the shipped
  look and the physics look side by side.
- :doc:`The image gate <../verification/image-gate>`: the numbers the
  pass leaves untouched.
- :doc:`Rotation and the LUT <../implementation/rotate-lut>`: where
  the colour table sits in the firmware.
