The animation pipelines
=======================

.. brief:
   Reader: a developer working on the home's live motion: the orbit, the hourly
   refresh, the boot presentation, the fade.
   They already know: C, FreeRTOS tasks, the atomic-display rule.
   After this page they can: trace each live pipeline from trigger to the atomic show.
   Page type: explanation.

The home has three live pipelines, and all of them obey the
atomic-display rule (:doc:`the architecture <architecture>`) and the
panel-write discipline (:doc:`the display pipeline <display>`). A moon
clock spends most of its time waiting for the next minute, hour or
wake, so these pipelines run rarely:

1. **The orbit** is a response to the tilt sensor, not an animation.
   It re-bakes the viewport and shows one atomic frame per sustained
   pose change.
2. **The hourly refresh** redraws the moon once per hour. The old frame
   stays up for the whole cycle while the producer makes the
   current-phase frame, from a cache hit or a cold bake. During a bake
   the home screen's seconds arc shows the bake's progress (:doc:`the
   compute progress <compute-progress>`); the transient WiFi screen
   carries no arc (no arc during the sync, user decision 2026-11-28),
   so a bake that lands while it covers the home shows no progress bar.
   The finished frame lands as one atomic whole-panel flush in the
   bright panel. The refresh sends no 0x51 traffic.
3. **The fade** dims the panel on a screen switch, on light-sleep entry
   and on the wake ramp. It writes no pixels. It is the one
   hardware-brightness-ramp exception to the atomic-display rule
   (:doc:`the architecture <architecture>`).

Light sleep is a **static dim frame**. The panel drops to 25 %, the
clock to 20 % alpha, and the deep-sleep countdown is armed at the entry
itself (:doc:`the clock and sleep machine <clock-sleep>`).

At boot the home shows a **first frame** (*The boot's first frame*,
below, and :doc:`the compute progress <compute-progress>`). A core-1
producer, ``moon_boot``, puts the newest stored TF hour up as the old
frame when the card has one. It uses a neutral tint, because the
stored grays do not depend on the sky event. The live current phase
bakes in parallel, and the home screen's seconds arc shows the bake's
progress (the bar is visible only while the home screen is up: on a
boot with a failed sync, the transient WiFi screen — which carries no
arc, user decision 2026-11-28 — covers the home for the sync window,
so the progress is not shown). The finished frame lands over the old
one as one atomic whole-panel flush, and the bookkeeping commits
there.

With no card, or no stored hour, the panel rests on **boot black**
until the bake lands. This follows the brief's *"if no cache is
available, the display stays black"* (:doc:`the design history
<../project/history>`). The stored hours are not replayed in order:
only the newest one stands in. The TF card serves the hourly refresh
as the **hour cache** (below), and boot touches the SD bus only when
the TF leg runs. Demo mode boots straight to the static current phase,
because the producer is compiled out (``#if !CONFIG_UI_DEMO_MODE``).

The home's moon is plain LVGL, shown static. The motion pipelines that
existed before it (the free spin, the computed boot sweep, the dusk,
the looping boot movie of :commit:`7693bffa` and the black-and-white
quick phase disc) are described in :doc:`the design history
<../project/history>`, with their per-frame measurements.

**Burn-in is accepted.** The S3's AMOLED shows the moon in one place
for weeks, so a faint burn-in of the moon is likely over the device's
life. This is a settled product decision (:doc:`the design history
<../project/history>`). A burned-in moon counts as a feature rather
than a bug: the ghost is the clock's own subject, and it will likely
not disturb reading the display. Adding any anti-burn-in machinery (a
rotation, a pixel nudge, anything else) needs a new product decision
first.

The remaining pipelines share one shape. A *bake task* on core 1
produces frames off screen into the shared PSRAM buffers. The *tick*
(the LVGL task, every 50 ms) shows each published frame as one atomic
whole frame. Backpressure, where the bake waits for the display, keeps
the two from tearing a frame in half.

The hourly refresh (``UI_MOON_HOURLY_ENABLE``)
----------------------------------------------

Once per hour the moon redraws while the old frame stays up for the
whole cycle, with no fade and no black window. The clock, the alarm
row and the seconds keep running throughout. The new frame lands over
the old one as one atomic whole-panel flush (:doc:`the compute
progress <compute-progress>`).

The original brief asked for a fade: *"Update the moon hourly with a
fade to black, redraw and fade-in"*. The compute-progress change of
:commit:`ee4e3efd` replaced it. With a computed image present the
product stays on that image, and the compute shows in the seconds arc
instead.

The refresh is a producer/consumer split, like the deferred re-bake,
so the LVGL task never blocks on a bake. It has three roles, all in
``components/ui/moon_ui.c`` under the ``hourly`` banner:

* **The probe** (``moon_hourly_probe``) runs on the minute path
  (``moon_ui_day_tick``). It gates and arms the cycle: it records the
  hour-centre epoch and ``s_hourly_start``, and does no panel work. It
  fires when the on-screen hour (``s_baked_hour``) is no longer the
  current hour. It skips when the device is idle (light sleep), when a
  moon-less screen is active, when the orbit, a re-bake or another
  hourly owns the buffers, or when a screen-switch fade or 0x51 ramp
  owns the panel.
* **The tick legs** (``moon_hourly_service``, on the LVGL task) send no
  0x51 traffic. The start leg spawns the producer. Its gates park the
  spawn while a screen-switch fade or light-sleep ramp owns the panel.
  The done leg shows the finished frame as one atomic whole-panel flush
  in the bright panel. Because the old frame is up the whole cycle, a
  **TF fetch hit** and a **cache miss** land the same way. A producer
  that misses its 5 s budget (``HOURLY_BUDGET_MS``) leaves the old
  frame up, so there is nothing to restore. A late producer that lands
  after the deadline still shows on its own done leg.
* **The producer** (``moon_hourly_task``, core 1, 12 KB stack,
  latest-wins) fills a PSRAM bounce buffer. It asks the **TF hour
  cache** first. A hit costs a JPEG decode instead of a bake of ~1.3 s
  (S3) or ~2.4 s (P4), and it runs no strip loop, so the arc keeps
  showing real seconds. On a miss it bakes in strip chunks with
  ``moon_bake_progress``, which gives the same output as ``moon_bake``
  (:doc:`the compute progress <compute-progress>`). After each strip it
  publishes the number of finished rows under ``s_rgb_mtx``, and that
  count drives the seconds-arc progress bar. The baked frame is then
  stored on the card (write-through), with eviction.

The producer classifies the hour-centre instant once. That sets the
gray-to-RGB565 tint LUT and the blood-moon occlusion. It then publishes
``s_frame`` and ``s_rgb`` in one ``s_rgb_mtx`` block, and it never
touches the panel. A sleep entry mid-bake sets ``s_compute_stop``, and
the producer deletes itself before the publish, so the partial bounce
is never shown and never stored.

The sequence below shows the whole cycle role by role: who touches the
panel, who touches the card, and where the two legs land.

.. raw:: html

   <pre class="mermaid">
   sequenceDiagram
       participant MIN as Minute path (probe)
       participant TICK as LVGL tick (legs)
       participant P as Producer core 1
       participant TF as TF hour cache
       participant PN as Panel

       MIN->>MIN: gate (idle, moon-less screen, buffers busy, a fade owns the panel) then arm s_hourly_start
       MIN->>TICK: armed
       TICK->>P: spawn (latest-wins, 5 s budget) — the OLD frame stays up (no 0x51 traffic)
       P->>TF: fetch the hour-centre key (hour*3600 + 1800)
       alt card hit
           TF-->>P: stored gray JPEG (no strip loop, arc shows real seconds)
           P->>P: tint LUT, publish s_frame + s_rgb in one s_rgb_mtx block
           TICK->>PN: ONE atomic whole-panel flush in the BRIGHT panel, drain-witnessed
       else card miss (compute progress)
           P->>P: moon_bake_progress strip-chunked, rows watermark under s_rgb_mtx (the seconds arc sweeps it)
           P->>TF: write-through store + eviction (max of synodic-back and new-moon floor)
           P->>P: publish s_frame + s_rgb in one s_rgb_mtx block
           TICK->>PN: ONE atomic whole-panel flush in the BRIGHT panel, drain-witnessed
       else sleep entry mid-bake (s_compute_stop)
           P->>P: deletes itself BEFORE the publish — the partial bounce never shows
           Note over MIN,PN: wake re-arms the cycle (s_baked_hour never committed)
       else producer misses the 5 s budget
           Note over TICK,PN: nothing to restore, the OLD frame is still up
       end
       Note over MIN,PN: s_baked_hour + s_baked_event commit ON SHOW — a cycle that never shows stays due and self-heals on the next minute tick
   </pre>

The bake key is the **hour centre**, ``hour * 3600 + 1800``. It is
stable across boots and boards, so a card seeded by one boot gives the
next boot the byte-identical gray. The frame on screen is at most
30 min stale when it is shown. :ref:`The freshness ladder
<freshness-ladder-perf>` plots this bound beside every other one on the
panel, and it reads the 1800 s offset from the source when the figure
is built.

``s_baked_hour`` and ``s_baked_event`` commit *on show*. A cycle that
never shows therefore leaves the next hour still due, and the next
minute tick retries it.

**Sleep hand-off.** If a sleep entry lands mid-cycle,
``moon_ui_pause(true)`` sets ``s_compute_stop``. The producer deletes
itself before the publish, so the partial bounce is never shown or
stored; the watermark only ever describes the bounce buffer. The pause
also drops the pending legs before it pauses the tick. The panel keeps
the consistent old frame into the sleep screens. Because
``s_baked_hour`` was never committed, the wake's day tick re-arms the
cycle.

**Bench hook.** ``CONFIG_TEST_HOURLY_FORCE_S=N`` fires the full cycle
every N seconds while the home is active and not idle. It is the
acceptance test for the produce and show legs without waiting for a
real hour boundary. A cold card exercises miss, bake and store; a warm
card exercises the fetch.

.. _calcver-keying:

The TF hour cache (``UI_MOON_TFCACHE`` + ``UI_MOON_HOURLY_TFCACHE``)
.....................................................................

The cache keeps one small gray JPEG per hour on the TF card. The three
sketches below show it sealed, then the card and the producers in
detail. They answer four questions: what a warm hour is, where the
folder's key comes from, who may touch the card (never both producers
at once), and why a missing card is a normal path rather than an error.

.. graphviz:: ../_graphs/tf-hour-cache.dot
   :alt: The TF hour cache sealed: folder keyed by calcver/target/bakepx, the card with one gray JPEG per hour and a bounded ≈709-file window, the two core-1 producers single-caller by construction, the lazy first-producer mount, tfcache_ready false as the normal card-less posture
   :caption: The sealed view. It shows the folder key, the card, and the two core-1 producers, which never run at once. The first producer mounts the card lazily and pays the ~1 s card-less probe once. ``tfcache_ready()`` false is the normal, silent posture (missing card, failed mount, bad decode, card pulled mid-run): the refresh then bakes every hour, like the knob's card-less path.
   :align: center

.. graphviz:: ../_graphs/tf-hour-cache-card.dot
   :alt: The card opened: folder named calcver underscore target underscore bakepx, one hour-centre gray JPEG per hour stable across boots and boards, meta.txt whose resolution mismatch wipes the folder while its non-authoritative new-moon floor line never does, the bounded ≈709-file window agreed by list, store and evict
   :caption: On the card. The folder is ``/moon_cache/<calcver>_<target>_<bakepx>/``. The hour key ``hour·3600 + 1800`` makes the gray JPEG stable across boots and boards, so one card serves them all. A resolution mismatch in ``meta.txt`` wipes and recreates the folder; its non-authoritative floor line never does. The window floor is the newer of one synodic month back and the new-moon floor the producers supply, and ``list_hours``, store and evict all agree on it (``moon_tfcache.c``).
   :align: center

.. graphviz:: ../_graphs/tf-hour-cache-flow.dot
   :alt: The producers opened: the boot producer listing hours and taking only the NEWEST, the hourly probe holding off while it does, a fetch HIT tinting and publishing in 185–235 ms, a MISS baking then write-through storing, the lazy once-only mount and the not-ready normal posture
   :caption: The producers. The boot producer lists the stored hours and takes only the newest as the old frame, with a neutral tint and no playback in order. The hourly probe and spawn hold off meanwhile, so the two core-1 producers never run at once. A fetch hit tints through the LUT and publishes in 185–235 ms, landing atomically over the old frame (the hourly has had no black window since :commit:`ee4e3efd`). A miss bakes in strip chunks, with the rows watermark driving the seconds arc, then stores write-through so the next fetch hits. The boot producer ends with its final now-bake leg, which commits on show. Init runs once, driven by the first producer: a card-less boot pays one ~1 s probe, and the scratch stays resident (the decode output buffer stays lazy).
   :align: center

The folder is ``/moon_cache/<calcver>_<target>_<px>/``, and its name
carries the calculation version. The repo sets that version by hand
with commitizen: ``cz bump`` writes ``version = "x.y.z"`` into
``.cz.toml``, and the root ``CMakeLists`` reads that line as
``MOON_CALC_VER``. The ``git describe`` short hash is only the fallback
before a first bump. The first bump (0.1.0 → 0.2.0, :commit:`97d1ebd7`)
made the version line the live key. A deliberate version bump
therefore starts an empty folder, while ordinary commits leave the card
alone. A self-describing ``meta.txt`` wipes and recreates the folder on
any resolution mismatch (``moon_tfcache.c``).

Two rules bound the folder (the cache policy, :commit:`dabbf475`). No
more than one synodic month of hourly keys survives (~709 files). At
each new moon, everything older than that new moon is cleared. The
floor needs the ephemeris, which this module does not link, so the
core-1 producers compute it:

- ``new_moon_epoch`` runs a two-pass illumination scan and hands the
  hour key to ``tfcache_set_new_moon_floor()``.
- ``tfcache_evict()`` and ``tfcache_list_hours()`` apply
  ``max(synodic-back, new-moon)``.
- The floor is written to ``meta.txt`` as a non-authoritative line
  that never invalidates the folder. A boot without a trustworthy
  clock still prunes on the last known new moon.
- The hourly producer re-runs the scan and the eviction every hour, so
  a board that never reboots still prunes at the crossing.

:doc:`The performance comparison <../verification/performance>`
(*The hour-cache footprint*) gives the cost of the two rules per
board: the per-frame codec scratch (resident pair or lazy pair) and
the bounded worst case of a full 709-file month on the card.

The first producer to run mounts the card lazily. When the TF keys
are on, that is the boot producer: a card-less boot then pays ~1 s of
mount probe before the now-bake starts, with the panel on boot black.
Otherwise it is the first hourly refresh, and boot never touches the
SD bus. Every card failure (missing card, failed mount, failed decode,
a card pulled mid-run, a store error) sets ``tfcache_ready()`` false.
Boot and the refresh then bake on the device without a message, which
is the card-less path. A fetched frame runs through the same
``moon_gray565()`` tint LUT as a baked frame, so the cache and compute
paths give identical pixels by construction.

The boot's first frame
......................

At boot the panel shows the last known frame while the current one
computes. The brief (:commit:`dabbf475`) asked for this: *"on bootup,
during re-calculation of the current moon, all displays should show
all previously calculated frames as an animation and stop at the last
calculated frame that was stored on the TF card… If no cache is
available, the display stays black until the current moon phase is
calculated."*

The firmware shows the newest stored TF hour when the card has one,
and boot black when it does not. The live now-frame computes in
parallel, and the finished frame lands as one atomic whole-panel
flush. The old frame comes from storage: it is one hour off the card,
not an animation, so boot touches the SD bus only when the TF keys are
on. There is no ``moon_movie`` partition row and no movie Kconfig
option (the partition tables and :doc:`the build system
<../reference/build-system>`). The earlier flash-resident movie of
:commit:`7693bffa` is in :doc:`the design history
<../project/history>`.

The work is one core-1 task, ``moon_boot_bake_task`` (task name
``moon_boot``), with a 12 KB internal-RAM stack at the hourly/rebake
priority. ``moon_ui_start`` spawns it under
``#if !CONFIG_UI_DEMO_MODE``, because demo mode's scripted tour owns
the display. If the spawn fails, the inline boot bake runs on the LVGL
task with the same shape. The task has three legs.

**1. The old frame (the newest stored hour).** The first producer
mounts the card here; a card-less boot pays ~1 s of mount probe with
the panel on boot black. The producer lists the stored hours with
``tfcache_list_hours`` (capped at ``BOOT_MAX_HOURS`` ≈ 709) and takes
only the newest. If the clock is already set, it runs the new-moon
cache policy (``new_moon_epoch_cached``,
``tfcache_set_new_moon_floor``, ``tfcache_evict``). It sets the tint
LUT to neutral (``set_event(NULL)``), because stored grays do not
depend on the sky event; the final publish sets the bake's LUT again.
It fetches the one gray JPEG and publishes it in one ``s_rgb_mtx``
block. That publish is the old frame. It uses the same bounce buffer
as the hourly producer (``s_hourly_gray``) and lands over boot black
as one atomic whole-panel flush.

**2. The now-frame (the live bake).** If the clock holds no
trustworthy instant yet, the producer polls every 500 ms, up to
``BOOT_CLOCK_WAIT_MS`` (30 s). It then classifies the day's sky event.
As a core-1 context it may scan in place (*Who pays for the day scan*,
below). It bakes the current phase into the same ``s_hourly_gray``
bounce buffer with the compute-progress watermark. The home screen's
seconds arc shows the rows done, over the old frame or over boot
black; this is the "during re-calculation" half of the brief. On the
sync paths (a boot without a trustworthy instant, the hourly gate) the
transient WiFi screen is up for the sync window — it carries no arc
(user decision 2026-11-28), so the bar is not shown then; the old
frame (or boot black) stays up the whole bake either way.

**3. The final publish.** The now-frame replaces the old frame in one
atomic whole-panel flush in the bright panel. The producer sets the
bake's tint LUT here, because it is the only LUT writer. The
bookkeeping commits here and nowhere else: ``s_orbit_epoch``,
``s_orbit_baked``, ``s_baked_hour``, ``s_baked_event`` and
``s_baked_day``. The card's new-moon prune runs in the same leg.

A degraded run sets ``s_frame_stale``. A run is degraded when there is
no clock by the wait budget, no albedo, no bounce buffer, or an abort
mid-bake; after an abort the bounce is partial and must never publish.
The day tick's re-bake, or the hourly probe, then takes the frame once
the presentation exits. If there is no clock at all by the budget, the
day-tick re-bake is the backstop.

The producer never touches the panel. The tick lands each published
frame as one atomic whole-panel ``lv_refr_now`` under ``s_rgb_mtx``,
and a drain witness confirms each one (``boot old frame`` and ``boot
now-frame``). Witnessing only the last frame would let a lost
completion stall the next strip for ~2 s. There is no fade, and the
brightness never moves.

The presentation is a show handshake. The producer waits for the tick
to consume the show flag, with a bounded wait
(``REPLAY_FRAME_WAIT_MS``), so a paused tick cannot wedge it.
``moon_ui_replaying()`` (``s_replay_presenting || s_replay_show ||
s_replay_final``) is true from the spawn until the task exits.

The knob has no SD socket and takes the same flow through its seam.
Its **saved frame** (``KNOB_UI_LAST_FRAME``) stands in for the card's
stored hour. The first boot after a fresh flash has no saved frame,
so the disk is hidden under the *moon unavailable* caption. The opening
bake lands as the ``s_buf[2]`` swap (:doc:`the knob display
<knob-display>`).

The flowchart shows the whole first frame, including the abort path
and the single-caller arbitration the producers rely on.

.. raw:: html

   <pre class="mermaid">
   flowchart TB
     BOOT["Boot, not demo"] --> SPAWN["moon_ui_start spawns moon_boot (core 1); idle ladder held"]
     SPAWN --> OLD["TF leg: lazy mount (card-less pays the ~1 s probe, panel boot black), list hours, NEWEST only, neutral LUT, publish as the OLD frame (atomic flush over boot black)"]
     OLD --> WAIT{"clock trustworthy yet? (poll 500 ms, BOOT_CLOCK_WAIT_MS 30 s)"}
     WAIT -- "no, budget out" --> DEG["degraded: s_frame_stale, the day-tick re-bake takes the frame on exit"]
     WAIT -- "yes" --> BAKE["now-bake: classify (IN PLACE) + moon_bake_progress into s_hourly_gray; the seconds arc sweeps the rows watermark over the old frame"]
     BAKE --> FINAL["final publish: the now-frame over the old frame, ONE atomic whole-panel flush, the bake's LUT, bookkeeping commits (s_baked_day), new-moon prune rides the leg"]
     FINAL --> END["exiting: re-arm the idle ladder"]
     SPAWN -. "sleep entry or screen switch away (s_replay_abort): the partial bounce never publishes" .-> ABORT["s_baked_day stays 0, the minute day-tick queues the corrective re-bake on return"]
     BAKE -. "aborted mid-bake: s_frame_stale" .-> ABORT
   </pre>

The presentation owns the screen while it runs, and the other
pipelines hold off. While ``moon_ui_replaying()`` is true:

- The spawn disables the idle-to-sleep ladder. The tick's **end leg**
  re-arms it when the presentation is over.
- Every idle re-arm site in ``actions.c`` defers: boot wake, the WiFi
  sync hand-off, the airplane switch and the test hooks.
- The hourly probe and spawn, the day tick and the orbit gate out. No
  fade cycle, corrective re-bake or orbit peek can race the
  presentation over ``s_frame``, ``s_rgb`` or the card.

The boot and hourly producers therefore never run at once, which keeps
tfcache's single-caller contract intact. The boot producer's old-frame
leg is its only card access.

A sleep entry (``moon_ui_pause(true)``) or a screen switch away from
the moon **aborts** the presentation. The frames not yet shown are
dropped and the final publish is skipped. ``s_baked_day`` stays 0, so
the minute day tick queues the corrective re-bake once the device is
back on the home. A degraded run sets ``s_frame_stale``. The panel
rests on the last complete frame (the old frame or boot black), so
there is nothing to heal.

The first frame plays one **stored** hour: one JPEG decode, with no
playback ladder, ending on the computed now-frame. The computed boot
sweep it replaced (the current synodic month played at boot, 1344
baked frames, with its own per-frame bake task) is in :doc:`the design
history <../project/history>`, together with what the sweep's TF-cache
era established. ``new_moon_epoch`` now only sets the TF hour cache's
new-moon floor. Demo mode boots straight to the static current phase.
The knob boots to its saved frame, or to the hidden disk without one
(:doc:`the compute progress <compute-progress>`, :doc:`the knob display
<knob-display>`).

Who pays for the day scan
..........................

The day scan must never run on the LVGL task, and its cost decides
where it runs instead. The classification rules are single-sourced in
:ref:`the sky events <sky-events-capi>`: the ±18 h moment test around
the exact opposition, the census-pinned super/micro bounds, the
umbra/penumbra cone and the 742-moon census itself. This section
covers the cost.

The scan is one sweep of a 60-day window on a 6 h grid. The code caps
it at *up to ~600* ``se_dot`` evaluations, and the knob-only
``s_scan_evals`` INFO line prints the true number once a day. On the
LVGL task it froze the clock between minute ticks and flooded the log
from the unwatched IDLE0 until the watchdog fired (the root cause
fixed in :commit:`36f1a635`).

Four facts fix where the scan runs:

1. The five core-1 pipeline tasks (hourly, boot, rebake, orbit, and
   the worker itself, as listed by ``moon_ev_scan_allowed``) may scan
   in place and warm the day cache on the way.
2. Every other caller goes through ``moon_event_classify_here``. On a
   cold day it hands the scan to the worker and returns a zeroed event.
   That gives a plain untinted bake, byte-identical to an all-false
   classify. A minute later the probe sees the signature change and
   the frame corrects itself.
3. The worker is pinned to the unwatched core, at a priority below
   the bake tasks, so a waiting bake outranks a warm-up.
4. The knob has no worker. It compiles a 20 ms wall-clock yield budget
   into the scan loops themselves. On the bench, a fixed yield every 32
   evaluations still starved IDLE1, because the argmax's 73 samples
   never yielded at all.

The surface sketch in :doc:`the C API <../reference/c-api>` shows who
in the shipped tree calls each of the core's 23 entries. Its amber
guard node is this wrapper.

.. graphviz:: ../_graphs/sky-events.dot
   :alt: The sky-events chain sealed: classify_here as the only gate every caller walks, the core-1 worker, the once-a-day scan cached per calendar day and never on LVGL, and the three consumers: tint LUT, eclipse bite, minute probe
   :caption: The sealed view. Every caller goes through ``moon_event_classify_here``. The five core-1 pipeline tasks (``moon_ev_scan_allowed``) may classify in place and warm the day. Any other caller on a cold day hands the scan to the worker and gets a zeroed event: a plain untinted bake that corrects itself the next minute, when the probe sees the signature change. The minute day tick deliberately runs the pipeline-busy guard before the classify: a running pipeline task classifies its own epoch and warms the day for free, and on a cold day ``classify_here`` returns false and the tick returns. The worker (``moon_event_task``) runs on core 1 with IDLE1 unwatched, so the 15–20 s scan can never trip a watchdog. It has a 12 KiB SPIRAM stack (era chain) at priority MAX−4, so a waiting bake outranks a warm-up. Its notify-take loop re-checks ``s_ev_want_day`` before warming, and a torn 64-bit read of the day cache is allowed for (worst case: one extra re-bake).
   :align: center

.. graphviz:: ../_graphs/sky-events-scan.dot
   :alt: The day scan opened: full_moments' 6 h grid over the minus-45 to plus-15 day window, about 600 se_dot evals cached per calendar day, se_argmax refining each peak at plus-minus 6 h in 10 min steps with peaks gated S·E greater than 0.9, classify's five flags on F and F_prev, and the knob's 20 ms yield budget compiled into both scan loops
   :caption: The scan. ``full_moments`` sweeps a 6 h grid over [−45 d, +15 d], up to ~600 ``se_dot`` evaluations, cached per calendar day. ``se_argmax`` refines each strict peak at ±6 h in 10 min steps (73 samples). A peak needs S·E > 0.9; F is the nearest one and F_prev the one before it (the blue test). ``classify`` sets the five flags: the ±18 h moment test, the shared-month blue test, super/micro measured at F (357 500 / 405 500 km), and blood, tested always because an eclipse can start hours before the window opens. The knob has no worker, so the 20 ms wall-clock yield budget is compiled into both scan loops. The bench of 2026-11-11 showed that a fixed yield every 32 evaluations still starves IDLE1.
   :align: center

.. graphviz:: ../_graphs/sky-events-consumers.dot
   :alt: The consumers opened: the event tint LUT composed over the warm base with the neutral gate LUT never tinted, the per-pixel eclipse bite riding the hour-centre bake, and the minute probe's 5-bit signature deciding the re-bake with the commit on show
   :caption: The three uses. Every core-1 producer calls ``moon_gray565_set_event(&ev)`` before its bake (``moon_render.c``). The event multipliers compose over the warm base, and ``set_warm(0)`` wins over ``set_event``, so the neutral gate LUT stays untinted and the image gate stays byte-identical. The bite is per-pixel lit Lambert × (1 − 0.85 × ``moon_event_occ``): 1 fully in the umbra, 0 outside the penumbra, linear between. It is part of the hour-centre bake, so the hourly refresh tracks its drift across the disk without extra work. The minute probe compares the 5-bit signature against ``s_baked_event`` (blood on entering the shadow, off at exit) and commits only on show, so a cycle that never shows stays due and retries. When the hourly probe takes the hour, it covers the re-bake too.
   :align: center

Wakes: the deferred re-bake
...........................

A wake from sleep (touch, tilt, or an alarm dismiss) shows the current
moon phase static, with no animation. When the day has not turned, the
boot's bake is still current, so the first wake frame is the current
phase and not a dark-side disk (:doc:`the clock and sleep machine
<clock-sleep>`).

When the frame is stale, the wake does not bake on the LVGL task. A
frame is stale after a new day, a changed sky-event signature, or a
bake that was running when the device slept. The parked frame shows at
once, and ``moon_rebake_request()`` re-bakes on a core-1 task. This is
the same worker pattern as the day-tick re-bake and the hourly
producer. The tick band of :ref:`the crew sketch <task-roster-arch>`
shows the spawn edges for all three callers of that request and the
hand-back arrows they share toward the tick.

The finished frame is never shown from another task. The convert
flushes only on the LVGL task (the 3.5 KB stack rule), so the bake
raises a show flag and the **next tick** shows the frame: invalidate,
one atomic whole-panel ``lv_refr_now`` under ``s_rgb_mtx``, then the
drain check. A bake aborted mid-frame marks the frame stale and is
never published, so a half-built disk never reaches the panel. The
~1.3 s bake is off the wake path: the wake handler returns at once.

The orbit (tilt viewport)
-------------------------

When the tilt sensor holds a sustained off-axis pose, the **orbit**
rotates the viewport and re-bakes the moon. The camera basis folds
about the screen normal by the tilt angle. The orbit is latest-wins:
only the newest pending orbit is baked, and older tilt samples are
dropped.

The orbit bake is a normal ``moon_bake`` into ``s_frame`` with the
folded camera basis. It runs row by row off the LVGL task, so a cancel
takes effect quickly. Its result lands as one atomic whole-frame flush.
The tick's orbit consumer caps its batch at ``MOON_ORBIT_BATCH`` = all
strips, and the publish is all-or-nothing. The new viewport therefore
appears as one ~150 ms frame, not as a top-to-bottom wipe.

The orbit makes "tilt the clock and the moon shows a different face"
true. Each sustained change costs a 1.3 s bake. The tilt confirmation
(1 s windowed mean, integer quadrant, sustained confirmation;
:doc:`the clock and sleep machine <clock-sleep>`) exists so that a
single sample never pays that cost.

The light-sleep entry
---------------------

The light-sleep entry is a static dim:

1. ``moon_ui_pause(true)`` interrupts the orbit and pauses the tick.
2. The clock widget drops to ``UI_CLOCK_ALPHA_PCT`` (20 %).
3. ``moon_ui_panel_dim_ramp`` walks the panel to
   ``UI_LIGHT_SLEEP_DIM_PCT`` (25 %).
4. The deep-sleep countdown is armed at the entry itself, so the sleep
   depth follows the timer (:doc:`the clock and sleep machine
   <clock-sleep>`).

The dusk spin that once rotated the pole to the dark side at this
point, and the constant-projection property that made it cheap, are in
:doc:`the design history <../project/history>`. The bake entry point
still has the ``dk_sup`` backlit-sliver parameter, because the
portable core is shared verbatim with the host tools. Every device
bake passes 0, and :doc:`the dark side <../science/darkside>` documents
the model.

The fade (no pixels written)
----------------------------

.. raw:: html

   <video src="../_static/img/fade.mp4" controls muted playsinline width="400"></video>

The fade-to-black screen switch, filmed from the bake (``fade.mp4``; :doc:`the build system <../reference/build-system>` regenerates it with ``docs/gen_media.py``).

Every screen switch dims the panel's own hardware brightness (0x51)
to 0, switches the screen while the panel is black, and ramps back.
The exception is a switch between two moon screens: airplane, WiFi
and the sleep screens share the one moon image. The sealed sketch
shows the machine; the two after it open the fade-out leg and the
three branches of ``moon_ui_screen_switched``, including the rescue
of a starved fade-in.

.. graphviz:: ../_graphs/screen-switch.dot
   :alt: The screen-switch fade machine sealed: loadScreen's both-moon decision, the self-guarded 0x51 fade-out ramp from the tracked level, the clock-widget reparent while black, and the three branches of moon_ui_screen_switched: the #34 starved-fade-in rescue (amber), the while-black atomic flush plus fade-in ramp, and the plain atomic switch
   :caption: The sealed view. ``loadScreen`` runs the both-moon test (``ui.c``): it fades every switch except one where old ≠ new and both sides show the moon (``moon_ui_screen_is_moon`` walks ``s_moon_roots``). Airplane, WiFi and the sleep screens share the one moon image, so dimming it would fade nothing. Then come the self-guarded fade-out, the reparent while black, and the one branch taken (``moon_ui.c``).
   :align: center

.. graphviz:: ../_graphs/screen-switch-fade.dot
   :alt: The fade-out leg opened: the self-guard that paints plain without pending, the owed fade-in flagging the 0x51 writers' multiplex, the ramp starting from the tracked cent (25 % after the light-sleep dim), and the scan-storm rule that drops every step
   :caption: The fade-out leg. ``moon_ui_fade_out`` (guards itself: with no moon, FADE ≤ 0, or a bake running, it paints plain without setting pending. Once it commits, the fade-in is owed either way. ``s_fade_busy`` arbitrates between the 0x51 writers, and the light-sleep dim queues behind it: a 0x51 queued behind a strip that never completes would park its writer forever (the settings-entry freeze). The ramp starts at the tracked level ``s_panel_pct``, so after the light-sleep dim it fades from 25 %. ``panel_hold_live()`` drops all steps and leaves the panel at its correct tracked level. The overlay fade the ramp replaced charged a full-screen ``lv_refr_now`` per step (~175 ms of QSPI strips each) and showed as a top-to-bottom crawl.
   :align: center

.. graphviz:: ../_graphs/screen-switch-branches.dot
   :alt: The three branches opened: entry bookkeeping with the presentation abort, the #34 starved fade-in rescue landing raw 100 percent under the panel mutex ignoring the hold, the fade-in leg's atomic flush while still black then the ramp to 100, and the plain atomic switch with its drain witness
   :caption: The three branches. Entry bookkeeping comes first: it sets the pipelines' display gate ``s_moon_screen``, and leaving the moon mid-presentation aborts it (``s_replay_abort``). The #34 starved branch fires when the bake guard won the race after the fade-out ramp landed (tracked 0). It writes a raw ``bsp_display_brightness_set(100)`` under ``s_panel_mtx`` and ignores the radio hold, because a black panel on a live app is worse than one 0x51 on the busy bus (P4 bench, 2026-11-13: pitch black, app fully alive). It logs ``fade-in starved by the bake guard``. The fade-in leg lands the new screen as one atomic whole-panel ``lv_refr_now`` while the panel is still black (drain witness "switch fade-in"), and only then ramps 0→100, so the fully rendered screen appears at once. The plain branch is the invariant's atomic switch under ``s_rgb_mtx``, witness "screen switch". The shared clock widget reparents onto the new root and refreshes from the RTC during the black window, so the wake's one frame shows the current minute.
   :align: center

.. code-block:: c
   :caption: components/ui/moon_ui.c (the fade ramp, shared by the screen switch and the light-sleep dim)

   static void fade_ramp(int from_pct, int to_pct, int ms) {
       if (panel_hold_live())
           return; /* storm: no write lands, so the panel stays at its tracked
                    * level -- s_panel_pct untouched is the truthful bookkeeping */
       for (int s = 1; s <= FADE_STEPS; s++) {
           int pct = from_pct + (to_pct - from_pct) * s / FADE_STEPS;
           xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
           bsp_display_brightness_set(pct);
           xSemaphoreGive(s_panel_mtx);
           if (s < FADE_STEPS)
               vTaskDelay(pdMS_TO_TICKS(ms / FADE_STEPS));
       }
       s_panel_pct = to_pct; /* the steps are portMAX_DELAY: by the end the
                              * panel is unambiguously at the target */
   }

The screen switch and the light-sleep dim both call it with
``UI_SCREEN_SWITCH_FADE`` = 240 ms. ``FADE_STEPS`` is 12, so each step
takes 20 ms at the default. Each step is one SPI parameter transaction
of ~100 µs. The ramp costs almost nothing, so it can use many short
steps, and each brightness step stays too small to see. The hourly
refresh has no fade legs: its old frame stays up for the whole bake.

The fade-in leg shows the new screen as one atomic whole-panel
``lv_refr_now`` while the panel is still black. The atomic display
still happens, out of sight. Then the brightness comes up and the
fully rendered screen appears at once.

The leg itself does not guarantee the fade-in; it is owed. When a bake
pipeline owns the buffers (today the orbit, the rebake or the hourly),
``moon_ui_screen_switched`` takes its early return and paints plain.
That branch rescues a starved fade-in. If the fade-out ramp actually
landed (tracked level at 0), it brings the panel back to 100 % under
the panel mutex and ignores the radio-traffic hold. A black panel on a
live app is worse than one 0x51 write on the busy bus, and the wake
path makes the same write. The branch logs ``fade-in starved by the
bake guard``. The P4 bench caught the version without the rescue on
2026-11-13: boot was pitch black while the app was fully alive.

The 0x51 fade writes no pixels. The panel scales everything on screen
at once (the moon, the labels, the arc), with no overlay to composite.
An overlay fade, a black rectangle composited over the screen in
steps, would charge one full-screen ``lv_refr_now`` per step (~175 ms
of QSPI strip traffic each), and the panel's left-to-right strip fill
would show as a slow crawl on every switch. That is why the fade is
the only sanctioned exception to the atomic rule: the rule still holds
off the visible path.

The light-sleep dim is the same ramp to a floor. The entry ramps down
to ``UI_LIGHT_SLEEP_DIM_PCT`` (production: 25%) over the fade duration,
and the wake or an alarm ring ramps it back to 100. The frame under it
is static, so nothing moves at the dim level. The clock widget also
drops to ``UI_CLOCK_ALPHA_PCT`` (20 % alpha), and the seconds timer
pauses with the tick. The sleeping display is one still image.

Measured timings
----------------

The table lists the device-side numbers of the live pipelines. The
full benchmark context is in :doc:`performance
<../verification/performance>`.

.. list-table::
   :header-rows: 1
   :widths: 30 22 48

   * - Pipeline
     - S3 (466 px, 400 disk)
     - P4 (720 px, 650 disk)
   * - Static / deferred bake, full ``MOON_PX``
       (boot, wake, day tick, hourly miss, orbit)
     - ~1.3 s (864-albedo PSRAM load-latency floor;
       deferred re-bake / hourly show the next tick)
     - ~2.4 s (2048 albedo; bake median ~1543 ms @ 650 px)
   * - Hourly refresh, warm card (TF hour-cache fetch)
     - **measured 185–235 ms** whole cycle (read + decode +
       publish; ``new_moon_epoch_cached`` memoization, :commit:`dabbf475`
       forced-hourly bench). No fade legs: the panel does not dim
       (:commit:`ee4e3efd`), and the hit frame lands atomically over
       the old one in the bright panel.
     - read ~55 ms + decode ~79 ms per hour (fetch path carried;
       P4 bench pending)
   * - Hourly refresh, cold card (bake + write-through store)
     - strip-loop bake internals **2687 ms**, whole cycle
       **3083 ms** (2026-11-14 bench). No fade legs are owed
       (:commit:`ee4e3efd`), so the whole cycle is the bake, one
       atomic show and the store, inside the 5 s budget. The old
       frame is up the whole cycle while the seconds arc sweeps the
       watermark (:doc:`the compute progress <compute-progress>`).
     - bake ~2.4 s; strip loop shared (P4 bench pending)
   * - Boot now-frame bake (the producer's final leg; the newest
       stored hour, or boot black, stands in meanwhile)
     - final strip-loop leg measured **2009–2615 ms** (400/400 rows,
       reveal-era bench, carried)
     - measured **2662 ms** (650/650 rows)
   * - Screen-switch fade (0x51 ramp, no pixels)
     - 240 ms × 2 legs, 12 steps (~100 µs param each)
     - 240 ms × 2 legs, 12 steps
   * - Light-sleep dim (the same ramp to a floor)
     - one ``UI_SCREEN_SWITCH_FADE`` ramp down to 25 %;
       clock to 20 % alpha
     - same

The bake paths share one pattern: everything expensive is built once
(the relief cache at boot, the static frame when a bake completes),
and the per-frame work is gather-class (8–50 ms). The motion
pipelines in the design history were paced by the display, not by the
bake. That is why they could run for minutes without the touch core
ever waiting on a bake. Their full per-frame tables are in the git
history of this page.

The clock digit roll (opt-in)
-----------------------------

The clock digits can animate a minute-pair change as a roll, like a
roller: a two-line strip with ease-out over ``CLOCK_ROLL_MS`` (300 ms),
in the direction of the wheel delta. ``UI_CLOCK_ROLL_ENABLE`` gates it,
and it is **off by default**. The roll fires exactly when the seconds
arc completes its cycle, and on the bench it looked like a spurious
arc animation ("the arc seems to have an animation active when
completing the full cycle"). With the roll off, every pair change
takes the mixed-jump hard-swap branch, and the label changes in one
frame. The seconds arc's own motion is the separate fast-forward
below.

The seconds arc fast-forward (default)
--------------------------------------

The seconds arc never jumps (user 2026-11-29): a value change larger
than one position — a time re-latch (manual commit, NTP step,
wake/sleep re-latch, the screen-switch attach) or the seconds ↔
bake-progress hand-off — fast-forwards the arc instead of snapping: a
forward ease-out sweep over the forward distance on the 61-position
value circle (0..60; 60 is the full ring and 59 → 0 is ONE position,
the minute rollover a real clock makes), 5 ms per position — 300 ms
at most around the full circle, the clock roll's ``CLOCK_ROLL_MS``
budget. The sweep is always clockwise, the way the seconds advance: a
manual commit sweeps through the top to 0, and a bake end unwinds
full → empty → the real seconds. The one-position change — the steady
+1 seconds tick and each progress strip step — stays instant, and the
steady tick never starts a sweep (unlike the roll above, which fired
*at* the rollover and read as a spurious animation).
``UI_ARC_SLEW_ENABLE`` (default on) gates it; off restores the plain
snap as the bench kill switch. The sweep is plain LVGL invalidates,
like the arc's whole life: no whole-panel flush, no drain witness.

Where to go next
----------------

- :doc:`The clock and sleep machine <clock-sleep>`: the clock, the
  idle/sleep state machine and the wake paths that decide when these
  pipelines run.
- :doc:`The compute progress <compute-progress>`: the watermark and
  the seconds arc in detail.
- :doc:`The display pipeline <display>`: how a frame reaches the
  panel.
