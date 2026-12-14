The portable C core
===================

.. brief:
   Reader: a developer who wants to change the renderer or port it to new hardware.
   They already know: C, the science pages.
   After this page they can: trace a frame from epoch in to gray square out.
   Page type: explanation.

The portable C core turns a UTC epoch into a 400×400 gray frame. It is
the dependency-free library in ``components/moon``. The same source
compiles unchanged on the host (the simulator and the gate) and on all
three boards: the Waveshare ESP32-S3-Touch-AMOLED-1.75 ("S3"), the
Waveshare ESP32-P4-WIFI6-Touch-LCD-XC ("4C") and the knob. It assumes
only a float FPU and a ``malloc``-like allocator.

The short version
-----------------

The library answers one question: what does the Moon look like from
Earth at this instant, as pixels? The input is one integer, a UTC
epoch. The output is a square of gray brightness values, one byte per
pixel, down to the jagged mountain shadows at the terminator. Four
points cover the rest of the page.

1. **It is a library, not a program.** It has no tasks, no drivers and
   no hardware headers. The identical source runs in the host simulator
   on a PC and on all three boards. A float FPU and a ``malloc``-like
   allocator are all it asks of the platform.
2. **A frame is three steps.** The ephemeris computes where the Sun,
   Earth and Moon are at the instant. That takes a few milliseconds,
   once per frame. The bake then applies the lighting recipe to every
   pixel of the square (~2 s on the S3, the hot path). Finally a look-up table
   outside the core turns the gray bytes into display color, so the
   core never learns that a panel exists.
3. **Speed comes from tables.** The chip's math hardware has no arc
   tangent, and terrain slopes would mean re-reading the height map
   several times per pixel. So the core precomputes four things:

   - a 1024-entry sine/cosine table;
   - a 257-entry arctangent table with its row-fraction twin;
   - the 4 MB block of terrain slopes, built once at boot;
   - the 256-entry tone curve.

   The per-pixel work becomes a few
   multiplies and table reads.
4. **The contract is bytes.** The bake is a pure function: the same
   inputs give the same bytes on every platform. This is why the
   :doc:`image gate <../verification/image-gate>` can compare the C
   core's frames against the Python prototype and NASA's frames and
   treat agreement as proof.

The three figures below show the data flow from one UTC epoch to one
frame. The first draws it as a sealed box: the core is board-blind and
allocation-free, and the device, ``host_sim`` and the knob compile the
same ``.c`` files. That shared source is what makes the
:doc:`image gate <../verification/image-gate>` proof portable, and the
host tools (bench, ``check_gate``, uisim) start from the same epoch.

.. figure:: ../_graphs/moon-core-flow.svg
   :alt: The portable core as a black box: UTC epoch in, one atomic whole-panel flush out, the same .c files on host and device.
   :align: center

   The data flow as a sealed box, read top to bottom from the epoch to the flush. The core box sits between its inputs and the device side; the next two figures open them.

The second figure opens the core's internals: geometry, assets, relief,
bake, event tint and render. The assets and the geometry meet in the row
bake. The relief gradient cache (int8, 0.003 rad) is built once at boot
from one DEM pass. The build takes ~2.9 s on the S3, ~1.0 s on the P4
and ~0.72 s on the knob.
``moon_bake_rows`` publishes rows as they finish; each pixel costs one
nearest-neighbour albedo tap and one packed gradient load. The event
classifier tints the gray→RGB565 LUT once (the blood-moon occlusion
rides the LUT), and rotate (Q15.15) and gray565 finish the rows.

.. figure:: ../_graphs/moon-core-flow-core.svg
   :alt: The core opened: geometry, assets, relief cache, moon_bake_rows, event LUT, rotate and gray565.
   :align: center

   The core opened. Each box is one stage of the core, named by its function or file; an arrow carries data from one stage to the next, and an edge label says what it carries.

The third figure opens the device side, which lands every published
state as one atomic flush under ``s_rgb_mtx`` (the invariant on
:doc:`the display pipeline <display>`). ``moon_ui.c`` is the only panel
writer. Its core-1 producers are the hourly task, the boot replay and
the day tick's re-bake. They never run concurrently, because the boot
producer's gate holds the hourly probe shut. After each strip the running producer records under
``s_rgb_mtx`` how many rows are done, whatever the tick does. The home
screen's seconds arc reads that count as the compute progress bar; it is
a plain LVGL object, never a panel write. The transient Wi-Fi screen
carries no arc. Publication is one atomic whole-panel ``lv_refr_now``
plus the drain witness. ``s_frame`` is written whole, and the partial
bounce of an in-flight bake is never displayed, so no heal path exists
(:doc:`the compute progress <compute-progress>`).

.. figure:: ../_graphs/moon-core-flow-panel.svg
   :alt: The device side opened: core-1 producers, the row watermark, the seconds-arc progress, one atomic lv_refr_now.
   :align: center

   The device side opened. Boxes are the producers, the row watermark, the seconds arc, the atomic show and the buffers; solid arrows are writes and publishes, dashed lines tie a box to what it relies on. The arc is a plain LVGL object, so it writes no panel pixels itself. The partial bounce is never displayed, so no heal path exists.

Three other pages own parts of this picture. The left half, the black
box ``moon_geometry`` and its internals edge by edge, is the geometry
chain on :doc:`the science page <../science/geometry>`.
:ref:`The resolution funnel <sharpness-funnel-perf>` audits the
nearest-neighbour tap on the asset→bake edge. On the device side, the
relay in ``docs/_graphs/buffers-relay.d2``
(:doc:`the architecture <architecture>`) shows which of the four PSRAM
buffers each leg writes, and under which of the two keys.

Vocabulary
----------

Fourteen terms carry the page. The astronomy terms have fuller entries
in the :doc:`glossary <../glossary>`.

- **Epoch (UTC epoch)**: seconds since 1970-01-01 00:00 UTC. One
  integer that names an instant, and the library's only input.
- **Ephemeris**: the astronomical formulas that say where the Sun,
  Earth and Moon are at an instant. They compute positions from
  theory; they do not look up observations.
- **ERFA**: the International Astronomical Union's C implementation of
  the standard ephemeris formulas.
- **Barycenter (EMB)**: the center of mass two bodies orbit together.
  Earth and Moon both circle their common barycenter, and ERFA gives
  positions relative to it.
- **Vendored**: someone else's source code copied into this tree and
  built with it, with no download at build time. The ``core/erfa/``
  directory is vendored ERFA.
- **Host**: a normal PC, as opposed to the device. The simulator and
  the gate run on the host.
- **FPU**: the floating-point unit, the hardware that adds and
  multiplies fractional numbers fast. The core assumes it exists and
  assumes nothing else about the chip.
- **libm**: the standard C math library (``sinf``, ``atan2f``, …). It
  is correct, runs in software, and is too slow for the hot path.
- **Hot path**: code that runs once per pixel, 160,000 times a frame.
  Anything measurably slow there costs seconds, so the design keeps
  slow operations out of it from the start.
- **Fixed-point (Q15.15)**: a fraction written as an integer with 15
  bits below the binary point, so 1.0 is the integer 32768. Additions
  stay exact and cheap. The rotation gather
  (:doc:`rotation and the LUT <rotate-lut>`) works entirely in these.
- **Look-up table (LUT) / linear interpolation**: an array of
  precomputed answers indexed by the question. For a value between two
  entries, interpolation takes the two neighbors and slides between
  them in proportion to the distance.
- **Gray frame**: the core's output, one brightness byte (0–255) per
  pixel. Color exists nowhere inside the core.
- **Pure function / stateless**: the output depends only on the
  inputs. Two calls with the same arguments give the same bytes on any
  platform, and nothing hides in global memory. The core's only state
  is two tables built on first use.
- **Lazily built / idempotent**: built on first use rather than at
  startup. A second call to the builder does no more than the first,
  so building "now, in case" is safe.

The file layout
---------------

Four source files and three headers make up the renderer, on top of the
vendored ERFA routines. ``include/`` is what the rest of the firmware
may see, and device code includes exactly one header, ``moon.h``.
``core/`` holds the machinery behind it. The API listing below reads as
the pipeline: ``moon_geometry`` finds where everything is,
``moon_bake`` computes how bright each pixel is, ``moon_rotate`` turns a
baked square, and ``moon_gray565`` colors it. Each has its own section
further down.

::

  components/moon/
  ├── include/
  │   ├── moon.h          — the public API (the only header device code
  │   │                     includes)
  │   ├── moon_consts.h   — the generated constants (:doc:`the reference data <../science/reference-images>`): body
  │   │                     frame, DEM range, earthshine fits, tone LUT
  │   └── moon_assets.h   — the albedo/DEM embedded assets + loaders
  └── core/
      ├── moon_astro.c    — moon_geometry: ERFA ephemeris -> moon_geom_t
      ├── moon_viewport.c — moon_viewport_rot_deg: the parallactic
      │                     angle for one city + instant (the observer
      │                     view's angle; ERFA + topocentric)
      ├── moon_bake.c     — moon_bake/moon_reproject/shade map + the
      │                     relief gradient cache (the hot path)
      ├── moon_render.c   — moon_rotate (Q15.15 gather) + the gray->565
      │                     LUT (moon_render.c)
      ├── moon_fixp.c     — the 1024-entry Q15.15 cos/sin quarter table
      └── erfa/           — vendored public-domain ERFA (eraEpv00,
                            eraMoon98 + the supporting routines)

The public surface is small on purpose:

.. code-block:: c
   :caption: components/moon/include/moon.h (abridged)

   void moon_geometry(int64_t utc_epoch, moon_geom_t *g);
   float moon_viewport_rot_deg(int64_t utc_epoch, float lat_deg,
                               float lon_deg);  /* the observer-view q */
   const uint8_t *moon_albedo(void);
   moon_grel_t *moon_relief(void);                       /* builds the cache once */
   void moon_bake(const moon_geom_t *g, const uint8_t *albedo, const moon_grel_t *grel,
                  uint8_t *frame, int size, int radius, int cx, int cy,
                  int alb_w, int alb_h, int dark_zero, float dk_sup);
   void moon_bake_rows(const moon_geom_t *g, ...);       /* one row sweep */
   void moon_shade_map_build(const moon_geom_t *g, ...);/* pre-shaded map, host-side
                                                           only (shared verbatim) */
   void moon_reproject(const uint8_t *map, int map_w, int map_h,
                       const moon_geom_t *g, uint8_t *frame, int size, ...);
   void moon_rotate(const uint8_t *src, int n, uint16_t *dst, int dst_w,
                    int dst_x, int dst_y, int r, int cx, int cy,
                    int c15, int s15);
   uint16_t moon_gray565(uint8_t g);
   void moon_gray565_set_warm(int on);

``moon_bake_rows`` exists so a device bake can report progress. The
core-1 producer bakes into a PSRAM bounce buffer strip by strip, and
after each strip it records how many rows are done. The home screen's
seconds arc shows that count as a progress bar while the old frame
stays on the panel. The transient Wi-Fi screen carries no arc, so a
bake landing while it is up shows no progress bar. The finished frame
then lands as one atomic flush (:doc:`the compute progress <compute-progress>`,
:doc:`the animation pipelines <animations>`). ``moon_bake`` is the
convenience wrapper that calls the rows function ``size`` times.

The geometry step
-----------------

The geometry step finds where the Sun and Earth sit relative to the
Moon, and how the Moon is tilted, before any pixel is lit. This is real
astronomy, so the core delegates it to the vetted ERFA routines. Two
calls return the positions, and ``moon_astro.c`` (~200 lines) turns them
into camera-ready directions packed into ``moon_geom_t``. It runs once
per frame and costs a few milliseconds, mostly in the ERFA series. This
is the one step that can afford slow, exact math.

The positions come from the vendored ``eraEpv00`` and ``eraMoon98``.
These are the same low-order models the validated Python prototype
uses through PyERFA's ``builtin`` backend. The body basis uses the
calibrated pole and prime meridian from ``moon_consts.h``
(:doc:`the geometry <../science/geometry>`). On the Python side,
:ref:`the package in one picture <python-surface>` shows where
``EPHEMERIS = "builtin"`` enters the prototype and which files import
it.

.. code-block:: c
   :caption: components/moon/core/moon_astro.c (the two ephemeris calls)

   eraEpv00(d1, d2, pvh, pvb);          /* Earth + EMB barycentric */
   eraMoon98(d1, d2, mpv);              /* Moon around the EMB */
   /* S = unit(sun - moon), E = unit(earth - moon), both rotated into
    * the body frame by the pole + W(JD) Rodrigues basis; the camera
    * basis follows the celestial-north-up, east-left convention. */

``eraEpv00`` gives the position of the Earth, and of the Earth–Moon
center of mass, around the Sun. ``eraMoon98`` gives the position of the
Moon around that center. The comment sketches the rest. Both positions
become unit vectors from the Moon toward the Sun and toward the Earth.
They are rotated into the Moon's own rotating frame, using the
calibrated pole and meridian from the generated header, and then into
the camera's "north up, east left" view.

The result fills ``moon_geom_t`` (:doc:`the geometry <../science/geometry>`).
The step makes no trigonometric libm calls on the hot path; the
ephemeris itself uses ``sinf``/``cosf`` in tabled or inline form. It
allocates nothing and uses no globals. Apart from two lazily built
tables in ``moon_bake.c``, the core is stateless.

The observer viewport step
--------------------------

``moon_viewport_rot_deg``
(:csrc:`components/moon/core/moon_viewport.c`) turns the north-up
frame into the view from the active timezone's reference city. The
geometry step knows what the Moon looks like but not who is looking.
This function takes a UTC instant and the zone's reference latitude
and longitude, and returns the Moon's **parallactic angle**. The UI's
``moon_rotate`` gather turns the frame by that angle, so the disk
appears as it does to an observer standing in that city.

The step is astronomy, not rendering, and has three parts:

- the IAU-2000 Earth Rotation Angle. ``eraMoon98`` answers in ICRF, and
  a GMST reckoning would silently add ~0.34° of accumulated precession;
- a topocentric Moon direction, with the observer's geocentric vector
  subtracted on a spherical Earth;
- the ``atan2`` of the hour-angle triangle.

It runs once per publish, takes microseconds, and is stateless like the
rest of the core. Its golden test against astropy 8 (16 entries, max
\|Δ\| 0.29°) lives in :csrc:`host_sim/viewport_test.c`
(:doc:`the observer view <observer-view>`).

The lookup tables
-----------------

Two 257-entry tables in internal RAM replace the inverse tangent the
bake needs per pixel. The Xtensa FPU has no ``atan`` or ``asin``, and a
software libm call for the texture longitude and latitude at 160,000
pixels would break the frame budget. The table covers only a small
slice of the problem. The code folds every input into that slice and
folds the answer back out:

.. code-block:: c
   :caption: components/moon/core/moon_bake.c (the tabled atan2)

   static float s_atan_deg[MOON_TBL_N];  /* atan(i/256) in degrees */
   static float s_row_frac[MOON_TBL_N];  /* row fraction for rz in [-1,1] */

   static inline float atan_interp(float t) {          /* t in [0,1] */
       float f = t * 256.0f;
       int i = (int)f;
       float fr = f - (float)i;
       return s_atan_deg[i] + fr * (s_atan_deg[i + 1] - s_atan_deg[i]);
   }

   static inline float atan2_deg(float x, float y) {
       if (x == 0.0f && y == 0.0f)
           return 0.0f; /* poles: atan2(0,0) = 0 in both C and Python */
       float ax = x < 0.0f ? -x : x;
       float ay = y < 0.0f ? -y : y;
       float a;
       if (ay > ax) { /* keep the ratio in [0,1] */
           a = 90.0f - atan_interp(ax / ay);
           if (x < 0.0f)
               a += 180.0f;
           return y >= 0.0f ? a : 360.0f - a;
       }
       a = atan_interp(ay / ax);
       if (x < 0.0f)
           a += 180.0f;
       return y >= 0.0f ? a : 360.0f - a;
   }

The first test reproduces C's ``atan2(0, 0)`` behavior: the poles map
to 0, and they map to 0 on the Python side too, so both agree. The
``ay > ax`` branch is the fold. Swapping the roles of the axes turns the
ratio into ``ax/ay``, which stays in [0, 1], the table's whole domain.
``90° − atan`` then converts the swapped answer back. The ``+180°`` and
``360° − a`` adjustments fold the answer back into the quarter of the
circle the input came from.

Two details matter. Because the ratio stays in [0, 1], the table needs
only the [0, π/2] quadrant. And the result uses the **[0, 360)
convention, measured from +x toward +y**, the same convention as the
Python ``moon.astro``. A port that "simplifies" this to the C
``atan2`` range (−180, 180] gives a moon that is correct at the poles
and wrong everywhere else: the west half mirrors. This 180°-convention
bug is one of the two classic failures in this pipeline. The other is
the 180° texture offset (:doc:`the geometry <../science/geometry>`).

The worst-case table error is a fraction of one texture pixel, well
under one texture row. The gate re-checks it after any change.

The relief gradient cache
-------------------------

The relief gradient cache stores the ground's slope at every DEM cell,
so the bake never derives it. The bake needs that slope at every pixel
(:doc:`the lighting model <../science/lighting>` explains why).
Deriving it on the fly would mean re-reading the height map from slow
PSRAM several times per pixel, on every frame. Instead the device pays
once, at boot. It walks the height map, computes each cell's slope,
rounds each slope to one byte, and packs the east and north slopes into
one 16-bit word.

From then on the bake reads one prepared word per pixel. The cache
depends only on the terrain, not on the Moon's phase, so one build
serves every frame the device renders. The cell-by-cell reading of the
code is on the lighting page, next to the math it implements.

The build path is ``moon_relief()``. It is lazy and idempotent, but two
tasks calling it for the first time at once would both build. So
``moon_ui_init`` calls it eagerly on the main task, before any bake
task exists. The device builds it with ``moon_relief_build_strips``,
which reads the 2 MB int8 DEM in row strips -- the DEM never whole in
memory, because the S3's fragmented runtime heap cannot place a
whole-DEM transient beside the 4 MB packed array at a runtime body
switch -- and writes the 4 MB packed array in PSRAM. The whole-array
``moon_relief_build`` remains the host-gate path; the strip loop's
cache is bit-identical to it (the ``relief_strip_cache`` ctest):

.. code-block:: c
   :caption: components/moon/core/moon_bake.c (one interior cell)

   static inline void relief_cell(const int8_t *row_n, const int8_t *row_m,
                                  const int8_t *row_s, int c, float mps,
                                  float inv_glon, float inv_glat, uint16_t *gpack) {
       float dhlon = ((float)row_m[c + 1] - (float)row_m[c - 1]) * mps;  // east-west
       float dhlat = ((float)row_n[c]     - (float)row_s[c])     * mps;  // north-south
       int8_t qn = slope_q(dhlon * inv_glon), qt = slope_q(dhlat * inv_glat);
       gpack[c] = (uint16_t)((uint16_t)(uint8_t)qn | ((uint16_t)(uint8_t)qt << 8));
   }

Each slope is quantized to **int8 units of 0.003 rad**
(``MOON_GREL_INV``). The range ``±127 × 0.003 = 0.381 rad`` covers the
DEM's steepest two-cell slopes, so the clamp only bites on synthetic
input. The error per slope is < 0.3% of :math:`L`.

The 4-wide unroll in ``moon_relief_row`` matters for speed. A
sequential per-cell loop would leave ~12 M PSRAM byte accesses each
waiting on its own latency, and the whole build would take ~4 s on the
S3. With the unroll the loads overlap; the build measured 2.9 s on the
S3 (bench 2026-12-01).

``moon_relief_row`` processes one DEM row, reading three PSRAM rows
(north, mid, south). ``moon_relief_build`` is 1024 calls of it; the
device's ``moon_relief_build_strips`` is the same calls over flash-read
row strips, and ``relief_strip_test.c`` memcpys the two builds against
each other per target. The cache is a pure function of the DEM,
independent of phase, so the device builds it once at boot and reuses
it for every frame it bakes.

The per-pixel bake
------------------

The per-pixel bake is the 1.3-second loop. It repeats the lighting
recipe from :doc:`the lighting model <../science/lighting>` once per
pixel and is written for speed rather than for reading. Everything a
row shares is computed once per row, in the "row context". The pixel
loop keeps the minimum: a dot product, the terrain correction, the
albedo and curve reads, a rounding and a store. One branch sends night
pixels to the dark side's own model.

``bake_px`` is inlined into ``moon_bake_rows`` with a 4-pixel unroll;
:doc:`the lighting model <../science/lighting>` shows its lit-side
steps. The row context holds the ``v`` coordinate, the row fraction and
the albedo row pointer. The per-pixel work is the ``u`` math, the
displaced-normal Lambert, the albedo load and the LUT:

.. code-block:: c
   :caption: components/moon/core/moon_bake.c (the hot loop, abridged)

   float d  = rx * g->S[0] + ry * g->S[1] + rz * g->S[2];
   /* tangent dots (:doc:`the lighting model <../science/lighting>`), then the displaced-normal term: */
   float gs = glon * east_s + glat * north_s;
   float lns = (d - gs) / sqrtf(1.0f + glon * glon + glat * glat);
   int is_night = c->dark_zero ? (d < c->dk_sup + MOON_DK_MARGIN) || (lns <= 0.0f)
                               : (lns <= 0.0f);
   if (is_night) {
       /* dark_zero = 1: the computed backlit surface (:doc:`the dark side <../science/darkside>`);
        * dark_zero = 0: the earthshine gradient (:doc:`the lighting model <../science/lighting>`). */
       ...
       return;
   }
   float L = lns > 1.0f ? 1.0f : lns;
   float A = (float)c->alb[r * c->alb_w + col];
   int idx = (int)(A * L + 0.5f);
   ...
   float out = MOON_TONE_LUT[idx] + earthshine(d);
   c->row[x] = (uint8_t)(out + 0.5f);

The variables read as follows:

- ``d`` is the sun cosine for a perfect ball: how directly this point
  faces the Sun.
- ``gs`` is the terrain's correction, the local slopes folded against
  the sun direction.
- ``lns`` is the cosine after the correction. ``lns <= 0`` means the
  ground faces away from the Sun, which is the night branch.
- On the lit side, ``L`` clamps the cosine at 1.
- ``A`` fetches the pixel's albedo with a row pointer and an offset, no
  math at all.
- ``A * L`` indexes the 256-entry tone LUT, which applies the
  calibrated curve.
- ``earthshine(d)`` adds the faint glow reflected from the Earth. It is
  built from ``max(0, −d)``, so it is zero wherever the Sun is above
  the flat surface. It only lifts the pixels the flat geometry would
  leave sunless: mountain faces that the relief tilts into the light.

The night branch carries both dark-side models
(:doc:`the dark side <../science/darkside>`) and the display-only soft
terminator (:doc:`the artistic pass <../science/art-pass>`). The
fields ``c->dark_zero`` and ``c->dk_sup`` select between them. For
``dark_zero = 0`` the test reduces to ``lns <= 0``, so the gate's path
is byte-identical to the bake before the backlit model existed.

What the core does not do
-------------------------

Three exclusions make the core portable. Slow, exact arithmetic
(doubles, libm) stays in the ephemeris, where accuracy is worth its
cost, and out of the hot path. The pixel loops never allocate, so a
bake cannot stall halfway on an allocator; the caller owns the
destination buffer. And the core stops at gray bytes, with no idea what
a display is. Together these make identical bytes on every platform a
property of the code.

- **No double precision.** The ephemeris uses doubles internally,
  because the ERFA series need them. Everything downstream is single
  precision. The gate's residual
  (:doc:`the image gate <../verification/image-gate>`) bounds the error
  a single-precision terminator position can accumulate to < 1 pixel.
- **No allocation on the bake path.** The caller owns ``frame``. The
  core's only state is the two lazily built tables and the relief
  cache. The UI layer, not the core, decides when to build the cache,
  through the single entry point ``moon_relief``.
- **No color.** The core outputs 8-bit gray. The gray→RGB565 step
  (:doc:`rotation and the LUT <rotate-lut>`) is the only place display
  color enters. It is a LUT, so the core never knows the panel exists.
  That page's last-mile sketch shows who calls the LUT and from where.
  The callers are the device convert path, the TF cache's replay, the
  knob's gather and the host tools. The knob gathers at the observer
  angle, or at the identity angle when the tilt is off. The C API page widens the same census to
  the whole surface, all 23 exported entries and every caller by file
  (:ref:`the surface in one picture <c-api-surface>`).

The host/device split is safe because ``moon_bake`` is a **pure
function of (geometry, albedo, gradient, parameters)**. The same inputs
give the same bytes on every platform. The gate
(:doc:`the image gate <../verification/image-gate>`) relies on this. It
compares the C core's bytes against the Python prototype's and against
NASA's frames. Both comparisons hold because the two implementations
run the same math.

Where to go next
----------------

- :doc:`Rotation and the LUT <rotate-lut>`: the fixed-point rotation
  gather and the gray→565 LUT, the last two core pieces the device path
  needs.
- :doc:`The display pipeline <display>`: how a finished frame reaches
  the panel.
