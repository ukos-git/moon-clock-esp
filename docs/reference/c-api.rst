The C API
=========

.. brief:
   Reader: a developer building against the Moon core, on the device or the host.
   They already know: C headers, the architecture page.
   After this page they can: find every core function, its fixed-point contract and its asset seam.
   Page type: reference.

The portable core (``components/moon/core``) exposes a small C API in three headers under ``components/moon/include``:

- ``moon.h``: the geometry, the observer viewport, the bake, the rotation, the fixed-point trig and the tone LUT;
- ``moon_event.h``: the sky-event classifier (harvest, blue, super, micro, blood);
- ``moon_assets.h``: the asset backend seam, device partition or host array.

The same translation units build into the device and into the host simulator, so this one API serves both (:doc:`the architecture <../implementation/architecture>`).
:ref:`The sharing ladder <sharing-ladder-perf>` counts how many of the twelve link images compile each unit.
The Python prototype that these units port one to one has a twin sketch at :ref:`the package in one picture <python-surface>`.
Use this page as the reference when you build against the core, on the device or on the host.

The design contract
-------------------

Three properties make the core portable, and they shape the API:

- **Pure C, with no ESP or LVGL dependency.**
  The core's translation units (``moon_astro.c``, ``moon_viewport.c``, ``moon_bake.c``, ``moon_render.c``, ``moon_fixp.c`` and the vendored public-domain ERFA) compile unchanged for the device (Xtensa and RISC-V) and the host (x86).
  The math path makes no ``esp_`` call, no ``lv_`` call and no PSRAM-specific allocation.
  The caller owns the buffers; the core never allocates in the bake path (:doc:`the C core <../implementation/core-c>`).
- **float32 in, 8-bit out, Q15.15 for the rotation.**
  The API boundary states the precision.
  Geometry is float32 (the ERFA port), and the bake writes 8-bit grayscale.
  The rotation takes Q15.15 (int32) trig and writes RGB565.
  The core has two fixed-resolution approximations: the 256-entry tone LUT and the 257-entry atan/row-frac tables (:doc:`the C core <../implementation/core-c>`).
  The API names both (``moon_gray565``, and the ``moon_sin15``/``moon_cos15`` pair).
- **Row-range variants for progressive display.**
  Every function that passes pixels has a ``*_rows`` sibling: ``moon_bake_rows``, ``moon_rotate_rows``, ``moon_shade_map_rows`` and ``moon_reproject_rows``.
  With them the caller can send a finished band of rows to the display while the rest is still being computed.
  The hourly bounce and the orbit bake use the rows today, and the boot producer's final leg uses the same bounce.
  The original users, the dusk's re-projected rows and the synodic boot sweep, were removed in :commit:`51119200` (:doc:`the animation pipelines <../implementation/animations>`).

.. _c-api-surface:

The surface in one picture
--------------------------

The core exports 24 entries across three headers, and the shipped tree calls 18 of them.
The figures follow the house pattern: one black-box overview, then one detail sketch per sealed box.
The detail sketches are the contract census, the device callers in blue (``moon_ui.c``, ``knob_moon.c``) and the host tools in teal.
Six entries have no caller outside the core:

- the four internal ``*_rows`` helpers;
- ``moon_event_occ``, header-inline for the bake's hot path;
- ``moon_deinit``, defined in both backends and called by no one.

The dashed box of the dusk pair is host-only, not dead: ``bench.c`` is its only caller.

.. graphviz:: ../_graphs/api-surface.dot
   :align: center
   :alt: Five sealed boxes: THE DEVICE CALLERS and THE HOST TOOLS side by side above THE CONTRACT (three headers, 24 entries), which hangs over THE DEFINITIONS and the amber THE ASSET SEAM box, joined by blue, teal and dashed legs.
   :caption: The core's public surface as the family uses it, drawn as black boxes with no internals. Blue edges are calls a shipped frame makes, and teal edges belong to a host tool. Amber prices the day-scan guard. Dashed legs are host-only (the dusk pair's whole-frame variants live only in ``bench.c``), internal (the four ``*_rows`` helpers), or dead (``moon_deinit``). The rotation is a shipped call again: the spin's removal (:commit:`79937e37`) left it dashed until the observer-view gather brought it back into every shipped frame (:commit:`d177a8fb`). Every edge was read out of the comment-stripped source before drawing, so the "gray565" mention in ``moon_tfcache.c`` at :18 is a comment, not a call. The boxes open below; each of the three claims that follow is checkable at the cited line.

The contract box opens into the census: the three headers, their 24 entries, and where each definition lives.

.. graphviz:: ../_graphs/api-surface-headers.dot
   :align: center
   :alt: Three amber header nodes (moon.h 17 entries, moon_event.h 4, moon_assets.h 3) fanning grey right to twelve entry boxes: geometry, the bake pair, the relief builder, the tone trio, the viewport, the rotation, the dashed rows siblings, the dashed dusk pair, the event classifier, the dashed deinit, and the two backend boxes.
   :caption: ``moon.h`` has 17 entries (:60-:277): float32 in, 8-bit out, Q15.15 for the rotation, and a ``*_rows`` sibling for every function that passes pixels. ``moon_event.h`` has 4 entries. Classify is at :119; ``any``, ``signature`` and ``occ`` are static INLINE at :124/:132/:143, so "the bake hot path and the host tools share it without a link dependency" (:100-102). ``moon_assets.h`` has 3 entries (:23/:29/:32): one seam, two backends, and the bake's caller never sees which one answers. The definitions: geometry at ``moon_astro.c``:80 (the cheap ``eraEpv00`` + ``eraMoon98`` ephemeris). The bake family in ``moon_bake.c``: ``bake`` :572 delegates the full square to ``bake_rows(0,size)`` at :575; ``relief_build`` :317 calls ``relief_row`` per row at :322; ``shade_map_build`` :773 and ``reproject`` :903 wrap their rows at :776/:905; the blood occlusion uses inline ``occ`` at :450/:735. The tone trio and the rotation in ``moon_render.c``: ``gray565`` :124, ``set_warm`` :71, ``set_event`` :88, with ``set_warm(0)`` winning over ``set_event`` (:29-31); the first rotate call builds the LUT lazily at :167 and delegates to ``moon_rotate_range``. The trig pair at ``moon_fixp.c``:35/:52. The viewport at ``moon_viewport.c``:60 (ERA + ``eraMoon98`` + the topocentric subtraction). Classify at ``moon_event.c``:221. The dashed islands are the third claim below.

The device callers box shows the paths a shipped frame takes in blue; amber prices the guard.

.. graphviz:: ../_graphs/api-surface-device.dot
   :align: center
   :alt: moon_ui.c and knob_moon.c on the left, the amber classify_here guard beside the clock, fanning blue to the entry boxes: geometry, whole bake, bake_rows, the tone trio, the viewport, the rotation, classify, the amber device backend.
   :caption: The line numbers of the first claim that the bullets below do not list. ``bake_rows`` has two sites, the hourly bounce :1418 and the orbit rows :2150, both with ``dark_zero`` 1; the boot producer's final leg uses the same :1418 bounce. ``set_event`` runs four times on the clock: ``moon_bake_epoch`` :1542, the hourly producer :1662, the boot producer's neutral ``set_event(NULL)`` :2025, and the boot final re-set :2067. Every producer reads the asset seam (:1526/:1531, :1695/:1702, :2046/:2054, :2119/:2120), and the eager warmup at :2661 is the "moon assets unavailable" guard. The knob file has the same shape, compressed: its event trio runs ``any`` :120 and ``signature`` :85/:95 alongside classify :82/:94 and ``set_event`` :83, its seam reads are :55/:56, and its row bakes use ``dark_zero`` 1 like the clock's. Only the clock calls ``moon_rotate`` (the observer gather, :1382, at the q from ``moon_viewport_rot_deg`` :1362); the knob keeps its fixed north-up viewport. Neither device file calls ``moon_gray565_set_warm``: warm is the shipped default, and the knob's identity gather holds by construction.

The host tools box shows teal edges.
The gate and the bench link exactly the core source list, and the sharing ladder checks that the sets are equal.

.. graphviz:: ../_graphs/api-surface-host.dot
   :align: center
   :alt: Four host boxes (main.c, bench.c, uisim/stubs.c, the dashed never-linked probes) fanning teal to the entry boxes: geometry, bake, the rotation, the viewport, the tone trio, classify, the dashed dusk pair, the amber host backend.
   :caption: ``main.c`` drives the gate's posture: ``bake`` :228 with ``dark_zero`` 0 and ``dk_sup`` 0.0, ``set_warm(0)`` :292 (the ``--neutral`` stance), classify :221, seam :181/:182. ``bench.c`` runs the A/B timing (``set_warm(0)`` :68, ``bake`` :111, ``rotate`` :119) and is the only caller of the dusk pair (:125/:129). ``uisim/stubs.c`` is the sim's whole home moon: geometry :473, then bake :474 with the seam inline. It then mirrors the observer gather from the device leg (``moon_viewport_rot_deg`` :482 behind ``clock_tz_observer``, ``moon_rotate`` :486, else the plain LUT ``gray565`` :491), and boot applies the stored zone first (:470). The file header says it "bakes the REAL current-phase moon … ``dark_zero`` = 1 like the device static/wake frame". The third probe, ``viewport_test.c``, drives only ``moon_viewport_rot_deg`` (:110) against its astropy golden table.

The picture makes three claims, each checkable at the cited line.

**The device owns the bake and the rotation.**
The rotation is back on the device since :commit:`d177a8fb`.
``moon_ui.c`` drives the geometry at six sites:

- :1522, ``moon_bake_epoch`` (the boot, inline and re-bake leg);
- :1694, the hourly producer;
- :2053, the boot producer's now-bake;
- :2133, the orbit;
- :1876 and :1891, the new-moon scan.

It runs the whole bake at one site, :1550 in ``moon_bake_epoch``; the boot producer's final leg uses the row bounce instead.
It runs ``moon_bake_rows`` at two sites, the hourly bounce :1418 and the orbit rows :2150.

The tone dictionary has two sites.
The single ``s_rgb`` build leg is ``moon_fill_rgb_from_frame`` (:1376), and it has five callers:

- the canonical ``moon_convert_to_rgb`` :1464;
- the hourly publish :1735;
- the boot publish (``boot_publish``, for the old frame and the final now-frame) :1955;
- the orbit publish :2172;
- the tz re-gather :2797.

Inside, it uses either the exact LUT (:1386) or the observer gather (``moon_rotate`` :1382 at the ``moon_viewport_rot_deg`` q, :1362).

The knob file has the same shape, compressed: geometry at :119, ``bake_rows`` row by row at :129/:146 and ``gray565`` per row at :134/:158.
It has no rotation and no viewport, because it stays north-up.
No device calls ``moon_gray565_set_warm``.
Warm is the shipped default, and the knob's identity gather holds "by construction, not hope" (``knob_moon.c``:9-13).

**Classify never runs on the LVGL task.**
``moon_event_classify`` has two device callers: ``knob_moon.c`` :82/:94 and, on the clock, the static wrapper ``moon_event_classify_here`` (:1261).
On a core-1 pipeline task the wrapper runs the scan in place (:1264).
Elsewhere, a cold day's 60-day peak scan goes to the core-1 worker: the notify rings at :1271, the worker blocks at :1245, and the day tick is at :2914.
When the day is warm, the wrapper takes the cached path inline (:1275).
:doc:`The animation pipelines <../implementation/animations>` tell the story of the freeze this guard prevents ("Who pays for the day scan").

**Six entries are exported for a caller that no longer exists, or never did.**
The four row siblings without a caller have zero external callers:

- ``moon_shade_map_rows``, wrapped by ``shade_map_build`` at :776;
- ``moon_reproject_rows``, wrapped by ``reproject`` at :905;
- ``moon_relief_row``, wrapped by ``relief_build`` at :322;
- ``moon_rotate_rows``, which delegates to the shared ``moon_rotate_range`` at :176.

``moon_event_occ`` is header-inline, and the bake's core is its only caller (``moon_bake.c``:450/:735).
``moon_deinit`` is defined twice and called nowhere: ``moon_esp_assets.c``:138 and ``moon_host_assets.c``:44 ("the cache lives for the simulator's process").
``moon_shade_map_build`` and ``moon_reproject`` are not dead; they are the host-only dusk pair that ``bench.c``:125/:129 exercises.
All six stay exported because the host tools' build census links the exact core list.
:doc:`The sharing ladder <../verification/performance>` prices every file here by how many of the twelve link images compile it.

The throwaway probes hang dashed off the sketch too: ``dark_test.c``, ``newmoon_test.c`` and the tz wave's ``viewport_test.c`` ("Throwaway ... Not part of the gate").
They are tracked in git, with hand-typed ``cc`` lines in their headers, and nothing links them; ``host_sim/CMakeLists.txt`` builds exactly ``moon_sim`` and ``moon_bench``.
A fourth probe, ``phase_dummy_test.c``, tested the B/W dummy disc and left the tree with it on 2026-11-28.

For the bake's per-pixel model, see :doc:`the core flow sketch <../implementation/core-c>`.
For the gray→RGB565 dictionary and the rotation's last step, see :doc:`rotate-lut <../implementation/rotate-lut>`.
For the dark-side branch, see :doc:`darkside <../science/darkside>`.

The geometry
------------

.. code-block:: c
   :caption: moon.h · the geometry

   typedef struct {
       float S[3];         /* Moon->Sun, unit, body frame (pole = +z) */
       float E[3];        /* Moon->geocenter, unit (the visible pole) */
       float right[3];    /* image +x (east left), body frame         */
       float up[3];       /* image +y (celestial north up)            */
       float subsolar_lon; float subsolar_lat;   /* deg (gate/debug) */
       float subearth_lon; float subearth_lat;
       float posangle;    /* deg, east of celestial north */
       float phase_angle_deg;
       float illum;       /* (1 + cos i) / 2 */
       float distance_km;
       float shadow_dir[3];   /* eclipse shadow axis, body frame: the
                               * geocentric ANTI-solar unit direction
                               * (the umbra cone's axis) — moon_event.h */
       float shadow_off[3];   /* the closest point of that axis to the
                               * Moon's center (perp. to shadow_dir), m */
       float off_ax;          /* the point's axial coordinate, meters
                               * from the EARTH (see moon_event.h) */
   } moon_geom_t;

   /* UTC epoch seconds -> body-frame geometry. Cheap ephemeris
    * (eraEpv00 + eraMoon98), validated against NASA SVS 5415:
    * max 0.43 deg subsolar / 0.51 deg subearth / 0.44 deg posangle
    * over the 32-frame gate set. */
   void moon_geometry(int64_t utc_epoch, moon_geom_t *g);

The body-frame vectors (``S``, ``E``, ``right``, ``up``) are the same basis that the Python prototype's ``Geometry`` carries (:doc:`the Python API <python-api>`).
That makes the gate's comparison of C and Python like for like.
The ``subsolar_*``, ``subearth_*`` and ``posangle`` fields are for the gate and debugging only; the bake works from the vectors and does not read them.
The three ``shadow_*`` fields locate the Earth's shadow in the body frame.
The classifier in ``moon_event.c`` turns them into the per-pixel umbra and penumbra occlusion of a blood moon (see the sky events below).

The bake
--------

.. code-block:: c
   :caption: moon.h · the bake (abridged; the full comment is the contract)

   typedef struct {
       const uint16_t *pack;  /* packed glon (low) / glat (high) slope cells */
   } moon_grel_t;

   void moon_bake(const moon_geom_t *g, const uint8_t *albedo,
                  const moon_grel_t *grel, uint8_t *frame, int size,
                  float radius, float cx, float cy, int alb_w, int alb_h,
                  int dark_zero, float dk_sup,
                  const moon_bake_ev_t *bev);

   void moon_bake_rows(..., int y0, int y1, ..., const moon_bake_ev_t *bev);
                                          /* the row-band variant */

The device always passes these parameters, and two of them carry the display decisions:

``grel``
   The one-time relief gradient cache, the output of ``moon_relief_build``.
   ``NULL`` gives relief-free Lambert, the A/B case (:doc:`the lighting model <../science/lighting>`).
   The cache is the performance win: 2 PSRAM loads per pixel instead of 6 (:doc:`the C core <../implementation/core-c>`).

``alb_w`` / ``alb_h``
   The albedo's dimensions.
   Every device bake passes ``MOON_ALB_W``/``MOON_ALB_H`` for the full texture (864×432 on the S3 and the knob).
   A caller may also pass a smaller albedo.

``dark_zero``
   The display decision (:doc:`the dark side <../science/darkside>`).
   ``0`` selects the phase-independent earthshine gradient, the validated model on the gate's path.
   ``1`` selects the computed backlit night side: albedo and relief lit from the anti-solar direction at a faint level.
   That follows the decision that "the unilluminated side is fully calculated".
   ``dark_zero = 0`` is byte-identical to a plain earthshine bake for every pixel, which the gate proves.

``dk_sup``
   The dark-side bound for the dusk.
   The dusk was removed in :commit:`f7740500`, but the portable core keeps the parameter because it is shared verbatim with the host tools.
   Every device bake passes ``0.0f``.
   With ``dark_zero`` set, a non-zero bound writes the dark side for ``d < dk_sup`` instead of ``d < 0``.
   That removes the geometrically lit rim sliver that would otherwise linger on the dark sleep screen as a bright arc (the "white ray", :doc:`the dark side <../science/darkside>`).
   The sliver is lit by the Sun, so the backlit color clips to pure black there.
   The result equals a flat-floor kill, computed instead of overlaid.

``bev``
   The pre-calculated sky event (``moon_event.h``, below; ``NULL`` means none).
   When ``bev->blood`` is set, the lit Lambert is multiplied per pixel by ``1 − 0.85 × the pixel's umbra occlusion`` (``MOON_EV_BLOOD_K``) before the tone LUT.
   So the eclipse "bite" lands in the right place on the disk, and a total eclipse still shows a faint copper disk, not a black hole.
   ``NULL`` or an all-false event gives a bake byte-identical to one without events, which is the gate's posture.

The per-pixel model in ``moon_bake.c`` runs these steps:

1. The base-sphere direction ``r = u*right + v*up + w*E``, from the bake's pass over the 257-entry atan/row-frac table.
2. The equirect albedo sample (``MOON_TEX_LON_OFFSET = 180°``, :doc:`the geometry <../science/geometry>`).
3. The displaced-normal Lambert ``L = clip(lns, 0, 1)`` from the cached gradient, with ``lns = (d − G·S)/sqrt(1 + |G|²)`` unclipped.
4. The phase-independent earthshine (``dark_zero = 0``) or the backlit computed surface (``dark_zero = 1``).
5. The 256-entry tone LUT.

The constant-projection pair (the dusk, host-only since :commit:`f7740500`)
---------------------------------------------------------------------------

.. code-block:: c
   :caption: moon.h · the dusk's map + re-project (abridged)

   void moon_shade_map_build(const moon_geom_t *g, const uint8_t *albedo,
                             const moon_grel_t *grel, uint8_t *map,
                             uint8_t *map_dark, int map_w, int map_h,
                             int dark_zero, float dk_sup,
                             const moon_bake_ev_t *bev);
   void moon_shade_map_rows(..., int y0, int y1, ...);

   void moon_reproject(const uint8_t *map, int map_w, int map_h,
                       const moon_geom_t *g, uint8_t *frame, int size,
                       float radius, float cx, float cy);
   void moon_reproject_rows(const uint8_t *map, const uint8_t *map_dark,
                            int map_w, int map_h, const moon_geom_t *g,
                            uint8_t *frame, int size, float radius,
                            float cx, float cy, int y0, int y1,
                            float lit_w);

The pair made the dusk cheap (:doc:`the dark side <../science/darkside>` and :doc:`the animation pipelines <../implementation/animations>`).
``moon_shade_map_build`` builds the pre-shaded body-frame equirect map once per epoch.
The color depends on the body direction and the epoch's fixed body-frame Sun; the camera basis never enters it.
``moon_reproject`` renders the map through a folded camera basis, the orbit, in-plane and pole rotations applied to ``g``.
It is a pure gather and recomputes no lighting.
A fixed surface point keeps its color across the pole spin; only the projection rotates.

The dark side of the re-projection is correct by construction.
The map carries the whole color, including the backlit night side.
The ``dk_sup`` margin erosion is applied to the map at build time, so a dark pixel can never sample a lit cell, and the re-projection needs no ``dk_sup`` early return.

The companion ``map_dark`` is the lit-fade variant.
Each pixel lerps ``lit * lit_w + dark * (1 − lit_w)`` of the two nearest-neighbor samples.
The companion is identical to the lit map in the backlit cells, so the lerp moves exactly the lit cells, and the "earth ray" rim arc eases to black over a spin.
The plain gather uses ``map_dark = NULL`` and ignores ``lit_w``; it is exact, with no rounding.

The relief cache
----------------

.. code-block:: c
   :caption: moon.h · the gradient cache

   /* Build the relief gradient cache: the DEM's 4-neighbor
    * central-difference slopes, quantized to int8, packed into ONE
    * MOON_DEM_W x MOON_DEM_H uint16 array (glon = longitude/east in
    * the low byte, glat = latitude/north in the high byte). Phase-
    * independent: build once at boot, bake forever. */
   void moon_relief_build(const int8_t *dem, int dem_w, int dem_h,
                          uint16_t *pack);
   void moon_relief_row(const int8_t *row_n, const int8_t *row_m,
                        const int8_t *row_s, int dem_w, int dem_h,
                        int r, uint16_t *gpack);

``moon_relief_build`` is the one-time boot cost that makes every later bake cheap (~1.3 s on the S3, :doc:`performance <../verification/performance>`).
Its quantization (``int8`` slope, the ``MOON_DEM_STEPS = 254`` DEM range) is the floor between prototype and device that the gate measures (:doc:`the image gate <../verification/image-gate>`).

The rotation (the spin-era gather)
----------------------------------

.. code-block:: c
   :caption: moon.h · the Q15.15 in-plane rotation

   void moon_rotate(const uint8_t *frame, int frame_size,
                    uint16_t *out, int size, int cx, int cy,
                    int f_cx, int f_cy, int32_t cos15, int32_t sin15);
   void moon_rotate_rows(..., int y0, int y1);

   int32_t moon_sin15(float rad);   /* Q15.15, 1025-entry quarter table */
   int32_t moon_cos15(float rad);

The rotation costs what it cost in the spin era, and that is still the host tools' cost (:doc:`rotation and the LUT <../implementation/rotate-lut>`).
It uses the quarter-symmetric Q15.15 table (``moon_fixp.c``), a nearest-neighbor gather (1 PSRAM read per pixel), and the ``moon_gray565`` LUT fused into ``moon_rotate``, with no separate gray->565 pass.
``cx/cy`` are the output centre and ``f_cx/f_cy`` the frame centre.
The spin integrated theta over time and converted it through the sin/cos pair; ``host_sim`` uses the same shape.

The observer viewport (the parallactic tilt)
--------------------------------------------

.. code-block:: c
   :caption: moon.h · the timezone's disk tilt

   float moon_viewport_rot_deg(int64_t utc_epoch,
                               float lat_deg, float lon_deg);

``moon_viewport_rot_deg`` returns the Moon's parallactic angle in degrees (−180..180, east of north) at the UTC instant, for an observer at (lat, lon).
It is pure C and uses the same vendored ``eraMoon98`` as the geometry.
The UI's ``moon_rotate`` gather turns the north-up baked frame by this angle, so the disk looks the way that city sees it.

The sidereal reference is the IAU-2000 Earth Rotation Angle.
``eraMoon98`` answers in ICRF, so GMST would silently add ~0.34° of precession.
The Moon direction is topocentric: the observer's geocentric vector is subtracted (spherical Earth, R = 6371 km), so the lunar parallax is included.
``host_sim/viewport_test.c`` golden-tests the function against astropy 8 (16/16, max \|Δ\| 0.29°).

The core does not decide the image's rotation direction; the UI owns that sign.
The bake stays north-up and the TF hour cache stays zone-agnostic, so the gather is the only tilt path (:doc:`the observer view <../implementation/observer-view>`).

The tone LUT
------------

.. code-block:: c
   :caption: moon.h · the display tone

   /* Gray 0..255 -> RGB565 (round-to-nearest 256-entry LUT;
    * 1 lookup/px). Warm by default (R x1.038 / B x0.933, calibrated
    * to the NASA lit-region balance). */
   uint16_t moon_gray565(uint8_t g);
   void moon_gray565_set_warm(int on);  /* off = neutral (the gate) */
   void moon_gray565_set_event(const moon_event_t *ev);
   /* the sky-event tint; the LUT is the COMPOSITE of every flag set
    * (harvest + super, ...), so one call per day covers the instant.
    * The neutral gate LUT is never tinted — set_warm(0) wins. */

The warm/neutral switch keeps the art pass separate from the physics (:doc:`the artistic pass <../science/art-pass>`).
The gate runs the simulator with the neutral LUT (``--neutral``), so its metrics validate the physics, and the device's default is the warm tint.
``moon_gray565_set_warm(0)`` is the one-line switch that configures a build for the gate.

.. _sky-events-capi:

The sky events (moon_event.h)
-----------------------------

.. code-block:: c
   :caption: moon_event.h · the classifier (abridged; the full comment is the rule set)

   typedef struct {
       bool blood;        /* lunar eclipse: Moon center inside the
                             Earth's shadow cone at the epoch */
       bool harvest;      /* full moon whose civil date falls in
                             Sep 22 .. Oct 23 (the closest full moon
                             to the autumn equinox — civil rule) */
       bool blue;         /* 2nd full moon of its civil month (the
                             PREVIOUS full moon shares the month —
                             exact, a month holds at most two) */
       bool super_moon;   /* full moon, geocentric < 357,500 km */
       bool micro_moon;   /* full moon, geocentric > 405,500 km */
       float shadow_dir[3], shadow_off[3], off_ax;
                          /* umbra axis (body frame, meters) — the
                             moon_geom_t fields; valid when blood */
   } moon_event_t;
   typedef moon_event_t moon_bake_ev_t;  /* the bake's 14th argument */

   void  moon_event_classify(int64_t utc_epoch, moon_event_t *ev);
   bool  moon_event_any(const moon_event_t *ev);        /* any flag set */
   int   moon_event_signature(const moon_event_t *ev);  /* 5-bit OR */
   float moon_event_occ(const moon_event_t *ev, const float d[3]);
                                                        /* 0..1 occlusion */

A 60-year census pins the rules: all 742 full moons of 2000..2060, with a geocentric envelope of 356,431 .. 406,528 km.
The super and micro bounds sit ~1,000 km inside the extremes and fire 60 and 61 times (about once a year each).
The naive perigee and apogee values would fire at most once in 60 years.

"Full moon" is a moment test: \|epoch − F\| ≤ 18 h around the exact opposition F, the argmax of S·E.
A literal dot test S·E > 0.999 misses every full moon whose ecliptic latitude exceeds 2.56°, roughly half of them.
The classification is cheap: a handful of ephemeris evaluations, plus the 60-day S·E peak search cached per calendar day.

The header also carries the shadow constants: ``MOON_EV_EARTH_R_M`` 6,371 km, ``MOON_EV_SUN_R_M`` 695,700 km, ``MOON_EV_AU_M``, ``MOON_EV_UMBRA_TIP_M``, ``MOON_EV_PENUMBRA_SLOPE`` and ``MOON_EV_BLOOD_K`` 0.85.
At the mean lunar distance they give the eclipse figures every almanac prints: umbra ~4,580 km, penumbra ~8,175 km.
``moon_event_occ`` is header-inline, so the bake hot path and the host tools share it without a link dependency.
It returns 1 fully inside the umbra, 0 outside the penumbra, and a linear ramp between the cone edges: the partial-eclipse "bite".

The device's day tick compares ``moon_event_signature`` with the last baked signature, so an event can start or end in the middle of a day.
A lunar eclipse happens at its hour, not at the UTC midnight that the date-change tick sees.
``moon_gray565_set_event`` carries the LUT tint.
The total eclipse of 2025-03-14 is the frozen test date (:doc:`the image gate <../verification/image-gate>`).

The asset seam (moon_assets.h)
------------------------------

.. code-block:: c
   :caption: moon_assets.h · one seam, two backends

   const uint8_t *moon_albedo(void);     /* MOON_ALB_W x MOON_ALB_H
                                            equirect u8, row 0 = north,
                                            col 0 = longitude 0 */
   const moon_grel_t *moon_relief(void); /* the relief gradient cache;
                                            NULL = partition missing /
                                            too small, or PSRAM alloc
                                            failed */
   void moon_deinit(void);               /* device: release; host: no-op */

The bake's caller never sees the backends.
The device reads the whole int8 DEM from the ``moon_assets`` partition in one ``esp_partition_read`` into a transient PSRAM buffer, builds the cache and frees the buffer.
The DEM is never kept resident, so the steady-state relief memory is the one 4 MB uint16 array.
That is why the cache fits the 8 MB pool alongside the albedo, ``s_frame``, ``s_rgb`` and LVGL (:doc:`the display pipeline <../implementation/display>`).
The host links the generated C arrays instead (``moon_assets_gen.c``, :doc:`the Python API <python-api>`).

The constants header
--------------------

``moon_consts.h`` is generated by ``python -m moon.assets`` (:doc:`the Python API <python-api>`); do not edit it:

.. code-block:: c
   :caption: moon_consts.h (abridged)

   // GENERATED by `python -m moon.assets` from moon/constants.py
   #define MOON_POLE_RA_ICRF   269.839977   /* calibrated IAU_Moon */
   #define MOON_POLE_DEC_ICRF  68.110423
   #define MOON_PRIME_MER_W0   40.017251
   #define MOON_PRIME_MER_RATE 13.17617251
   #define MOON_J2000_JD       2451545.0
   #define MOON_TEX_LON_OFFSET 180.0        /* the LROC albedo offset */
   #define MOON_ALB_W 864   #define MOON_ALB_H 432
   #define MOON_DEM_W 2048  #define MOON_DEM_H 1024
   #define MOON_DEM_STEPS 254
   #define MOON_ES_A 30.455 #define MOON_ES_B -11.733 #define MOON_ES_C -2.615
   static const unsigned char MOON_TONE_LUT[256] = { ... };

The calibration constants (pole and prime meridian) are the output of ``moon.calibrate`` (:doc:`the Python API <python-api>`).
The body frame is fitted against NASA SVS 5415, not taken from the IAU 2015 default.
The ``MOON_TONE_LUT`` is the calibrated fit (:doc:`the lighting model <../science/lighting>`).
A change to any of these is a device change.
Regenerate the header, re-bake the assets, re-flash, and re-run the gate (the standing rule in CLAUDE.md).

Building against the core (host)
--------------------------------

The host build links exactly the device's translation units; the ``moon_bench`` build is the canonical example:

.. code-block:: bash
   :caption: host_sim/CMakeLists.txt (the core as a source list)

   set(MOON_CORE_SRCS
       ../components/moon/core/moon_astro.c
       ../components/moon/core/moon_bake.c
       ../components/moon/core/moon_render.c
       ../components/moon/core/moon_fixp.c
       # + the vendored ERFA translation units
   )
   add_executable(moon_sim main.c ${MOON_CORE_SRCS})
   add_executable(moon_bench bench.c ${MOON_CORE_SRCS})
   target_link_libraries(moon_sim m)
   target_link_libraries(moon_bench m)

A minimal host caller, in the bench's shape:

.. code-block:: c
   :caption: A one-frame bake on the host (abridged)

   moon_geom_t g;
   moon_geometry(strtoll(utc, NULL, 10), &g);

   uint16_t *grel = malloc(MOON_DEM_W * MOON_DEM_H * sizeof(uint16_t));
   moon_relief_build(dem, MOON_DEM_W, MOON_DEM_H, grel);  /* once */

   uint8_t *frame = malloc(size * size);
   moon_bake(&g, albedo, (moon_grel_t){ .pack = grel }, frame, size,
             radius, cx, cy, MOON_ALB_W, MOON_ALB_H,
             /* dark_zero */ 1, /* dk_sup */ 0.0f, /* bev */ NULL);

   uint16_t *rgb = malloc(size * size * sizeof(uint16_t));
   moon_rotate(frame, size, rgb, size, cx, cy, cx, cy,
               moon_cos15(theta), moon_sin15(theta));      /* the spin-era gather;
                                                            * host tools today */
   /* rgb is RGB565 (the device bswaps on the S3; the P4 is identity —
    * the display pipeline's byte-order seam). */

What the API leaves out
-----------------------

The omissions are part of the design:

- **No allocation in the bake path.**
  The caller owns every buffer, and the device's split between PSRAM and internal RAM is the caller's concern (:doc:`the display pipeline <../implementation/display>`).
  The core's only allocation is the caller's ``moon_relief_build`` output, the one-time cache.
- **No color, no gamma, no display.**
  The bake writes 8-bit luminance.
  The ``moon_gray565`` LUT is the one color step, and it is a lookup, not a per-pixel computation.
  The warm/neutral switch is the only display setting in the core.
- **No ephemeris upgrade path.**
  The core is pinned to eraEpv00 + eraMoon98, the validated models.
  A higher-order ephemeris would move the gate's NASA residual and need a re-validation; that is a project decision, not an API option.
- **No row-band bake of a rotating frame.**
  The ``*_rows`` variants sweep the result out progressively.
  The spin's per-frame gather was whole-frame, on the 8 ms budget (:doc:`performance <../verification/performance>`).

The device wraps the API in the display pipeline (``moon_panel_draw_bitmap`` and the atomic-frame invariant, :doc:`the architecture <../implementation/architecture>`).
The core never sees the panel.
That separation lets the gate run the device's math on the host and call it verified: the math and the display are different layers, and only the math is portable.

Where to go next
----------------

- :doc:`The build system <build-system>`: the build layer that keeps the core building everywhere, with three boards from one tree. The knob is an esp32s3 target of the same project and compiles the same shared components.
- :doc:`The C core <../implementation/core-c>`: what the bake does per pixel.
- :doc:`The Python API <python-api>`: the prototype these units port.
