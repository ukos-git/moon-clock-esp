The device API
==============

.. brief:
   Reader: a developer working on the board-specific layers (UI, clock, Wi-Fi, knob).
   They already know: the core API (api-core), and which component owns which header.
   After this page they can: read every device symbol's full contract from its header comment.
   Page type: reference (generated).

Every entry below renders from the Doxygen XML (``doxygen Doxyfile`` →
``docs/_build/doxygen``), so the header comments in ``components`` are the
single source — this page is never edited by hand. The architecture and the
screen flow are explained at :doc:`the architecture
<../implementation/architecture>` and :doc:`the UI
<../ui/index>`; this page only lists the surface.

The moon UI (components/ui)
---------------------------

The display pipeline, the screens' shared state and the burn-in-free
switching contract:

.. doxygenfile:: moon_ui.h

The alarm sound table:

.. doxygenfile:: alarm_audio.h

The bake loops' yield budget (``components/moon``, device only; the host
simulator never includes it):

.. doxygenfile:: moon_yield.h

The clock (components/clock)
----------------------------

The UTC discipline (SNTP + the RTC seam):

.. doxygenfile:: clock.h
.. doxygenfile:: clock_sntp.h
.. doxygenfile:: clock_cb.h
.. doxygenfile:: clock_minute.h

The alarms and the wake sources:

.. doxygenfile:: clock_alarm.h
.. doxygenfile:: clock_alarm_scheduler.h
.. doxygenfile:: clock_interrupt.h

The sleep pipeline (light sleep, deep sleep, timers):

.. doxygenfile:: clock_idle.h
.. doxygenfile:: clock_timer.h

The runtime timezone table and the settings persistence:

.. doxygenfile:: clock_tz.h
.. doxygenfile:: settings_store.h

Wi-Fi (components/wifi)
------------------------

The credential handling, the provisioning flow and the link state:

.. doxygenfile:: wifi.h

The knob (components/knob_ui)
-----------------------------

The shared knob screen, the dial and the battery gauge:

.. doxygenfile:: knob_ui.h
.. doxygenfile:: knob_dial.h
.. doxygenfile:: knob_battery_ui.h

Where to go next
----------------

- :doc:`The Moon core API <api-core>`: the portable core these headers build on.
- :doc:`The system architecture <../implementation/architecture>`: which component owns which header.
- :doc:`The C API <c-api>`: the hand-written overview of both surfaces.
