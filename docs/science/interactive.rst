The interactive simulator
=========================

.. brief:
   Reader: a science reader who wants to vary the model's parameters live, or a developer who wants the JavaScript port's API.
   They already know: the geometry, lighting and dark-side pages, or will read them alongside.
   After this page they can: drive Moon Lab and watch each design decision take effect.
   Page type: explanation (with an API reference).

This page runs the model in your browser. **Moon Lab**, below, is a
line-by-line JavaScript port of the clock's own renderer. It uses the same displaced-normal Lambert, the same
relief gradients (from a 1024×512 downsample of the elevation map), the
same tone curve, backlit night side, soft terminator and warm tint.
Only the geometry is precomputed, as explained below.

.. note::
   The simulator is embedded as a page. If it does not appear, open
   ``_static/moonjs/moonlab.html`` directly from the site's static
   directory. It is self-contained: no network, no build step.

.. raw:: html

   <iframe src="../_static/moonjs/moonlab.html"
           style="width:100%; min-height:880px; border:0; border-radius:12px;"
           loading="lazy" title="Moon Lab — interactive moon simulator"></iframe>

What differs from the device
----------------------------

A full ephemeris is too large for a browser page. So the geometry, the
directions to the Sun and Earth and the camera basis, is precomputed
by the same validated Python code the image gate uses
(``moon.astro``: PyERFA and the calibrated IAU_Moon body frame). It is
sampled every 2 hours across 2026 and 2027 (8,760 rows) and linearly
interpolated between rows, with the vectors renormalised. The
interpolation error is far below the ephemeris's own tolerance, so the
browser and the device agree pixel for pixel. Dates outside 2026–2027
are not available.

A guided tour
-------------

Six steps through one synodic month. Each says what to change, what
you should see, and which page's claim you are testing. The dates are
real 2026 phase instants that fall exactly on the table grid.

1. **Watch a month pass.** Set the date to **2026-04-17 15:00**, a new
   moon: a black disk carrying only the faint backlit maria. Step
   forward: **2026-04-23 18:00** is first quarter, **2026-05-01 21:00**
   full, **2026-05-09 10:00** last quarter. The terminator sits where
   NASA's geometry puts it (:doc:`geometry`).
2. **Remove the terrain.** At first quarter, switch **Relief DEM**
   off. The rough detail along the terminator disappears and its shape
   shifts slightly. This is the flat-sphere model that the
   :doc:`lighting page <lighting>` rejects. Switch it back on.
3. **Set the night level.** Drag **K** from 0 to 0.5 and watch the
   dark half. At 0 it is a silhouette; at the shipped 0.20 the maria
   read as a Moon in shadow; past about 0.35 the relief looks too
   bright. This is the calibration from :doc:`the artistic pass
   <art-pass>` on one slider.
4. **Compare the two night sides.** On a crescent, switch **Backlit
   dark side** off. You now see the gate's earthshine model. On is the
   display model. It is the same code with one flag, ``dark_zero``
   (:doc:`darkside`).
5. **Harden the terminator.** Set **terminator softness** to 0. Day
   turns to night within one pixel, the cut-out edge the artistic pass
   removes. Set it back to 0.03.
6. **Warm it and time it.** Switch **Warm tint** on and off, then read
   the **bake time**. A 466×466 frame takes a few tens of milliseconds
   in JavaScript on a laptop, and about 1.3 s in C on the S3
   (:doc:`performance <../verification/performance>`).

The controls
------------

Each control is one decision from an earlier page.

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Control
     - What it changes
   * - Date
     - Any 2-hour instant in 2026 and 2027. Phase, illumination and
       terminator follow the ephemeris.
   * - Backlit dark-side level (K)
     - The night-side constant ``MOON_NIGHT_BACKLIT_K``. 0 is a
       silhouette, 0.5 too bright, 0.20 shipped.
   * - Terminator softness
     - The blend half-width ``MOON_TERM_SOFT`` in units of
       :math:`lns`. 0 is the gate's hard step, 0.03 shipped.
   * - Relief DEM
     - On: the displaced-normal model. Off: the flat sphere,
       :math:`\max(0, d)`.
   * - Backlit dark side
     - On: the display night side (``dark_zero = 1``). Off: the
       validated earthshine model (``dark_zero = 0``).
   * - Warm tint
     - On: the warm gray-to-RGB565 table. Off: neutral.

With every toggle at its display setting, the simulator renders the strip below.
The relief shows along every terminator, and the backlit night side carries the maria through the whole cycle.

.. figure:: ../_static/figs/phase_strip.png
   :alt: Eight Moons in a row, from new through full and back to crescent, rendered by the simulator
   :figclass: align-center

   One synodic month left to right, rendered by the simulator at the display settings (backlit night side, K = 0.20, soft terminator, warm tint).

.. for-developers:: How the port maps to the C core

   ``moonlab.js`` is a translation, not a re-derivation. Each
   pixel-touching C function has a JavaScript twin, so auditing the
   port means reading the pairs side by side:

   .. list-table::
      :header-rows: 1
      :widths: 34 66

      * - C core
        - JavaScript (``moonlab.js``)
      * - ``bake_px`` (``moon_bake.c``)
        - ``MoonLab.prototype.bake`` (the per-pixel loop)
      * - ``moon_relief_build`` / ``moon_relief_row``
        - ``MoonLab.prototype._buildRelief`` (the gradient cache)
      * - ``moon_backlit_night``
        - ``MoonLab.prototype._backlit``
      * - ``earthshine``
        - ``MoonLab.prototype._earthshine``
      * - ``g565_build`` (``moon_render.c``)
        - ``MoonLab.prototype._g565`` (warm/neutral LUT)
      * - (geometry)
        - ``MoonLab.prototype.geometryAt`` (table lerp)

   The geometry table is written by ``docs/tools/gen_moonjs.py`` as a
   :math:`\text{Float32}` array. The two textures (the 864×432 albedo
   and a 1024×512 downsample of the relief DEM) and the 256-entry tone
   LUT are embedded as base64 in ``moonlab_data.js``. The albedo is the
   same 8-bit one the S3 bakes from. The S3 builds its gradient cache
   from the full 2048×1024 grid; the browser carries the halved
   downsample.

One renderer for the figures
----------------------------

The comparison figures on the science and verification pages are
rendered by this same ``moonlab.js`` bake. A separate figure renderer
could drift from the simulator, which would be the worst possible
failure for pages about validation.

.. for-developers:: How the site's figures are generated from the same code

   The figures on :doc:`the artistic pass <art-pass>`, :doc:`the image
   gate <../verification/image-gate>` and :doc:`performance
   <../verification/performance>` come from this pipeline:

   .. code-block:: bash
      :caption: Regenerating the site's moon figures

      # 1. The geometry table + textures (needs the gate venv: numpy, astropy)
      host_sim/.venv/bin/python docs/tools/gen_moonjs.py

      # 2. The A/B frames (needs node; writes PPM to a scratch dir)
      node docs/tools/gen_figures.js /tmp/bookfigs

      # 3. The montages (PIL, from the same gate venv)
      host_sim/.venv/bin/python docs/tools/assemble_figures.py /tmp/bookfigs

   ``gen_figures.js`` calls ``MoonLab.bake`` with explicit parameter sets
   (K, soft, relief, backlit, warm) and writes PPM frames;
   ``docs/tools/assemble_figures.py`` (a small PIL script) composes them
   into the labeled montages you see in the other
   pages. If you change a constant in the C core, you change it here too
   — and the figures, the sim, and the device all agree.

The JavaScript API
------------------

The page's figures and the lab are driven through one small JavaScript class.
Its parameters are the model's knobs from the pages before: the backlit level, the terminator width, relief on or off, and the warm tint.

.. for-developers:: The ``moonlab.js`` API: baking a frame, the geometry calls and the ``bake`` parameters

   ``moonlab.js`` exports a single class. The minimal driver:

   .. code-block:: javascript
      :caption: Baking one frame (Node or browser)

      const { MoonLab } = require("./moonlab.js");      // or window.MOONLAB
      const lab = new MoonLab(MOONLAB_DATA);            // the data from moonlab_data.js

      const ms  = Date.parse("2026-04-15T12:00:00Z");
      const gray = lab.bake(ms, 466, { K: 0.20, soft: 0.03, relief: true, backlit: true });
      // gray: Uint8ClampedArray, 466*466, row-major, 0 outside the disk

      lab.draw(canvas, gray, 466, /* warm */ true);     // browser only

   ``new MoonLab(MOONLAB_DATA)`` takes the embedded asset bundle (albedo,
   relief, tone table and geometry table, all base64) and builds the
   relief gradient cache once. Every entry point takes the instant as
   milliseconds since the Unix epoch, UTC. ``bake`` interpolates the
   geometry for that instant and computes the frame; the example uses the
   S3 panel's 466 pixels and the shipped display constants. It returns one
   byte per pixel, row-major, 0 outside the disk, the same values the C
   core writes. ``draw`` paints the bytes onto a ``<canvas>`` through the
   warm or neutral colour table; in Node there is no canvas, so the
   ``gray`` array is the output (``gen_figures.js`` writes it as PPM).

   .. code-block:: javascript
      :caption: The geometry + phase API

      const g = lab.geometryAt(ms);      // { S, E, right, up, phase, illum }
      const p = lab.phaseLabel(ms);      // { name, illum, phase }

      // p.name is one of: "new moon", "waxing crescent", "first quarter",
      // "waxing gibbous", "full moon", "waning gibbous", "last quarter",
      // "waning crescent"

   The ``bake`` parameters:

   .. list-table::
      :header-rows: 1
      :widths: 18 20 62

      * - param
        - default
        - meaning
      * - ``K``
        - required
        - backlit dark-side level (``MOON_NIGHT_BACKLIT_K``)
      * - ``soft``
        - 0
        - terminator smoothstep half-width (``MOON_TERM_SOFT``, in units of :math:`lns`)
      * - ``relief``
        - true
        - displaced-normal model (false = flat base-sphere Lambert)
      * - ``backlit``
        - false
        - true = display path (``dark_zero = 1``); false = gate/earthshine path

   .. for-developers:: The same frame from the C core

      The C equivalent, for reference:

      .. code-block:: c
         :caption: The same frame from the C core

         moon_geom_t g;
         moon_geometry(utc_epoch, &g);
         uint8_t frame[SIZE * SIZE];
         moon_bake(&g, albedo, &grel, frame, SIZE, RADIUS, CX, CY,
                   MOON_ALB_W, MOON_ALB_H,
                   /* dark_zero */ 1,          /* backlit */
                   /* dk_sup    */ 0.0f);

Where to go next
----------------

- :doc:`How the clock works <../how-it-works>`: the same story in plain words, without the maths.
- :doc:`The image gate <../verification/image-gate>`: the same model
  compared with NASA, frame by frame.
- :doc:`The C core <../implementation/core-c>`: how the bake is laid
  out for speed on the device.
- :doc:`The science <index>`: back to the overview.
- :doc:`The glossary <../glossary>`: the terms used here.
