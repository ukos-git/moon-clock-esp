Boot movie and the B/W phase disc retired
   The flash-resident boot movie (the ``moon_movie`` partition, the ``moon.movie`` bake, the ``esp_new_jpeg``-based flash reader) and the black-and-white flat phase disc (``moon_bake_phase_dummy``) both went, all three boards: the clocks' first frame is now taken by a single core-1 producer — the newest stored TF hour published as the old frame (boot black when the card has none), the live now-frame baked in parallel, the finished frame landing as ONE atomic whole-panel flush; the knob keeps its saved frame (or the honest pre-frame caption) until its fresh bake lands. The ``moon_movie`` partition rows retired with the movie (the knob's coredump ring moved to the offset they left free); the movie's Kconfig knobs (``UI_MOON_BOOT_REPLAY`` / ``UI_MOON_REPLAY_FPS`` / ``UI_MOON_REPLAY_BUDGET_MS`` / ``KNOB_UI_MOVIE_ENABLE`` / ``KNOB_UI_MOVIE_FPS``) are gone.
   The ``moon_movie`` row (added 2026-11-25) sat after ``moon_assets`` on every board: on the S3 it took the space that is now the 11648 K unallocated rest, and on the knob it took today's 9088 K rest, with the knob's ``coredump`` ring after it at 0xE00000 (today auto-placed at 0x710000).
   The knob's one bake path stayed byte-identical to the final frame of its removed boot sweep (:commit:`e8efbee3`).

Compute progress replaces the bake reveal
   The bake reveal (``UI_MOON_BAKE_REVEAL`` / ``KNOB_UI_BAKE_REVEAL``, added :commit:`5008dade`) showed a computing frame as a black canvas plus one atomic strip band per 50 ms tick.
   That was the "atomicity-per-state" second exception to the atomic-frame rule.
   :commit:`ee4e3efd` deleted its display side (band state machine, pacing, heal path, the hourly fade choreography); the strip loop and its rows watermark survived as the progress source for the seconds arc.
   The same change added the phase disc and stopped the hourly refresh from riding the fade-to-black, so the old frame stays up the whole cycle.
   The 2026-11-14/15 reveal bench measured the S3 boot final leg at 2009–2615 ms (400/400 rows, 40 watermark states at ~80 ms), the S3 hourly cold cycle at 2687 ms internals / 3083 ms whole, the warm TF hit at 185–235 ms, the P4 boot final bake at 2662 ms (650/650 rows) and the knob boot bake at 2028–2059 ms revealed against a 991 ms hidden baseline.
   The 2026-12-01 bench on the current firmware replaced them (:doc:`/implementation/compute-progress`).
   The 2026-11-14 reveal bench counted the drain witness across the reveal legs: ~5 in-place heals per boot leg, 0 site restarts, 0 ``PANEL IO STUCK``. With the reveal's display side, the hourly cycle's fade-back happened at the first strip (``bake reveal: first strip up, panel brightness 0 -> 100``).
   See :doc:`/implementation/compute-progress`.

Knob observer view
   At the P1 parity step (:commit:`d177a8fb`) the knob's ``moon_ui_tz_changed`` was a no-op; :commit:`3c24316f` (2026-12-01) gave the knob full observer-view parity, with the producer gathering at the zone's city angle and a zone change re-gathering the resting frame.
   See :doc:`/implementation/observer-view`.

Observer view added
   ``UI_MOON_OBSERVER_ENABLE`` (:commit:`d177a8fb`) rotates the north-up frame to the parallactic angle of the time zone's reference city; the same change replaced the fixed UTC±hh:mm offsets with the 67 named IANA zones, which alone can carry the reference lat/lon the view is computed from.
   See :doc:`/implementation/observer-view` and :doc:`/ui/settings-tz`.

Burn-in accepted
   With the spin gone the S3 shows the Moon statically, and a faint burned-in Moon is expected on the AMOLED panel.
   The user's call (2026-11-14, :commit:`eed1d856`) is that it is a feature, not a bug, because it will likely not disturb reading the display.
   See :doc:`/implementation/animations`.

Boot replay added
   ``UI_MOON_BOOT_REPLAY`` (:commit:`dabbf475`) brought back a boot presentation as pure playback of stored TF hour frames, with no per-frame bake.
   It took the place of the computed boot sweep and set the new-moon cache policy (nothing older than the last new moon survives on the card).
   On :commit:`7693bffa` the presentation was re-sourced: the stored hours became the fallback for a flash-resident boot movie (since retired, 2026-11-28 — see the entry above), and the card's role narrowed to the hourly refresh cache.
   See :doc:`/implementation/animations`.

Knob cold-boot sweep retired
   The knob sibling dropped its own cold-boot synodic sweep (:commit:`e8efbee3`); with no SD socket it boots to the single static frame.

Spin and keep-mask removed
   The spin was the burn-in rotation: a once-baked frame re-projected by the Q15.15 gather at 8 fps and written directly to the panel, bypassing LVGL for that frame.
   Its keep-mask was a full-screen ``lv_snapshot`` overlay that kept the clock legible while the Moon rotated beneath the direct writes.
   Both went in :commit:`79937e37`; the home Moon is plain LVGL, shown static.
   The full mechanism is in the appendix below.
   See :doc:`/implementation/architecture`.

Dusk removed
   The dusk was the light-sleep entry: a constant-projection pole spin to the dark side, a backlight dim to 25 %, and the RTC countdown armed on the last frame.
   :commit:`f7740500` replaced it with a static dim frame; the shade map has host-side callers only since then, and sleep depth follows the timer instead of the animation.
   The full mechanism is in the appendix below.
   See :doc:`/implementation/animations` and :doc:`/science/darkside`.

Boot sweep removed
   The clocks' boot animation played the last synodic month: 1344 card-less, tick-displayed frames, always ending on the live full-resolution final bake.
   The clocks dropped it in :commit:`51119200`; the sweep code (``moon_sweep_task`` / ``moon_sweep_interrupt`` / ``s_sweep_*``) and its Kconfig (``UI_MOON_ANIM_*``) are gone from the tree, and the hourly refresh replaced it as the home's live motion.
   The full mechanism is in the appendix below.
   See :doc:`/implementation/animations` and :doc:`/implementation/knob-display`.

P4 moon disk upscaled
   The P4's moon disk grew from 618 to 650 px (``MOON_PX`` 650, ``MOON_R`` 325) in the seam work of :commit:`f23f9c77`.
   See :doc:`/devices/p4`.

The boot old frame waited on the cache policy
   The boot producer ran the TF cache policy (a cold ``new_moon_epoch_cached``, a ~8 s ephemeris scan) before it fetched the newest stored hour, so the old frame reached the panel 8.9 s (S3) and 6.4 s (P4) after the producer started instead of after one decode (bench 2026-12-01).
   :commit:`99e344e7` publishes the stored hour first and prunes after it: 282 ms on the S3, 268 ms on the P4.
   See :doc:`/verification/performance`.

Bakes ran 30–60 % slower than the November captures
   The 2026-12-01 bench measured the S3's static bake at 1743–2217 ms and the knob's at 1276–1379 ms (issue #7).
   In November they had read ~1.2–1.35 s and 991 ms.
   The S3 and the knob built the whole app at the IDF debug default ``-Og``.
   The strip loop also called ``vTaskDelay(1)`` after every strip, a full 10 ms tick at 100 Hz.
   :commit:`8a7ca46f` builds the moon component at ``-O2`` on every board and yields one tick per 200 ms of compute (``moon_yield_budget``).
   A global ``-O2`` was rejected: it added ~30 KB of IRAM code and starved the S3's internal heap.
   See :doc:`/verification/performance`.

The lunation searches replaced the grid scans
   The boot's now-frame waited on two ephemeris scans, not on the bake (bench 2026-12-01).
   It landed 22.8–31.1 s after the producer started on the S3 and 23.6 s on the P4; the knob's first bake came 28.8 s after boot.
   ``full_moments`` swept S·E on a 6 h grid over [t−45 d, t+15 d] and refined each peak with ``se_argmax``'s 73 samples.
   That was ~460 evaluations, ~20 s on the S3.
   ``new_moon_epoch`` swept the illumination on a 6 h grid over one synodic month, then ran a 20 min pass: ~155 evaluations, ~8 s.
   :commit:`0dbe416e` seeds both on the mean lunation and runs a bracketed golden-section search of ~40 and ~18 evaluations.
   The now-frame now lands after 5.0 s (S3) and 4.3 s (P4).
   See :doc:`/implementation/animations`.
