Wall-mount trim became a roller
   The ZERO ANGLE trim used to be a thin arc handle at the panel rim, too small to grab reliably on a touch panel.
   :commit:`81bce40c` replaced it with the house 0..359 single-slot roller (the alarm/time/pomodoro picker); the roller is the value display, and a release commits and re-pushes the screen tilt.
   See :doc:`/ui/settings-display`.

Companion input removed
   The knob's earlier role was a companion input: UDP frames driving the clock's screens.
   At the owner's direction the companion code was removed from the whole repo and the clock lost its listener in :commit:`955cf91c`; the knob kept only the standalone moon display.
   See :doc:`/devices/knob`.

Demo mode and the hub ring radius
   :commit:`1d994b0d` added demo mode (an MM:SS countdown that walks the screens in order) and set the settings hub's ring radius to the balanced value that kept the exit disk and the icons an equal distance apart on the 466 px panel.
   See :doc:`/ui/settings-hub` and :doc:`/verification/demo-mode`.

Clock digit roll adopted the settings motion
   The split-flap minute-pair roll (``UI_CLOCK_ROLL_ENABLE``, off by default) took its ease-out two-line roll from the settings roller in :commit:`5f50c8d0`.
   It fires exactly when the seconds arc completes its cycle and read as a spurious arc animation, so the default stayed off.
   See :doc:`/implementation/animations` (the clock digit roll).

Orientation re-sync gated on a stable on-axis pose
   :commit:`fa0f419e` fixed a rotated ghost in the reveal and gated the 2 s press orientation re-sync so a palm released mid-flip is dropped rather than adopted as the new home pose.
   See :doc:`/implementation/clock-sleep` (the orientation pipeline).

No seconds arc on the Wi-Fi sync screen
   By user decision (2026-11-28), :commit:`a2c26da5` took the seconds arc off the transient Wi-Fi sync screen.
   A bake that runs while that screen covers the home (a boot with a failed sync, the hourly gate) therefore shows no progress bar; the old frame, or boot black, stays up the whole bake.
   See :doc:`/implementation/animations` and :doc:`/implementation/compute-progress`.

The seconds arc fast-forwards instead of jumping
   By user decision (2026-11-29), :commit:`aa23628a` made the seconds arc sweep forward (ease-out, 5 ms per position, at most 300 ms) on any change larger than one position, instead of snapping.
   ``UI_ARC_SLEW_ENABLE`` (default on) gates it; off restores the snap.
   See :doc:`/implementation/animations`.

Tilt settling gated on pose velocity
   The 1 Hz tilt monitor's slow reference EMA used to absorb the pose only while the departure from the reference stayed small.
   After a re-pose the departure pinned far above the 5° activity bar, the reference never caught up and the monitor never settled again.
   The tilt then held the idle timer every second (the device never slept), and the orientation home stayed locked to the stale pose.
   :commit:`2886635b` keyed "at rest" on the fast pose EMA's velocity instead (``UI_IMU_REST_VELOCITY_DEG``, 3°/s), so a still hold at any pose settles within a second.
   The trigger was a tilt during a Wi-Fi sync that left the screen orientation stuck and later applied it wrongly.
   See :doc:`/implementation/clock-sleep`.

Knob boot arm fits in internal RAM; the ladder rides the LVGL wrapper
   On the 2026-11-28 bench the knob's ``knob_boot`` arm task silently never existed: two 30-row flush buffers (21,600 B each) left the last-created task no internal RAM, so there was no WiFi screen, no SNTP window and the time stayed on the NVS snapshot.
   :commit:`76f8420c` cut the flush strip to 18 rows and right-sized the stack to 12 K (its ``last_frame_warm`` path had moved to ``app_main`` on 2026-11-22, so 16 K paid for work that no longer ran there).
   The same change, building on the holder-and-depth wrapper of :commit:`a44eb66c`, routed the power ladder's rungs through the reentrant LVGL wrapper: the raw mutex take plus the seam's re-take inside ``loadScreen`` had parked the supervisor at the first idle dim, freezing the board on the home frame.
   See :doc:`/implementation/knob-display`.

Manual time entry on every hub ring
   The hub's clock icon (manual time entry, ``SCREEN_ID_SETTINGS_TIME``) was first compiled for the P4 and the knob only.
   The offline-capability call in :commit:`007d31d8` made it unconditional, so every board can be corrected by hand when WiFi sync is unavailable (the S3 writes its PCF85063A, the P4 and the knob set the host clock).
   The S3's ring moved from radius 140 to the family's uniform ``UI_PX(162)`` 8-icon lattice: at 140 the 8-icon chord (~107 px) barely clears the 96 px icon ink, at 162 (~124 px) it clears with headroom.
   The P4 ring had already moved 140 → 162 in :commit:`7dc1233a` after the 2026-11-16 "speaker + rotate overlap on the P4" report.
   The S3 regular icon font tier gained the clock U+F017 (237 → 238 glyphs); before that only the 720 and 360 tiers added 61463 for the guarded clock entry.
   See :doc:`/ui/settings-hub` and :doc:`/ui/settings-time`.

Flush strips stream as 8-row chunks
   ``max_transfer_sz`` made each 25-row strip one 23,300 B transaction.
   The SPI driver bounces every transaction through its own contiguous internal-RAM DMA copy.
   After every Wi-Fi session the largest free DMA block was 19,456 B (issue #8).
   A clock-label flush during a cold hourly bake then rode out ``ESP_ERR_NO_MEM`` for ~1.8 s.
   :commit:`d9cd0e90` sets the chunk to 8 rows (7,456 B), held under one CS.
   The bench of 2026-12-02 logged no NO_MEM in 260 s of hourly cycles and syncs.
   The longer bus hold widened an old boot race: the backlight write ran beside the adapter's first flush and aborted in ``spi_device_release_bus``.
   ``main.cpp`` now takes the LVGL lock first.
   See :doc:`/implementation/display`.
