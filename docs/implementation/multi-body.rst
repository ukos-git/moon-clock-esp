Multi-body: the body seam and Mars
==================================

.. brief:
   Reader: a firmware developer working on the moon core, the assets or the UI.
   They already know: the bake pipeline (:doc:`core-c`), the atomic-frame rule, the partition layout.
   After this page they can: add a second body without touching the Moon's path, run the Mars gate, and say why the selector is not a hub icon.
   Page type: explanation.

The clock renders one body at a time: the Moon by default, Mars when the settings store says so.
Nothing about that is a second renderer.
The moon core was a generic body kernel from the start -- equirect albedo plus an int8 relief DEM, lit by a body-frame sun vector and projected through a camera basis -- so the multi-body work added a *seam*, not a fork: one body descriptor, one switch, one event classifier per body, and the Moon's code path left exactly where it was.
Mars is the first body; the plan that started it is the reference for what a next body (Mercury, Earth, a Jovian moon) would reuse.

The body descriptor
-------------------

:csrc:`components/moon/include/body.h` carries two types.
``body_id_t`` names the bodies (``BODY_MOON``, ``BODY_MARS``).
``body_model_t`` bundles the constants the bake and render read as compile-time ``#define``s for the Moon: the mean radius, the DEM quantization and its bounds, the three earthshine coefficients, the texture longitude offset and the 256-entry tone LUT.
The es and DEM-bounds and offset fields are ``double`` because their ``MOON_*`` literals are: a ``float`` field would round differently and break the Moon's byte-identity.

The bake takes the model as a trailing argument.
``resolve_model(NULL)`` returns the Moon's model, built from the exact ``MOON_*`` defines the code used before the parameterization, so every Moon caller -- the gate, the device, the UI -- keeps identical values and identical per-pixel math.
Mars passes :csrc:`components/moon/core/mars_astro.c` ``mars_body_model()``, built from the ``MARS_*`` defines of the generated ``mars_consts.h``: radius 3 389 500 m (the CGI kit convention, matching the Moon's), earthshine 0/0/0 (a pure dark side), the identity tone LUT, and the calibrated texture offset.
The Moon's ``NULL`` path is the byte-identity guarantee: the Moon's rendered frames did not change when the parameterization landed, proven by PNG byte-diff against a pre-change stash.

The Mars ephemeris
------------------

:csrc:`components/moon/core/mars_astro.c` ``mars_geometry()`` mirrors the Moon's routine one for one, with two differences that matter.
The position comes from :csrc:`components/moon/core/erfa/plan94.c` ``eraPlan94`` (planet index 4, ERFA being 1-based), which answers *heliocentric* in J2000.0 -- so the geocentric Mars vector is the difference of the two heliocentric vectors, ``mars_helio - earth_helio``, using the ``eraEpv00`` position the Moon path already calls.
There is no barycentric machinery and no DE file: ``eraPlan94`` is the IERS 1994 planetary theory (Simon et al. 1994), about 0.0025 degrees, and that is far below the display's need (the phase moves 0.46 degrees a day).

The Earth-umbra cone block of the Moon routine is dropped: Mars has no eclipse events, the shadow fields stay zero, and every Mars bake passes ``bev = NULL``.
The body frame is the IAU 2009 convention the Moon already uses as hardcoded constants -- pole right ascension 317.68143 degrees, declination 52.88650 degrees, prime meridian W0 = 176.630 degrees at J2000 with a rate of 350.89198226 degrees per day -- and the physical precession residual over the project span is sub-arcmin (:doc:`the geometry <../science/geometry>`).

The texture offset is the one calibration risk, and it is settled: the Olympus Mons anchor (the DEM maximum at planetographic 226 degrees east) proves the texture axis *is* planetographic longitude, so ``MARS_TEX_LON_OFFSET`` is 0.0 -- not the Moon's 180, which is an LROC-specific convention.

The board-independent constants, single-sourced and drift-checked against the generated header:

.. include:: ../reference/_fragments/mars-consts.inc

Assets, partitions and the exclusive load
-----------------------------------------

The Mars sources are pinned like the Moon's (:doc:`the sources <../reference/sources>`): eight USGS Viking colorized mosaic tiles and the MOLA topography grid, sha256- and size-pinned, fetched on demand into a gitignored kit directory.
``assets/images/moon/moon/bake_mars.py`` stitches and bakes them per board; the per-board blobs are byte-identical in size to the Moon's (373 248 B albedo + 2 097 152 B DEM on the S3, and so on), so the ``mars_assets`` partition rows mirror the Moon's shape (2560 K on the S3 and the knob, 5120 K on the P4) and the root CMake guard carries over pointed at the Mars manifest and ``MARS_ALBEDO_W``.

The host side mirrors the device seam: ``mars_host_assets.c`` serves the generated arrays when the bake has run and NULL stubs when it has not, so a fresh clone links and runs Moon-only.

One PSRAM budget, one body at a time.
The S3's 8 MB pool holds the Moon's albedo, relief cache, shade maps and frame buffers with room to spare -- and not both bodies.
A body switch therefore frees the outgoing body's assets *first* (``mars_deinit`` / ``moon_deinit`` through the same seam), then loads the incoming one.
The incoming relief cache builds strip-wise (``moon_relief_build_strips``): the S3's fragmented runtime heap places the 4 MB packed array plus a strip window, but not a whole-DEM transient beside it -- which is why a runtime switch keeps full relief instead of falling back to a flat bake.
The rule is uniform across the boards (the P4 could coexist; exclusive is cheaper to reason about) and it doubles as the asset-level Moon guarantee: a default boot loads the Moon blob through the untouched Moon backend.

Events and the daily cadence
----------------------------

Mars has oppositions, not new moons.
``core/mars_event.c`` classifies one sky event per instant, reusing the Moon's event struct and the super/micro tint LUTs: the opposition is the cycle's "full" (the same 18-hour moment test around the argmax of the sun-direction dot the earth-direction), and the opposition's distance decides the tint -- perihelic oppositions fire the ``super_moon`` bit, apohelic ones the ``micro_moon`` bit.
The thresholds come from the Moon's 60-year census method, run against the Python twin: 28 oppositions 2000-2060 envelope 55 779 991 km (2003-08-28) to 101 416 917 km (2027-02-19), and the bounds sit about 1 % inside that envelope -- 56 300 000 and 100 400 000 km -- firing super on 2003 and 2050 and micro on 2012, 2027, 2042 and 2059.
``verify/mars_event_test.c`` pins all 28 census epochs and the bound flags as a ctest.

Two traps are recorded because both burned once.
Mars has *two* illumination maxima per synodic period: the opposition and the superior conjunction, where Earth sees the fully sunlit face 2.4-2.7 AU away.
A census that does not filter by distance counts conjunctions as oppositions.
And the true oppositions deviate from the linear mean ephemeris by up to about 41 days (the perihelic cycle plus the eccentricities; intervals run 764-801 days around the 779.94-day mean), so the Moon's floor-at-or-before seeding does not transfer -- the search seeds the *nearest* mean cycle and brackets +-55 days, one maximum per bracket.

The cadence is daily, not hourly: the Mars phase moves about 0.46 degrees a day, so the day tick's rollover (or an event-signature change) arms the producer at the day centre, and the hourly refresh stays Moon-only.
An event-signature-only arm force-bakes: a stored day frame carries the old event tint, and a fetch hit would show it.

The TF card cache follows the same body seam with a second key space: day keys ``d<day>.jpg`` beside the Moon's frozen ``<hour>.jpg`` hour files, in one folder (a folder-level body tag would trip ``wipe_sibling_folders()``; the prefix keeps the parsers disjoint).
Eviction floors at the newer of one synodic cycle back (~780 day frames) and :csrc:`components/moon/core/mars_event.c` ``mars_opposition_before``, persisted as a non-authoritative ``mars_floor`` meta line.
The boot producer's old-frame leg serves the newest stored day for Mars the way it serves the newest stored hour for the Moon (:doc:`the animation pipelines <animations>`, :doc:`compute progress <compute-progress>`).

The runtime switch
------------------

``components/ui/moon_ui.c`` keeps one ``s_body``, seeded from the settings store at init (``body = moon|mars``, validated, default moon).
Every producer path reads the body through one seam -- geometry, albedo, relief, model, albedo dims, event classifier -- so the boot bake, the daily cycle, the orbit peek and the observer gather are body-agnostic.
``moon_ui_set_body()`` arms a core-1 switch cycle in the hourly's shape: the old frame stays up the whole time (no 0x51 traffic, no black window), the task deinits the outgoing body, loads the incoming one, re-bakes with the old frame up, and publishes under the mutex; the tick commits ``s_body`` on show, so a failed switch keeps the old body and the old frame and restores the outgoing body's assets.
The budget is 15 s (the relief build alone is 0.6-2.8 s across the three boards: 636 ms on the knob, 942 ms on the P4, 2.5-2.8 s on the S3).

The observer view dispatches by body too: :csrc:`components/moon/core/mars_viewport.c` ``mars_viewport_rot_deg`` is the Moon's parallactic formula with one change -- geocentric only.
Mars's parallax (~0.0017 degrees) is below the 2-degree dead band, so the topocentric subtraction adds nothing but noise; the angle cross-checks against astropy to within the ephemeris-model spread (:doc:`the observer view <observer-view>`).

The selector, and why it is not a hub icon
------------------------------------------

The switch is reachable from the sky page (the hub's globe icon): a self-labelled one-row roller, "BODY: MOON / BODY: MARS", above the TIMEZONE caption (:doc:`the sky page <../ui/settings-tz>`).
RELEASED persists the store key and arms the switch.
The options list carries no trailing separator: LVGL counts one option per ``\n`` plus one, so a list ending in a newline hands the selector a blank third row -- a flick past MARS lands on it, the roller renders empty and the commit reads an index outside the two-option table.
:csrc:`components/ui/screens.c` ``settings_create_roller`` drops one trailing separator for every settings roller, so no list can ship the phantom row.

It is not a ninth hub icon because the hub's ring is full.
The 8-icon ring at radius 162 (466 space) is at its measured chord clearance: adjacent icons sit 124 px apart and the widest glyph ink (the speaker and rotate icons, ~125 px) clears it; the 2026-11-16 overlap report pushed the ring out to 162 after a 140-radius ring made them touch at a 107 px chord.
A ninth icon at radius 162 gives a 111 px chord -- inside the ink -- and the radius that clears (~178) puts the ink at the panel rim.
The one-row roller is the display page's "roller *is* the value display" pattern, and the 466 panel has no room for a second caption row plus a multi-row roller above the TIMEZONE caption.
The knob stays Moon-only: its render seam (:csrc:`components/knob_ui/knob_moon_render.c`) carries no body switch, and its defaults pin ``CONFIG_UI_MARS_ENABLE=n``, so the section compiles out there.

The body on the panel
---------------------

.. figure:: ../img/screens/mars/home_s3.png
   :alt: The Mars home screen on the S3 panel: the Martian disk behind the clock face, the seconds arc above it.
   :align: center

   Mars on the S3 home (466 px): the same producer, the same seam and the same atomic show as the Moon, with the Mars albedo, the Mars model and the Mars observer angle.
   The P4 capture sits beside it (``mars/home_p4.png``, same media run); the knob has no Mars path.

Verification
------------

The Mars gate (:doc:`the image gate <../verification/image-gate>`, ``check_mars_gate.py``) grades the geometry against two references -- the Python twin (port fidelity, tight tolerances) and the committed JPL DE440 truth (accuracy, ``eraPlan94``'s theory residual with a wide margin) -- and ``--image`` adds the per-target pixel leg: the C bake against the Python twin at the 24 committed epochs, per-frame MAE within 3.0 (measured 1.33 on the S3, 1.34 on the P4, 1.28 on the knob).
Mars has no rendered NASA-style series, so the pixel leg is C-vs-Python by necessity; the soft visual pass (real opposition imagery) was done 2026-12-14 on the annotated Hubble 2016 opposition disk (heic1609b) and the 2016/2018 opposition pair (heic1814g): the near-full phase, the north-up polar placement and the dark/bright albedo assemblage agree with our bakes at the inferred epochs, but the photos stay a sanity check, not a gate -- the 2016 apparition was a cloudy day and the releases publish no observation instant (and no east/west handedness), so a placement registration is not attempted, and the 2018 dust storm is likewise outside a static clear-air albedo.
The Moon's gate numbers are unchanged by all of this except the limb sliver the bake sampler's atan2 quadrant fix corrects -- a pre-existing mirrored-longitude sampling of the body hemisphere beyond lon 90, invisible on the Moon's few-pixel limb sliver and fatal for Mars's wide crescent.
``app --body mars`` bakes the selected body for the captures, and the Linux app's roller commit re-bakes live through the same seam (:doc:`the build system <../reference/build-system>`), so the selector is exercisable off the board; the settings round-trip and validation tests pin the store key.

What is not here
----------------

The knob's Mars path (its producer core would need the same seam) stays deferred.
The on-device flash and boot smoke of the Mars assets ran on 2026-12-14 on all three boards (S3 and P4 left on Mars, the knob restored to its Moon configuration), and the runtime roller touch-switch smoke ran the same day on the S3: both directions, every cycle releasing the outgoing body, building the incoming relief cache strip-wise, and committing with relief in 3.8-6.5 s of the 15 s budget -- the strip-wise build is what makes the switch fit the S3's fragmented runtime heap.
The knob took the strip build on its own extender reseat.
The leg-C opposition imagery pass is done (above).
Side-by-side two-body display stays out of scope: it breaks the single-frame contract.
