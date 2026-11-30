Rotation and the gray→RGB565 LUT
================================

.. brief:
   Reader: a developer working on frame rotation or the color conversion.
   They already know: the C core, the panel's RGB565 format.
   After this page they can: find the Q15.15 rotation LUT and the gray→RGB565 table, and their costs.
   Page type: explanation.

Two small functions close the core: the **in-plane rotation** and the
**gray→RGB565** conversion. Both live in
``components/moon/core/moon_render.c``, and the fixed-point sine table
the host drives the rotation with lives in ``moon_fixp.c``. Every
displayed frame goes through the conversion LUT (``moon_gray565``). The
rotation runs on the device for the observer view, which turns the
north-up frame by the Moon's parallactic angle at the active zone's
reference city (:doc:`the observer view <observer-view>`). The host
tools call it too. Both functions were first tuned for the burn-in
spin, which showed a once-baked frame at 8 fps until it was removed in
:commit:`79937e37`.

The short version
-----------------

The core produces a square of gray brightness bytes. This page covers
the two steps between that square and a lit panel, and both are
table look-ups rather than math.

1. **The rotation turns a photograph, not a globe.** It spins the
   finished picture about the axis that points out of the screen, the
   way a printed disk turns under your thumb. A real 3-D turn would need
   a new bake.
2. **Bake once, turn cheaply.** A bake costs ~1.3 s on the S3. The
   rotation reuses the result: a nearest-neighbor gather that sweeps
   400×400 in ~8 ms.
3. **One byte read per pixel, integers only.** The gather works
   backwards: each destination pixel pulls its source byte, so there
   are no holes and no averaging. Per call it needs two integers, the
   cosine and sine of the angle. The inner loop is adds, shifts and one
   range test, with no multiply and no float.
4. **Color is a 256-entry table.** There are 256 possible grays and one
   panel format, so the conversion is computed once and read inside the
   gather's loop. The table carries the art pass's warm tint by default.
   On event days the precomputed sky-event tint is composed over it
   (:doc:`the C API <../reference/c-api>`). Two source comments record
   the bug the table exists to prevent: every gray rendered pink.

Vocabulary
----------

Thirteen terms carry the page. The retired spin and the warm tint also
have fuller entries in the :doc:`glossary <../glossary>`.

- **In-plane rotation**: turning a flat picture around the axis
  perpendicular to the screen. Every pixel keeps its distance from the
  center and nothing new comes into view. A true 3-D turn, with a limb
  sliding into sight, needs a new bake.
- **Ball-in-hand**: the product name for the effect, the baked moon
  turning under the viewer's hand like a physical model.
- **Spin** *(glossary)*: the burn-in countermeasure that called the
  rotation at 8 fps. It was removed in :commit:`79937e37`.
- **Gather (inverse mapping)**: building an image destination-first.
  Each output pixel asks which input pixel it wants and reads exactly
  one. The opposite, *scatter*, pushes each source pixel forward and
  must then fill the holes it leaves. A gather has no holes by
  construction.
- **Nearest-neighbor**: sampling that takes the single closest input
  pixel instead of blending the four around it. It costs a third of
  the work, and at these sizes the difference is invisible.
- **Fixed-point (Q15.15)**: a fraction written as an integer with 15
  bits below the binary point, so 1.0 is the integer 32768.
  Multiplying by a cosine becomes one integer multiply and one shift,
  and running sums stay exact. The bake's tables use the same trick
  (:doc:`the C core <core-c>`).
- **Quarter table / quadrant fold**: store a curve only on the quarter
  turn where it is simple, and answer every other angle with mirrors and
  sign flips. One table covers the full circle.
- **PSRAM**: the boards' off-chip RAM. It holds the big buffers,
  frames included, but reads are slower than from internal RAM. That is
  why the gather's load pattern matters.
- **Bandwidth-bound**: limited by how many bytes per second the memory
  delivers, rather than by waiting for each read in turn. Keeping
  several loads in flight (the 4-px unroll below) turns waiting into
  throughput, and this loop sits comfortably on the throughput side.
- **RGB565**: the panel's 16-bit color format, with 5 bits red, 6
  green and 5 blue. The eye resolves green most finely, so green gets
  the extra bit. The LUT's quoted comments below show what happens if
  the code forgets that the green field is 6 bits wide.
- **Byte order (MSB-first)**: which half of a 16-bit pixel goes on the
  wire first. LVGL and this panel's QSPI io disagree. The adapter swaps
  at the boundary, so the core only ever produces LVGL-native order.
- **Round-to-nearest (integer idiom)**: add half a step before a
  truncating division. ``(g * 31 + 127) / 255`` scales to a 5-bit
  field, and the added half does the rounding the integer division
  cannot.
- **Warm / neutral / event LUT**: the three builds of the same table.
  Warm ships, with the lit side tinted like the reference frames
  (:doc:`the artistic pass <../science/art-pass>`). Neutral is what the
  image gate validates against, so no display choice enters a
  validation number. The sky-event tint (blood, harvest, blue, super,
  micro) is a third layer composed over the warm base. The neutral gate
  LUT is never tinted, because ``set_warm(0)`` wins over ``set_event``
  (``moon_render.c``).

Why a rotation at all
---------------------

A bake takes ~1.3 s on the S3 (the Waveshare ESP32-S3-Touch-AMOLED-1.75),
so the picture can never be recomputed to follow a turning hand or a
changing angle. It can be turned. The core computes the phase once,
then presents a rotated copy of that result. The copy models a printed
disk spinning under a thumb exactly. It does not model a ball turning
in 3-D: seeing around the limb needs a new bake, which is what the
orbit pipeline does when a real tilt demands it
(:doc:`the animation pipelines <animations>`).

The rotation has one device caller today: the observer view. The bake
stays north-up, which is the frame the gate validates and the frame the
TF hour cache stores. When the active zone's reference city gives the
Moon a tilt outside the dead band, ``moon_fill_rgb_from_frame``
(``components/ui/moon_ui.c``) gathers the frame through
``moon_rotate`` while it converts it to RGB565. Inside the dead band it
runs the plain LUT loop.

The burn-in spin used the same gather to show a once-baked frame at
8 fps, with a 125 ms display budget per frame. The spin was removed in
:commit:`79937e37` ("It does more things worse than good"). The
gather's speed figures below still come from that work.

The fixed-point table
---------------------

``moon_fixp.c`` supplies the cosine and sine of the rotation angle as
Q15.15 integers. A rotation needs those two numbers per call, and the
chip pays software prices for trigonometry. So the core precomputes, as
the bake does for its own slow math (:doc:`the C core <core-c>`). One
small static table holds samples of a single quarter turn. Every other
angle is folded into that quarter, mirrored and re-signed, and cosine
is sine a quarter turn ahead. The table builds itself on first use and
then the caller never touches the math library. Values have 15
fractional bits and range over :math:`[-2^{15}, 2^{15}]`.

.. code-block:: c
   :caption: components/moon/core/moon_fixp.c (abridged)

   #define NQ 1024 /* quarter-table entries: 0..pi/2 inclusive */
   static int32_t sin_tab[NQ + 1];

   int32_t moon_sin15(float rad) {
       /* fold rad into [0, pi/2] by quadrant, table look-up + linear
        * interpolate, then re-sign per quadrant */
       ...
   }
   int32_t moon_cos15(float rad) { return moon_sin15(rad + M_PI / 2.0); }

The build and the lookup work as follows:

- ``fixp_build`` walks the quarter turn in even steps. It takes the
  real sine of each step once, in double, where the cost does not
  matter, and scales it by 32768 into an integer.
- ``red16`` folds any angle, positive or negative, into one full
  circle of table steps.
- The quadrant unpacking mirrors the answer. The second quadrant walks
  the table backwards; the third and fourth negate it.
- ``moon_cos15`` is a one-liner because cosine is sine advanced by a
  quarter turn.
- The values live in 32-bit variables on purpose. Cosine's maximum,
  32768, is one too many for a signed 16-bit integer. Wrapped to
  −32768 it would mirror the disk, as the header of ``moon_fixp.c``
  records.

The table is 1025 int32 entries (8 KB) covering [0, π/2], and the
``red16`` four-quadrant fold covers the full circle. The lookup rounds
the angle to the nearest table step (``moon_fixp.c``). The abridged
comment above mentions linear interpolation, but the code does not
interpolate. With 4096 steps per turn, one step is about 0.088°, well
under one pixel at the disk edge.

The device's observer gather does not use this table.
``moon_fill_rgb_from_frame`` computes its pair once per publish with
``lroundf(cosf(rad) * 32768.0f)`` and the matching ``sinf``. The table's
callers are the host tools (``host_sim/main.c``,
``host_sim/bench.c``).

The gather
----------

The rotation is an **inverse mapping**. Instead of pushing each source
pixel to where it lands (a scatter, which leaves holes where nothing
landed and writes twice where two pixels land), the function stands at
each destination pixel :math:`(x, y)`, computes where it came from in
the source frame, and reads that one byte. The full rotation formula
runs once per group of four pixels. Each later pixel in the group steps
one fixed increment further along the same line. There is no
interpolation and no disk test: the disk is centered on the rotation
center, so pixels inside the disk always read from inside the frame.

.. code-block:: c
   :caption: components/moon/core/moon_render.c (moon_rotate_range)

   for (int y = y0; y < y1; y++) {
       int dy = y - cy;
       uint16_t *row = &out[y * size];
       for (int x0 = 0; x0 < size; x0 += 4) {
           int n = size - x0; if (n > 4) n = 4;
           int dx = x0 - cx;
           int32_t fx = (int32_t)dx * c15 + (int32_t)dy * s15;
           int32_t fy = (int32_t)dy * c15 - (int32_t)dx * s15;
           for (int k = 0; k < n; k++) {
               /* Inverse rotation (gather): p = R(-theta) s, Q15.15.
                * |dx|, |dy| < 234, max |fx| ~ 1.6e9 fits int32. */
               int32_t fx15 = fx >> 15; /* arithmetic shift = floor */
               int32_t fy15 = fy >> 15;
               int ix = f_cx + (int)fx15 + ((fx & 32767) > 16383 ? 1 : 0); /* round half up */
               int iy = f_cy + (int)fy15 + ((fy & 32767) > 16383 ? 1 : 0);
               uint8_t gval = 0;
               if ((unsigned)ix < (unsigned)frame_size && (unsigned)iy < (unsigned)frame_size)
                   gval = frame[iy * frame_size + ix];
               row[x0 + k] = g565[gval];
               fx += c15;   /* incremental: exact integer math */
               fy -= s15;
           }
       }
   }

Reading the loop, line by line:

- ``dy = y - cy`` and ``dx = x0 - cx``: coordinates measured from the
  rotation center, the only point the rotation formula is defined
  around.
- ``fx = dx * c15 + dy * s15`` and ``fy = dy * c15 - dx * s15``: the
  rotation itself in Q15.15, run backwards. They answer which source
  point lands here, which is what makes this a gather. The four
  multiplies run once per group of four pixels.
- ``fx >> 15``: converts Q15.15 back to whole pixels. The arithmetic
  shift rounds toward minus infinity (floor).
- ``((fx & 32767) > 16383 ? 1 : 0)``: tests the discarded fraction,
  the low 15 bits. If it exceeds half a pixel, the index steps one
  further. Floor plus this test is round-to-nearest, the
  nearest-neighbor sample, decided with a bit-and and a compare.
- ``f_cx +`` …: the source frame's own center. Destination and source
  centers are separate arguments, which lets the host tools draw a
  rotated frame into a canvas with a different center.
- ``if ((unsigned)ix < (unsigned)frame_size && ...)``: the whole bounds
  test in two comparisons. A negative value cast to unsigned becomes a
  huge number, so one ``<`` catches both below zero and past the edge.
  Out of frame leaves ``gval = 0``, black, with no mask (property 4
  below).
- ``row[x0 + k] = g565[gval]``: the gathered gray becomes a panel color
  in the same step, because the LUT read sits inside the gather
  (property 3 below).
- ``fx += c15; fy -= s15``: one pixel over in the destination is one
  fixed rotation step over in the source, so the next source address is
  an addition away. Integer additions are exact, so no rounding error
  drifts along the row (the comment's "exact integer math").

.. figure:: ../_static/figs/rotate_gather.png
   :alt: The gather standing at destination pixels pulling source bytes through the inverse map, and the stored quarter turn folded into the full circle
   :align: center

   The two lookups, drawn by ``docs/tools/gen_rotate_gather.py``.
   Left: the dashed square is the baked source frame turned −θ, and the
   solid blue square is the destination. Each blue dot is a destination
   pixel, and the amber dot is the source byte it reads through
   ``R(−θ)``. The four hollow dots are one unroll group; neighbours in
   the group are one ``fx += c15`` / ``fy −= s15`` pair apart.
   Right: the lazily built ``moon_fixp`` table. One quarter turn is
   stored (1024 entries, 8 KB), and the other three quadrants are folded
   in by mirror and sign flip. It is Q15.15, so ``cos 0`` is the
   integer 32768.

A full 400×400 gather takes **~8 ms** on the S3, the figure that made
the spin's 125 ms frame budget work. Four properties account for it:

1. **Incremental Q15.15.** :math:`f_x` and :math:`f_y` update by one
   add or subtract per pixel (``fx += c15; fy -= s15``). The math is
   exact and the inner loop has no multiply.
2. **4-px unroll.** Up to 4 PSRAM source loads are in flight per
   iteration, so the gather is bandwidth-bound, not latency-bound. The
   relief cache build (:doc:`the C core <core-c>`) is the same lesson
   at 4 million cells.
3. **Fused LUT.** The gathered byte goes straight through
   ``g565[gval]`` in the same instruction stream, so the gray→565 step
   costs nothing extra.
4. **Unsigned range test.** ``ix < frame_size`` with an unsigned
   :math:`ix` makes "out of frame → black" one comparison per axis.
   Out-of-frame pixels read ``gval = 0``, and the LUT's bin 0 is 0, so
   the disk edge falls off to black with no mask.

``moon_rotate`` runs the whole square, and ``moon_rotate_rows(y0, y1)``
runs the same operation on a band of rows. On the device,
``moon_fill_rgb_from_frame`` calls ``moon_rotate`` once per publish for
the observer tilt, on the finished frame, never in the middle of a bake.
The orbit does not gather. It bakes on a basis pre-rotated by
``moon_orbit_geometry`` and publishes converted rows through
``moon_bake_rows`` (:doc:`the animation pipelines <animations>`).
``moon_rotate_rows`` has no device caller. On the host, ``host_sim`` and
the bench drive ``moon_rotate``.

The gray→RGB565 LUT
-------------------

The conversion is a 256-entry LUT built once. The core produces gray
and the panel takes 16-bit color. Converting each pixel with multiplies
would spend real time on a question with only 256 possible answers, so
all 256 are computed once and each pixel costs one array read. The
panel is RGB565 (5-6-5, no alpha), the CO5300's only useful mode. The
LUT ships warm, with the lit side tinted toward the reference frames'
measured balance, and rebuilds on request. The block below is its
entire build cost. The neutral build is round-to-nearest:

.. code-block:: c
   :caption: components/moon/core/moon_render.c (the LUT)

   static void g565_build(void) {
       for (int g = 0; g < 256; g++) {
           int r5 = (g * 31 + 127) / 255;   /* 5 bits */
           int g6 = (g * 63 + 127) / 255;   /* 6 bits — full 6-bit green */
           int b5 = r5;
           if (g565_warm) {
               r5 = (g * 32 + 127) / 255;   /* R x1.038, capped at 31 */
               if (r5 > 31) r5 = 31;
               b5 = (g * 29 + 127) / 255;   /* B x0.933, capped at 31 */
               if (b5 > 31) b5 = 31;
               /* Sky-event tint: multiply the channels by the
                * (pre-calculated) event multipliers and cap */
               int nr = (int)(r5 * g565_ev_r + 0.5f);
               if (nr > 31) nr = 31;
               int ng = (int)(g6 * g565_ev_g + 0.5f);
               if (ng > 63) ng = 63;
               int nb = (int)(b5 * g565_ev_b + 0.5f);
               if (nb > 31) nb = 31;
               r5 = nr; g6 = ng; b5 = nb;
           }
           g565[g] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
       }
       g565_init = 1;
   }

Reading the build:

- ``int r5 = (g * 31 + 127) / 255;`` scales gray's 0–255 range to the
  red field's 0–31. The added half divisor makes the truncating integer
  division round to nearest instead of always down. The ``g6`` line
  does the same for green's 0–63 field.
- ``int b5 = r5;``: in the neutral build blue copies red exactly. Equal
  channels are what gray means, so neutrality follows from the code
  rather than from tuning.
- The warm branch repeats the idiom with 32 for red and 29 for blue
  where neutral uses 31. These are the ×1.038 and ×0.933 multipliers,
  lifting and lowering the channels around neutral. The ``> 31`` caps
  keep the lifted top grays inside their fields.
- The event branch sits inside the warm branch. Each channel is
  multiplied by its precomputed sky-event multiplier
  (``g565_ev_r/g/b``, all ``1.0f`` on an ordinary day,
  ``moon_render.c``), rounded with ``+ 0.5f`` and capped again. An
  event can never overflow its field, and with the multipliers at 1 the
  event build equals the warm one exactly.
- ``g565[g] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);`` packs the
  three fields into one 16-bit pixel. The shifts move each field to its
  slot (red bits 15–11, green 10–5, blue 4–0) and the bitwise-or
  combines them. The layout is the panel format written out, which is
  why the pink-gray bug quoted below is invisible in the source and
  obvious on the panel.

Two source comments record real bugs this LUT prevents:

- *"Using the full 6-bit green is what keeps the gray balanced —
  writing the 5-bit value into the 6-bit green field caps green at
  31/63 (~49%) and renders every gray as magenta/pink on the panel."*
- The warm multipliers (R ×1.038, B ×0.933) are calibrated to the
  reference frames' measured lit-region balance
  (:doc:`the artistic pass <../science/art-pass>`).
  ``moon_gray565_set_warm(0)`` rebuilds the neutral LUT, and the gate
  runs the host simulator with ``--neutral``, so the tint never enters
  a validation number.

The third build changes without anyone deciding to rebuild.
``moon_gray565_set_event(ev)`` composes the day's sky-event multipliers
over the warm base (``moon_render.c``):

- blood: the copper-red of a total-eclipse disk, "deep orange-red at
  peak warm gray, ~(255, 138, 98) 8-bit", R ×1.15, G ×0.55, B ×0.42;
- harvest: golden, ×1.10 / ×0.92 / ×0.62;
- blue: cool grey, ×0.92 / ×1.00 / ×1.12;
- super and micro: a flat ±8 % across all channels.

The multipliers compose multiplicatively, "so one call per day covers
all of the instant's events", for example harvest + super in
``moon_gray565_set_event``. The function "rebuilds only when the
multipliers actually change (the device calls this once per day; an
event-less day is a no-op)" (its own comment in ``moon_render.c``).
The tint is display-only in the strictest sense the core offers.
``set_warm(0)`` wins over ``set_event`` (the note above the
``g565_ev_*`` statics),
so the neutral gate LUT is never tinted, and the call that paints a
blood moon on the panel leaves every gate number untouched. The
classifier that decides which multipliers a day gets (``moon_event.c``,
pinned by the 742-moon census) is documented under "The sky events" in
:doc:`the C API <../reference/c-api>`.

The LUT emits **LVGL-native** RGB565, with red in the high bits, as
LVGL expects in an ``LV_COLOR_FORMAT_RGB565`` draw buffer. The panel's
QSPI io sends 16-bit pixels MSB-first, which is the swapped order. The
adapter pre-swaps the LVGL flush path at the panel boundary, so the
core never deals with byte order
(:doc:`the display pipeline <display>`).

Where these run on the device
-----------------------------

The rotation runs on the device for the observer view -- the clocks'
``moon_fill_rgb_from_frame`` re-gather leg and the knob's bake itself --
and the LUT sits in every path that reaches a panel. The core is
shared byte for byte between device and host, and the host is where
the rotation's guarantees are tested.

- ``moon_rotate``: called by ``moon_fill_rgb_from_frame``
  (``moon_ui.c``) when the observer tilt is active, and by the knob's
  tz re-gather (``knob_moon_regather``, re-rotating the resting gray
  frame at the new city's angle). The host tools
  (``host_sim/main.c``, ``host_sim/bench.c``) drive the whole-frame
  variant verbatim.
- ``moon_rotate_rows``: the knob's bake gather leg (``knob_moon.c``)
  sweeps the north-up gray frame 8 rows at a time at the caller's
  Q15.15 angle -- the identity angle (``32768/0``) is the fixed
  north-up viewport, the plain LUT pass the gather reduces to.
- ``g565``: on every live path. It is fused into the gather and, on the
  clocks, read by the plain LUT loop in ``moon_fill_rgb_from_frame``
  (``moon_ui.c``). That function is the single place ``s_rgb`` is
  built from ``s_frame``: the static convert (``moon_convert_to_rgb``),
  the hourly and replay publishes and the orbit all run it. The TF
  cache's replay passes the fetched frame through the same LUT as a
  computed one (``moon_tfcache``), and the knob's companion
  (``knob_moon``) reads it inside its gather.
- The producers set the event tint before publishing: in the static bake
  (``moon_bake_epoch``), in the hourly producer (``moon_hourly_task``)
  at the hour-centre epoch, and in the boot replay's final publish
  (``moon_boot_bake_task``). Boot replay resets the LUT to neutral
  first with ``set_event(NULL)``, because "stored grays are
  event-independent; the final publish re-sets the bake's LUT".

The last mile in one picture
----------------------------

The picture draws who uses the two look-ups. The gather's customers
are the observer view on the device and the host tools; the spin,
dashed, is gone. The LUT sits under every device path. The producers
set the event tint at publish time, and the TF card stores gray, so it
never decides a frame's color.

The family follows the house pattern: one black-box overview of who
owns what, then two detail sketches. The first shows the gather with
its trig pair and customers; the second shows the LUT with its three
builds and its live users.

.. figure:: ../_graphs/rotate-lut.svg
   :align: center
   :alt: Six sealed boxes: THE TRIG PAIR, the teal THE GATHER, the amber THE TINT SWITCHES, the blue THE DICTIONARY and THE LIVE CUSTOMERS, and the dashed THE BYTE-ORDER BOUNDARY, joined by blue, teal-less and amber legs into the dictionary.

   The last mile as an ownership picture, in black-box form. Blue marks the dictionary under every device path. The producers set the event tint at publish time, and the TF card stores gray, so it never decides a frame's color. The gather serves the host tools and, on the device, the observer view -- on the clocks ``moon_ui.c``'s re-gather leg, on the knob the bake's own gather leg and its tz re-gather (``knob_moon.c``, the identity angle being the fixed north-up viewport). The two sketches below open the internals, and the three claims follow them. The panel boundary belongs to :doc:`the display pipeline <display>` (flush-path.d2).

**The gather**: the trig pair and ``moon_rotate_range``.

.. figure:: ../_graphs/rotate-lut-gather.svg
   :align: center
   :alt: A vertical chain (4-px unroll, the inverse map, the round step, the two-comparison bounds test, the fused LUT read) fed by the teal gate and bench boxes (above which the dashed retired spin hangs) and by the trig triple sin_tab, moon_sin15, moon_cos15; the dotted incremental-update node feeds the round step.

   The gather's numbers, from ``moon_fixp.c``. ``sin_tab[NQ+1]`` with NQ 1024 is 1025 int32 (8 KB), built once on first use ("1025-entry quarter-symmetric table"). It is int32 on purpose: in int16, ``cos 0 = 32768`` "would wrap to -32768 and mirror the disk". ``moon_sin15`` folds any angle with ``red16`` into ``[0, 4·NQ)``, and unpacks the quadrant: q1 walks the table backwards (``NQ − idx``), q2 negates, q3 mirrors and negates. ``moon_cos15`` is one line, because cosine is sine a quarter turn ahead. The lookup takes the nearest of 4096 steps per turn, sub-pixel per frame. In ``moon_render.c`` the gather takes ~8 ms for 400×400. The 4-px unroll "keeps up to 4 PSRAM frame loads in flight so the gather is not latency-bound", the relief cache's lesson at 4 M. The inverse map ``fx = dx·c15 + dy·s15``, ``fy = dy·c15 − dx·s15`` ("p = R(−theta) s", Q15.15) runs once per group of 4, with ``|dx|, |dy| < 234, max |fx| ~ 1.6e9 fits int32``. The floor and round pair is an arithmetic shift plus a bit-and and a compare. The bounds test is two comparisons, ``(unsigned)ix < (unsigned)frame_size``: a negative becomes huge, so one ``<`` catches both below zero and past the edge, and out of frame keeps ``gval = 0`` ("Out of frame = black", no disk mask). The LUT read sits in the same instruction stream, and one destination pixel over is one fixed rotation step: "exact integer math", so no multiply returns and nothing drifts along the row. The teal customers are ``host_sim/main.c`` (the gate's render_one: the whole 400 px square per PNG, angle from ``rot_deg``) and ``bench.c`` (the timing loop). The blue device customers are the observer view (``moon_ui.c``, which computes its own pair with ``cosf``/``sinf`` instead of ``sin_tab``) and the knob's bake (``knob_moon.c``: ``moon_rotate_rows`` per 8-row band at the angle ``knob_ui.c``'s ``knob_observer_theta`` folds from the same ``moon_viewport_rot_deg`` -- the identity ``32768/0`` is the fixed north-up viewport). The burn-in spin, which once rotated one baked frame at 8 fps, was removed in :commit:`79937e37` ("the product decision outlived its justification").

**The dictionary**: ``g565_build``, the two switches and the live users.

.. figure:: ../_graphs/rotate-lut-dict.svg
   :align: center
   :alt: Two stacked columns: the blue live users (converts, the TF card, the knob, the producers, the replay) on the left; the amber build ladder set_event, set_warm, event branch, warm branch, neutral base in the middle; the blue pack box on the right.

   The build ledger (``moon_render.c``). Neutral base: ``r5 = (g·31+127)/255``, ``g6 = (g·63+127)/255``, ``b5 = r5``, the round-to-nearest idiom; ``b5 = r5`` is what gray means, so neutrality is structural. The pink bug it prevents, verbatim: the 5-bit value in the 6-bit green field "caps green at 31/63 (~49%) and renders every gray as magenta/pink". Warm branch: ``r5 = (g·32+127)/255`` and ``b5 = (g·29+127)/255``, capped at 31. That is R ×1.038 and B ×0.933, calibrated to NASA's lit-region RGB (164,160,153), R/B = 1.07: "a warm moon reads as a real moon photo against the AMOLED's true black". Warm is the shipped default. Sky-event branch: the precomputed multipliers apply on top of the warm base. Blood is 1.15/0.55/0.42, harvest 1.10/0.92/0.62, blue 0.92/1.00/1.12, super/micro ×1.08/×0.92, each rounded (+0.5) and capped (31/63/31). Pack: ``(r5 << 11) | (g6 << 5) | b5``, the panel's format made literal. The build is lazy, on first call. The switches: ``set_warm`` rebuilds only when the flag changes; ``set_event`` is called "once per day; an event-less day is a no-op". The live users in ``moon_ui.c``: every displayed frame goes through ``moon_gray565`` in ``moon_fill_rgb_from_frame``, called by the convert, the hourly and boot publishes, the orbit publish and the timezone re-gather. The producers call ``set_event(&ev)`` in ``moon_bake_epoch``, ``moon_hourly_task`` (hour-centre epoch) and ``moon_boot_bake_task``. Boot replay's ``set_event(NULL)`` and the TF card's quote are the tint-on-show pair. The knob's bake IS the gather path (``moon_rotate_rows`` per 8-row band, the armed LUT fused into the stream -- the identity angle being the fixed north-up viewport, the plain LUT pass the gather reduces to), and its tz re-gather (``knob_moon_regather``) re-rotates the resting frame through the same table; it sets the event tint at ``display_begin``.

The picture makes three claims.

1. The gather has few customers. ``moon_rotate`` runs on the device
   for the observer view (``moon_ui.c`` on the clocks, the knob's
   re-gather) and ``moon_rotate_rows`` for the knob's bake; the host
   calls the whole-frame variant from ``host_sim`` (``main.c``,
   ``bench.c``). Every blue node is a path a shipped frame takes
   through ``g565``.
2. The LUT has three builds, and the third is display-only by
   construction. The event multipliers sit inside the warm branch,
   ``set_warm(0)`` wins over ``set_event`` (``moon_render.c``),
   and the gate times and validates against the neutral build
   (``bench.c``, ``main.c``). A blood moon never changes a
   gate number.
3. Tint is applied on show, not on store. The TF hour cache keeps gray
   frames, and the show path applies the same LUT the compute path used
   ("pixel-identical by construction", ``moon_tfcache.c``). Boot
   replay resets to neutral (``moon_ui.c``). The knob converts
   through the LUT directly, which is what an identity gather
   (``cos(0) = 32768`` in Q15.15) reduces to. That makes its frames
   pixel-identical to the host rotation path "by construction, not
   hope" (``knob_moon.c`` header).

This sketch covers the customers of the two look-ups. The census for
the whole core surface (all 23 exported entries, the four device
convert roles, the two host tools and the six never-called exports) is
the twin sketch on :doc:`the C API reference <../reference/c-api>`
(:ref:`the surface in one picture <c-api-surface>`).

Where to go next
----------------

- :doc:`The display pipeline <display>`: how a finished frame reaches a
  panel whose DMA path moves 32 KiB at a time.
- :doc:`The observer view <observer-view>`: the device caller of the
  rotation.
