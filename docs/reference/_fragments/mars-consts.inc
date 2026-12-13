.. NOTE: shared fragment — see kconfig-board-choice.inc for the conventions
   (no top-level headings, ../<section>/<page> :doc: targets).

The board-independent Mars constants, from the generated ``mars_consts.h``
(:doc:`multi-body <../implementation/multi-body>`; the drift check compares
these rows with the S3 header).
The per-target rows -- the albedo and DEM widths (864×432 on the S3 and the
knob, 2048×1024 on the P4) and the DEM bounds, which follow each bake's own
min/max -- live in each board's generated header, like the Moon's.

.. list-table::
   :header-rows: 1
   :widths: 30 18 52

   * - Constant
     - Value
     - Meaning
   * - ``MARS_POLE_RA_ICRF``
     - ``317.68143``
     - IAU 2009 Mars pole right ascension (deg)
   * - ``MARS_POLE_DEC_ICRF``
     - ``52.8865``
     - IAU 2009 Mars pole declination (deg)
   * - ``MARS_PRIME_MER_W0``
     - ``176.63``
     - Prime meridian W₀ (deg, the J2000 epoch value)
   * - ``MARS_PRIME_MER_RATE``
     - ``350.89198226``
     - Prime meridian rotation rate (deg/day)
   * - ``MARS_J2000_JD``
     - ``2451545.0``
     - J2000 epoch (Julian day)
   * - ``MARS_RADIUS_M``
     - ``3389500.0``
     - Mean radius (m) — the CGI kit convention, matching the Moon's
   * - ``MARS_POSANGLE_SIGN``
     - ``1.0``
     - Camera-basis handedness (east-of-north posangle)
   * - ``MARS_TEX_LON_OFFSET``
     - ``0.0``
     - Texture column-0 longitude offset (deg) — calibrated through the
       Olympus Mons anchor: the mosaic axis IS planetographic longitude
   * - ``MARS_DEM_STEPS``
     - ``254``
     - DEM int8 code range (−128..126)
   * - ``MARS_ES_A``
     - ``0.0``
     - Earthshine cubic coefficient A — zero: a pure dark side
   * - ``MARS_ES_B``
     - ``0.0``
     - Earthshine quadratic coefficient B
   * - ``MARS_ES_C``
     - ``0.0``
     - Earthshine linear coefficient C
