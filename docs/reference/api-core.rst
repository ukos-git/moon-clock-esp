The Moon core API
=================

.. brief:
   Reader: a developer building against the portable moon core, on the device or the host.
   They already know: C, and which header carries which symbol.
   After this page they can: read every core symbol's full contract from its header comment.
   Page type: reference (generated).

Every entry below renders from the Doxygen XML (``doxygen Doxyfile`` →
``docs/_build/doxygen``), so the header comments in
``components/moon/include`` are the single source — this page is never
edited by hand. The narrative design contract, the surface sketch and the
per-parameter discussion live at :doc:`c-api`.

The three headers of the portable core
--------------------------------------

``moon.h`` — the geometry, the observer viewport, the bake, the constant-projection pair,
the relief cache, the rotation, the tone LUT and the fixed-point trig:

.. doxygenfile:: moon.h

``moon_event.h`` — the sky-event classifier (harvest, blue, super, micro, blood), the
per-pixel eclipse occlusion and the new-moon search:

.. doxygenfile:: moon_event.h

``moon_assets.h`` — the asset backend seam (device partition or host array):

.. doxygenfile:: moon_assets.h

Where to go next
----------------

- :doc:`The device API <api-device>`: the board-specific headers built on this core.
- :doc:`The portable C core <../implementation/core-c>`: how the core's pieces fit together.
- :doc:`The C API <c-api>`: the hand-written overview of both surfaces.
