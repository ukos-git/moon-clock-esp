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
   compute progress <compute-progress>`). The transient WiFi screen
   carries no arc, so a bake that runs while it covers the home shows
   no progress bar.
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
progress. The bar is visible only while the home screen is up. On a
boot with a failed sync, the transient WiFi screen covers the home for
the sync window, and it carries no arc. The finished frame lands over
the old one as one atomic whole-panel flush, and the bookkeeping
commits there.

With no card, or no stored hour, the panel rests on **boot black**
until the bake lands. This follows the brief's *"if no cache is
available, the display stays black"*. The stored hours are not
replayed in order. Only the newest one stands in. The TF card serves the hourly refresh
as the **hour cache** (below), and boot touches the SD bus only when
the TF leg runs. Demo mode boots straight to the static current phase,
because the producer is compiled out (``#if !CONFIG_UI_DEMO_MODE``).

The home's moon is plain LVGL, shown static. The removed motion
pipelines, with their per-frame measurements, are in :doc:`the design
history <../project/history>`.

**Burn-in is accepted.** The S3's AMOLED shows the moon in one place
for weeks, so a faint burn-in of the moon is likely over the device's
life. This is a settled product decision. A burned-in moon counts as
a feature rather than a bug. The ghost is the clock's own subject, and
it will likely not disturb reading the display. Adding any anti-burn-in machinery (a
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
progress <compute-progress>`). With a computed image present, the
product stays on that image, and the compute shows in the seconds arc.

The refresh is a producer/consumer split, like the deferred re-bake.
The LVGL task therefore never blocks on a bake. It has three roles, all in
``components/ui/moon_ui.c`` under the ``hourly`` banner:

* **The probe** (``moon_hourly_probe``) runs on the minute path
  (``moon_ui_day_tick``). It gates and arms the cycle: it records the
  hour-centre epoch and ``s_hourly_start``, and does no panel work. It
  fires when the on-screen hour (``s_baked_hour``) is no longer the
  current hour. It skips in four cases:

  - the device is idle (light sleep);
  - a moon-less screen is active;
  - the orbit, a re-bake or another hourly owns the buffers;
  - a screen-switch fade or 0x51 ramp owns the panel.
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
  cache** first. A hit costs a JPEG decode instead of a bake of ~2 s
  (S3) or ~1.6 s (P4). A hit runs no strip loop, so the arc keeps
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

The sequence below shows the whole cycle role by role. It shows who
touches the panel, who touches the card, and where the two legs land.

.. figure:: ../_graphs/animations-hourly-cycle.svg
   :alt: A sequence diagram of one hourly refresh across five roles: the minute-path probe, the LVGL tick, the core-1 producer, the TF hour cache and the panel. It shows the card-hit, card-miss, sleep-abort and missed-budget outcomes.
   :align: center

   Read top to bottom in time; each vertical line is one role. The
   probe gates on idle, a moon-less screen, busy buffers or a fade that
   owns the panel, then arms ``s_hourly_start``. The producer fetches
   the hour-centre key (``hour*3600 + 1800``). The blue groups are the
   two normal outcomes: a card hit (no strip loop, so the arc shows real
   seconds) and a card miss (``moon_bake_progress`` with the rows
   watermark, then a write-through store and eviction to the newer of
   the synodic-back and new-moon floors). Both end in one atomic
   whole-panel flush in the bright panel, drain-witnessed. The amber
   groups are the two exits that show nothing: a sleep entry
   (``s_compute_stop``) and a missed 5 s budget. ``s_baked_hour`` and
   ``s_baked_event`` commit on show, so a cycle that never shows stays
   due and the next minute tick retries it.

The bake key is the **hour centre**, ``hour * 3600 + 1800``. It is
stable across boots and boards. A card seeded by one boot therefore
gives the next boot the byte-identical gray. The frame on screen is at most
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
stored. The watermark only ever describes the bounce buffer. The pause
also drops the pending legs before it pauses the tick. The panel keeps
the consistent old frame into the sleep screens. Because
``s_baked_hour`` was never committed, the wake's day tick re-arms the
cycle.

**Bench hook.** ``CONFIG_TEST_HOURLY_FORCE_S=N`` fires the full cycle
every N seconds while the home is active and not idle. It tests the
produce and show legs without waiting for a real hour boundary. A cold card exercises miss, bake and store; a warm
card exercises the fetch.

.. _calcver-keying:

The TF hour cache (``UI_MOON_TFCACHE`` + ``UI_MOON_HOURLY_TFCACHE``)
.....................................................................

The cache keeps one small gray JPEG per hour on the TF card. The three
sketches below show it sealed, then the card and the producers in
detail. They answer four questions:

- What is a warm hour?
- Where does the folder's key come from?
- Who may touch the card? (Never both producers at once.)
- Why is a missing card a normal path rather than an error?

The first sketch is the sealed view: the folder key, the card and the
two core-1 producers. The producers never run at once. The first one
to run mounts the card lazily and pays the ~1 s card-less probe once.
``tfcache_ready()`` false is the normal, silent posture: the refresh
then bakes every hour, like the knob's card-less path.

.. figure:: ../_graphs/tf-hour-cache.svg
   :alt: The TF hour cache sealed: the folder key, the card with one gray JPEG per hour in a bounded window of about 709 files, the two core-1 producers, the lazy mount and the not-ready posture.
   :align: center

   The sealed view. Blue boxes are the producers and the card, amber boxes the key and the window rules, gray the mount. The dashed box is the card-less posture. Dashed edges are conditional paths.

The second sketch opens the card. The hour key ``hour·3600 + 1800``
makes each gray JPEG stable across boots and boards, so one card
serves them all. A resolution mismatch in ``meta.txt`` wipes and
recreates the folder. Its non-authoritative floor line never does.
The window floor is the newer of one synodic month back and the
new-moon floor. ``list_hours``, store and evict all agree on it
(``moon_tfcache.c``).

.. figure:: ../_graphs/tf-hour-cache-card.svg
   :alt: The card opened: the folder name, meta.txt and its floor line, one hour-centre gray JPEG per hour, the wipe on a resolution mismatch, and the bounded window of about 709 files.
   :align: center

   On the card. The blue box is the per-hour image, amber boxes the naming, floor and wipe rules, gray boxes ``meta.txt`` and the bounded window. The dashed edge is the wipe, taken only on a mismatch.

The third sketch opens the producers. The boot producer lists the
stored hours and takes only the newest as the old frame, with a
neutral tint and no playback in order. The hourly probe and spawn hold
off meanwhile. A fetch hit tints through the LUT and publishes in
209–263 ms on the S3 and 226–229 ms on the P4. It lands atomically
over the old frame. A miss bakes in strip chunks, with the rows
watermark driving the seconds arc. It then stores write-through, so
the next fetch hits. The boot producer ends with its final now-bake
leg, which commits on show. The scratch stays resident, and the
decode output buffer stays lazy.

.. figure:: ../_graphs/tf-hour-cache-flow.svg
   :alt: The producers opened: the boot producer takes only the newest stored hour while the hourly probe holds off; the hourly producer publishes a hit or bakes and stores a miss; no card means boot black.
   :align: center

   The producers. The two blue boxes are the boot and hourly producers; the amber hold-off between them keeps them apart. Gray boxes are their outcomes, and the dashed box is the not-ready posture both share.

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

- ``new_moon_epoch`` calls the core's ``moon_new_moon_before``, the
  bracketed search of *Who pays for the day scan* (below). It hands
  the hour key to ``tfcache_set_new_moon_floor()``.
- ``tfcache_evict()`` and ``tfcache_list_hours()`` apply
  ``max(synodic-back, new-moon)``.
- The floor is written to ``meta.txt`` as a non-authoritative line
  that never invalidates the folder. A boot without a trustworthy
  clock still prunes on the last known new moon.
- The hourly producer re-runs the scan and the eviction every hour.
  A board that never reboots still prunes at the crossing.

The Mars body rides the same module with day keys
(:doc:`multi-body <multi-body>`). The day cycle stores one JPEG per
calendar day under ``d<day>.jpg`` -- the ``d`` prefix keeps the day keys
disjoint from the hour files inside the same folder (a folder-level body
tag would trip ``wipe_sibling_folders()``), and the Moon's ``<hour>.jpg``
format stays frozen. Its eviction floor is the newer of one synodic
cycle back (~780 day frames) and ``mars_opposition_before``, handed
through ``tfcache_set_mars_floor()`` and persisted as a second
non-authoritative ``meta.txt`` line. The boot producer's old-frame leg
serves the newest stored day for Mars the way it serves the newest
stored hour for the Moon, and an event-signature-only arm force-bakes:
a stored day frame carries the old event tint.

:doc:`The performance comparison <../verification/performance>`
(*The hour-cache footprint*) gives the cost of the two rules per
board. It lists the per-frame codec scratch (resident pair or lazy
pair) and the bounded worst case of a full 709-file month on the card.

The first producer to run mounts the card lazily. When the TF keys
are on, that is the boot producer. A card-less boot then pays ~1 s of
mount probe before the now-bake starts, with the panel on boot black.
Otherwise it is the first hourly refresh, and boot never touches the
SD bus. Every card failure sets ``tfcache_ready()`` false: a missing
card, a failed mount, a failed decode, a card pulled mid-run or a
store error.
Boot and the refresh then bake on the device without a message, which
is the card-less path. A fetched frame runs through the same
``moon_gray565()`` tint LUT as a baked frame, so the cache and compute
paths give identical pixels by construction.

The boot's first frame
......................

At boot the panel shows the last known frame while the current one
computes. The brief (:commit:`dabbf475`) asked for this, in its own
words: *"on bootup,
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
<../reference/build-system>`).

The work is one core-1 task, ``moon_boot_bake_task`` (task name
``moon_boot``), with a 12 KB internal-RAM stack at the hourly/rebake
priority. ``moon_ui_start`` spawns it under
``#if !CONFIG_UI_DEMO_MODE``, because demo mode's scripted tour owns
the display. If the spawn fails, the inline boot bake runs on the LVGL
task with the same shape. The task has three legs.

**1. The old frame (the newest stored hour).** The first producer
mounts the card here. A card-less boot pays ~1 s of mount probe with
the panel on boot black. The producer lists the stored hours with
``tfcache_list_hours`` (capped at ``BOOT_MAX_HOURS`` ≈ 709) and takes
only the newest. It sets the tint LUT to neutral (``set_event(NULL)``),
because stored grays do not depend on the sky event. The final publish
sets the bake's LUT again. It fetches the one gray JPEG and publishes
it in one ``s_rgb_mtx`` block. That publish is the old frame. It uses
the same bounce buffer as the hourly producer (``s_hourly_gray``) and
lands over boot black as one atomic whole-panel flush. Only then, if
the clock is already set, it runs the new-moon cache policy
(``new_moon_epoch_cached``, ``tfcache_set_new_moon_floor``,
``tfcache_evict``), so the search never holds the stored hour off the
panel (:commit:`99e344e7`).

**2. The now-frame (the live bake).** If the clock holds no
trustworthy instant yet, the producer polls every 500 ms, up to
``BOOT_CLOCK_WAIT_MS`` (30 s). It then classifies the day's sky event.
As a core-1 context it may scan in place (*Who pays for the day scan*,
below). It bakes the current phase into the same ``s_hourly_gray``
bounce buffer with the compute-progress watermark. The home screen's
seconds arc shows the rows done, over the old frame or over boot
black. This is the "during re-calculation" half of the brief. The
sync paths are the exception: a boot without a trustworthy instant,
and the hourly gate. There the transient WiFi screen is up for the
sync window. It carries no arc (user decision 2026-11-28), so the bar
is not shown then. Either way, the old frame (or boot black) stays up
the whole bake.

**3. The final publish.** The now-frame replaces the old frame in one
atomic whole-panel flush in the bright panel. The producer sets the
bake's tint LUT here, because it is the only LUT writer. The
bookkeeping commits here and nowhere else: ``s_orbit_epoch``,
``s_orbit_baked``, ``s_baked_hour``, ``s_baked_event`` and
``s_baked_day``. The card's new-moon prune runs in the same leg.

A degraded run sets ``s_frame_stale``. A run is degraded in four
cases: no clock by the wait budget, no albedo, no bounce buffer, or an
abort mid-bake. After an abort the bounce is partial and must never
publish.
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
and the idle-ladder hold the presentation relies on.

.. figure:: ../_graphs/animations-boot-first-frame.svg
   :alt: A flowchart of the boot's first frame: moon_ui_start spawns moon_boot, the TF leg shows the newest stored hour, the producer waits for a trustworthy clock, bakes the now-frame and publishes it, with a degraded exit and an abort exit.
   :align: center

   Read top to bottom. Blue boxes are the normal path. The TF leg
   mounts the card lazily (a card-less boot pays the ~1 s probe on boot
   black), lists the hours, takes the newest only with a neutral LUT
   and lands it as one atomic flush over boot black. The now-bake
   classifies in place and runs ``moon_bake_progress`` into
   ``s_hourly_gray`` while the seconds arc shows the rows done. The
   final publish sets the bake's LUT, commits the bookkeeping
   (``s_baked_day``) and runs the new-moon prune. Amber boxes are the
   exits. Degraded sets ``s_frame_stale``, and the day-tick re-bake
   takes the frame on exit. The dashed edges are aborts
   (``s_replay_abort``): the partial bounce never publishes,
   ``s_baked_day`` stays 0, and the minute day tick queues the
   corrective re-bake on return.

The presentation owns the screen while it runs, and the other
pipelines hold off. While ``moon_ui_replaying()`` is true:

- The spawn disables the idle-to-sleep ladder. The tick's end leg
  re-arms it when the presentation is over.
- Every idle re-arm site in ``actions.c`` defers. The sites are boot
  wake, the WiFi sync hand-off, the airplane switch and the test
  hooks.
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
playback ladder, ending on the computed now-frame. The boot
presentations that came before it are in :doc:`the design history
<../project/history>`. ``new_moon_epoch`` only sets the TF hour
cache's new-moon floor. Demo mode boots straight to the static current
phase.
The knob boots to its saved frame, or to the hidden disk without one
(:doc:`the compute progress <compute-progress>`, :doc:`the knob display
<knob-display>`).

Who pays for the day scan
..........................

The day scan must never run on the LVGL task, and its cost decides
where it runs instead. The classification rules are single-sourced in
:ref:`the sky events <sky-events-capi>`. They are the ±18 h moment
test around the exact opposition, the census-pinned super/micro
bounds, the umbra/penumbra cone and the 742-moon census itself. This section
covers the cost.

Each ephemeris evaluation costs ~45–50 ms on the S3.
ERFA runs in double precision, and the S3's FPU is single-precision only.
So the number of evaluations, not the bake, sets the cost of the day.

Both lunation searches seed on the *mean* lunation (Meeus, ch. 49).
The mean new moon of 2000-01-06 18:14 UTC and the synodic month of
29.530588853 d give every mean instant. A true new or full moon lies
within ~0.6 d of its mean instant. So a golden-section search
(``lattice_argmax``) over a ±36 h bracket always holds it. A closing
pass then evaluates every lattice point of the final bracket, with the
old fine pass's tie rule.

- ``full_moments`` finds F, the full moon nearest the instant, and F_prev, the one before it.
  It searches S·E on a 10 min lattice in about 40 evaluations.
- ``moon_new_moon_before`` finds the last new moon before the instant.
  It searches the illuminated fraction on a 20 min lattice in about 18 evaluations.

Both searches log their cost once per call on every device build
(``full_moments: N evals in M ms`` and ``new moon before: N evals in M
ms``).
The old 6 h grid scans took ~460 and ~155 evaluations (:doc:`/project/history`).
The host test ``scan_test`` (ctest ``lunation_searches``) runs both searches against verbatim copies of the old scans.
Over 3,966 instants from 2000 to 2060, F and F_prev match exactly.
The new moon matches or moves by one 20-minute tie step. The
exceptions are 16 instants where the old scan returned the previous
lunation.

On the LVGL task even a short search freezes the clock between minute ticks.
The old grid scan also flooded the log from the unwatched IDLE0 until
the watchdog fired (:commit:`36f1a635` moved it off).

Four facts fix where the scan runs:

1. The five core-1 pipeline tasks may scan in place and warm the day
   cache on the way. ``moon_ev_scan_allowed`` lists them: hourly, boot,
   rebake, orbit, and the worker itself.
2. Every other caller goes through ``moon_event_classify_here``. On a
   cold day it hands the scan to the worker and returns a zeroed event.
   That gives a plain untinted bake, byte-identical to an all-false
   classify. A minute later the probe sees the signature change and
   the frame corrects itself.
3. The worker is pinned to the unwatched core, at a priority below
   the bake tasks. A waiting bake therefore outranks a warm-up.
4. The knob has no worker. It compiles a 20 ms wall-clock yield budget
   into every evaluation (``scan_geometry``). A fixed yield every 32
   evaluations still starved IDLE1 on the bench of 2026-11-11.

The surface sketch in :doc:`the C API <../reference/c-api>` shows who
in the shipped tree calls each of the core's 23 entries. Its amber
guard node is this wrapper.

The first sketch below is the chain sealed: the gate, the worker, the
scan and its three uses. The minute day tick runs the pipeline-busy
guard before the classify on purpose. A running pipeline task
classifies its own epoch and warms the day for free. On a cold day
``classify_here`` returns false and the tick returns. The worker
(``moon_event_task``) runs on core 1 with IDLE1 unwatched, so the
search can never trip a watchdog. It has a 12 KiB SPIRAM stack
(the era chain) at priority MAX−4. Its notify-take loop re-checks
``s_ev_want_day`` before warming. A torn 64-bit read of the day cache
is allowed for: the worst case is one extra re-bake.

.. figure:: ../_graphs/sky-events.svg
   :alt: The sky-events chain sealed: classify_here as the one gate every caller walks, the core-1 worker, the once-a-day scan, and its three uses (tint LUT, eclipse bite, minute probe).
   :align: center

   The sealed view. Blue boxes are the gate and the scan, the gray box the worker, the green box the three uses. The bold blue edges run the scan; the dashed amber edge is the cold-day hand-off to the worker.

The second sketch opens the scan. ``full_moments`` searches around
the nearest mean full moon, cached per calendar day. When the instant
sits near the midpoint between two full moons, it refines the
neighbour on that side too. F is the nearer peak, and F_prev the
previous lunation's peak (the blue test). ``classify`` sets the five
flags from four tests:

- the ±18 h moment test;
- the shared-month blue test;
- super/micro, measured at F (357 500 / 405 500 km);
- blood.

Blood is tested always, because an eclipse can start hours before the
window opens.

.. figure:: ../_graphs/sky-events-scan.svg
   :alt: The day scan opened: the search around the nearest mean full moon, the golden-section refinement, the five-flag classify, and the knob's 20 ms yield budget inside every evaluation.
   :align: center

   The scan, top to bottom: the mean-lunation seed, the bracketed refinement and the classify (blue for the two main stages, gray for the refinement). The amber box is the knob's yield budget; its dashed edge marks where it applies.

The third sketch shows the three uses of the flags. Every core-1
producer calls ``moon_gray565_set_event(&ev)`` before its bake
(``moon_render.c``). The event multipliers compose over the warm base.
``set_warm(0)`` wins over ``set_event``, so the neutral gate LUT stays
untinted and the image gate stays byte-identical. The bite is per-pixel:
lit Lambert × (1 − 0.85 × ``moon_event_occ``). The occlusion is 1
fully in the umbra, 0 outside the penumbra, and linear between. It is part of the hour-centre
bake, so the hourly refresh tracks its drift across the disk without
extra work. The minute probe compares the 5-bit signature against
``s_baked_event`` (blood on entering the shadow, off at exit). It
commits only on show. A cycle that never shows therefore stays due and
retries. When the hourly probe takes the hour, it covers the re-bake
too.

.. figure:: ../_graphs/sky-events-consumers.svg
   :alt: The three uses of the sky-event flags: the tint LUT over the warm base, the per-pixel eclipse bite, and the minute probe's 5-bit signature.
   :align: center

   The three uses. The blue box is the classify's answer (the five flags and the umbra axis); each green box is one consumer, fed by a gray edge.

Wakes: the deferred re-bake
...........................

A wake from sleep (touch, tilt, or an alarm dismiss) shows the current
moon phase static, with no animation. When the day has not turned, the
boot's bake is still current. The first wake frame is then the current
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
flushes only on the LVGL task (the 3.5 KB stack rule). So the bake
raises a show flag, and the **next tick** shows the frame in three
steps: invalidate, one atomic whole-panel ``lv_refr_now`` under
``s_rgb_mtx``, then the drain check. A bake aborted mid-frame marks the frame stale and is
never published, so a half-built disk never reaches the panel. The
~1.5 s bake is off the wake path: the wake handler returns at once.

The orbit (tilt viewport)
-------------------------

When the tilt sensor holds a sustained off-axis pose, the **orbit**
rotates the viewport and re-bakes the moon. The camera basis folds
about the screen normal by the tilt angle. The orbit is latest-wins:
only the newest pending orbit is baked, and older tilt samples are
dropped.

The orbit bake is a normal ``moon_bake`` into ``s_frame`` with the
folded camera basis. It runs row by row off the LVGL task. A cancel
therefore takes effect quickly. Its result lands as one atomic whole-frame flush.
The tick's orbit consumer caps its batch at ``MOON_ORBIT_BATCH`` = all
strips, and the publish is all-or-nothing. The new viewport therefore
appears as one ~150 ms frame, not as a top-to-bottom wipe.

The orbit makes "tilt the clock and the moon shows a different face"
true. Each sustained change costs a ~1.5 s bake. The tilt confirmation exists so that a single sample never pays that
cost. It is a 1 s windowed mean, an integer quadrant and a sustained
confirmation (:doc:`the clock and sleep machine <clock-sleep>`).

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

The bake entry point has the ``dk_sup`` backlit-sliver parameter,
because the portable core is shared verbatim with the host tools.
Every device bake passes 0. :doc:`The dark side
<../science/darkside>` documents the model.

The fade (no pixels written)
----------------------------

.. raw:: html

   <video src="../_static/img/fade.mp4" controls muted playsinline width="400"></video>

The fade-to-black screen switch, filmed from the bake (``fade.mp4``).
:doc:`The build system <../reference/build-system>` regenerates it with
``docs/gen_media.py``.

Every screen switch dims the panel's own hardware brightness (0x51)
to 0, switches the screen while the panel is black, and ramps back.
The exception is a switch between two moon screens. Airplane, WiFi
and the sleep screens share the one moon image. The sealed sketch
shows the machine. The two after it open the fade-out leg and the
three branches of ``moon_ui_screen_switched``, including the rescue
of a starved fade-in.

In the sealed sketch, ``loadScreen`` (``ui.c``) runs the both-moon
test first. It fades every switch except one where old ≠ new and both
sides show the moon (``moon_ui_screen_is_moon`` walks
``s_moon_roots``). Dimming a shared moon image would fade nothing.
Then come the self-guarded fade-out, the reparent while black, and the
one branch taken (``moon_ui.c``).

.. figure:: ../_graphs/screen-switch.svg
   :alt: The screen-switch fade machine sealed: the both-moon test, the 0x51 fade-out, the clock-widget reparent while black, and the branch that lands the new screen.
   :align: center

   The sealed view, top to bottom in the order a switch runs. The bold blue edge is the fade path; the dashed gray edge skips the fade. The amber box is the 0x51 rule every ramp obeys.

The second sketch opens the fade-out leg. ``moon_ui_fade_out`` guards
itself. With no moon, FADE ≤ 0, or a bake running, it paints plain
without setting pending. Once it commits, the fade-in is owed either
way. ``s_fade_busy`` arbitrates between the 0x51 writers, and the
light-sleep dim queues behind it. A 0x51 queued behind a strip that
never completes would park its writer forever. That was the
settings-entry freeze. The ramp starts at the tracked level ``s_panel_pct``, so
after the light-sleep dim it fades from 25 %. ``panel_hold_live()``
drops all steps and leaves the panel at its correct tracked level.

.. figure:: ../_graphs/screen-switch-fade.svg
   :alt: The fade-out leg opened: the self-guard, the owed fade-in, the ramp from the tracked level, and the radio-traffic hold that drops every step.
   :align: center

   The fade-out leg, top to bottom. The blue box is the commit point after which the fade-in is owed; gray boxes are the guard, the ramp and its start level. The amber box, on a dashed edge, is the storm case that drops the steps.

The third sketch opens the three branches of
``moon_ui_screen_switched``. Entry bookkeeping comes first. It sets
the pipelines' display gate ``s_moon_screen``. Leaving the moon
mid-presentation aborts the presentation (``s_replay_abort``). The fade-in branch
lands the new screen while the panel is still black (drain witness
"switch fade-in"), then ramps 0→100. The plain branch is the
invariant's atomic switch under ``s_rgb_mtx``, witness "screen
switch". The starved branch (#34) is the rescue described below the
code block. The shared clock widget reparents onto the new root and
refreshes from the RTC during the black window. The wake's one frame
therefore shows the current minute.

.. figure:: ../_graphs/screen-switch-branches.svg
   :alt: The three branches of moon_ui_screen_switched: the starved fade-in rescue, the fade-in leg that flushes while black and then ramps up, and the plain atomic switch.
   :align: center

   The three branches, left to right from the entry box. Amber is the starved-fade-in rescue, blue (bold edge) the normal fade-in leg, gray the plain atomic switch. Exactly one branch runs per switch.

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

The leg itself does not guarantee the fade-in; it is owed. A bake
pipeline may own the buffers (the orbit, the rebake or the hourly).
Then ``moon_ui_screen_switched`` takes its early return and paints
plain.
That branch rescues a starved fade-in. It acts only if the fade-out ramp
actually landed (tracked level at 0). It then writes a raw
``bsp_display_brightness_set(100)`` under ``s_panel_mtx`` and ignores
the radio-traffic hold. A black panel on a live app is worse than one
0x51 write on the busy bus. The wake path makes the same write.
The branch logs ``fade-in starved by the bake guard``. Without it, the
P4 bench of 2026-11-13 booted pitch black while the app was fully
alive.

The 0x51 fade writes no pixels. The panel scales everything on screen
at once (the moon, the labels, the arc), with no overlay to composite.
An overlay fade would composite a black rectangle over the screen in
steps. Each step would cost one full-screen ``lv_refr_now``, ~175 ms
of QSPI strip traffic. The panel's left-to-right strip fill would then
show as a slow crawl on every switch. That is why the fade is the only
sanctioned exception to the atomic rule: the rule still holds off the
visible path.

The light-sleep dim is the same ramp to a floor. The entry ramps down
to ``UI_LIGHT_SLEEP_DIM_PCT`` (production: 25%) over the fade duration.
The wake or an alarm ring ramps it back to 100. The frame under it
is static, so nothing moves at the dim level. The clock widget also
drops to ``UI_CLOCK_ALPHA_PCT`` (20 % alpha). The seconds timer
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
     - **1265–1524 ms** strip-loop compute, 400/400 rows (864-albedo
       PSRAM load-latency floor; bench 2026-12-02)
     - **1558–1611 ms** strip-loop compute, 650/650 rows (2048 albedo;
       bench 2026-12-02)
   * - Hourly refresh, warm card (TF hour-cache fetch)
     - **209–263 ms** whole cycle (read + decode + publish;
       ``new_moon_epoch_cached`` memoization, :commit:`dabbf475`;
       forced-hourly bench 2026-12-02). The panel does not dim, and the
       hit frame lands atomically over the old one in the bright panel.
     - **226–229 ms** whole cycle (forced-hourly bench 2026-12-02)
   * - Hourly refresh, cold card (bake + write-through store)
     - **1680 ms** whole cycle on a bake of 1265 ms (bench
       2026-12-02). The whole cycle is the bake, one atomic show and
       the store, inside the 5 s budget. The old frame is up the whole
       cycle while the seconds arc sweeps the watermark (:doc:`the
       compute progress <compute-progress>`).
     - **1971 ms** whole cycle on a 1558 ms compute (bench
       2026-12-02)
   * - Boot now-frame (the producer's final leg; the newest stored
       hour, or boot black, stands in meanwhile)
     - compute **1431–1524 ms**; the frame lands **5.0–5.1 s** after
       the boot producer starts with a card (the stored hour is up at
       **318–323 ms**); the new-moon search (1.0 s) and the full-moon
       search (2.0 s) before the bake hold core 1 for most of that wait
     - compute **1609–1611 ms**; the frame lands **4.3 s** after the
       boot producer starts (the stored hour is up at **258 ms**)
   * - Screen-switch fade (0x51 ramp, no pixels)
     - 240 ms × 2 legs, 12 steps (~100 µs param each)
     - 240 ms × 2 legs, 12 steps
   * - Light-sleep dim (the same ramp to a floor)
     - one ``UI_SCREEN_SWITCH_FADE`` ramp down to 25 %;
       clock to 20 % alpha
     - same

The bake paths share one pattern. Everything expensive is built once:
the relief cache at boot, the static frame when a bake completes. The
per-frame work is gather-class (8–50 ms). The per-frame tables
of the removed motion pipelines are in :doc:`the design history
<../project/history>`.

The clock digit roll (opt-in)
-----------------------------

The clock digits can animate a minute-pair change as a roll, like a
roller: a two-line strip with ease-out over ``CLOCK_ROLL_MS`` (300 ms),
in the direction of the wheel delta. ``UI_CLOCK_ROLL_ENABLE`` gates it,
and it is **off by default**. The roll fires exactly when the seconds
arc completes its cycle. On the bench it looks like a spurious arc
animation ("the arc seems to have an animation active when completing
the full cycle"). With the roll off, every pair change
takes the mixed-jump hard-swap branch, and the label changes in one
frame. The seconds arc's own motion is the separate fast-forward
below.

The seconds arc fast-forward (default)
--------------------------------------

The seconds arc never jumps. Two kinds of change move it by more than
one position:

- a time re-latch: a manual commit, an NTP step, a wake or sleep
  re-latch, or the screen-switch attach;
- the hand-off between seconds and bake progress.

Each fast-forwards the arc instead of snapping it.

The fast-forward is a forward ease-out sweep on the 61-position value
circle (0..60). Position 60 is the full ring, and 59 → 0 is one
position, the minute rollover a real clock makes. The sweep takes 5 ms
per position, so a full circle takes at most 300 ms, the clock roll's
``CLOCK_ROLL_MS`` budget. It always runs clockwise, the way the
seconds advance. A manual commit sweeps through the top to 0, and a
bake end unwinds full → empty → the real seconds.

A one-position change stays instant. That covers the steady +1
seconds tick and each progress strip step. The steady tick never starts a sweep, unlike
the roll above, which fires *at* the rollover.
``UI_ARC_SLEW_ENABLE`` (default on) gates the sweep. Off restores the
plain snap as the bench kill switch. The sweep is plain LVGL
invalidates, like every other arc update: no whole-panel flush, no
drain witness.

Where to go next
----------------

- :doc:`The clock and sleep machine <clock-sleep>`: the clock, the
  idle/sleep state machine and the wake paths that decide when these
  pipelines run.
- :doc:`The compute progress <compute-progress>`: the watermark and
  the seconds arc in detail.
- :doc:`The display pipeline <display>`: how a frame reaches the
  panel.
