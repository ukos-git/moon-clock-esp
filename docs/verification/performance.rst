Performance, measured
=====================

.. brief:
   Reader: a developer who wants to reproduce a timing, or to explain a number on another page.
   They already know: the project's build, the three boards.
   After this page they can: re-run the benchmark suite and read every figure.
   Page type: reference (benchmarks, with commands).

This page times the same moon bake on **six engines** and across
**every disk size** the product renders. The engines are the C core on
the host, the C core on each of the three boards, the Python prototype
(numpy, float64, vectorized) and the JavaScript port (V8, scalar). The
three boards are the Waveshare ESP32-S3-Touch-AMOLED-1.75, the
Waveshare ESP32-P4-WIFI6-Touch-LCD-XC and the Waveshare
ESP32-S3-Knob-Touch-LCD-1.8. The page also breaks each pipeline into
its steps (geometry, relief build, rotation, shade map, re-project) and
lists the on-device CPU costs.

Every measurement is shown as a plot, because time series and
time-against-input-count are data, not table rows. Every command is in
the text. The device numbers are quoted from accepted captures
(:doc:`on-device verification <device-verify>`); this page does not
touch the device.

``docs/tools/gen_perf_figs.py`` draws the plots from
``docs/tools/perf_data.json``, which is committed next to the
generator. ``docs/tools/perf_measure.py`` writes that data file. It
runs the whole suite: both ``moon_bench`` builds at all three settings,
the Python prototype, and the JS port under Node.

.. code-block:: bash
   :caption: Re-measure everything, then redraw the figures

   docs/.venv/bin/python docs/tools/perf_measure.py --iters 5
   docs/.venv/bin/python docs/tools/gen_perf_figs.py

The benchmark harness
---------------------

The host numbers come from ``host_sim/bench.c``. This tracked harness
links the exact core the device compiles (``moon_astro.c``,
``moon_bake.c``, ``moon_render.c``, ``moon_fixp.c`` and the vendored
ERFA), built at ``-O2``.

.. code-block:: bash
   :caption: Building and running the bench by hand

   cd host_sim
   cmake -B build -S . && cmake --build build --target moon_bench -j
   ./build/moon_bench --utc 2026-04-15T12:00 --iters 5 \
       --sizes 200 240 320 400 466 618 650

   # the A/B variants:
   ./build/moon_bench --utc 2026-04-15T12:00 --sizes 400 --no-relief
   ./build/moon_bench --utc 2026-04-15T12:00 --sizes 400 --darkzero --neutral

``perf_measure.py`` runs exactly these commands for both targets: the
S3-asset build ``build/`` and the P4-asset build ``build-p4/``. It also
runs two comparators. One is the validated prototype's
``moon.animation.render_frame`` under ``assets/images/moon/.venv``. The
other is the interactive sim's ``moonlab.js`` bake under Node
(``docs/tools/perf_bench_moonlab.js``). Every engine runs at one fixed
epoch (2026-04-15T12:00), so the numbers are comparable, and each
number is the median of 5 iterations.

The bench times each step as the device runs it:

- ``moon_geometry``: the ERFA ephemeris, once per bake.
- ``moon_relief``: the gradient cache build. It runs once; the device
  builds it at boot.
- ``moon_bake``: the per-pixel model.
- ``moon_rotate``: the Q15.15 gather that turns the north-up frame to
  the observer view (``moon_fill_rgb_from_frame``, ``moon_ui.c``).
- ``moon_shade_map_build``: a body-frame shade map, built once per
  epoch.
- ``moon_reproject``: one gather through that map.

The last two are core functions with host-side callers only; no
firmware path calls them. The bench keeps timing them as the
constant-projection reference (:doc:`the dark side
<../science/darkside>`).

The host is an AMD Ryzen 9 9950X3D (Zen 5, 16 cores, AVX-512) running
Linux 7.0. Its numbers measure compute only. Host RAM has no 32 KiB DMA
cap and no staging copy, and its load latency is on the order of
nanoseconds. The host C bake therefore measures the algorithm, not the
memory system. That is the split this page needs. The host says how much work a bake is; the
device says what the work costs on the silicon it ships on.

The six engines
---------------

- **C core (host)**: float32, scalar, load latency of a few ns. This is
  the algorithm's compute cost.
- **C core (S3)**: float32 with FPU, Xtensa, octal PSRAM with random
  loads in the 100s of ns. This is the shipping product (400 px disk).
- **C core (P4)**: float32 with the RISC-V vector unit, X16 PSRAM
  shared by instructions and data. This is the second product (650 px
  disk).
- **C core (knob)**: float32 with FPU, Xtensa, octal PSRAM. The chip is
  the same S3-class ESP32-S3R8 at 240 MHz. This is the family's third
  board (360 px disk, :doc:`the knob display
  <../implementation/knob-display>`).
- **Python (numpy)**: float64, vectorized, load latency of a few ns.
  This is the validated reference model.
- **JS (V8)**: float64, scalar. This is the browser simulator
  (:doc:`the interactive simulator <../science/interactive>`).

The Python and JS comparators run the port paths, sized to match the C
bake's square disk. Python runs the validated prototype's
``moon.renderer`` through ``animation.render_frame``. JS runs the
site's ``moonlab.js`` ``MoonLab.bake`` at the display settings: K=0.20,
soft=0.03, backlit, relief on.

The complexity of each step
---------------------------

Before the numbers, here is what each step has to cost. The bake reads
the board's base albedo asset: 864×432 on the S3, 2048×1024 on the P4.
It scales down to disk size by sampling, picking one
**nearest-neighbour** tap per output pixel. :ref:`The resolution
funnel <sharpness-funnel-perf>` explains why one NN tap is enough. The
bake is native, so the home frame lands on the panel 1:1 with no
resample. Below, ``N`` is the bake's pixel count (``size²``).

- **geometry**: one ERFA series per frame, **O(1)** in every input. It
  measures ``0.0 ms`` at every size, which is below the bench's
  0.05 ms resolution. At this resolution the choice of a cheap model
  (:doc:`the geometry <../science/geometry>`) costs nothing measurable.
- **relief cache build (once, at boot)**: one pass over the DEM
  (2,097,152 px), so **O(N_dem)** and independent of disk size. The
  device feeds that pass in 64-row strip windows
  (``moon_relief_build_strips``), holding no whole-DEM transient; the
  math is the same single pass. It takes ~16 ms on the host and ~12 ms
  in the JS port. On the devices it takes 2.9 s on the S3 (with the
  4-wide unroll) and 1.0 s on the P4 (bench 2026-12-01); the
  2026-12-14 strip-build boots measure 2.5 s on the S3, 0.9 s on the
  P4 and 0.6 s on the knob.
- **bake**: one lighting evaluation per output pixel, so **O(N)** in
  pixels and **O(size²)** in the disk's linear size. Sampling the base
  asset is **O(1) per pixel whatever the asset resolution**. A
  2048-wide P4 albedo costs the same per bake pixel as the S3's
  864-wide one, and the plots show both host builds on top of each
  other.
- **rotate (observer-view gather)**: one Q15.15 gather per output
  pixel, **O(N)**.
- **shade-map build (once per epoch)**: one evaluation per map pixel,
  so **O(N_map)**. ``N_map`` is the asset map (864×432 S3, 2048×1024
  P4), which makes this step **O(1) in display size**. The curve is
  flat across all seven bake sizes.
- **re-project (one frame)**: one map tap per display pixel, so
  **O(N)** in display pixels. Each tap is **O(1)** whatever the map
  resolution.
- **up-scale to the panel**: this step does not exist. The native bake
  (``MOON_PX`` 400/650) lands the home frame 1:1, with no bilinear
  sample per display pixel (:doc:`the display pipeline
  <../implementation/display>`).

The measured log-log slopes in the figures below confirm these classes.
Every per-pixel step has a slope between 1.8 and 2.2 against linear
size, which means linear in pixels. The one-time builds have a slope
of about 0.

The bake, across sizes and engines
----------------------------------

The first figure below puts all six engines on one log-log chart of
bake time against disk size. Look for the parallel lines: every engine
rises at the same quadratic slope, and only the offset between them
differs. The host data is the 2026-11-15 run (median of 5). The device
points are the 2026-12-02 bench on the current firmware, one
native-size bake per board:

- the S3 at 400 px (~1.4 s);
- the P4 at 650 px (~1.6 s);
- the knob at 360 px (0.62 s).

.. figure:: ../_static/figs/perf_engines.png
   :alt: Log-log chart of single-frame bake time against disk size for
       the host C builds, Python, JS and the three boards; every engine
       rises in parallel.
   :figclass: align-center

   Bake time (ms, log) against disk size (px, log). Filled markers on
   lines are host engines, and the legend gives each measured slope.
   Hollow markers are device captures: circles S3, squares P4, diamond
   knob. The dashed grey line is the ``size²`` reference.

The second figure replots the same data against pixel count on linear
axes. The host engines (C, JS, Python) are straight lines through the
origin, which shows the O(N)-in-pixels claim; the host C fit is
13.7 ns per pixel. The device points do not share one line, because
they come from captures of different dates and firmware: the S3's
400 px point is the earlier 0.72 s capture.

.. figure:: ../_static/figs/perf_vs_pixels.png
   :alt: Bake time against pixel count on linear axes; the host engines
       are straight lines through the origin, the device captures sit
       far above them.
   :figclass: align-center

   Bake time (ms) against pixels baked (size²), both axes linear, in
   the colours and markers of the chart above. The dashed grey line is
   the host C linear fit.

The two plots show five facts.

1. **At the device's sizes, the C core is by far the fastest engine.**
   At 400 px the host C bake takes 2.25 ms. The JS port takes 10.3 ms
   (4.6×). The Python reference takes 47.6 ms (21×); that number is
   ``moon.animation.render_frame``, the module the comparator's blue
   edge points at in :ref:`the package in one picture
   <python-surface>`. The C core is not a re-implementation of the
   Python model for speed. It is the same model, written for the
   constraints (float32, a gradient cache, no per-pixel allocation),
   and on a 2025 desktop it runs faster than the vectorized reference.
2. **On the device, the cost is memory, not maths.** The S3's 400 px
   bake takes ~1.2–1.35 s (measured 2026-11-08 with the 864 albedo; an
   earlier capture read ~0.72 s). The host does it in 2.25 ms, so the
   device is ~500× slower (~300× against the earlier capture). The FPU
   work is identical, because the host C bake is that FPU work. The
   gap is the PSRAM. Each pixel loads one albedo byte and a 2-byte
   gradient from octal PSRAM, at a random-access latency of 100s of ns.
   The unroll (:doc:`the C core <../implementation/core-c>`) overlaps
   that latency but cannot remove it. The relief-off floor proves the
   point: at 466 px the relief-off bake still takes 0.95 s, because the
   albedo load alone sets the floor. The gradient cache adds 0.35 s of
   PSRAM traffic, which is cheaper than the naive alternative of six
   loads per pixel (~3.3 s, :doc:`the lighting model
   <../science/lighting>`). The bake is bound by PSRAM load latency. No
   FPU change will make it faster; only the load pattern (the cache,
   the unroll) can.
3. **The P4's vector unit puts it in a different class.** The P4 bakes
   650 px in ~1.6 s, about the time the S3 takes for 400 px (~1.4 s).
   That is 2.6× the pixel count, at 3.8 µs per pixel against the S3's
   8.8. The RISC-V
   vector unit amortizes the per-pixel FPU operations, and the X16
   PSRAM has the bandwidth for the loads.
4. **JS and Python are both slower than the C core.** The JS port (V8,
   scalar, float64) is 4.6× slower than host C at 400 px. It pays for
   float64 and the missing cache without an FPU head start. The Python
   reference is 21× slower: it uses SIMD and float64, but computes the
   full-resolution per-pixel gradient without the cache. On the same
   silicon, the cache is worth ~6× of the C core's lead over the
   reference model. The JS port beats the Python reference at every
   size, because the browser sim runs the cached gradient and the
   prototype does not.
5. **The knob confirms the memory-bound class from a third point.** The
   knob is S3-class silicon (ESP32-S3R8, 240 MHz, octal PSRAM) at a
   third disk size. Its 360 px boot bake takes **617–624 ms**
   (2026-12-02 bench), which is 4.8 µs per pixel. The
   S3 pays ~8.8 µs/px at 400 px. The two Xtensa boards bake with
   different loops: the knob runs its own row loop (``knob_bake`` in ``knob_ui.c``), the
   S3 the clock's strip loop. This bench does not split the S3's extra
   per-pixel cost between them. On both boards the bake time scales
   with the pixel count. Only the P4 (fact 3) leaves the class, with
   its vector unit and its wider PSRAM.

The comparison per board variant
---------------------------------

This table sets the same bake side by side at each board's native disk
size. Every cell is an accepted capture or a gate run, never a
projection.

.. list-table::
   :header-rows: 1
   :widths: 18 14 28 20 20

   * - Board variant
     - native bake px
     - single bake (accepted capture)
     - one-time relief build
     - image gate (MAE / SSIM)
   * - S3 AMOLED 466
     - 400
     - 1265–1524 ms (2026-12-02, 864 albedo)
     - 2.9 s (2048×1024 DEM)
     - 6.68 / 0.908
   * - P4 4C 720
     - 650
     - 1558–1611 ms (2026-12-02, 2048 albedo)
     - 1.04 s (2048×1024 DEM)
     - 6.73 / 0.907
   * - Knob 360
     - 360
     - 617–624 ms (2026-12-02)
     - 642 ms (1024×512 DEM)
     - 6.45 / 0.907

The gate column comes from ``check_gate.py --target …`` runs on
2026-11-15 at the family HEAD. :doc:`The image gate <image-gate>` has
the per-board gate results.

Read the table as throughput per pixel, not as wall time. The knob's
620 ms at 360 px and the S3's ~1.4 s at 400 px run on the same silicon,
at 4.8 and 8.8 µs per pixel (fact 5). The P4 bakes 2.6× the S3's pixel
count in about the same wall time (fact 3). The
relief-build column scales with the DEM grid, as the **O(N_dem)** class
predicts: the knob's DEM has a quarter of the cells and takes a quarter
of the S3's build.

The 2026-12-01 bench read 30–60 % slower than the November captures
(the S3 at ~1.2–1.35 s, the knob at 991 ms; `issue #7
<https://github.com/ukos-git/moon-clock-esp/issues/7>`__). The S3 and
the knob built the whole app at the IDF debug default ``-Og``, and the
strip loop yielded a full tick after every strip. The moon component
now builds at ``-O2`` on every board, and the bake loops yield on a
200 ms budget (``moon_yield_budget``, :commit:`8a7ca46f`). The S3's
hourly bake (1265 ms) is back in the November range, and the knob now
beats its November capture.

The figure below draws the table as two charts. On the left, the
knob bar sits between the S3's and the P4's, and the P4 bar sits 2.3×
to the left of the S3's. On the right, the relief build tracks the DEM
cell count, the **O(N_dem)** signature. The P4 builds the same grid as
the S3 in a third of the time. The generator is ``docs/tools/gen_perf_variants.py``:
it quotes the device constants and re-reads ``perf_data.json`` for the
host row, so figure and table cannot drift apart.

.. figure:: ../_static/figs/perf_variants.png
   :alt: Two bar charts per board: time per baked pixel at native size,
       and the one-time relief build per DEM grid.
   :figclass: align-center

   **Left:** µs per baked pixel at native size (log axis), host C grey,
   S3 blue, P4 vermillion, knob violet. **Right:** one-time relief
   build (ms) per board, labelled with its DEM grid.

The per-step breakdown (host C)
-------------------------------

The figure below splits the host bake into its steps, one line per
step on log-log axes. Look at the slopes in the legend: the per-pixel
steps climb with size, the one-time shade-map build stays flat. The run
is ``moon_bench`` at 2026-04-15T12:00, ``-O2``, median of 5, on the
S3-asset build.

.. figure:: ../_static/figs/perf_steps.png
   :alt: Host step times against disk size on log-log axes; bake,
       rotate and re-project rise, the shade-map build is flat.
   :figclass: align-center

   Step time (ms, log) against disk size (px, log), one coloured line
   per step. The legend gives each step's measured log-log slope: about
   2 for a per-pixel step, about 0 for a one-time build.

The breakdown shows three facts about where the cost sits.

- **Geometry is free.** It measures ``0.0 ms`` (< 0.05 ms) for one ERFA
  series per frame. Against the bake, the ephemeris is a rounding
  error, so the choice of a cheap model (:doc:`the geometry
  <../science/geometry>`) costs nothing at this resolution.
- **The shade-map build does not depend on display size.** Its
  measured slope is −0.03, a rounding error, so it is **O(1)** in
  display size. It takes ~2.4 ms on the S3-asset build and ~12.5 ms on
  the P4-asset build, at every bake size. It builds the asset map
  (864×432 S3, 2048×1024 P4); the 5.2× time ratio matches the 5.6×
  pixel ratio. Only the re-project (0.3–3.0 ms host) grows with the
  display. :doc:`/project/history` records the light-sleep animation
  that used this pair on the device.
- **The rotate costs ~1/13th of the bake** (0.18 ms against 2.25 ms at
  400 px). The Q15.15 gather with its fused LUT (:doc:`rotation and the
  LUT <../implementation/rotate-lut>`) turns a baked frame to the
  observer view without a re-bake. On the S3 the same gather measured
  ~8 ms, 40× the host, again because of the PSRAM.

The A/B variants (host C)
-------------------------

The next chart compares three bake settings at every disk size. At the
400 px product size, **relief off saves 31 % and the display path
costs +24 %**, and the shape of the trade-off holds across the size
range. The run is host C, S3-asset build, same epoch, median of 5.

.. figure:: ../_static/figs/perf_ab.png
   :alt: Grouped bars of host bake time at seven disk sizes for three
       settings: relief on, relief off, and the display path.
   :figclass: align-center

   Bake time (ms) per disk size, three bars per size: blue the gate
   path (relief on), amber relief off, cyan the display path
   (``dark_zero=1`` with the neutral LUT). Each bar carries its value.

The display path is the product's backlit-night and soft-terminator
branch, and its +24 % has two sources. The backlit night side covers a
large fraction of the disk at a crescent, and each dark pixel runs the
``moon_backlit_night`` branch. The soft terminator adds a smoothstep at
the terminator. Those 24 % are what :doc:`the artistic pass
<../science/art-pass>` costs: ~0.17 s per 400 px frame on the S3. The
relief cache's 31 % is the cheap side of the trade. Its one-time
gradient-cache build (~1.3 s on the S3) saves ~2 s per frame of naive
DEM sampling at six loads per pixel.

The device pipelines (bench 2026-12-02)
---------------------------------------

The device runs three moon paths:

- **The static bake** at native resolution, on boot, wake, the day tick
  and the hourly producer's TF-miss path. It takes ~1.4 s on the S3,
  1.6 s on the P4 and 0.6 s on the knob. The PSRAM load-latency floor
  of the 864/2048 albedo sets these times (the per-variant table above).
- **The orbit re-bake**, at ~1.7–2.4 s (2026-12-01, before the ``-O2``
  build; not re-measured since).
- **The hourly refresh.** It keeps the old frame up the whole time
  (:doc:`the compute progress <../implementation/compute-progress>`).
  It sends no 0x51 traffic. After each strip the producer records how
  many rows are done, and the seconds arc shows that count. The
  finished frame lands as one atomic flush in the bright panel.

The figure below collects the device costs of the current firmware
from the 2026-12-02 bench. Each capture meets the on-device
verification standard: progress, timing, and zero failure lines. Look
at the bake bars against the cache-hit bars: a bake costs 0.6–1.6 s, a
TF hour-cache hit about a quarter of a second. The costs of the
removed spin, sweep and dusk pipelines are in :doc:`/project/history`.

.. figure:: ../_static/figs/perf_device.png
   :alt: Horizontal bars of device wall times: three static bakes of
       0.6 to 1.6 s, three relief builds, two cache hits and the fade.
   :figclass: align-center

   Wall time per frame or step (ms), one bar per capture, the board in
   brackets. Colours: blue per-frame bakes, cyan TF hour-cache hits,
   amber one-time builds, vermilion the brightness ramp.

The same bench put numbers on the hourly path, with
``CONFIG_TEST_HOURLY_FORCE_S`` (a cycle on each minute tick) and the
auto-wake hook for repeated warm cycles.

- **Hourly warm TF hits** land the frame in **209–263 ms** on the S3
  and **226–229 ms** on the P4, ~6× cheaper than the bake they
  replace. They depend on the ``new_moon_epoch_cached`` memoization.
  Without it, the cache-policy leg re-ran the old ~8.2 s new-moon grid
  scan every cycle and overran the 5 s producer budget every time (a
  bench-#44 catch).
- **The S3's cold cycle** (a miss, a bake and the write-through store)
  takes **1680 ms** for the whole cycle on a 1265 ms compute, inside
  the 5 s budget. The P4's takes **1971 ms** on a 1558 ms compute.
- **The one-time relief build** takes **2.9 s** on the S3, **1.04 s**
  on the P4 and **642 ms** on the knob. The knob's 1024×512 DEM has a
  quarter of the cells: the **O(N_dem)** signature.

The reveal-era numbers of the 2026-11-14 bench and the slower
2026-12-01 numbers are in :doc:`/project/history`.

The next figure draws this list as one picture, judged against the
producer's single budget constant (``HOURLY_BUDGET_MS``,
``components/ui/moon_ui.c``). Look at the dashed line: every live
outcome lands far to its left, and only the pre-memoization cycle
(the red cross) lands to its right. The generator is
``docs/tools/gen_perf_hourly.py``; it quotes the 2026-12-02 bench and
reads the budget line from the device's own constant.

.. figure:: ../_static/figs/perf_hourly.png
   :alt: Hourly refresh outcomes and static bakes on one log axis
       against the dashed 5 s budget; a red cross marks the pre-fix cycle.
   :figclass: align-center

   Wall time (ms, log) per outcome; the black error bar is the measured
   range. Blue is the S3, vermilion the P4, violet the knob. The dashed
   red line is ``HOURLY_BUDGET_MS`` (5 s); the red ✗ is the
   pre-memoization cycle.

The boot-path ladder
--------------------

The boot ladder is what the user waits for first. The hourly ladder
above is the steady state: what the most frequent refresh costs once
the device runs.

On the clocks, one core-1 producer takes the first frame. It publishes
the **newest stored hour** as the old frame. That is a q90 decode, not
a bake, and it is the only boot path that touches the SD bus. The live
now-frame bakes in parallel, and after each strip the producer records
how many rows are done, which the seconds arc shows. The finished frame
lands as one atomic whole-panel flush. With no card, the panel rests on
boot black. The knob has no SD socket. It keeps its saved frame
(``KNOB_UI_LAST_FRAME``) up, or hides the disk under the pre-frame
caption, until the fresh bake lands.

The device's own sources set the bound on the wait. The generator,
``docs/tools/gen_perf_boot.py``, parses the wait constants at figure
time from ``components/ui/moon_ui.c`` and ``sdkconfig.defaults.knob``.
The knob's constant is the ``CLOCK_NTP_TIMEOUT_MS`` pin in that file,
since the ``knob_time`` component dissolved in December 2026. The
generator quotes the 2026-12-02 bench beside the constants, so figure
and source cannot drift apart. Bench times count from the boot
producer's start.

- ``BOOT_CLOCK_WAIT_MS`` (**30 s**, a ``#define`` in ``moon_ui.c``)
  bounds the producer's wait for a trustworthy clock. The producer
  polls at 500 ms. Past the budget it exits **degraded**
  (``s_frame_stale``), and the day-tick re-bake is the backstop. A slow
  fix therefore costs one extra bake, never a black panel for more than
  the minute.
- The old-frame leg costs the ~**1 s** SD mount probe (on a card-less
  boot, paid once) plus the stored-hour decode. The old frame is up
  **318–323 ms** (S3) and **258 ms** (P4) after the producer starts.
  The cache policy (a cold new-moon search, 1.0 s on the S3) runs after
  it, so it never delays the old frame.
  After a fresh flash it misses by design, because of :ref:`per-version
  keying <calcver-keying>`.
- The now-bake is the plain bake: **1431–1524 ms** of compute on the
  S3, **1609–1611 ms** on the P4 and **617–624 ms** on the knob. The
  new-moon search (1.0 s S3, 0.72 s P4) and the event classification's
  full-moon search (2.0 s S3, 1.55 s P4) run before it. The now-frame
  lands **5.0–5.1 s** (S3, with a card) and **4.3 s** (P4) after the
  producer starts; the card-less S3 path was not re-measured. The
  knob's first bake lands **7.0 s** after boot.
- Demo mode boots without the producer (``#if !CONFIG_UI_DEMO_MODE``)
  and never touches the SD bus.

The figure below prices these legs. The left chart shows what the user
sees while the now-frame bakes:

- the old frame, after about 0.3 s;
- the card-less S3's boot black, after the probe timeout;
- the knob's saved frame or pre-frame caption, after about one 50 ms
  tick.

The right chart sets the boot paths against the 30 s wait line. Look
at the two "now-frame lands" bars. The bake itself is about 1.5 s. The
two lunation searches before it set most of the rest, and the old
frame covers that time.

.. figure:: ../_static/figs/perf_boot.png
   :alt: Two bar charts: the cost of what the user sees while the frame
       bakes, and the boot paths against the dashed 30 s clock-wait line.
   :figclass: align-center

   **Left:** landing-path cost (ms, log); blue the S3, vermilion the
   P4, grey the probe, violet the knob. **Right:** boot-path wall time
   (ms, log) against ``BOOT_CLOCK_WAIT_MS`` (dashed red); the dotted
   bar is the knob's Kconfig fix window.

.. _cache-footprint-perf:

The hour-cache footprint
------------------------

This axis is capacity: what one hour of moon costs the codec while it
flows, and what a full card month costs the card. The cache holds at
most ``TF_MAX_HOURS`` = **709** files, one synodic month of hourly keys
with slack. The worst case is therefore bounded by the encoder's own
out-buffer formula, ``S² + S²/2 + 1024``, which the code calls "the max
a valid cached file can be". Nothing here was measured on a card. The
real JPEGs at the default ``UI_MOON_TFCACHE_JPEG_Q`` = 90 are far
smaller than the bound. No instrumentation records their size, so the
figure states the bound and stops there.

- **The codec scratch is per frame, not per card.** The resident pair
  that the boot log prints ("ready: ... scratch=NN KB") is ``s_enc_in``
  (GRAY probe, ``S²``) plus ``s_enc_out`` (the out-capacity above). The
  two big buffers are allocated **lazily**: ``s_fetch_in`` (sized to
  the same out-capacity) and ``s_dec_rgb`` (3·S² RGB888). On the S3,
  an eager ``3·S²`` decode buffer starves the 8 MB board's slot floor
  and silently kills the card path on every boot. A cold folder never
  decodes, so that memory would be dead weight on the board that can
  least spare it (:doc:`the animation pipelines
  <../implementation/animations>`, the lazy-decode line).
- **A full card month is 709 files at each board's own resolution.**
  The raw decoded payload is **108 MiB** on the S3 (disk 400) and
  **286 MiB** on the P4 (disk 650). The on-card worst case, with every
  file at the encoder bound, is **163 MiB** and **429 MiB**. Both are
  far below any plausible card size. Eviction keeps only frames newer
  than the later of two floors: one synodic month back, and the
  new-moon floor the producers set (:doc:`the animation pipelines
  <../implementation/animations>`, *The TF hour cache*).
- **The knob never stores.** It has no SD socket, so every frame takes
  the bake path (the knob rows of the boot ladder). The knob appears
  only in the figure's footnote. The whole subsystem exists only with
  ``UI_MOON_TFCACHE=y`` (the default), so the figure shows the default
  build. :ref:`The write ladder <write-ladder-perf>` below covers how
  often the card is written: 48 media operations a day on the clock
  boards, zero on the knob. This figure prices what one card month
  costs; that one prices how often it is paid.

The figure below draws both sides. On the left, compare the solid
resident pair with the hatched lazy pair: the lazy decode buffer is the
largest bar on both boards. On the right, the raw month and the
on-card worst case stay in the hundreds of MiB. The generator,
``docs/tools/gen_perf_cache.py``, parses these values from the live
sources at figure time:

- the cap and the synodic window;
- the out-capacity formula and the decode-buffer comment;
- the ``MOON_PX`` pair;
- the ``UI_MOON_TFCACHE``/``JPEG_Q`` Kconfig values.

The card itself is only bounded, never touched.

.. figure:: ../_static/figs/perf_cache.png
   :alt: Two bar charts per board: the per-frame codec buffers in KiB,
       and one full card month of 709 hourly files in MiB.
   :figclass: align-center

   **Left:** codec buffers per frame (KiB, linear); solid bars are the
   resident encode pair, hatched bars the lazy pair. **Right:** one
   card month (MiB, log); hatched is the raw decoded payload, solid the
   on-card worst case at the encoder bound. S3 blue, P4 vermillion.

The interactive pacing ladder
-----------------------------

This ladder measures how often the device wakes itself, not how long an
event costs. Eight timers carry the product:

- the 10 ms LVGL adapter park and UI tick;
- the 50 ms moon tick, the rhythm of the compute strip loop (its
  per-strip row count drives the seconds-arc progress bar);
- the 50 ms WoM event consumer, the sleep side of the tilt wake. It
  reads one volatile flag per 50 ms while the QMI8658C is armed, and
  makes a static check while it is not. The interrupt, not this timer,
  is the wake;
- the 1 Hz idle trio (idle check, tilt monitor, seconds increment);
- the 1300 ms RTC interrupt poll.

The two shared rhythms are deliberate. The adapter park is the UI
tick's floor, and the sleep ladder beats at a single rate. Every other
timer holds its own slot, and the periods span two orders of magnitude,
from 10 ms to 1300 ms. Every value is **parsed from the live sources**
at figure time: the Kconfig-paced rows from their Kconfig, the rest
from their call sites. The ladder therefore cannot drift from the
firmware. The boot's bounded waits are on :ref:`the patience ladder
<patience-ladder-perf>` and in the boot-path figure.

The figure below draws seven of the eight timers; the WoM event
consumer has no row. Read the right chart as rates. The adapter parks
the LVGL task at 100 Hz. The moon tick lands at exactly 20 Hz, the
rate at which the compute strip loop's row count moves. The RTC poll
runs below 1 Hz. The generator is ``docs/tools/gen_perf_pacing.py``.

.. figure:: ../_static/figs/perf_pacing.png
   :alt: Two bar charts of the device's self-wake timers: their periods
       on a log millisecond axis, and the same rows as events per second.
   :figclass: align-center

   **Left:** timer period (ms, log), each row annotated with its source
   file. Blue is LVGL-side, violet the moon pipeline, amber the
   idle/sleep ladder, red the RTC poll; dotted rows are Kconfig-paced.
   **Right:** the same rows as events per second (1000 / period).

.. _patience-ladder-perf:

The patience ladder (how long a wait is allowed)
------------------------------------------------

This ladder measures deadlines: one-shot waits the firmware sits in
before it acts. The pacing ladder lists periods, things that repeat.
Eleven deadlines carry the product, spanning 1 s to 240 s:

- the drain witness gating on the panel mutex (**2 s**);
- the panel-io watchdog, which owns the true-stall case (**3 s**);
- the traffic hold's tail (**4 s**) behind its cap (**15 s**);
- the deliberate orientation press (**2 s**);
- the scan-retry gap (**1 s × 4 attempts**);
- the two NTP fix windows (**10 s** clock, **20 s** knob);
- the knob's join wait (**15 s**);
- the two budgets that the hourly and boot ladders measure against
  (``HOURLY_BUDGET_MS`` **5 s**, ``BOOT_CLOCK_WAIT_MS`` **30 s**).

Every value is **parsed from the live sources** at figure time. None is
measured on the bench, because none needs to be: they are the
firmware's own promises.

The figure's real content is the pairs. The drain-witness gate and the
orientation press are both 2 s, with opposite intent. The gate gives up
on a lost GPSPI completion so that LVGL can proceed; the function's own
log line reads "bus still busy >2000 ms (lost trans-done hand …)". The
press is a deliberate hold that the user times by feel.

The 2 s/3 s guard pair is the split the flush path's design keeps
apart. ``moon_flush_wait_cb``'s comment says the 2 s cap "only fires on
a genuinely stuck bus … the panel-io watchdog keeps owning the
true-stall case: still ``s_panel_mtx``-stuck, still 3 s" (:doc:`the
display pipeline <../implementation/display>`, ``flush-path.d2``).

The radio rows are the same waits that the :doc:`clock machine
<../implementation/clock-sleep>` shows as trust raisers. The boot fix
window is the 10 s spent inside ``clock_init`` before the panel wakes.
The knob's 20 s fix window is what the "last known" NVS arming races
against.

The figure below draws the eleven deadlines and then divides each by
``HOURLY_BUDGET_MS``. In the right chart, the panel-bus guards up to
the traffic-hold tail are fractions of a producer cycle (0.4–0.8×). A
stall response therefore costs less than one hour's refresh. Only the
15 s traffic-hold cap reaches 3×. The hourly budget sits at 1× and the boot
clock-wait at 6×. The radio waits take 2× to 4×, which is why the
syncs run on background tasks instead of the UI tick (:doc:`the
wake-freeze fix <../implementation/clock-sleep>`, *The wake paths*).
The generator is ``docs/tools/gen_perf_guards.py``.

.. figure:: ../_static/figs/perf_guards.png
   :alt: Two bar charts of every one-shot wait in the firmware: the
       deadline in milliseconds, and the same rows as multiples of the
       5 s hourly producer budget.
   :figclass: align-center

   **Left:** deadline (ms, log), each row annotated with its source
   file. Red marks the panel-bus guards, amber the human press, teal
   the radio, violet the two budgets; dotted rows are Kconfig-paced.
   **Right:** the same rows ÷ ``HOURLY_BUDGET_MS``, with the 1× line
   dashed red.

The brightness ladder (ramp vs single write)
--------------------------------------------

This ladder covers the panel's hardware brightness, the axis the sleep
machine lives on. Every state the display settles in is written through
the 0x51 family, the sanctioned ramp exception in :doc:`the display
pipeline <../implementation/display>`. A reader who knows its two
rhythms, the ramp and the single write, knows the whole sleep cost
model. As with the pacing ladder, every value is **parsed from the live
sources** at figure time.

The figure below follows the panel through awake, light sleep, deep
sleep and wake. The dim to ``UI_LIGHT_SLEEP_DIM_PCT`` (25 %) and the
wake ramp back are each ``UI_SCREEN_SWITCH_FADE`` (240 ms) long, in
``FADE_STEPS`` (12) discrete 0x51 writes 20 ms apart. The light-sleep
clock is not a panel write at all. It is the clock container's LVGL
style opacity, ``UI_CLOCK_ALPHA_PCT`` (20 %), over the already dimmed
panel. Deep-sleep entry is a single 0x51
(``moon_ui_panel_brightness_set(0)``, ~100 µs). That is one
transaction according to ``fade_ramp``'s own comment; the figure
annotates it rather than measuring it. The dim ramp starts from the
panel's tracked level (``s_panel_pct``). This is the #34 rule: a
re-entry never flashes brighter first.

The hourly refresh does not use this family: the old frame stays up
the whole bake, with zero 0x51 traffic (:doc:`the compute progress
<../implementation/compute-progress>`).

In the right chart, the two ramps share the parsed 240 ms and the two
single writes sit at the one-transaction floor. The 2400× spread is the
design: brightness animates, pixels never half-move. The generator is
``docs/tools/gen_perf_dim.py``.

.. figure:: ../_static/figs/perf_dim.png
   :alt: A brightness timeline from awake through light and deep sleep
       to wake, and the time to target of each transition on a log axis.
   :figclass: align-center

   **Left:** schematic timeline of panel brightness (%); the dots on
   the ramps are the twelve 0x51 steps, and each transition carries
   its real duration. **Right:** time to target per transition (ms,
   log): amber the two ramps and the deep-sleep write, blue the
   alarm/wake relight.

.. _static-footprint-perf:

The static footprint (how much memory)
---------------------------------------

This axis is bytes. It covers three resources, and their ceilings
caused both NO_MEM families. One ceiling is the 32 KiB SPI-DMA staging
cap. The other is the 64 KiB LVGL pool, which a panel-sized rotated
layer does not fit into. Every bar is **parsed or derived from the live
sources at figure time**:

- the allocators and ``MOON_PX`` from ``components/ui/moon_ui.c``;
- the 25-row double buffer from the vendored S3 BSP;
- the task stacks from their ``xTaskCreate`` sites;
- the LVGL pool default from the lvgl Kconfig (unpinned in every
  ``sdkconfig``);
- the flash assets from the three manifests.

Figure and sources therefore form one chain, as with the pacing and
brightness ladders. Runtime watermarks (free heap, largest block) are
the device's own ``heap internal/psram`` boot lines, and this page does
not repeat them.

The figure below draws the three resources side by side, one chart
each; the text after it walks through them.

.. figure:: ../_static/figs/perf_mem.png
   :alt: Three stacked-bar charts per board: the PSRAM working set, the
       internal-RAM pool and stacks, and the flash moon assets against
       their partition.
   :figclass: align-center

   **Left:** PSRAM working set (KiB), one stacked segment per buffer;
   the hatched violet top is the rotated layer. **Middle:** internal-RAM
   pool and task stacks (KiB); dotted means a PSRAM stack. **Right:**
   albedo (amber) and DEM (blue) against the outlined partition.

In the left chart, the clocks carry three moon buffers: ``s_frame``
(gray), ``s_rgb`` (RGB565) and the hourly bounce ``s_hourly_gray``,
sized ``MOON_PX² × {1,2,1}``. The P4 pays 2.6× the S3 for its 650 px
disk, and its MIPI draw buffers come on top. The hatched bar is the
rotated root's panel-sized layer. It exists only while the screen is
rotated, and it comes from the clib malloc because the 64 KiB LVGL pool
cannot hold it. The knob instead double-buffers the full 360² square.
``moon_ui.c`` is excluded from the knob build, and the knob's working
set lives in ``knob_ui``.

The middle chart holds the static LVGL pool and the task stacks. The
one task with a ``MALLOC_CAP_SPIRAM`` stack (``moon_event``) is
dotted, because it is not internal-RAM debt. The knob producer's stack
is in internal RAM (the tick-ISR flash-write family,
:commit:`d7edb36f`).

The right chart sets the flash moon assets against their own partition
rows. The S3's 2 MiB DEM pushes the combined image to 94 % of its
2,560 KiB partition. The P4's 4 MiB combined image sits at 80 %. The
knob's half-axis DEM (1024×512) leaves it at 34 %, and the asset
pipeline's size guards keep that headroom. The generator is
``docs/tools/gen_perf_mem.py``.

.. _loudness-ladder-perf:

The ring's loudness (the alarm audio ladder)
---------------------------------------------

This axis is volume: what the ringing state costs the ear and the bus.
As with the brightness ladder, every value is **parsed from the live
sources at figure time**:

- the eight ``#define``\ s of :csrc:`components/ui/alarm_audio.c`;
- the header's ``ALARM_SOUND_COUNT``;
- the stop fade's ``vol -= 5`` step;
- the four ``loop_gen_all`` frequency arrays and ``ALARM_NAMES``.

The two pacing numbers, the ~46 ms chunk and the ~33 ms level spacing,
are plain divisions of parsed constants. Nothing here was measured on
the bench, because the ring is heard, not instrumented. The dB tick
labels are the curve line of the ``RING_VOL_FULL`` comment, read
literally.

The left chart of the figure below follows one player task through
two flows. The ring ramps from 0 to ``RING_VOL_FULL`` (75) over
``RING_RAMP_MS`` (2500 ms). Each ``CHUNK_SAMPLES`` (1024) boundary of
the blocking ``esp_codec_dev_write`` is a dot. The write is the
metronome (``portMAX_DELAY``, self-pacing), so the ramp needs no timer.
Each chunk computes its volume from ``xTaskGetTickCount()`` against
``ramp_ms``, and a new integer level arrives only ~33 ms apart. The
dashed hold is the loop until touch, one ``LOOP_MS`` lap per pass; its
duration is schematic. The stop fade is the code's exact staircase of
−5 per 10 ms (15 steps ≈ 150 ms), played as silence through the
drained DMA, followed by ``esp_codec_dev_close``. The preview is the
same machine with ``PREV_RAMP_MS`` (300) and exactly one pass; looping
is the only thing the ring adds.

The right chart draws the five baked loops as scores over one 1000 ms
lap, with frequencies and timings read from ``loop_gen_all``:

- the alternating A5/E5 two-tone;
- three 200 ms bursts of the 2 kHz square;
- the 880 Hz bell, with four amplitude-weighted partials under a
  350 ms exponential decay;
- the C5–E5–G5–C6 arpeggio;
- the 196 Hz church-bell strike, with its seven-partial inharmonic
  ladder (hum through the third upper partial, each with its own
  decay) — the loop the hourly church-bell rule rings.

They are baked
once at init into 5 × 22 050 samples × 2 B = 430 KiB of PSRAM, as the
boot log's own line says. On the knob the whole ladder collapses to
silence: the same header, five "Silent" names, and no codec to open
(:doc:`the knob <../devices/knob>`). The generator is
``docs/tools/gen_perf_audio.py``. :doc:`The alarm screen
<../ui/alarm>` sketches the state machine around it.

.. figure:: ../_static/figs/perf_audio.png
   :alt: The ring and preview volume curves over time, and the four
       baked alarm loops drawn as frequency scores over one second.
   :figclass: align-center

   **Left:** output volume (0–100, with the comment's dB labels)
   against time in ms; blue is the ring, violet the preview, grey dots
   the chunk boundaries. **Right:** each loop's notes over one
   1000 ms lap, labelled in Hz.

The device CPU (one-core shares)
--------------------------------

The CPU budget has the architecture's shape. The bake runs on a
dedicated core (core 1, the bake tasks), and the UI runs on core 0
(LVGL, touch and clock). A bake that starves the UI is therefore a
design bug, not a timing accident. The touch pipeline never sees a
bake.

The figure below shows the one-core shares the ``TEST_CPU_STATS_SEC``
probe measured on the 2026-12-01 bench (the task table in :doc:`the
architecture <../implementation/architecture>`). Look at the one long
bar: LVGL runs at 92–95 % of core 0 for about 2.5 s while the finished
boot frame is flushed as one whole panel. At rest both screens stay
under 7 %.

.. figure:: ../_static/figs/perf_cpu.png
   :alt: Horizontal bars of one-core CPU share: idle home and hub
       screens at 2 to 7 % on both clocks, and the S3's LVGL at 92 to
       95 % during the boot flush.
   :figclass: align-center

   CPU share of one core (%), one bar per measured state, IDLE tasks
   excluded; the black error bar is the per-second range.

The idle screens sit at 2–7 %, because the LVGL adapter's
``task_min_delay_ms`` floor parks the loop at ~93 Hz. Without that
floor, a ``vTaskDelay(0)`` yield makes the loop spin at 3500 Hz and
73–91 %; :doc:`the architecture <../implementation/architecture>`
records the fix.

The bake core shows a different shape. The boot producer
(``moon_boot``) holds core 1 for its whole run: the new-moon search,
the event classification and the bake. That run ends about 5 s after
it starts on the S3 and 4.3 s on the P4 (bench 2026-12-02). FreeRTOS books a task's run time when it blocks, so the probe
reports the whole run in one window. Core 0 keeps its 93 Hz loop
throughout.

.. _scheduler-ladder-perf:

The scheduler ladder (who outranks whom)
----------------------------------------

This axis is priority: when two tasks want the CPU at the same
instant, which one runs. Every dot is an ``xTaskCreate*`` call site,
parsed at figure time for its stack, priority expression, pinned core
and stack caps. The generator checks them against the kernel's own
constants:

- ``configMAX_PRIORITIES`` (25) from the IDF FreeRTOSConfig;
- the adapter's LVGL priority, stack and core from
  ``esp_lv_adapter.h``;
- the P4's stack override from :csrc:`main/main.cpp`, with its line
  number;
- the WDT and timer-daemon baselines from **both** generated
  ``sdkconfig.h`` files, in the clocks' and the knob's build dirs.

Because both headers are parsed, the figure also plots where they
disagree. The clocks leave CPU1's idle unwatched; the knob checks it,
with panic.

The ladder makes visible how the two families invert the render path.

- **The clocks put the producers above the renderer.** The core-1
  producers (re-bake, hourly, the boot producer) sit at
  ``configMAX_PRIORITIES − 3`` = 22, pinned to core 1. That is sixteen
  levels above the LVGL worker's 6. The renderer can afford to wait.
  The producer rebuilds the frame off-panel while the old frame or the
  boot black stays up, and the finished frame lands as one atomic flush
  (:doc:`the animation pipelines <../implementation/animations>`). This
  band prevents the bug class of a bake that an LVGL redraw could
  starve. The sky-event worker takes the band below, "below the bake
  tasks in priority" in the code's own comment. Its comment cites a
  parsed fact: IDLE1 is not WDT-watched on the clocks. The worker's day
  search (about 2 s on the S3) therefore can never trip the watchdog.
- **The knob puts the renderer above its producer.** ``knob_lvgl``
  (10) outranks ``knob_swap`` (7), which outranks ``knob_bake`` (5).
  The producer fills a back buffer that nobody waits on. The swap task
  edge-detects the producer's progress count and publishes, and the
  renderer is the foreground (:doc:`the knob display
  <../implementation/knob-display>`). The inversion is the sign flip in
  the right panel. It also lets the knob keep the producer deliberately
  **unregistered** from the TWDT (dotted edge; "its work never feeds
  the watchdog", says the code's comment). The swap stays a plain
  registered task ("a watchdog on it is a feature"). Because the CPU1
  idle check is on, with panic, on the knob, an unyielding scan still
  aborts the boot.
- **The radio tier is shared code, so its tie is shared too.**
  ``wifi_sync`` runs at priority 10 from the single
  :csrc:`components/ui/actions.c` call site on all three boards. On
  the knob it ties with the renderer (co-equal, time-sliced). On the
  clocks it preempts the LVGL worker (+4), which is why the wake path
  runs the sync on that background task instead of on the UI tick. The
  scan (5) sits below both renderers on both families.
- **The guard tier always runs but never disturbs.** It holds the
  panel-io watchdog (3, pinned to core 0), the alarm ring player (4),
  the two dial tasks and the power supervisor (4–5). All of them
  outrank IDLE (0) and rank below every renderer. They can always
  preempt the idle tasks,
  which the parsed 5 s TWDT baselines watch. A ring, a turn of the dial
  or a stuck-bus probe still never delays a frame.
- **One band belongs to no app task.** The ``esp_timer`` daemon shares
  the producer band by definition, not by coincidence:
  ``ESP_TASK_TIMER_PRIO`` is defined as ``(ESP_TASK_PRIO_MAX - 3)``. It
  is the only non-app task in the shaded band.

The right panel shows the same rows as headroom over each family's own
LVGL task: one subtraction, nothing new measured. Two tasks are not
drawn. The ``hang_watch`` probe's ``xTaskCreate`` sits under ``#if
CONFIG_TEST_HANG_WATCH``, a test hook that never ships. The knob's
alarm is a silent stub with no player task at all. The generator is
``docs/tools/gen_perf_sched.py``.

Other pages show the same task set from other sides:

- in prose: the task table of :doc:`the architecture
  <../implementation/architecture>`;
- wired (who spawns whom, who wakes whom, which chip each task asks):
  :ref:`the crew sketch <task-roster-arch>`;
- the memory each row commits: :ref:`the static footprint
  <static-footprint-perf>` above;
- the locks those tasks queue behind: :ref:`the guard ladder
  <guard-ladder-perf>` and its twin :ref:`the guards sketch
  <guards-arch>`. The clocks have two keys, the knob one
  reentrant-wrapped key, and no board has a queue.

In the figure below, the clocks' producers sit at the top of the left
column, and the knob's producer sits near the bottom of the right one.
The right chart turns that into one signed number per task. The clocks'
producers clear their renderer by +16, the knob's producer sits −5
below its own.

.. figure:: ../_static/figs/perf_sched.png
   :alt: The FreeRTOS priority of every shipped task on the clocks and
       the knob, and the same tasks as headroom over each family's LVGL
       task.
   :figclass: align-center

   **Left:** one dot per task at its priority (``pNN``), clocks in the
   left column, knob in the right; dot size follows the stack. The
   violet band is the producer band (22); a dotted edge marks a
   TWDT-unregistered task. **Right:** priority minus the family's LVGL
   priority.

The response ladder (how soon the user is noticed)
--------------------------------------------------

This ladder plots the human side: how quickly a finger, a tilt or a
dial detent becomes a visible change. The pacing ladder plots the
device's own heartbeat and the patience ladder its allowed waits; this
one completes the set. Ten rows span 3 ms to 2 s on one log millisecond
axis, and every value is parsed from the live sources at figure time:

- the knob encoder's ``ENC_POLL_MS`` poll. ``pdMS_TO_TICKS(3)`` lands
  at one tick, 10 ms, at the knob's parsed ``CONFIG_FREERTOS_HZ``, and
  the row notes that;
- the debounce pair behind the poll;
- the 20 ms ``dial_task``;
- the single ``CONFIG_LV_DEF_REFR_PERIOD`` read timer that every touch
  path shares;
- the 10 ms UI tick;
- the 2 × ``UI_SCREEN_SWITCH_FADE`` navigation round-trip;
- the three human-scale rows.

The figure's real content is a race between two input paths. The
knob's dedicated encoder chain (poll, ``ENC_DEBOUNCE`` 2-tick streak,
``dial_task`` consume, 33 ms repaint) is the only input path in the
family that is faster than the LVGL read timer. Every touch on both
clocks is detected no sooner than ``CONFIG_LV_DEF_REFR_PERIOD``. The
generator parses that value from **all three** generated headers and
asserts they are equal, re-verifying the one-beat claim of
``input-chain.d2`` at figure time. On the P4 that timer is the whole
story: the GT911's INT is NC, so nothing wakes it early.

The three teal rows are the same 2000 ms with three different intents.

- The code states the 90° step's visible cost in its own sentence:
  "the 1 s window lags the step changes by ~1 s, and the sustained
  confirmation needs a second ~1 s on top". The row is derived as ``2 ×
  ORI_SAMPLE_MS × ORI_WINDOW``.
- The wake needs two consecutive above-bar samples at the 1 Hz
  monitor.
- The press is the one wait the user owns. It is the same constant as
  on the patience ladder, drawn here with human intent.

The right panel shows the same rows as multiples of the beat: one
division, nothing new measured. The encoder chain clears the beat at
0.09–0.61×. The beat row lands at 1× by definition. Navigation pays 15×
for its fade round-trip. Every human confirmation sits at 61×. No human
ever waits on the beat; the machine always waits on the human.

:ref:`The input chain <input-chain-ui>` describes the mechanism: who
reads the input, and how. :ref:`The silicon ladder
<silicon-ladder-perf>` below counts the same legs as asks per day
instead of wait time. The ``docs/tools/gen_perf_response.py`` generator
draws both panels of the figure below: the left chart reads as
latency, the right one as multiples of the beat.

.. figure:: ../_static/figs/perf_response.png
   :alt: Every detection-to-visible-response latency on one log axis,
       and the same rows as multiples of the 33 ms LVGL read timer.
   :figclass: align-center

   **Left:** detection-to-visible latency (ms, log), each row annotated
   with its source. Amber is the knob's encoder path, blue the shared
   LVGL beats, violet the fade round-trip, teal the human-scale holds;
   dotted rows are Kconfig-paced. **Right:** the same rows ÷
   ``CONFIG_LV_DEF_REFR_PERIOD``, with the 1× beat dashed.

.. _bus-ladder-perf:

The bus ladder (how many bytes cross the wire)
----------------------------------------------

This ladder counts the bytes one panel update pushes across the display
bus. It has nine rows, three per board:

- the full RGB565 frame that the atomic ``lv_refr_now`` sends (S3
  434,312 B, P4 1,036,800 B, knob 259,200 B);
- the hourly disk-only flush, ``MOON_PX``\ ² × 2 B (320,000 B against
  the P4's 845,000). The knob has no such row, because it has no SD
  socket;
- the single DMA transaction the bus really sees (7,456 / 72,000 /
  12,960 B). On the S3 it is one 8-row chunk of its 25-row strip; on
  the knob it is its 18-row internal-RAM strip.

The right panel shows the raw wire floor of the QSPI x4 panels: 4 lanes
× the parsed 40 MHz ÷ 8 = 20 MB/s. That gives the S3's whole panel
21.7 ms, the S3's hourly disk 16.0 ms and the knob's whole panel
13.0 ms. The generator parses the 33 ms beat they are compared with
from all three generated headers and asserts it equal. The P4
row is deliberately **not plotted**. Its MIPI-DSI lane rate lives in the
target-gated XC BSP, which is absent from the shared
``managed_components/`` tree, and inventing a number would make the
figure lie.

The figure's real content is the cap line. The transactions of both
QSPI boards land under the family's 32 KiB SPI-DMA cap, by
construction. The cap is ``SPI_LL_DMA_MAX_BIT_LEN = 1<<18``, in the
vendored BSP's own comment in ``esp32_s3_touch_amoled_1_75.c``.

- The S3's ``max_transfer_sz`` is the literal ``BSP_LCD_H_RES * 8 *
  BSP_LCD_BITS_PER_PIXEL / 8`` in the BSP source, and
  ``buffer_height`` is 25. The generator asserts that the chunk is no
  taller than the strip. A 25-row strip therefore streams as four
  CS-held chunks, each with its own small internal-RAM DMA bounce. This
  is the post-Wi-Fi NO_MEM fix of
  `issue #8 <https://github.com/ukos-git/moon-clock-esp/issues/8>`__.
- The knob's ``max_transfer_sz`` formula
  (``knob_board_display.c``) carries the clock board's lesson in
  its own comment.
- The P4's 72,000 B DPI transaction, the cited 50-row buffer
  (``moon_ui.c``, hatched), stands far above the line. Its bus has
  no such cap, which is why its 130-row strip height is "a pacing
  choice, not a hard limit" (in ``moon_ui.c``'s own words).

Every parsed constant carries its source file as a bar annotation.
The raw floor excludes the per-transaction command overhead: one queue
round trip per chunk, microseconds against the ~2 ms pixel time of a
strip.

This figure counts only the bytes that move. The bytes the hour cache
occupies on the card are in the footprint figure above. :doc:`The
display path <../implementation/display>` draws the staging geometry
that the transaction rows describe. ``docs/tools/gen_perf_bus.py`` draws
both panels, and the strip anatomy shares its constants with
``gen_strip_staging.py``. :ref:`The pixel ladder <pixel-ladder-perf>`
below counts the pixels those bytes carry, the currency the O(N)
statements use. :ref:`The storage ladder <storage-ladder-perf>` shows
the same bytes at rest in their partition rows.

In the figure below, look at the dashed red cap line on the left. Both
QSPI transactions sit under it; the P4's DPI transaction deliberately
does not. On the right, the S3 spends two-thirds of one read-timer beat
on its whole panel, and the knob a third.

.. figure:: ../_static/figs/perf_bus.png
   :alt: Bytes per panel refresh for all three boards against the 32 KiB
       SPI-DMA cap, and the raw QSPI wire time of one frame against the
       33 ms LVGL beat.
   :figclass: align-center

   **Left:** bytes per refresh (KiB), three rows per board: blue the
   full frame, violet the hourly disk flush, teal one DMA transaction.
   Dashed red is the 32 KiB cap, dotted means cited, italic means no
   such leg. **Right:** raw wire time (ms) against the dashed 33 ms
   beat.

.. _pixel-ladder-perf:

The pixel ladder (how many pixels every stage touches)
-------------------------------------------------------

This ladder counts the pixels that the bus ladder's bytes are moved
for. It is the axis the complexity section has priced everything in:
every per-pixel step is O(N), and here is N, drawn. Like the rest of
the family, the figure is fed by parses that fail with ``SystemExit``
when a source changes shape:

- the ``MOON_PX`` pair, with the ``MOON_R = MOON_PX/2`` shape;
- the strip and compute geometry (``MOON_STRIP_ROWS`` 25/130,
  ``MOON_COMPUTE_ROWS`` 10/13), with divisibility re-asserted as in
  the code's own ``#error`` guards;
- the P4's cited 50-row DPI buffer and the knob's compute rule of one
  row per progress step, both read from the comments that state them;
- the panel sizes, from the vendored BSP header, the generated
  ``CONFIG_BSP_LCD_TYPE_720_720_4_INCH`` and the knob's
  ``components/knob_board/include/knob_board.h``;
- the ``max_transfer_sz`` formulas, parsed from the vendored sources.
  The bus generator's chunk rule applies again: the S3's
  ``max_transfer_sz`` rows (8) may not exceed its ``buffer_height``
  (25);
- the knob's ``MOON_SIZE = KNOB_LCD_H_RES`` (its bake square is its
  panel), its ``s_buf[2]`` double buffer and its shared-home disk
  geometry, all parsed, not recalled;
- all three generated ``moon_consts.h``, with the albedo asserted to be
  2:1 equirectangular.

The one-DMA-transaction rows are the bus ladder's teal bars ÷ 2: the
same parses in a different currency. The relay sketch
(``docs/_graphs/buffers-relay.d2``) in :doc:`the architecture
<../implementation/architecture>` shows the same buffers in bytes,
under their locks.

The pixel view shows three facts that the byte view cannot.

- **The flush outruns the bake.** The whole-panel screen-switch flush
  touches 1.36× (S3) and 1.23× (P4) the pixels the bake has computed.
  The reason is that the clock row, the alarm row and the seconds arc
  cross the bus with every moon. On the knob the ratio is 1.00 by
  construction: ``MOON_SIZE`` is the panel, so the moon square is the
  screen.
- **The hourly refresh is the flush without the furniture.** Its teal
  bar is exactly the bake square (the bus ladder's 320,000/845,000 B ÷
  2). The hourly finish's ``lv_refr_now`` commits only the moon disk,
  not the screen, and the old frame stays up the whole bake. This
  disk-only geometry is what makes re-lighting the moon every hour
  affordable.
- **The relief wall is the ratio of asset to work.** Behind every frame
  stand packed relief cells worth 13.1× (S3), 5.0× (P4) and 4.0× (knob)
  the bake square. Yet the bake reads exactly one cell per pixel. That
  one load per pixel is what ranked decision 1 priced when it bought
  the relief gradient cache.

The figure below draws one published frame per board on the left. The
rows are:

- the bake square;
- the gray→RGB565 gather;
- the hourly disk flush (the bus ladder's violet bar ÷ 2);
- the whole-panel flush, with the moon image's share of it;
- the single DMA transaction;
- one compute step: one ``MOON_COMPUTE_ROWS`` strip, 4,000 px on the
  S3, 8,450 on the P4 and one row on the knob.

The knob has two *no such legs*: its bake
writes RGB565 straight into the back buffer, and it has no card. The
right chart is the pixel universe each bake samples from: albedo
texels, the relief pack with its factor over the bake, the bake square
and the panel. The generator is ``docs/tools/gen_perf_pixels.py``.

.. figure:: ../_static/figs/perf_pixels.png
   :alt: Pixel counts per processing stage for each board, and the
       source pixels behind one bake: albedo, relief pack, bake square
       and panel.
   :figclass: align-center

   **Left:** pixels per stage (log), board colours S3 blue, P4
   vermillion, knob violet, with teal for flushes and DMA transactions.
   Dashed bars are one compute step, dotted is cited, italic is no such
   leg. **Right:** source pixels (log); amber is the asset, grey the
   panel.

The head of this page gives the time these counts cost. The
:ref:`resolution funnel <sharpness-funnel-perf>` below gives the
fineness of the sources they gather from. The bus ladder above gives
the bytes they become on the wire. The storage ladder, next, shows
where those bytes live: the partition rows the blobs and the app sit
in, counted against their reservations.

.. _storage-ladder-perf:

The storage ladder (how many bytes lie in the flash)
----------------------------------------------------

This ladder covers the data side of the flash budget, row by row. The
app side belongs to :doc:`the binary chronology <binary>`. Every number
is parsed at figure time from these sources:

- the three partition CSVs;
- the three asset manifests;
- the on-disk ``moon_assets.bin`` blobs;
- the generated ``moon_consts.h`` headers;
- the two clock ``sdkconfig.h`` files;
- the ``spiffs/`` payload.

The left panel has ten occupancy bars, each the fraction of its
reservation in use. The right panel shows the ``moon_assets`` row, the
product's tightest budget, with the three what-ifs its CSV comments
keep. As in the rest of the family, nothing is recalled. The CSV
comments are **re-derived, not trusted**. The layout rule (u8 albedo,
int8 DEM) re-checks every byte figure they print. The generator
refuses to draw until comment and arithmetic agree. The check has
caught a real slip: a P4 comment gave a 2560-wide albedo as
"2,228,224 B", where its own numbers (5,373,952 total − 2,097,152
DEM) give 3,276,800.

The left chart shows what each data row holds:

- ``factory`` holds the live binary. These are the same files the
  drift gate checks, so binary.rst, its table and this bar form one
  chain.
- ``moon_assets`` holds the blob, stacked as albedo (amber) and int8
  DEM (orange).
- ``storage`` holds the 1,152-byte spiffs payload: the tracked
  ``alarm.txt`` and ``wifi_credentials.example.txt``, plus the
  gitignored ``wifi_credentials.txt`` that the image really bakes.
  On a clean checkout it is 1,136 B. ``settings.txt`` is asserted
  **absent**, because the app owns it at runtime.
- The knob's 64 K ``coredump`` ring is drawn in italic as *no bytes
  until a crash*. The space is reserved, not filled, following the
  bus ladder's *no such leg* precedent.

The right chart sets the ``moon_assets`` row against its ceiling tick
for the three shipped blobs and three what-ifs. The generator,
``docs/tools/gen_perf_storage.py``, also asserts that the root's
``FATAL_ERROR`` trio and the knob's copy of it still exist in the two
``CMakeLists.txt`` files. The figure is the docs-side twin of the
build-time guards, and it fails if one is removed.

.. figure:: ../_static/figs/perf_storage.png
   :alt: Occupancy of every flash data row per board, and the
       moon_assets row for the shipped blobs and three what-ifs against
       each board's row ceiling.
   :figclass: align-center

   **Left:** fraction of each partition row in use; app rows in the
   board colour, assets as albedo (amber) plus DEM (orange). **Right:**
   ``moon_assets`` bytes against the row ceiling (vertical tick in the
   board colour); hatched bars are cited from a CSV comment.

The data side shows three facts that the app-side budget cannot.

- **The tightest flash budget in the product is not the app.** The S3
  ``moon_assets`` row runs at **94.2 %**, with 151,040 B free under a
  2,621,440 B ceiling. The S3 app, by contrast, keeps 17 % free. The
  headroom
  is exactly the price of the next albedo width: 1024×512 − 864×432 =
  524,288 − 373,248 = 151,040 B. The next width in the root guard's own
  even-width set therefore fills the row **to the byte**. The figure
  asserts that equality, and at that width the guard's fit check
  becomes a hair trigger.
- **The DEM is the floor under every board.** The S3's blob is 85 %
  relief (2,097,152 of 2,470,400 B). That wall made the 16 MB chip a
  requirement (binary.rst's chronology). The P4's blob is a 50/50
  split, with a 2048×1024 albedo and a 2048×1024 DEM. The knob's DEM is
  halved to 1024×512 (524,288 B). One signed byte per grid cell is what
  lets the whole flash layout fit.
- **The knob's row is sized in advance for the clock's proven bake.**
  Its own 864×432 albedo plus the clock's 2048×1024 DEM would weigh
  exactly 2,470,400 B: the S3's shipped blob, to the byte. That is the
  whole meaning of the CSV comment "2560K is sized for the proven
  2048x1024-DEM bake too, so the table never has to change". The
  comment's own reason is that a partition change means a full flash
  on the bench unit. The figure re-derives the claim before trusting
  it.

The chip reservations close the ledger: S3 16384 K of 16 MB, P4
32768 K of 32 MB and knob 16384 K of 16 MB. All three comment totals
are re-derived from the rows. The rows leave the rest of each chip
unallocated: S3 11648 K, P4 18304 K and knob 9088 K. Each leftover is
re-derived as chip − 64 K prefix − rows. binary.rst's widening rule
therefore has the whole leftover to grow into on every board.

The two amber and orange segments are the same bytes that the
sharpness funnel samples per pixel and that the pixel ladder's relief
wall unpacks at boot. The hour cache, by contrast, stores baked output
on the TF card: a derived copy of what these rows make, not another
resident copy of them. :ref:`The write ladder <write-ladder-perf>`
below covers how often the firmware rewrites these media, from a
241,024-byte encoder bound down to an 8-byte NVS commit.

.. _write-ladder-perf:

The write ladder (how often the media are written, and how big one write is)
----------------------------------------------------------------------------

This ladder counts how often the media are written. The storage ladder
counts bytes at rest in the flash. The hour-cache footprint counts
capacity, and the bus ladder counts bytes the display moves. None of
them counts write frequency. This ladder counts scheduled flash writes
per day per board, and the size of a single write. It covers the four
media the firmware owns: TF card, NVS, spiffs and the coredump
partition. Nothing was measured on a card or in NVS. Every number is
parsed from the live sources or is arithmetic on parsed numbers, and
the generator's parsers fail when a source drifts.

- **The hourly producer causes the churn: 48 media operations a day.**
  ``UI_MOON_HOURLY_ENABLE``, ``UI_MOON_HOURLY_TFCACHE`` and
  ``UI_MOON_TFCACHE`` are all ``default y``
  (``components/ui/Kconfig``). The steady state is
  therefore one ``tfcache_store`` write-through per new hour
  (``components/ui/moon_ui.c``). That is the only store call site,
  and the parser asserts that it sits inside its ``#if
  CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE`` guard.

  Once the 709-file window is full, ~24 eviction unlinks a day come on
  top. ``cache_floor`` (``moon_tfcache.c``) advances one hour per
  hour, so one file per hour falls below it, and the producers call
  ``tfcache_evict`` every hour (``moon_ui.c``). The store's
  own ``> 24``-hour gate (``moon_tfcache.c``, "one scan per day of
  new hours") only guarantees the scan when the producers are idle.

  ``meta.txt`` is rewritten at the new-moon crossing, **once per
  synodic month**, because ``tfcache_set_new_moon_floor`` returns early
  on an unchanged floor. Its own comment says "the meta rewrite only
  ever fires on the new-moon crossing". The second ``meta_write`` site
  fires once per fresh or wiped folder.
- **The most frequent write is the cheapest, and the RTC decides who
  pays it.** The NVS epoch snapshot runs every 15 minutes
  (``CLOCK_NVS_SAVE_INTERVAL_SEC`` 900, ``clock_sntp.c``). The code's
  comment says "one commit per quarter hour". The minute tick
  (``clock_interrupt.c``) is its only caller. That makes **96
  commits/day** of an 8-byte ``int64`` (``nvs_set_i64`` +
  ``nvs_commit``), plus one forced save per SNTP sync, on the RTC-less
  boards only.

  The whole ``clock_nvs_*`` family sits under ``#if
  !CONFIG_CLOCK_USE_PCF85063A`` (``clock_sntp.c``). The calling
  minute-tick branch lives in the RTC-less block of the same guard in
  ``clock_interrupt.c``. The S3's
  built ``sdkconfig.h`` defines the RTC, so **the S3's daily NVS bill is
  zero, compiled out**. The P4 (``sdkconfig.defaults.esp32p4`` pins
  ``=n``) and the knob (``sdkconfig.defaults.knob`` pins ``=n``; the
  board has no PCF85063A) each pay the 96.
- **On the knob, the clock is the only scheduled writer.**
  ``moon_tfcache.c`` is a ``UI_BOARD_SRCS`` member that the
  ``KNOB_BOARD`` branch empties (``components/ui/CMakeLists.txt``).
  The TF legs are not compiled, following the bus ladder's no-such-leg
  precedent.

  ``alarm.txt``'s writer (``clock_alarm_scheduler_write``,
  ``clock_alarm_scheduler.c``) has **zero call sites in the repo**.
  The file belongs to the spiffs image, not to the runtime.

  ``settings.txt`` has 2 comment lines and 7 key lines, 287 B computed
  from the asserted ``fprintf`` template. Only five settings-screen
  writers write it: the sleep-roller commit
  (``event_handler_cb_settings_sleep_roller_released``), the sleep
  kill-switch toggle (``event_handler_cb_settings_sleep_toggle_clicked``),
  timezone (``settings_tz_commit_value``), alarm sound
  (``event_handler_cb_settings_alarm_sound_commit``) and display trim
  (``event_handler_cb_settings_display_save``), all in ``screens.c``.
  The TEST settings demo (``main.cpp``) writes it too.

  ``wifi_credentials.txt`` is written only by the provisioning wheel's
  commit (``screens.c``, its single caller), at 87 B with a sample
  SSID. The knob's 64 K coredump partition (``partitions_knob.csv``)
  sees its first bytes on a crash. The coredump row that the storage
  ladder draws in italic as *no bytes until a crash* is a write target
  whose schedule is a flat zero.

The ladder shows three facts that the other ladders cannot.

- The most numerous write is the 8-byte NVS value: 96 operations a day
  per board, with a total payload under 1 KB/day. The hourly stores
  are 24× rarer but write up to 5.5 MiB/day on the S3 and 14.5 MiB/day
  on the P4 at the encoder bound. The real q90 JPEGs are far smaller,
  and no instrumentation records them.
- The same shared component bills two boards 96 commits a day and the
  third zero. One ``#if`` decides it, and three sdkconfig layers answer
  it differently.
- The knob, the board with the smallest screen, writes flash on a tap
  and on a crash, and on nothing else. Its largest media subsystem is
  excluded at CMake level, not disabled at runtime.

The human-paced writers (five screen actions, one provisioning commit,
one TEST demo) are call-site counts, not frequencies. They deliberately
add zero to the day bar.

The figure below stacks the scheduled writes per day on the left:

- the hourly store (24);
- eviction unlinks (~24 once the window is full);
- meta at the new-moon crossing (~1/synodic ≈ 0.03);
- the 15-min NVS epoch commit (96, RTC-less boards only).

The totals are S3 48, P4 144 and knob 96. The two zero legs are
annotated where their bars are missing (the RTC ``#if``, the
``KNOB_BOARD`` source exclusion). The right chart sizes one write
each:

- the 8-byte NVS value;
- the 87 B credentials write;
- the 287 B settings rewrite;
- the ~82 B meta rewrite (from both boards' asserted templates);
- the 64 K coredump partition bound;
- the encoder's file bound ``S²+S²/2+1024``: 241,024 B at 400 px and
  634,774 B at 650.

alarm.txt gets a zero stub: its writer exists in
``clock_alarm_scheduler.c`` but has no caller.

The generator, ``docs/tools/gen_perf_writes.py``, parses these values
from the live sources at figure time:

- the caps and the fprintf templates;
- every call-site count (1 store, 5+1 settings writers, 1 credentials
  writer, 0 alarm writers, 1 ``maybe_save`` caller);
- the Kconfig defaults;
- the ``CLOCK_USE_PCF85063A`` state across all three sdkconfig layers;
- the partition rows.

Nothing touches a card, an NVS partition or a spiffs image.

.. figure:: ../_static/figs/perf_writes.png
   :alt: Scheduled flash writes per day per board as stacked bars, and
       the size of one write per writer on a log byte axis.
   :figclass: align-center

   **Left:** scheduled writes per day, stacked by leg in the legend's
   colours, outlined in the board colour; hatched is eviction.
   **Right:** bytes per single write (log); the hatched encoder bounds
   are never a measured JPEG.

Other ladders count what this one does not:

- the bytes the display moves per refresh: the :ref:`bus ladder
  <bus-ladder-perf>`;
- the resident flash images: :ref:`the storage ladder
  <storage-ladder-perf>`;
- the 709-file card month as capacity: the :ref:`hour-cache footprint
  <cache-footprint-perf>` above;
- the contents and ownership of the spiffs files: :doc:`the SPIFFS store
  <../reference/spiffs-store>`.

.. _census-ladder-perf:

The build census (how many parts make each image, and how many are silent)
--------------------------------------------------------------------------

This census counts the parts each board's image is assembled from, and
how many of them compile to nothing. The binary chronology counts the
app's bytes and the storage ladder counts bytes at rest. The seam
sketch (:doc:`the build system <../reference/build-system>`,
``build-seam.d2``) draws the shape of the seam: one project, three
builds. The census counts the parts behind that shape. Every number is
parsed at figure time from these sources:

- the component inventory;
- the root ``CMakeLists.txt``, with its three pre-``project()`` blocks;
- the three dependency locks;
- the font tiers;
- the three build trees.

The figure has three panels.

- **Left:** one stacked bar per board of the components under project
  control. The same steel **shared-4** (``clock``, ``wifi``, ``moon``,
  ``ui``) sits under all three bars. On top come the app, the
  board-side pair, the vendored BSP, the five knob-native components
  and the registry set each lock resolves. The totals are 29 / 31 / 20
  parts. The IDF core
  set is target-specific and deliberately not counted.
- **Middle:** the seam's prices in lines of code. The knob build never
  compiles the four ``UI_BOARD_SRCS`` translation units (``moon_ui.c``,
  ``demo.c``, ``moon_tfcache.c``, ``alarm_audio.c``). They hold
  **~5,400** lines, and the figure prints the live count. Against them
  stand the knob's answers to the board-specific names:

  - the clock's 38-line ``board_display.c``;
  - the knob's ~520-line ``knob_board`` bring-up;
  - the ~30-line ``imu_stub.c``;
  - **0** in-tree lines for ``esp_codec_dev``, which is a real managed
    dependency.
- **Right:** who names what. The ``board``/``imu``/``esp_codec_dev``
  matrix is read from the four shared ``REQUIRES`` literals: ``clock``
  names ``board``, ``ui`` names all three, ``wifi`` and ``moon`` name
  none. Below it is the ``FONT_DIR`` branch, with one tier per build.

As in the rest of the family, the parsers assert the rules before the
figure draws:

- the three ``EXCLUDE_COMPONENTS`` blocks, both ``DEPENDENCIES_LOCK``
  pins and the ``KNOB_BOARD`` promotion all come before ``project()``;
- the KNOB branch still empties the four translation units;
- the three locks still differ per build: hosted never on the S3, the
  co5300 BSP never on the P4, the knob's seven name-for-name, sh8601
  never on a clock lock;
- the on-disk ``managed_components/`` holds the CI union: the S3 set
  plus the P4-only ``gt911`` and the knob-only ``sh8601``.

The figure is the docs-side twin of the seam's rules, and it refuses
to draw when one is removed.

In the figure below, the left chart shows that the shared-4 is
identical under every bar: the seam only moves the ends. The S3
carries the vendored AMOLED BSP in-tree; its managed name is shadowed,
and the 25-row patch lives there. The P4's bar changes through
``EXCLUDE_COMPONENTS`` instead. The vendored BSP and ``knob_board`` are
removed. The XC BSP, ``esp_hosted`` and ``esp_wifi_remote`` come back
as managed entries, so the managed part grows from 21 to 24. The
knob keeps the same ``board`` and ``imu`` components, which compile
their ``KNOB_BOARD`` rows (``knob_board`` + ``knob_include``,
``imu_stub.c``); the vendored S3 BSP is excluded from its tree.

In the middle chart, each amber bar is annotated with what answers it.
The ``esp_codec_dev`` row is a **zero** bar, following the bus
ladder's *no such leg* precedent. It is a real managed dependency in
``knob_board``'s manifest, under a ``target == "esp32s3"`` rule. (The
component manager's ``prepare_dependencies`` step runs before kconfig,
so a ``$CONFIG`` rule could not resolve there.) The name exists, the
early pass is satisfied, and zero in-tree lines compile. In the right
chart there are four filled cells, exactly the four answers the shared
tree must each provide. Below them are the three font tiers, 7 ``.c``
files each, asserted to have the same file names; ``FONT_DIR`` compiles
exactly one per build.

.. figure:: ../_static/figs/perf_census.png
   :alt: Three panels: components per board image as stacked bars, the
       lines of code the knob build drops against the lines that answer
       them, and which shared component names board, imu and
       esp_codec_dev.
   :figclass: align-center

   **Left:** components per image, stacked by family (legend below).
   **Middle:** lines of code per file; amber marks a file the knob
   never compiles. **Right:** a filled dot means that component's
   ``REQUIRES`` names the column.

The census shows three facts that the byte view cannot.

- **The knob drops ~5,400 lines and answers them with ~600, all
  inside the shared tree itself.** The dropped side is the
  four ``UI_BOARD_SRCS`` files. The knob answers each of them
  elsewhere. ``knob_moon_render.c`` answers the whole ~3,400-line UI, a
  ``"Silent"`` stub the audio, and nothing at all the TF cache and the
  demo (the knob has no SD socket and no demos). The answering side is:

  - the 38-line shared board surface ``board_display.c``, one surface
    for three boards, whose ``KNOB_BOARD`` row dispatches to
    ``knob_board`` + ``knob_include``;
  - the knob's own ~520-line bring-up in ``knob_board`` (SH8601 display,
    touch and dial);
  - the ~30-line ``imu_stub.c``;
  - a managed dependency, ``esp_codec_dev``, with zero in-tree lines.

  All of these are asserted name-for-name at figure time.
- **On the P4, a managed set grown to 24 makes up for the excluded
  names.** The vendored S3 BSP and ``knob_board`` are
  ``EXCLUDE_COMPONENTS`` entries. Excluding ``knob_board`` keeps the
  knob-only managed deps (``esp_lcd_sh8601``, ``esp_codec_dev``) out of
  the P4 lock; a target rule alone could not, because the knob is an
  esp32s3 target. In the BSP's place arrives a whole radio stack: the
  XC BSP, ``esp_hosted`` and ``esp_wifi_remote`` (the remote C6) are
  lock entries, not tree entries. The target-gating is asserted both
  ways: hosted never on the S3, co5300 never on the P4, sh8601 never on
  a clock lock.
- **The clock's whole named "board" is 38 lines, and the purest cost
  of the early pass compiles to 0.** ``clock`` and ``ui`` list the name
  ``board`` in ``REQUIRES``. A 38-line component over the BSP answers
  it, and its ``KNOB_BOARD`` row dispatches to ``knob_board`` +
  ``knob_include``. ``esp_codec_dev`` is the limiting case. The name
  must exist for the requirements pass (build.cmake sees neither
  project variables nor ``CONFIG_`` symbols). On the knob it exists as
  a managed dependency whose objects never link on the codec-less
  board. The smallest unit the seam trades in is a name, not code.

The census is the ledger behind the seam sketches. ``build-seam.d2``
(:doc:`the build system <../reference/build-system>`) shows where the
names resolve. ``build-flash.d2`` (:doc:`build and flash any board
<../devices/build-and-flash>`) shows what the command carries. The
census counts how many parts each image assembles from. The knob's
answers are the only segments that compile to nothing.

.. _sharing-ladder-perf:

The sharing ladder (how many images compile each source)
---------------------------------------------------------

This ladder turns the census around and asks how many of the family's
twelve link images compile each source. The census counts the parts
each image assembles from. The twelve images are the three device
firmwares plus the host tools built per target: ``moon_sim`` ×3,
``moon_bench`` ×3 and the uisim ×3. The gate and the bench are one
``add_executable`` pair, configured once per target dir, so the host
alone compiles every moon source three times.

- **Left:** one bar per source or family of sources. The 17
  portable-core translation units (six maths files and eleven vendored
  ERFA files) are the only repo-owned files that reach the dotted
  "every image" line at 12/12. The vendored LVGL's 412 translation
  units (cited, hatched) stop at 6, because the firmwares and uisims
  link it and the sim and bench do not. The four ``UI_BOARD_SRCS`` top
  out at **2**.
- **Right:** the same model read per image. The generator recomputes
  the repo-owned translation units per link image from the rows and
  asserts them: S3 **50**, P4 **50**, knob **58**, each sim **20**,
  each bench **20**, each uisim **32** (+412 vendored).

Every count is parsed at figure time from
``components/moon/CMakeLists.txt``, ``host_sim/CMakeLists.txt``,
``host_sim/uisim/build.sh``, the four shared component ``CMakeLists``
and the knob's component listing. The parser asserts three things:

- The three core source lists must be **name-for-name equal**. This
  makes the "shared verbatim" invariant mechanical. If a host list
  drifts from the component list, the figure refuses to draw.
- The throwaway probes must stay off the build, and the two proven
  ones must also be tracked in git.
- The font tiers must have 7 files each, with identical names.

In the figure below, the left chart's colours say who owns each
source:

- blue: the portable core, the founding invariant and the only bar
  that reaches the line;
- light blue: the shared UI;
- slate: the clock-side device translation units;
- amber: the four the knob drops;
- violet: the knob's own 12 (the board-selected ``main_knob.c`` plus
  the eleven knob_* translation units);
- teal: the host tools' own files;
- grey: the cited 412-unit LVGL walk (``drivers/`` excluded, counted
  from the uisim's own find);
- a dashed ghost at zero: the throwaway probes.

The right chart sums the same rows per link image, never by hand:
three firmwares, three gates, three benches, three screenshot rigs.

.. figure:: ../_static/figs/perf_share.png
   :alt: Two bar charts: how many of the twelve link images compile each
       source, and how many repo-owned translation units each image
       holds.
   :figclass: align-center

   **Left:** images per source (0–12), coloured by owner (legend
   below); the dotted line marks "every image". **Right:**
   repo-owned translation units per link image, vendored LVGL noted
   beside the uisim bars.

The ladder shows three facts that the census's part view cannot.

- **The core is the only code in every image, and the figure guards
  it.** 17 of the 50 repo-owned translation units in a device image
  belong to ``components/moon/core``. They are six maths files and
  eleven public-domain ERFA files. They are the only repo-owned files compiled
  into all twelve images. The parser reads the core list from three
  places: the component's ``SRCS``, ``host_sim/CMakeLists.txt``'s
  ``MOON_CORE_SRCS`` and the uisim's ``build.sh``. It fails unless the
  three are name-for-name equal. The "shared verbatim" promise of the
  project instructions is therefore also checked whenever the figure
  is drawn.
- **The knob builds the largest repo-owned image, yet re-uses the
  least of its own code.** Its 58 translation units beat the clocks'
  50. The shared clock's whole 11-unit body compiles from the same
  ``components/`` tree, and the knob adds its 13 own files to the
  inherited core and UI. Yet the violet rows top out at **1**: nothing
  knob-owned compiles twice. The four ``UI_BOARD_SRCS`` that the census
  priced at ~5,400 lines reach only **2** images (S3 and P4). This
  mirrors the configuration ladder's finding: the smallest screen
  carries the biggest menu and the biggest single-use image.
- **Screenshots are the most expensive host artefact, and dead code
  costs exactly zero.** Each uisim panel compiles 32 repo-owned
  translation units plus the 412-unit vendored LVGL (cited). The docs'
  three panel sets therefore cost 1,236 vendored compiles. ``moon_sim`` and
  ``moon_bench``, which produce the image gate's numbers, link no LVGL
  at all. The throwaway probes (``dark_test.c``, ``newmoon_test.c``
  and the tz wave's ``viewport_test.c``) draw the dashed ghost bar at
  **0**. They are never linked, but each is tracked by git, called in
  code, and part of its own wave's commit. A stale gitignored
  ``pole_test`` ELF is all that remains of an even earlier probe.

The sharing ladder is the transpose of the census and the ledger
behind the surface sketch. :ref:`The surface in one picture
<c-api-surface>` names who calls each core entry; this ladder counts
how often each source is compiled. :doc:`The build system
<../reference/build-system>` shows where the lists live, and :doc:`the
knob display <../implementation/knob-display>` covers the 13
single-use files.

.. _config-ladder-perf:

The configuration ladder (how many choices each layer hands over)
-------------------------------------------------------------------

This ladder counts the options: the layer above the parts that the
build census counts. It has three panels:

- every ``config`` entry that the tree's ``menuconfig`` menus define
  across the three builds (left);
- who actually reads each entry (middle), which re-counts the census's
  silence for the menu;
- the layer the user owns, the eight keys of ``settings.txt`` (right).

A configuration option is the product's cheapest component and its
most numerous, and an option can be silent in four different ways.

**Left: what each menu hands over.** The shared 62 entries sit under
every bar: UI 45, CLOCK 9, MOON 2 and BOARD 6. The generator parses
every name from the five first-party Kconfigs. The knob does not re-declare the board
``choice``. The shared ``components/board`` menu carries ``BOARD_S3``,
``BOARD_KNOB`` and ``BOARD_P4`` plus the three ``esp_hosted`` registry
guards. On top of the shared entries, the S3 carries the vendored
AMOLED BSP's 12 options for **72**. They are hatched, because the file
is upstream's and counted, not curated. The P4 excludes that BSP by
name and lands at **60**. The knob adds 28 knob-native entries across
its five ``knob_*`` component menus to the 60 shared ones, for **88**.
The count is per file and name-for-name. The generator exits with
``SystemExit`` if any option is added, renamed or removed in any of the
ten Kconfig files.

**Middle: who reads it where.** The colours say who reads each entry:

- blue: read by code that every build compiles;
- amber: read only by the four ``UI_BOARD_SRCS`` and the clock's
  ``main.cpp``. The knob build never compiles those files, so these
  entries are silent on the knob;
- steel: names a CMakeLists guard (the ``MOON_ALBEDO_W`` fit check, the
  ``BOARD_S3`` mismatch check);
- dark-grey hatch: a key that no C reads at all. These are the three
  ``int`` esp_hosted manifest guards, whose only consumer is the
  registry's if-clause parser;
- pale-grey dots: read by nobody anywhere.

**23 of the 45 UI entries and 1 of the 9 CLOCK entries compile to
silence on the knob**, so 24 of the 61 entries the knob inherits are
clock-private. Five entries are dead letters across the whole repo:

- the two ``CLOCK_TIME_FORMAT_*`` entries. The 12/24 h choice is made
  at runtime, and no C reads them;
- ``UI_IMU_ROLL_OFFSET_DEG``, an obsolete rest angle that its own help
  text keeps only so existing sdkconfig files validate. It is stamped
  ``=0`` into all three live sdkconfigs;
- ``BSP_I2C_FAST_MODE``, the vendored BSP's I2C-speed option, read by
  no C outside the BSP it lives in;
- ``UI_DEMO_FULL_TOUR``.

Two entries never reach a menu. ``UI_DEMO_FULL_TOUR`` is hidden behind
``depends on UI_DEMO_MODE``, and the knob's ``KNOB_DEMO_PHASE_SEC``
behind ``depends on KNOB_DEMO_MODE``. Both parents are off in all three
configures, so neither entry is stamped into a live ``sdkconfig``. The
generator accepts that absence only when it can prove the gate is off
everywhere. Being absent does not make the knob's entry a dead letter:
``knob_ui`` honours ``KNOB_DEMO_PHASE_SEC``, so it stays blue
in the ledger. Only **nineteen** UI entries are read by code every
build compiles. The most surprising of them is ``UI_SCREEN_SWITCH_FADE``,
which the knob's own ``knob_moon_render.c`` uses to gate its
fade-to-black. The three observer-view entries are read by the knob's
own producer in ``knob_ui.c``.

**Right: the user's whole layer.** The user owns not dozens of options
but **eight keys** in ``settings.txt``, every one written by a screen:

- the two sleep timeouts, written by the shared sleep-roller commit
  (``screens.c``) and both clamped to 60..1800 s by the store's own
  ``SETTINGS_TIMEOUT_MIN/MAX_SEC``;
- the two **power-off kill switches**, which turn each timer off
  entirely. The shared toggle (``screens.c``) writes
  ``idle_timeout_enable`` on the light-sleep screen and
  ``deep_sleep_countdown_enable`` on the deep-sleep screen;
- the timezone (``screens.c``);
- the alarm sound (``screens.c``), whose range is asserted against
  ``ALARM_SOUND_COUNT`` 5;
- the display trim for the wall mount (``screens.c``), parsed and
  clamped to 0..359°, seeded from ``SETTINGS_DISPLAY_ROT_DEFAULT`` 0;
- the rendered body (``screens.c``), ``moon`` or ``mars`` -- the sky
  page's BODY roller; an unknown stored value falls back to the Moon at
  load (:doc:`multi-body <../implementation/multi-body>`).

The figure below draws the three layers side by side. Every number is
parsed at figure time, and the generator refuses to draw when:

- a Kconfig entry vanishes from a ``kconfig-*.inc`` fragment;
- a documented option gains or loses a reader against the
  classification;
- an entry appears in no live ``sdkconfig`` without a provably-off
  ``depends on`` gate;
- the twelve BSP options leave the fragments' documented-nowhere
  state;
- a guard key stops being ``int``;
- the seven keys of ``settings_store.c`` stop matching its save
  block.

.. figure:: ../_static/figs/perf_config.png
   :alt: Three panels: menuconfig entries per board as stacked bars, a
       per-menu ledger of who reads each entry, and a matrix of the seven
       settings.txt keys.
   :figclass: align-center

   **Left:** entries per board, one segment per menu; the hatched
   segment is the vendored BSP. **Middle:** entries per menu, coloured
   by who reads them (legend below). **Right:** one row per
   ``settings.txt`` key; a filled dot means the column's claim holds.

The ladder shows three facts that no other ladder can.

- **The menu is inverted against the product.** The smallest screen
  (the knob, 360 px) carries the biggest menu: 90 entries against the
  S3's 74 and the P4's 62. It adds 28 knob-native entries across its
  five ``knob_*`` component menus, while **24 of the 62 shared entries
  it inherits are clock-private** (amber). More than a quarter of the
  knob's menu compiles to nothing in the knob build.
- **Silence comes in four kinds.**

  - 24 entries are read only by the other build's files (amber).
  - 5 are dead letters that no file reads.
  - 2 are configure-time only: a CMake guard is their sole reader (the
    ``MOON_ALBEDO_W`` fit check, the ``BOARD_S3`` mismatch check).
  - 3 are read by no C at all. They exist to answer the esp_hosted
    registry's ``if:`` clauses.

  A Kconfig entry can be documented, configured and
  stamped into ``sdkconfig`` at the same time, and still be inert in
  four different ways.
- **The user's configurability is seven keys wide.** Everything else
  about the device is compiled in. Every key has a screen writer and a
  validated range.

The generator is ``docs/tools/gen_perf_config.py``. Its parsers read:

- the ten Kconfig files;
- the ``kconfig-*.inc`` fragments, including the
  ``BATTERY_DIV_NUM`` / ``_DEN`` shared-prefix idiom;
- the ``UI_BOARD_SRCS`` set from ``components/ui/CMakeLists.txt``;
- the ``CONFIG_*`` tokens of every ``.c``/``.h``/``.cpp`` under
  ``components/`` and ``main/``;
- the seeds and clamps of ``settings_store.c``;
- the five writer sites in ``screens.c``, whose line numbers are quoted
  live;
- the three live ``sdkconfig`` files.

It is the configuration sibling of :ref:`the build census
<census-ladder-perf>`: that one counts parts, this one counts choices.

.. _freshness-ladder-perf:

The freshness ladder (how old every shown number is)
----------------------------------------------------

This ladder plots how old every number on the panel may be when the
user looks at it. It mirrors the response ladder, which plots how soon
the user is noticed on the input side. It has eleven rows on one log
millisecond axis, and every timer is parsed from the live sources at
figure time:

- the 1000 ms seconds-tick timer and the 1300 ms clock-interrupt poll
  that own the digits. Each is annotated with the render beat, which is
  parsed and asserted equal in all three generated ``sdkconfig.h``
  files;
- the wall-minute reload that flips the alarm row's 24 h-boundary
  prefix (``actions.c``);
- the knob's 60 s gauge timer ("the cell moves on the minute scale, not
  the second", says the code's own comment);
- the 900 s NVS snapshot gate of the two boards without an RTC, forced
  on every SNTP fix;
- the SNTP correction interval (Kconfig-paced);
- the moon disk's hour-centre pin, the parsed ``hour * 3600 + 1800``
  offset, which the code itself calls "at most 30 min stale at the
  show";
- the hour cache's same pin on deterministic content ("byte-identical
  across boots and boards");
- the sky tint's calendar-day scan ("the one untinted bake
  self-heals").

Two rows have **no bar**. The Wi-Fi state has no timer at all, only
three on-demand kickoffs. The albedo/DEM blob is a pure function keyed
by calcver: it ages with the pipeline and is never stale.

The figure's content is the difference between refreshing and going
stale. The right panel shows the same rows as checks per day (86400 s /
cadence: one division, nothing new measured). Of ~156,000 checks a
day, the ~153,000 fastest re-derive the ephemeris, which is fresh by
construction. The only rows that can actually **age** are the ADC
(1,440/day), the radio (on demand) and the NVS snapshot (96/day). That
is why the P4 marks its one stale row. The unsynced clock sits at
``LV_OPA_50`` until a fix lands (:doc:`the chain of trust
<../implementation/clock-sleep>`).

The minute, hour and day bars are wall-calendar definitions, labelled
as such on the rows, not firmware constants. Hardware drift between
SNTP corrections is deliberately **not plotted**. It is the
32k-crystal bench question of :doc:`the P4 device page
<../devices/p4>`, and inventing a drift rate would make this figure
lie. The generator is ``docs/tools/gen_perf_fresh.py``. :doc:`The image
gate <image-gate>` is the host-side proof that the ephemeris rows show
the right values. :ref:`The capture grammar <capture-grammar-verify>`
is the device half, proving that the pipelines actually land them.

In the figure below, the left chart gives each shown value's worst age
and the right chart turns it into checks per day. The panel re-derives
the ephemeris ~153,000 times a day and polls the three things that can
age another ~3,000 times.

.. figure:: ../_static/figs/perf_fresh.png
   :alt: The worst age of every shown value on one log axis, and the
       same rows as checks per day.
   :figclass: align-center

   **Left:** worst age (ms, log), nine timed rows and two italic rows
   with no timer. Blue is the shared tick family, amber the knob's
   ADC, teal the time source, violet the moon family; dotted rows are
   Kconfig-paced. **Right:** checks per day (86400 s ÷ cadence, log).

.. _sharpness-funnel-perf:

The resolution funnel (how finely each stage can speak)
--------------------------------------------------------

This funnel counts how finely each stage can resolve the picture. The
other ladders count resources a refresh consumes: time, bytes, RAM,
watts. The bake samples the equirect albedo and the relief gradient
cache by **nearest neighbour**: one tap per output pixel, no filtering.
That is allowed only when the source is dense enough that a wrongly
chosen neighbour moves the picture by less than a pixel.

The bake's header comment justifies NN with a density number: "the
per-board equirect texture is >= 1 texel per screen px on the disk, so
NN is sub-pixel-accurate". This figure audits that claim and restates
it accurately. The density that holds is the disk **average**. The
disk centre is the worst place, because orthographic projection
stretches texels widest there. At the centre, the density dips below 1
for two of the six source legs. What actually guarantees sub-pixel accuracy is the
half-texel **pick error**, which stays inside the pixel on every leg of
every board.

The funnel narrows from left to right: panel, disk, source columns. The
NN tap lives at the narrow point. At the disk centre, one radian spans
exactly *R* screen px. (The bake's base direction is ``r = u*right +
v*up + w*E``, with ``w = sqrt(1 - r²)``.) The centre density of a
*W*-column source is therefore ``W / (2·pi·R)`` texels per screen
pixel. This **orthographic worst case** is pi/2 ≈ 1.57× below the
naive diameter average ``W / (4R)`` on which the comment's ">= 1"
rests.

Every value is parsed at figure time by parsers that fail with
``SystemExit``:

- ``MOON_ALB_W``/``MOON_ALB_H``/``MOON_DEM_W``/``MOON_DEM_H`` from all
  three generated ``moon_consts.h``. They are asserted equal to the
  widths the bake comment itself quotes;
- the ``MOON_PX`` pair from ``moon_ui.c``, with the ``MOON_R =
  MOON_PX/2`` shape assert;
- the knob's shared-home disk radius, parsed from
  ``knob_ui_set_disk_geom(150.0f, …)`` (``knob_moon_render.c``):
  150, not recalled;
- the panel sizes from ``BSP_LCD_H_RES``, the P4's generated
  ``CONFIG_BSP_LCD_TYPE_720_720_4_INCH`` and ``KNOB_LCD_H_RES``;
- the two NN rounding lines, asserted present in ``moon_bake.c``:
  ``int col = (int)(colf + 0.5f)`` and its row twin ``(int)(row_frac *
  alb_h + 0.5f)``. The pick-error bound is that half-texel rounding. If
  the sampler ever changes, the generator refuses to plot.

The six bars give the verdict at the centre:

- S3 albedo **0.69** (the comment's 1.08 is the Ø-average), S3 relief
  **1.63**;
- P4 albedo and relief both **1.003**, so the claim holds to 0.3 %;
- knob albedo **0.92**, knob relief **1.09**.

Three legs clear the bar at the centre, two miss it, and one holds by a
hair. The pick error is half a texel at centre scale, or ``pi·R/W`` px.
It is **0.73/0.31/0.50/0.50/0.55/0.46 px: all six sub-pixel**. That is
the accurate form of the comment's guarantee. The code comment says
exactly this, with the "ON AVERAGE" qualifier and the pick-error
sentence, and cites this generator. The same reasoning is why the gate
re-checks "the NN/bilinear and table/atan2 differences against the
Python model" after any change to the sampler. When a density number
is argued rather than plotted, the validated model is the backstop.

The figure below draws the funnel. On the left, every board narrows
from source to screen. On the right, compare each bar with the dashed
1.0 line: two albedo legs miss it, yet every bar's printed pick error
stays below one pixel.

.. figure:: ../_static/figs/perf_sharpness.png
   :alt: Source and screen widths per board, and source texels per
       screen pixel at the disk centre against a 1.0 line.
   :figclass: align-center

   **Left:** parsed widths in pixels or columns: grey panel, blue disk
   diameter, teal albedo, violet relief DEM. **Right:** texels per
   screen pixel at the disk centre; teal clears the dashed 1.0 line,
   red does not, and each bar prints its NN pick error.

The generator is ``docs/tools/gen_perf_sharp.py``. Related pages cover
the rest of the tap's story:

- the sampling itself (the displaced-normal Lambert, the +180° texture
  offset): :doc:`the lighting model <../science/lighting>`;
- the vectors that feed the tap: :doc:`the geometry chain
  <../science/geometry>`;
- the asset widths, as a reference table: :doc:`the moon constants
  <../reference/moon-consts>`;
- the bake time these taps cost: the work ladder at the head of this
  page;
- the count of pixels they fill per published frame: :ref:`the pixel
  ladder <pixel-ladder-perf>` above.

.. _taps-ladder-perf:

The tap ladder (how much human labour each screen costs)
--------------------------------------------------------

This ladder prices the finger: how many taps from the awake home screen
each screen of the ``ScreensEnum`` costs. The other ladders on this
page price the machine in milliseconds, bytes, watts and priorities.
The answer is three levels deep: the hub at 1, the ring at 2, the
subtrees at 3, and nothing deeper. Four screens the finger cannot reach
at all, because the machine loads them. The right panel prices the
product's only keyboard. A password costs **one press-and-release per
character** plus rounding, so you pay for the secret, not for the
keyboard.

The graph is not drawn by hand. The generator **parses the navigation
edges from ``screens.c``**:

- the home tap, ``event_handler_cb_home_tap``. It is registered on
  exactly the two home roots and opens the hub only while
  ``!clock_is_idle()``. The wake tap is deliberately a second tap;
- the unconditional ``ring[]`` table: 8 icons on every board, the
  clock entry first;
- the alarm screen's two ``user_data`` entries;
- the roller row that opens the wheel, and the wheel's exit;
- all ten bottom-exit buttons.

An **accounting rule** applies: any literal ``loadScreen(SCREEN_ID_*)``
in ``screens.c`` outside this set causes a ``SystemExit``. Unexplained
navigation therefore cannot appear silently. The four machine-only
views (alarm, transient sync, light-sleep, deep-sleep) become italic
**"no tap leg"** rows that cite their ``actions.c`` drivers. This
follows the bus ladder's *no such leg* precedent. You cannot tap into the alarm
view; you tap your way out of it (touch stops the ring and returns
home).

The per-panel bars are cross-checked against the **drift-gated
reachability matrix** of :doc:`the UI index <../ui/index>` (18/18/18).
The exact set of absent screens is asserted, and it is empty: every
board reaches all 18 screens. The knob's two sleep views are machine
rows too. The ladder loads the family screens as its last-lit frames
(``power.c``). It then dims the real backlight or runs the real
``esp_deep_sleep_start`` after them. On the knob a "tap" is a
dial-click; ``docs/_graphs/input-chain.d2`` shows who reads the finger.

**Depth never exceeds 3**: nothing in the product hides behind a fourth
tap. Everything the finger can reach is one of these:

- the hub (1);
- a ring icon (2);
- one of three leaves at level 3: the alarm screen's two entries
  (``settings-pomodoro``, ``settings-alarm-time``) and the wheel
  (``settings-wifi-password``).

The parser also asserts one fact the plot does not draw, and that fact
turns depth into a bill. **Every screen's bottom-exit button goes to
its BFS parent.** The parsed exit table reads:

- pomodoro and alarm-time exit to the alarm screen;
- the wheel exits to the scan screen;
- every other screen exits to the hub;
- the hub's central disk exits to home.

Going up therefore costs exactly what going down cost. A round trip to
any screen is exactly ``2·depth`` taps: 2 to the hub, 4 to a settings
screen, 6 to the wheel. ``settings-time`` has a bar on
every panel.

The right chart prices the wheel as a function of the password. It is
derived from the registers parsed verbatim from ``s_wheel_sets[]``:
letters and capitals have 26 slots, digits and symbols 25 each,
counted by ``strlen``, never by hand. There are three curves:

- lowercase only, ``N+1``. The wheel draws the letters register first,
  per the ``s_wheel_mode`` comment;
- one register hop, ``N+2``;
- alternating letters and symbols, ``1.5N+1.5``.

The register premium is half a tap per character. At a 12-character key
the three paths cost 13, 14 and 19 taps: **the per-character term
dominates, and the registers are rounding**. The cap pair is parsed,
not recalled: ``WHEEL_PW_MAX`` 63 (the commit guard) under
``MAX_PASSWORD_LEN`` 64, the firmware's own reject of lengths 0 and
≥ 64. The floor is therefore one character, and no 8-character minimum
exists anywhere.

In the figure below, the left chart shows every screen's depth on all
three boards at once, with no bar past 3. On the right, the three
password curves stay close together, and the vertical red line marks
the 63-character cap.

.. figure:: ../_static/figs/perf_taps.png
   :alt: Taps from the awake home to every screen on each board, and the
       taps needed to enter a password against its length.
   :figclass: align-center

   **Left:** taps from the awake home per screen (S3 blue, P4 cyan,
   knob amber); machine-driven views carry their italic driver instead
   of a bar. **Right:** taps to enter and commit an *N*-character
   password, one line per register pattern.

The generator is ``docs/tools/gen_perf_taps.py``.
``docs/_graphs/wheel-commit.d2`` on :doc:`the round keyboard
<../keyboard>` draws what one press-and-release is: the exact-box
hit-test, the sticky sector, and the rule that commits only in band.
:doc:`The UI index <../ui/index>` holds the matrix the bars are checked
against. :doc:`The knob display <../implementation/knob-display>`
covers the knob's dial-click path.

.. _assembly-ladder-perf:

The assembly ladder (how many objects every screen assembles, and what a visit pays)
------------------------------------------------------------------------------------

This ladder counts the population: the LVGL objects that exist at boot,
before a finger has touched anything. The ladders above price work:
the finger's labour, movement, bytes, milliseconds. The generator
counts the population from ``screens.c``. There are seventeen detached
roots and **265 object instances**, identical on all three boards.
``create_screens()`` (``screens.c``) builds them exactly once, inside
``ui_init`` (``ui.c``), before the first ``loadScreen``.

The ladder then prices the build-once model that makes visiting them
free. The code's own comment in ``screens.c`` is the contract:

   *"The widgets are created once (loadScreen never destroys them), so
   the pointers live here."*

The awake home **shows 17** objects; the other
248 are hidden. A screen visit costs **zero creations and zero
destructions**. ``loadScreen`` (``ui.c``) swaps roots, and the
sub-screens pay only an entry refresh.

The graph is not drawn by hand: the generator **parses the census from
the live sources**. Its parsers are also docs-side twins of the UI's
structural rules. They fail with ``SystemExit`` when a screen, a
ticker or a registry entry appears or vanishes.

* The 17 ``SCREEN_ID_*`` ids are read in enum order (``screens.h``).
  There is exactly one ``create_screen_*`` per id, and each is rooted at
  exactly **one detached** ``lv_obj_create(0)`` (layout contract 1).
  Bodies are brace-matched, not regex-sliced.
* ``create_screens()`` calls exactly those 17 creators in enum order,
  and ``ui_init`` runs it before ``loadScreen(SCREEN_ID_MODEM_SLEEP)``.
  Every object exists before the first frame.
* ``loadScreen`` contains **no creator call at all**. The build-once
  claim is asserted, not quoted: add a ``*_create(`` inside it and the
  figure refuses to draw.
* There are exactly 17 ``tick_screen_*`` definitions plus
  ``tick_screen_funcs[]`` (``screens.c``), in enum order.
  ``ui_tick`` (``ui.c``) dispatches **only the current screen**, so
  the sixteen off-screen roots tick zero times.
* Helper bodies are resolved **transitively**: the exit button is a
  container plus a glyph, the hub icon one label, the roller helper one
  roller. ``create_user_widget_clock`` counts toward the home. It is the
  single clock widget, called exactly once, from the airplane creator
  (layout contract 2). ``ui_clock_attach_to`` reparents it onto every
  moon root (``screens.c``).
* Object creation inside a loop is priced by the parsed bound:
  ``WHEEL_N_SECTORS`` 12 (``screens.c``), literal bounds, and the
  hub's ``sizeof(ring)`` loop at the parsed 8-entry ring table. **Any
  loop bound the generator cannot model causes a SystemExit**, so an
  unmodelled loop cannot ship a bar.
* The structural tables re-derive the tap ladder's own. There are
  exactly 10 ``settings_sub_screen_prepare`` exits and exactly 11 cases
  in ``settings_screen_refresh_for`` (``screens.c``, the 11
  sub-screens, no more). There are exactly **4** ``moon_screen_prepare``
  call sites (``screens.c``): the airplane, wifi,
  light and deep roots, which share the single moon image through
  ``moon_ui_create_image`` (``moon_ui.c``). The knob's P2 dial
  block creates **zero** objects; the dial cursor only restyles
  existing ones.

**The wheel is the bill.** One screen, entered once per provisioning,
assembles **150 of the 265 objects (57 %)**: 42 arcs, 49 containers and
59 labels. The 12-sector loop dominates (36 box arcs, 24 box dividers,
12 sector dividers), together with the 26 letters drawn twice (52
in/out labels). The wheel is not a roller either. The round keyboard is
assembled by hand from arcs and boxes, and the family's 14
``lv_roller`` instances all live on the list screens.

Everything else is small:

- the home has 17 objects (13 of them the shared clock widget);
- the hub has 11 (8 of them ring labels);
- the lightest screen, the alarm view, has 3.

The awake user of a home screen
sees 17 of the 265, so **under seven percent of the objects are ever
on screen at once**. That is what the build-once model buys. Paying for
all objects once at boot beats building and tearing down a screen per
visit, because the visit then costs nothing.

In the right chart of the figure below, the panels' bills are
identical. There is only one ``screens.c``, and the hub's ring table is
unconditional, with 8 entries on every board. Every board totals 265.
The ledger box states the lifecycle the parsers proved:

- 0 created and 0 destroyed per visit;
- an entry refresh on the 11 sub-screens;
- tick dispatch to the current screen only;
- four roots sharing one moon image.

The left chart sorts the screens by their object budget: the wheel's
bar dwarfs every other. Its loop-bound multipliers are parsed at
figure time, so the wheel's 150 is arithmetic over the parsed loop,
not a hand count.

.. figure:: ../_static/figs/perf_assembly.png
   :alt: Object counts per screen as stacked bars by widget class, and
       the identical total of 265 objects on each board.
   :figclass: align-center

   **Left:** objects per screen, stacked by class: containers slate,
   labels blue, arcs vermillion, rollers violet, the shared moon image
   amber. **Right:** objects per board, the dark segment being the
   hub ring labels; the box is the build-once ledger.

The generator is ``docs/tools/gen_perf_assembly.py``. Other pages
count what this ladder does not:

- the bytes each object costs: the **static footprint** above;
- the taps to reach any bar: :ref:`the tap ladder <taps-ladder-perf>`;
- what the LVGL pool charges when a bake, not the object population,
  draws on it: the
  render-path story of :doc:`the architecture
  <../implementation/architecture>`;
- who may visit whom: the reachability matrix of :doc:`the UI index
  <../ui/index>`.

.. _glyph-ladder-perf:

The glyph ladder (how many glyphs every panel carries, and what the rasters cost)
---------------------------------------------------------------------------------

This ladder counts the ink. The assembly ladder counts the objects.
Every word the UI shows comes from **seven faces** baked **three
times**:

- ``components/ui/fonts/`` (96/48/32 px) for the S3;
- ``fonts_p4/`` (148/74/50) for the P4;
- ``fonts_knob/`` (74/37/25) for the knob.

The 21 ``lv_font_conv`` files have identical ``lv_font_t`` symbol
names, so the tier is a CMake directory choice and no consumer ever
names a panel. The ladder prices what the 21 files carry: **238
glyphs in every tier**. They take **87 KiB of raw 4 bpp raster on the
S3, 222 KiB on the P4 and 47 KiB on the knob**. That is the same text
at three densities. It also prices what the firmware statically asks them to
paint.

Nothing in the bill is recalled. Every number is parsed from the 21
files and the two files that ask for fonts (``screens.c`` and
``styles.c``; a repo-wide scan for ``&ui_font_`` finds no other file).
The parsers fail with ``SystemExit`` on any mismatch:

* **Identity across tiers.** All 21 headers must parse to ``Bpp 4`` and
  ``--no-compress``, with ``--size`` matching the ``Size:`` line. All
  seven faces must share their Opts charset **byte-equal** across
  tiers, so only ``--size`` differs. A charset that drifts between
  tiers stops the figure.
* **The px triples** (96/48/32 · 148/74/50 · 74/37/25) are asserted
  **against the board pages**: ``devices/p4.rst`` and
  ``devices/knob.rst`` must still carry the literals the files bake.
* **Carried sets** come from the files' own ``/* U+XXXX */``
  annotations:

  - digits ``0-9 : -`` (12) and digits ``+ .`` (13);
  - the two SSID faces, the full printable 0x20–0x7E (95 each);
  - the weekday face, **derived from the two weekday tables
    themselves**: ``s_day_abbr`` in ``actions.c`` and
    ``ALARM_DAY_ABBR`` in ``screens.c``, plus ``-``. It is asserted
    equal to the 12 baked codepoints in both directions;
  - the icon faces, from the decoded UTF-8 of the ``GLYPH_*`` defines
    (escape bytes checked against their own ``U+XXXX`` comments).
* **Asked ⊆ carried.** The ring's per-board glyph sets, the xmark and
  the stopwatch must lie inside the solid and regular sets. Every
  character of the wheel's four ``s_wheel_sets`` registers (88
  distinct) must lie inside the 95 of the 32 SSID face. A register
  character outside it causes a ``SystemExit``. This is the charset bug
  the stopwatch define still records: *"was U+F9F2, absent -> a box"*
  (``screens.c``).
* **Ask counts.** ``screens.c`` has 46 references and ``styles.c`` 4,
  per face exactly 12/7/15/3/2/6/5 across the seven faces. The digits
  faces do most of the work; the weekday face serves two labels. The
  repo-wide scan refuses to draw if a third asking file appears. The
  knob and the clocks' main ask for **nothing**; they rely on
  ``screens.c``.

**The P4 pays for pixels, the knob for ink.** The P4's tier costs
**2.6×** the S3's, where the pure density square (720/466)² predicts
2.39×. The knob pays **54 %** of the S3's bill, where (360/466)²
predicts 60 %. 4 bpp rasters follow the square of density, but not
exactly: each glyph box is rounded at bake time.
The same-face pairs scale as expected: the 48 SSID face costs 34.0 /
78.4 / 20.4 KiB at 48 / 74 / 37 px.

The right chart of the figure below sets carried against asked, per
face. The weekday face is
**12 = 12**: the alphabet of "Mo-Fr", with nothing carried that the
tables cannot spell. The solid icons are **9 = 9** (xmark + the five
ring entries + stopwatch + the sleep-timer power-off + the church
bell). The 32 SSID face
holds its 88 register characters inside 95. The digits faces and the
48 SSID face have no static stub, because their content is formatted
at runtime (marked in italic).

No tier carries a glyph it never draws. The parsed per-board asked
sets are **3 · 3 · 3** on all boards, against carried sets of
**3 · 3 · 3**. The regular icon face is uniform across the tiers. The
ring's clock entry (``screens.c``) is live code on every board, so the
clock U+F017 is asked and carried everywhere.

In the left chart, compare the three bars of each face: the P4 bar is
always the longest, the knob bar the shortest.

.. figure:: ../_static/figs/perf_glyphs.png
   :alt: Raster bytes of the seven font faces in the three tiers, and
       the glyphs each face carries against the glyphs the firmware asks
       for.
   :figclass: align-center

   **Left:** raster bytes per face (log), one bar per tier: S3 blue, P4
   vermillion, knob violet, each labelled with its pixel size.
   **Right:** carried glyphs (grey dot) against statically asked sets
   (open circles); the bottom bars are the per-board totals at half
   scale.

The generator is ``docs/tools/gen_perf_glyphs.py``. Its parsers are
the figure-time twin of :ref:`the type sketch <type-family-ui>`. Other
pages price what this ladder does not:

- the objects these faces paint: :ref:`the assembly ladder
  <assembly-ladder-perf>`;
- the RAM the fonts cost at runtime: the static footprint above;
- the factory partition the rasters land in: :doc:`the binary page
  <binary>`, whose chronology already records the keyboard's widened
  font as a size event.

The per-board font statements stay with the board pages: :doc:`S3
<../devices/s3>`, :doc:`P4 <../devices/p4>`, :doc:`knob
<../devices/knob>`.

.. _silicon-ladder-perf:

The silicon ladder (how often each chip is asked)
-------------------------------------------------

This ladder counts interrogations: how many times a day each board's
firmware asks a chip for something while it is awake. The other axes
count bytes (bus, storage, writes, footprint) or waits (pacing,
patience, response, freshness). The pacing and patience ladders, and
the dark hours they price, cover sleep. Every bar is parsed at figure
time:

- the shared beat ``CONFIG_LV_DEF_REFR_PERIOD``, asserted **equal
  across all three** generated headers. It is also the LVGL indev read
  period (``lv_indev.c``), so every touch chip answers 2,618,181
  reads a day;
- the tilt monitor's 1 s ask, against the QMI8658C's parsed 1000 Hz
  ODR. While the panel is dark the monitor skips. The chip then sits in
  its own Wake-on-Motion mode (in-chip 128 Hz, zero host asks), and the
  tilt wake is the INT2 interrupt on GPIO21 instead (:doc:`the clock
  and sleep machine <../implementation/clock-sleep>`);
- the clocks' ``RTC_POLL_INTERVAL_MS`` 1300, which drives the
  expander-INT and PCF-CTRL2 double read;
- the encoder's nominal ``ENC_POLL_MS`` 3, clamped to one tick at the
  knob's parsed 100 Hz;
- the hour-centre epoch ``hour * 3600 + 1800``;
- the 60 s battery gauge;
- the day scan in the ``moon_event`` worker.

The ladder's two comparisons are gaps, not rates.

- **The 1000×.** The IMU streams 86,400,000 samples a day (the CTRL2
  "1000 Hz = 3" setting, drawn as a hatched chip-side ghost and never
  billed to a board). The firmware asks for 86,400. One sample in a
  thousand is read, and the departure model that wakes the device
  lives entirely inside that one in a thousand.
- **The 3×.** The dial's nominal 3 ms poll cannot exist at a 100 Hz
  tick. ``pdMS_TO_TICKS(3)`` is zero, and the code's own ``poll < 1 ?
  1 : poll`` clamp lands it at 10 ms. The nominal 28,800,000 becomes an
  effective 8,640,000. The response ladder prices what the user pays
  for that clamp; here it is priced as polls.

The right panel is the presence matrix. Filled dots are asked at the
printed rate. Open dots are **zero legs with a parsed reason**:

- the P4's IMU probe fails ("moon tilt disabled"); the P4 board page
  never mentions the chip, while the S3 page does;
- the RTC leg is compiled out by the three ``#if
  !CONFIG_CLOCK_USE_PCF85063A`` legs and the undefined P4-header macro;
- the knob's ``imu_stub.c`` answers ``false``;
- the knob's own sources have no RTC driver;
- the hour cache's whole module is on the ``KNOB_BOARD`` side of
  ``UI_BOARD_SRCS`` (four files, emptied; "no SD socket");
- the radio re-sync's airplane-screen gate is never reached on the
  knob.

The same 1.3 s metronome appears three times, with three different
meanings:

- on the S3, 66,461 two-read I2C interrogations;
- on the P4, a compiled-out timer callback;
- on the knob, a software minute tick with no chip behind it.

The figure does not draw three things: the alarm ring player, which is
event-driven (:ref:`the ring ladder <loudness-ladder-perf>` covers
when it runs), the ``esp_timer`` daemon's own housekeeping, and any
quiet sleep window. The bars are rates while awake. Every figure number fails with
its source:

- the CST9217 driver is lock-only (asserted in ``dependencies.lock``,
  with no address ever drawn);
- GT911 0x5D/0x14 and PCF85063A 0x51 are parsed from the on-disk
  headers;
- the four ``UI_BOARD_SRCS`` are parsed name-for-name from the
  component CMakeLists;
- the knob's zero claims are checked over the knob's own sources. The
  vendored ``managed_components`` package it never links is excluded
  by rule.

The generator is ``docs/tools/gen_perf_silicon.py``. :ref:`The crew
sketch <task-roster-arch>` shows which task holds each of these legs;
its amber arrows are these legs. :ref:`The bus ladder
<bus-ladder-perf>` gives what one interrogation costs on the panel bus,
and :ref:`the write ladder <write-ladder-perf>` what the card is asked
to write.

In the figure below, find the two gaps first: the IMU's hatched stream
standing 1000× above its asks, and the dial's hatched nominal standing
3× above its clamped poll. Then read the matrix on the right for which
board asks which chip at all.

.. figure:: ../_static/figs/perf_silicon.png
   :alt: Chip interrogations per day per leg and board on a log axis,
       and a presence matrix of which board asks which chip.
   :figclass: align-center

   **Left:** asks per day (log), one bar per board (S3 blue, P4 teal,
   knob amber). Hatched bars are chip-side or nominal ghosts, never
   billed; open dotted bars are zero legs with their reason.
   **Right:** filled dot asked at the printed rate, open dot zero,
   ``×`` leg not built.

.. _certainty-ladder-perf:

The certainty ladder (what each of the thirteen costs the finger, and buys against error)
------------------------------------------------------------------------------------------

This ladder prices the **twelve counterfactuals**: the keyboard methods
the round keyboard lab rejected or deferred. For each it shows what it
would have cost the finger and bought against error, on the corpus's
published numbers. The tap ladder prices only the wheel that won the
study.

The ladder makes the study's own trade, **certainty over speed**,
visible as one ratio. The wheel's wall-clock entry bill comes from the
report's own back-of-envelope estimate: 16 characters in 30–60 s ⇒
**16–32 CPM**. That is roughly **6.5×** slower than the corpus's
fastest published class (watch trace, 29–33 WPM ⇒ 145–165 CPM). It is
roughly **4.0×** slower than watch QWERTY tap (18–20 WPM ⇒ 90–100 CPM).
In return it has the one property no measured method has: a double
entry is structurally impossible, because a character commits only on
release.

Every bar is parsed at figure time from three tracked sources.

- **The dated record**, ``docs/research/circular-keyboard-alternatives.md``:

  - the 18–20/14–15 pair, the trace 29–33, and the Crownboard
    2.3 %/0.53 % pair;
  - the 37,370-volunteer 36.2 WPM/2.3 % phone anchor;
  - the CHI 2025 dwell ceiling;
  - the in-car "> 94 % for all methods";
  - the 0.7–1.5 s motion pair and its wall-clock pair;
  - the A–M table, whose verdict cells colour the bars.
- **The operable record**: the lab's ``CARDS``/``OFF`` tables, ranked
  and classed, with their Speed rows re-checked against the report's
  own numbers. The widget timings ``const T = 700`` / ``< 400`` /
  ``>= 400`` / ``/ 1000`` are re-read, and the ring geometry ``LARC =
  360 / 26`` is re-derived into the 27.7°/41.5° spans.
- **The shipped wheel**: ``WHEEL_SHARE``, the twelve groups
  name-for-name, the 25/25 registers, and the in-tree 400 ms dwell
  ``CONFIG_LV_INDEV_DEF_LONG_PRESS_TIME`` that seeds ``lv_indev.c``.

The fidelity notes that the docs pages owe the frozen mocks are
asserted **together** with the firmware's pairing comment. The lab card
and widget still draw ⊗/trash, while ``screens.c`` records the
:commit:`f8c8d95b` move to check-commit and xmark-discard. The ladder
refuses to draw while the RST notes and the firmware comment disagree
about it.

**The wheel's bar is a wall-clock band.** Two hatched ghosts sit beside
it and are never added to it:

- its own **motion-only floor**: 0.7–1.5 s per commit before aiming and
  settling ⇒ 40–86 CPM. Real glass could move the wheel toward it, and
  that is exactly the pending device check;
- the phone anchor (36.2 WPM ⇒ 181 CPM): the 2D ceiling when a panel
  can host a QWERTY. This is the finding-7 counter-evidence, and this
  35 mm disk cannot host one.

An open circle marks the report's own **"4–8 CPM" slip**. It implies
7.5–15 s per commit and follows from neither of the report's own pairs.
Both pages carry the corrected arithmetic, and the parser fails if
the gloss upstream ever becomes consistent.

The three SHIPs each give up a different part of the certainty.

- Multi-tap keeps the 30° target but drops the live preview (40–60 CPM,
  strictly between the wheel's bill and the tap band).
- Dwell keeps the preview and pays the CHI 2025 **ceiling** (100 CPM,
  drawn inside the watch-tap band, asserted).
- Auto-scan keeps the certainty but is serialised at the scan **floor**
  (60 CPM). It has the corpus's best measured errors (0.53–2.3 %,
  Crownboard).

The right panel prices the error side. The wheel's diamond is a
**structural zero**: double entry is impossible, and no real-glass
benchmark exists, so the cell is an italic note, not a number. QWERTY
carries its 14–15 % WER band. Every method the corpus never measured
is an open circle with its parsed reason. Two examples are the IMU
twist ("a twist *is* a roll change") and the T9 decode ("passwords
defeat the word list"). The in-car study's "> 94 %" accuracy note is the panel's
footer, not a row. Accuracy was never what set the methods apart; the
dial's case rests on glance and distraction. The two context ghosts
(phone 2.3 %, handwriting 25 % WER) are never added to a row's
evidence.

In the left chart of the figure below, bar colour is the recorded
verdict: KEEP blue, SHIP green, HOLD amber, REJECT red, EXPERIMENTAL
violet, v2 BOARD teal, INFEASIBLE grey. Range bars show measured bands,
and an edge tick marks the scan floor and the dwell ceiling. Three
ghosts are never added in: the wheel's 40–86 CPM motion floor, the
phone's 181 CPM, and the report's 4–8 CPM slip as an open circle. The
right chart sets the same thirteen against published accuracy
evidence.

.. figure:: ../_static/figs/perf_certainty.png
   :alt: Thirteen keyboard methods on two log axes: characters per
       minute on the left, published error percentages on the right.
   :figclass: align-center

   **Left:** characters per minute (log), coloured by verdict; open
   dotted stubs are rows with no published figure. **Right:** error
   rate (%, log); filled marks are measured, the diamond the wheel's
   structural zero, open circles unmeasured, grey ``×`` off-hardware.

The generator is ``docs/tools/gen_perf_certainty.py``. Other pages
cover what this ladder does not count:

- the shipped wheel's per-tap bill and the 63/64 cap pair: :ref:`the
  tap ladder <taps-ladder-perf>`;
- what the wheel's 150 objects cost at boot: :ref:`the assembly ladder
  <assembly-ladder-perf>`;
- which method supported which, and which constraint ruled each out:
  :ref:`the thirteen in one picture <thirteen-sketch-lab>`;
- the wheel's own commit machine: :doc:`the round keyboard
  <../keyboard>`.

The literature rows it converts are the HCI shelf of :doc:`the sources
page <../reference/sources>`.

.. _guard-ladder-perf:

The guard ladder (how many locks stand between the hands)
----------------------------------------------------------

This ladder counts the contention machinery: the objects that decide
which task goes first. The earlier ladders count a task doing
something: interrogations, bytes crossing a wire, allowed waits. The
generator counts the guards from the live sources. The app owns
exactly **three mutexes, two event groups, one task-notify pair and
four SEQ_CST fences, and zero queues**. The fences are the knob's
key-free publish hand-off. ``xQueueCreate`` never runs outside the
vendored BSP.

The wait-site bars tell the sharper story. All sixteen image-key takes
use ``portMAX_DELAY``: a publish block is a memcpy plus a gather, never
a bus access, so there is nothing to time out on. The panel key
carries the **entire timeout policy of the app**:

- the 2 s flush-wait gate;
- the 500 ms quiesce;
- the drain verify's audited hold without timeout;
- the watchdog's single bounded 3 s probe.

The drain hold measured ~53 ms on the 2026-11-15 bench. Behind a multi-strip flush the
witness always ends in the immediate heal (:doc:`the display pipeline
<../implementation/display>`). Against that hold the 3 s probe leaves
**~55× headroom**.

The graph is not drawn by hand: the generator **parses the whole census
from the live sources**. Its parsers are the gate: they fail with
``SystemExit`` when a guard appears, vanishes or changes its timing.

* There are exactly **3** mutex-creation sites (``moon_ui.c``
  and the knob's ``main/main_knob.c``), and **zero** ``xQueueCreate``
  in app code. The zero is an assertion, not an absence of evidence.
* All **16** ``s_rgb_mtx`` takes are ``portMAX_DELAY``. The
  ``s_panel_mtx`` take policies must match exactly the **multiset**
  ``[6x portMAX_DELAY, 2 s witness, 500 ms quiesce, 3 s probe]``. A new
  take or a retimed one stops the figure.
* The **one-way lock order** is asserted per site: no image-key take
  appears between any panel-key take and its give. The single function
  that takes both keys, ``moon_ui_screen_switched``, is checked for the
  sequential order ``b_panel_t < b_panel_g < b_rgb_t`` instead.
* The drain witness is pinned to the S3. ``moon_panel_drain_verify``
  is one take inside ``#if !defined(CONFIG_BOARD_P4)``, and the P4 leg
  is ``(void)site;``. The presence matrix therefore bills the S3 **10**
  panel takes and the P4 **9**. This is the same "same shared
  component bills zero, compiled out" shape that the write ladder draws
  for the RTC. The 9 drain call sites and their site strings are
  enumerated.
* The watchdog is pinned to its literals: the spawn line
  ``"panel_wdg", 4096, NULL, 3, &s_panel_watchdog, 0``, the
  ``xSemaphoreGetMutexHolder`` call that names the holder, the "PANEL
  IO STUCK" restart line, and the 2000/3000 ms defines.
* The knob's mux is pinned to **one** take site: the ``knob_ui.c``
  wrapper take behind the holder-and-depth guard ("NOT recursively
  takable", the non-owner guard). The shared-UI rungs' entry in
  ``power.c`` (``power_set_lvgl_lock``) rides the same
  wrapper. A raw take there would park the supervisor on its own
  non-recursive lock inside the seam's re-take, so the ladder is
  regression-asserted mutex-raw-free. The wrapper's **18 entries** are
  recounted across five files:

  - 7 in ``knob_ui.c``;
  - five in ``main_knob.c``: the park loop, the transient-WiFi arm, the
    two modem-sleep swaps and the alarm wake;
  - the dial;
  - the two seam legs;
  - the ladder's three rung legs.

  The seam is asserted
  **mutex-free**: the ``moon_ui_init`` seam carries no lock.
* The two event groups are pinned to their waits. ``WaitBits`` is
  bounded by ``pdMS_TO_TICKS(timeout_ms)``; callers pass 10000 from
  ``clock.c`` and ``actions.c``, and 20000/2000 on the knob. The join
  waits 8000 ms.
* All four fences sit in ``knob_ui.c``:

  - the s_pub publish fence (in ``bake_publish``);
  - the owner-clear of the producer's progress count (also in
    ``bake_publish``);
  - the observer re-gather's publish (the ``moon_regather`` path);
  - the swap reader's (in ``swap_task``).

  No row-count fence is needed: the seam reads only the completed-row
  count, never a partial prefix.
* The notify pair is at ``moon_event_classify_here`` and ``moon_event_task``.
* The compiled-out facts come from the build, not from prose:

  - four ``UI_BOARD_SRCS`` entries emptied by ``if(KNOB_BOARD)``;
  - the S3 header carrying ``CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH 1``,
    where the P4 header lacks the symbol;
  - the orbit gate unset in all three ``sdkconfig.h`` files (the ghost
    leg stays a ghost).

**The clocks hold two keys, the knob holds one, and nobody holds a
queue.** The image key is the wide bar, with sixteen sites that all
wait forever. The family's invariant, one atomic whole-panel
``lv_refr_now``, requires a publish block that cannot half-fail. Every
bounded wait in the firmware lives on the panel key, and all of them
exist for one reason: the wedge where a GPSPI DMA completion gets lost.
The drain witness turns that wedge into an audited hold, with ~60×
headroom against the ~50 ms heal the code states. The watchdog turns
it into a restart that names the holder.

The right chart of the figure below is the presence matrix: what is
compiled on each board.

- The two clock keys are ``x`` on the knob, because ``UI_BOARD_SRCS``
  empties ``moon_ui.c`` there.
- The knob's mux is ``x`` on the clocks, because their seam takes the
  BSP's panel path, not the LVGL task's own mutex.
- The adapter mutex is one app take on each clock (``main.cpp``,
  boot build, ``-1``) and absent on the knob.
- The three open circles on the ``xQueueCreate`` row show that the
  family hands off through fences and flags.

In the left chart, the solid violet bars are the forever waits and the
hatched red segments the bounded ones. Every hatched segment on a
mutex row sits on ``s_panel_mtx``. The red note prices the watchdog's
~60× headroom. The grey note records that the knob's one wrapper take
serves 18 entries.

.. figure:: ../_static/figs/perf_locks.png
   :alt: Wait sites per synchronization object, forever against
       bounded, and a matrix of which guard each board builds.
   :figclass: align-center

   **Left:** app-owned wait sites per object; solid is
   ``portMAX_DELAY``, hatched red a bounded timeout, each note parsed
   from the call site. **Right:** filled dot built and taken (count
   above), open circle zero, ``×`` not built on this board.

The generator is ``docs/tools/gen_perf_locks.py``. Other pages count
what this ladder does not:

- how often the guards are asked: the **silicon ladder** (the 33 ms
  indev beat prices the tasks that queue behind them);
- the waits they buy: :ref:`the patience ladder
  <patience-ladder-perf>`;
- the priorities that decide who wakes first: :ref:`the scheduler
  ladder <scheduler-ladder-perf>`;
- the relay that sequences the two keys: :ref:`the guards sketch
  <guards-arch>` and its twin :ref:`the crew sketch
  <task-roster-arch>`;
- the wedge these guards turn into bounded states: the witness family
  of :doc:`the display pipeline <../implementation/display>`.

The performance decisions, ranked
---------------------------------

The measured costs justify five performance decisions, ranked here by
how much they matter. :doc:`/project/history` records the decisions
that belonged to removed pipelines.

1. **The relief gradient cache** (:doc:`the C core
   <../implementation/core-c>`) is the largest single win. It takes the
   bake from ~3.3 s to ~1.3 s (S3, 466 px, the 2026-11 measurement) by
   turning six dependent PSRAM loads per pixel into one packed 2-byte
   load. That is worth ~2 s per frame on the S3. On the host, where
   loads are free, the same cache is worth the 31 % the A/B plot
   measures.
2. **The TF hour cache** (:doc:`the animation pipelines
   <../implementation/animations>`, :commit:`ce3c2e1b`). A warm hit
   lands the hourly frame in 209–263 ms instead of the ~1.4 s bake, ~6×
   cheaper. The ``new_moon_epoch_cached`` memoization keeps
   its cache-policy leg inside the 5 s producer budget.
3. **The dedicated bake core.** The producers run on core 1 at
   priority 22, the UI on core 0, so a 0.6–1.6 s bake never starves a
   touch. The old frame stays up while the producer works, and the
   finished frame lands as one atomic flush.
4. **The native bake** (``MOON_PX`` 400/650/360). The frame lands on
   the panel 1:1, with no up-scale step and no resample. It costs the
   full PSRAM-bound bake per frame, which the hour cache and the
   dedicated core make affordable.
5. **The 25-row strips and the 8-row chunks** (:doc:`the display
   pipeline <../implementation/display>`). This is the NO_MEM fix, and
   it is a throughput decision rather than a speed one. The 320 KB
   moon stream stages in 7,456 B chunks. The chunks fit the internal
   heap, even after a Wi-Fi session, and stay under the 32 KiB SPI-DMA
   cap.

The limit is the S3's bake, at ~1.5 s, and the product accepts it.
The alternatives (faster silicon, a smaller disk, a coarser relief)
would buy speed and lose physical correctness at this resolution. The
gate's numbers (:doc:`the image gate <image-gate>`) are the price of
the resolution. The job of the performance architecture is to make
that correctness affordable.

Where to go next
----------------

- :doc:`The binary-size chronology <binary>`: the other budget, the
  flash budget that keeps the app inside its partition.
- :doc:`On-device verification <device-verify>`: the accepted captures
  this page quotes.
- :doc:`The image gate <image-gate>`: what the bake time buys in
  correctness.
