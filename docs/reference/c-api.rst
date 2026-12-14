The C API
=========

.. brief:
   Reader: a developer building against the Moon core, on the device or the host.
   They already know: C headers, the architecture page.
   After this page they can: find every core function, its fixed-point contract and its asset seam.
   Page type: reference.

The portable core (``components/moon/core``) exposes a small C API in three headers under ``components/moon/include``:

- ``moon.h``: the geometry, the observer viewport, the bake, the rotation, the fixed-point trig and the tone LUT;
- ``moon_event.h``: the sky-event classifier (harvest, blue, super, micro, blood) and the new-moon search;
- ``moon_assets.h``: the asset backend seam, device partition or host array.

The same translation units build into the device and into the host simulator.
So this one API serves both (:doc:`the architecture <../implementation/architecture>`).
:ref:`The sharing ladder <sharing-ladder-perf>` counts how many of the twelve link images compile each unit.
The Python prototype that these units port one to one has a twin sketch at :ref:`the package in one picture <python-surface>`.
Use :doc:`api-core` as the rendered reference: the signatures and the full doc comments, from the Doxygen XML.
This page is the design contract around them.

The design contract
-------------------

Three properties make the core portable, and they shape the API:

- **Pure C, with no ESP or LVGL dependency.**
  The core's translation units compile unchanged for the device (Xtensa and RISC-V) and the host (x86).
  They are ``moon_astro.c``, ``moon_viewport.c``, ``moon_bake.c``, ``moon_render.c``, ``moon_fixp.c``, ``moon_event.c`` and the vendored public-domain ERFA.
  The math path makes no ``esp_`` call, no ``lv_`` call and no PSRAM-specific allocation.
  The caller owns the buffers, and the core never allocates in the bake path (:doc:`the C core <../implementation/core-c>`).
- **float32 in, 8-bit out, Q15.15 for the rotation.**
  The API boundary states the precision.
  Geometry is float32 (the ERFA port), and the bake writes 8-bit grayscale.
  The rotation takes Q15.15 (int32) trig and writes RGB565.
  The core has two fixed-resolution approximations: the 256-entry tone LUT and the 257-entry atan/row-frac tables (:doc:`the C core <../implementation/core-c>`).
  The API names the tone LUT (``moon_gray565``) and the fixed-point trig pair (``moon_sin15``/``moon_cos15``).
- **Row-range variants for progressive display.**
  Every function that passes pixels has a ``*_rows`` sibling: ``moon_bake_rows``, ``moon_rotate_rows``, ``moon_shade_map_rows`` and ``moon_reproject_rows``.
  With them the caller can send a finished band of rows to the display while the rest is still computing.
  The hourly bounce and the orbit bake use the rows, and the boot producer's final leg uses the same bounce.
  The knob bakes row by row and gathers its observer tilt in 8-row bands with ``moon_rotate_rows``.

.. _c-api-surface:

The surface in one picture
--------------------------

The core exports 25 entries across three headers, and the shipped tree calls 20 of them.
Five entries have no caller outside the core:

- the three internal ``*_rows`` helpers (``moon_shade_map_rows``, ``moon_reproject_rows``, ``moon_relief_row``);
- ``moon_event_occ``, header-inline for the bake's hot path;
- ``moon_deinit``, defined in both backends and called by no one.

The dusk pair (``moon_shade_map_build``, ``moon_reproject``) is host-only, not dead.
``bench.c`` is its only caller.

The figures follow the house pattern: one black-box overview, then one detail sketch per sealed box.
Every edge was read out of the comment-stripped source before drawing.
So the "gray565" mention in ``moon_tfcache.c`` is a comment, not a call.
The overview below shows who calls the contract and what stands behind it.

.. figure:: ../_graphs/api-surface.svg
   :align: center
   :alt: Five sealed boxes: the device callers and the host tools above the contract (three headers, 25 entries), which hangs over the definitions and the asset seam.

   Black boxes with no internals. Blue edges are calls a shipped frame makes, teal edges belong to a host tool, and the dashed amber edge is the asset seam behind the definitions. The device callers are ``moon_ui.c`` and ``knob_ui.c``. The host tools are ``main.c`` (the gate), ``bench.c`` and ``uisim/stubs.c``, plus three probes that nothing links. The definitions are pure C, with no ``esp_`` or ``lv_`` call in the math path.

The contract box opens into the census: the three headers, their 25 entries, and where each definition lives.

- ``moon.h`` has 17 entries.
  It takes float32 in, writes 8-bit out and uses Q15.15 for the rotation.
  Every function that passes pixels has a ``*_rows`` sibling.
- ``moon_event.h`` has 5 entries: classify, the new-moon search ``moon_new_moon_before``, and the static-inline ``any``, ``signature`` and ``occ``.
  The inline trio lives in the header so "the bake hot path and the host tools share it without a link dependency".
- ``moon_assets.h`` has 3 entries: one seam with two backends.
  The bake's caller never sees which backend answers.

The definitions sit in five files.
Geometry is in ``moon_astro.c`` (the cheap ``eraEpv00`` + ``eraMoon98`` ephemeris).
The bake family is in ``moon_bake.c``:

- ``bake`` delegates the full square to ``bake_rows(0,size)``;
- ``relief_build`` calls ``relief_row`` per row;
- ``shade_map_build`` and ``reproject`` wrap their rows;
- the blood occlusion uses inline ``occ``.

The tone trio and the rotation are in ``moon_render.c``.
The trio is ``gray565``, ``set_warm`` and ``set_event``, and ``set_warm(0)`` wins over ``set_event``.
The first rotate call builds the LUT lazily and delegates to ``moon_rotate_range``.
The trig pair is in ``moon_fixp.c``.
The viewport is in ``moon_viewport.c`` (ERA + ``eraMoon98`` + the topocentric subtraction).
Classify and the new-moon search are in ``moon_event.c``.

.. figure:: ../_graphs/api-surface-headers.svg
   :align: center
   :alt: Three header nodes (moon.h 17 entries, moon_event.h 5, moon_assets.h 3) fanning out to their entry boxes: geometry, the bake pair, relief, the tone trio, the viewport, the rotation, the row siblings, the dusk pair, classify, the new-moon search, deinit and the two backends.

   Each header on the left fans out to the entries it declares. A solid edge is an entry with a caller outside the core; a dashed edge is an entry with none, or a host-only one.

The device callers box shows the paths a shipped frame takes, in blue; amber marks the day-scan guard.
``bake_rows`` has two clock sites, the hourly bounce and the orbit rows, both with ``dark_zero`` 1.
The boot producer's final leg uses the same hourly bounce.
``set_event`` runs at four clock sites:

- ``moon_bake_epoch``;
- the hourly producer;
- the boot producer's neutral ``set_event(NULL)``;
- the boot producer's final re-set.

Every producer reads the asset seam, and the eager warmup in ``moon_ui_init`` is the "moon assets unavailable" guard.
The knob file has the same shape, compressed.
Its event trio runs ``any`` and ``signature`` alongside classify and ``set_event``, and its row bakes use ``dark_zero`` 1 like the clock's.

Both device files call the observer gather at the q from ``moon_viewport_rot_deg``.
The clock calls ``moon_rotate`` in its ``s_rgb`` fill leg.
The knob runs ``moon_rotate_rows`` per 8-row band as the bake's own gather leg.
It runs ``moon_rotate`` in its tz re-gather (``moon_regather`` in ``knob_ui.c``).
The knob's angle comes from ``knob_observer_theta`` in ``knob_ui.c``; the identity angle is the fixed north-up view.

.. figure:: ../_graphs/api-surface-device.svg
   :align: center
   :alt: moon_ui.c and knob_ui.c on the left, with the classify_here guard beside the clock, fanning out to geometry, the whole bake, bake_rows, the tone trio, the viewport, the rotation, classify and the device backend.

   The two device files are on the left. A blue edge is a call from shipped firmware, and each entry box carries its site count; the amber path is the clock's classify guard.

The host tools box shows teal edges.
The gate and the bench link exactly the core source list, and the sharing ladder checks that the sets are equal.

- ``main.c`` drives the gate's posture: ``bake`` with ``dark_zero`` 0 and ``dk_sup`` 0.0, and ``set_warm(0)`` (the ``--neutral`` stance).
  It also calls classify and reads the seam.
- ``bench.c`` runs the A/B timing (``set_warm(0)``, ``bake``, ``rotate``) and is the only caller of the dusk pair.
- ``uisim/stubs.c`` is the sim's whole home moon: geometry, then bake with the seam inline.
  It mirrors the observer gather from the device leg: ``moon_viewport_rot_deg`` behind ``clock_tz_observer``, then ``moon_rotate``, else the plain LUT ``gray565``.
  Boot applies the stored zone first.
  The file header says it "bakes the REAL current-phase moon … ``dark_zero`` = 1 like the device static/wake frame".
- The probe ``viewport_test.c`` drives only ``moon_viewport_rot_deg`` against its astropy golden table.

.. figure:: ../_graphs/api-surface-host.svg
   :align: center
   :alt: Four host boxes (main.c, bench.c, uisim/stubs.c and the never-linked probes) fanning out to geometry, bake, the rotation, the viewport, the tone trio, classify, the dusk pair and the host backend.

   The host files are on the left. A teal edge is a call from a built host tool; a dashed edge is the bench-only dusk pair or a probe that nothing links.

The picture makes three claims, each naming the code it is about.

**The device owns the bake and the rotation.**
``moon_ui.c`` drives the geometry at four sites:

- ``moon_bake_epoch`` (the boot, inline and re-bake leg);
- ``moon_hourly_task`` (the hourly producer);
- ``moon_boot_bake_task`` (the boot producer's now-bake);
- and ``moon_orbit_task`` (the orbit).

The new-moon search is the core's ``moon_new_moon_before``.
``moon_ui.c``'s ``new_moon_epoch`` and the knob's ``moon_new_moon_epoch`` (``knob_ui.c``) both call it.

``moon_ui.c`` runs the whole bake at one site, in ``moon_bake_epoch``.
The boot producer's final leg uses the row bounce instead.
It runs ``moon_bake_rows`` at two sites, the hourly bounce and the orbit rows.

The tone dictionary has two sites.
The single ``s_rgb`` build leg is ``moon_fill_rgb_from_frame``, and it has five callers:

- the canonical ``moon_convert_to_rgb``;
- the hourly publish (``moon_hourly_task``);
- the boot publish (``boot_publish``, for the old frame and the final now-frame);
- the orbit publish (``moon_orbit_task``);
- the tz re-gather (``moon_ui_tz_changed``).

Inside, it uses either the exact LUT or the observer gather (``moon_rotate`` at the ``moon_viewport_rot_deg`` q).

The knob file has the same shape, compressed: geometry, ``bake_rows`` row by row, then ``moon_rotate_rows`` per 8-row band, with the LUT inside the gather.
No device calls ``moon_gray565_set_warm``.
Warm is the shipped default, and the knob's identity gather holds "by construction, not hope" (``knob_ui.c``).

**Classify never runs on the LVGL task.**
``moon_event_classify`` has two device callers: ``knob_ui.c`` and, on the clock, the static wrapper ``moon_event_classify_here``.
On a core-1 pipeline task the wrapper runs the scan in place.
Elsewhere, a cold day's full-moon search goes to the core-1 worker:

- the notify rings from ``moon_event_classify_here``;
- the worker blocks in ``moon_event_task``;
- the day tick probes in ``moon_ui_day_tick``.

When the day is warm, the wrapper takes the cached path inline.
:doc:`The animation pipelines <../implementation/animations>` tell the story of the freeze this guard prevents ("Who pays for the day scan").

**Five entries are exported without an outside caller.**
Three row siblings have zero external callers:

- ``moon_shade_map_rows``, wrapped by ``shade_map_build``;
- ``moon_reproject_rows``, wrapped by ``reproject``;
- ``moon_relief_row``, wrapped by ``relief_build``.

``moon_event_occ`` is header-inline, and the bake's core is its only caller (``moon_bake.c``).
``moon_deinit`` is defined twice, in ``moon_esp_assets.c`` and ``moon_host_assets.c``, and called nowhere ("the cache lives for the simulator's process").
``moon_shade_map_build`` and ``moon_reproject`` are not dead.
They are the host-only dusk pair that ``bench.c`` exercises.
All five stay exported because the host tools' build census links the exact core list.
:doc:`The sharing ladder <../verification/performance>` prices every file here by how many of the twelve link images compile it.

The throwaway probes hang dashed off the sketch too: ``dark_test.c``, ``newmoon_test.c`` and the tz wave's ``viewport_test.c``.
Their headers say "Throwaway ... Not part of the gate".
They are tracked in git, with hand-typed ``cc`` lines in their headers, and nothing links them.
``host_sim/CMakeLists.txt`` builds two tools, ``moon_sim`` and ``moon_bench``, and two ``ctest`` tests.
``settings_test`` links no core file.
``scan_test`` (ctest ``lunation_searches``) compiles ``moon_event.c`` into its own file to reach the searches' statics.
It links the rest of the core.

For the bake's per-pixel model, see :doc:`the core flow sketch <../implementation/core-c>`.
For the gray→RGB565 dictionary and the rotation's last step, see :doc:`rotate-lut <../implementation/rotate-lut>`.
For the dark-side branch, see :doc:`darkside <../science/darkside>`.

The geometry
------------

The body-frame vectors (``S``, ``E``, ``right``, ``up``) are the same basis that the Python prototype's ``Geometry`` carries (:doc:`the Python API <python-api>`).
That makes the gate's comparison of C and Python like for like.
:c:func:`moon_geometry` is the cheap ephemeris pair behind them.
It is validated against NASA's published geometry at max 0.41 deg subsolar / 0.51 deg subearth / 0.44 deg posangle over the 32-frame gate set.
The gate/debug fields and the three ``shadow_*`` fields are on the rendered :c:type:`moon_geom_t` at :doc:`api-core`.
The classifier turns the ``shadow_*`` fields into the blood moon's per-pixel umbra and penumbra occlusion.

The bake
--------

The signatures render at :doc:`api-core`. The parameters carry two display decisions:

``dark_zero``
   The dark-side choice (:doc:`the dark side <../science/darkside>`).
   ``0`` selects the phase-independent earthshine gradient, the validated model on the gate's path.
   It is byte-identical to a plain earthshine bake for every pixel, which the gate proves.
   ``1`` selects the computed backlit night side: albedo and relief lit from the anti-solar direction at a faint level.
   That follows the decision that "the unilluminated side is fully calculated".

``dk_sup``
   A dark-side bound for the host tools; every device bake passes ``0.0f``.
   The core keeps it because it is shared verbatim with the host tools (it was the dusk's bound, :doc:`/project/history`).
   With ``dark_zero`` set, a non-zero bound writes the dark side for ``d < dk_sup`` instead of ``d < 0``.
   That removes the geometrically lit rim sliver that the backlit color clips to pure black on (the "white ray", :doc:`the dark side <../science/darkside>`).

``bev``
   The pre-calculated sky event (:c:type:`moon_bake_ev_t`; ``NULL`` means none).
   When ``bev->blood`` is set, the bake multiplies the lit Lambert per pixel by ``1 − 0.85 ×`` the pixel's umbra occlusion (``MOON_EV_BLOOD_K``).
   This happens before the tone LUT, so the eclipse "bite" lands in the right place on the disk.

The per-pixel model in ``moon_bake.c`` is sketched at :doc:`the core flow <../implementation/core-c>`.
Its steps are the base direction from the 257-entry atan/row-frac table, the equirect albedo sample, the displaced-normal Lambert from the cached gradient, the dark side and the 256-entry tone LUT.
The ``*_rows`` siblings let the caller sweep a finished band of rows out while the rest is still computing.

The constant-projection pair (host-only)
----------------------------------------

The map + re-project pair (:c:func:`moon_shade_map_build`, :c:func:`moon_reproject` and their ``*_rows`` siblings) is host-only.
``bench.c`` is the only caller.
It builds one pre-shaded body-frame equirect map per epoch.
Then it re-projects the map through a folded camera basis: the orbit, in-plane and pole rotations applied to ``g``.
It is a pure gather and recomputes no lighting, so a fixed surface point keeps its color across a pole rotation.
The dark side of the re-projection is correct by construction.
The map carries the whole color, lit side and backlit night side.
The ``dk_sup`` margin erosion is applied to the map at build time, so the re-projection needs no dark-side bound.
The companion ``map_dark`` lerp (``lit * lit_w + dark * (1 − lit_w)``) moves exactly the lit cells.
So the "earth ray" rim arc eases to black over a rotation.
The pair was built for the removed light-sleep dusk (:doc:`/project/history`; the science is in :doc:`the dark side <../science/darkside>`).

The relief cache
----------------

:c:func:`moon_relief_build` is the one-time boot cost that makes every later bake cheap (the per-board timings live in :doc:`performance <../verification/performance>`).
The device's asset backends build it strip-wise (:c:func:`moon_relief_build_strips` -- the DEM never whole in memory); the whole-array builder remains the host-gate path, and the ``relief_strip_cache`` ctest pins the two caches bit-identical.
Its quantization is the ``int8`` slope and the ``MOON_DEM_STEPS = 254`` DEM range.
That quantization is the floor between prototype and device that the gate measures (:doc:`the image gate <../verification/image-gate>`).

The rotation (the observer gather)
----------------------------------

:c:func:`moon_rotate` and the row-band :c:func:`moon_rotate_rows` are the observer gather on every board and in the host tools (:doc:`rotation and the LUT <../implementation/rotate-lut>`).
Each output pixel costs three things:

- the quarter-symmetric Q15.15 trig pair (:c:func:`moon_sin15` / :c:func:`moon_cos15`), once per frame;
- a nearest-neighbor gather, 1 PSRAM read per pixel;
- the :c:func:`moon_gray565` LUT fused into the gather, with no separate gray->565 pass.

``cx/cy`` are the output centre and ``f_cx/f_cy`` the frame centre.
The caller converts the tilt angle (the parallactic q) through the sin/cos pair, and ``host_sim`` uses the same shape.

The observer viewport (the parallactic tilt)
--------------------------------------------

:c:func:`moon_viewport_rot_deg` is the UI's one tilt path.
The bake stays north-up and the TF hour cache stays zone-agnostic, so the gather is the only tilt (:doc:`the observer view <../implementation/observer-view>`).

The sidereal reference is the IAU-2000 Earth Rotation Angle.
``eraMoon98`` answers in ICRF, so GMST would silently add ~0.34° of precession.
The Moon direction is topocentric.
The function subtracts the observer's geocentric vector (spherical Earth, R = 6371 km), so the lunar parallax is included.
``host_sim/viewport_test.c`` golden-tests the function against astropy 8 (16/16, max \|Δ\| 0.29°).
The core does not decide the image's rotation direction; the UI owns that sign.

The tone LUT
------------

The warm/neutral switch keeps the art pass separate from the physics (:doc:`the artistic pass <../science/art-pass>`).
The gate runs the simulator with the neutral LUT (``--neutral``), so its metrics validate the physics.
The device's default is the warm tint.
:c:func:`moon_gray565_set_warm` with ``0`` is the one-line switch that configures a build for the gate.
The sky-event tints (:c:func:`moon_gray565_set_event`) are the composite of every flag set, so one call per day covers the instant's events.
The neutral gate LUT is never tinted.

.. _sky-events-capi:

The sky events (moon_event.h)
-----------------------------

:c:func:`moon_event_classify` is ephemeris-only.
A 60-year census pins the rules: all 742 full moons of 2000..2060, with a geocentric envelope of 356,431 .. 406,528 km.
The super and micro bounds sit ~1,000 km inside the extremes and fire 60 and 61 times (about once a year each).
The naive perigee and apogee values would fire at most once in 60 years.

"Full moon" is a moment test: \|epoch − F\| ≤ 18 h around the exact opposition F, the argmax of S·E.
A literal dot test S·E > 0.999 misses every full moon whose ecliptic latitude exceeds 2.56°, roughly half of them.
The classification is cheap: a handful of ephemeris evaluations.
The S·E peak search around the two nearest mean full moons adds to it, cached per calendar day.

The device's day tick compares :c:func:`moon_event_signature` with the last baked signature.
So an event can start or end in the middle of a day.
A lunar eclipse happens at its hour, not at the UTC midnight that the date-change tick sees.
:c:func:`moon_event_occ` computes the partial-eclipse "bite", 0..1 between the cone edges.
It is header-inline, so the bake hot path and the host tools share it without a link dependency.
:c:func:`moon_gray565_set_event` carries the LUT tint.
The total eclipse of 2025-03-14 is the frozen test date (:doc:`the image gate <../verification/image-gate>`).

The asset seam (moon_assets.h)
------------------------------

The bake's caller never sees the backends.
The device reads the whole int8 DEM from the ``moon_assets`` partition in one ``esp_partition_read`` into a transient PSRAM buffer.
It builds the :c:func:`moon_relief` cache and frees the buffer.
The DEM is never kept resident, so the steady-state relief memory is the one 4 MB uint16 array.
That is why the cache fits the 8 MB pool alongside the albedo, ``s_frame``, ``s_rgb`` and LVGL (:doc:`the display pipeline <../implementation/display>`).
The host links the generated C arrays instead (:doc:`the Python API <python-api>`).

The constants header
--------------------

``python -m moon.assets`` generates ``moon_consts.h`` (:doc:`the Python API <python-api>`).
Do not edit it; the values are single-sourced at :doc:`moon-consts`.
The calibration constants (pole and prime meridian) are the output of ``moon.calibrate``.
The body frame is fitted against NASA SVS 5415, not taken from the IAU 2015 default.
The ``MOON_TONE_LUT`` is the calibrated fit (:doc:`the lighting model <../science/lighting>`).
A change to any of these is a device change.
Regenerate the header, re-bake the assets, re-flash, and re-run the gate (the standing rule in CLAUDE.md).

Building against the core (host)
--------------------------------

The host build links exactly the device's translation units.
The ``moon_bench`` build is the canonical example:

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
               moon_cos15(theta), moon_sin15(theta));      /* the observer gather;
                                                            * theta = the tilt */
   /* rgb is RGB565 (the device bswaps on the S3; the P4 is identity —
    * the display pipeline's byte-order seam). */

What the API leaves out
-----------------------

The omissions are part of the design:

- **No allocation in the bake path.**
  The caller owns every buffer.
  The device's split between PSRAM and internal RAM is the caller's concern (:doc:`the display pipeline <../implementation/display>`).
  The core's only allocation is the caller's ``moon_relief_build`` output, the one-time cache.
- **No color, no gamma, no display.**
  The bake writes 8-bit luminance.
  The ``moon_gray565`` LUT is the one color step, and it is a lookup, not a per-pixel computation.
  The warm/neutral switch is the only display setting in the core.
- **No ephemeris upgrade path.**
  The core is pinned to eraEpv00 + eraMoon98, the validated models.
  A higher-order ephemeris would move the gate's NASA residual and need a re-validation.
  That is a project decision, not an API option.
- **No rotated bake.**
  The bake is always north-up, and a tilt is a separate gather over the finished frame (``moon_rotate`` or ``moon_rotate_rows``).
  The ``*_rows`` variants sweep the result out progressively.

The device wraps the API in the display pipeline: ``moon_panel_draw_bitmap`` and the atomic-frame invariant (:doc:`the architecture <../implementation/architecture>`).
The core never sees the panel.
That separation lets the gate run the device's math on the host and call it verified.
The math and the display are different layers, and only the math is portable.

Where to go next
----------------

- :doc:`The build system <build-system>`: the build layer that keeps the core building everywhere, with three boards from one tree.
  The knob is an esp32s3 target of the same project and compiles the same shared components.
- :doc:`The C core <../implementation/core-c>`: what the bake does per pixel.
- :doc:`The Python API <python-api>`: the prototype these units port.
