.. NOTE: shared fragment — see kconfig-board-choice.inc for the conventions
   (no headings, ../<section>/<page> :doc: targets).

Twenty-six keys across three menus (the ``battery``, ``power`` and
``knob_ui`` components' own ``Kconfig`` files; the shared clock keys
the P0 seam brings in are listed on the page above — including
``CLOCK_NTP_TIMEOUT_MS``, the knob's 20 s boot-fix window since the
``knob_time`` component dissolved 2026-12-02; the battery divider's
``_NUM``/``_DEN`` pair shares one row):

.. list-table::
   :header-rows: 1
   :widths: 30 18 52

   * - Key
     - Default
     - Meaning
   * - ``KNOB_UI_ENABLE``
     - ``y``
     - The P1 umbrella: ``y`` boots the **shared** home screen
       (``components/ui`` over the render seam); ``n`` keeps the K7
       own-screen moon view (disk + caption) and keeps ``ui`` out of
       the runtime start — the plan's staged bring-up
       (:doc:`the knob display <../implementation/knob-display>`)
   * - ``KNOB_UI_LAST_FRAME``
     - ``y``
     - Show the persisted last frame before the fresh wake bake lands:
       deep sleep loses the PSRAM double buffer, so every dial/tap/
       TIMER wake would otherwise start from a black window behind the
       Wi-Fi + NTP window. ``y`` persists the last applied frame to
       ``/spiffs/moon_frame.bin`` (raw RGB565, 259,200 B + a 24-byte
       header: magic, baked epoch, UTC day, event signature, crc32)
       **only when the (day, signature) pair changed** — one ~259 K
       flash rewrite per UTC day or sky-event change, not per wake —
       and the next boot's first arm shows a saved frame at most 2
       days old as ONE atomic whole-panel flush, the caption seeded
       from the saved instant (the shared home's gated row hides it;
       the legacy view rolls it with the minute like any day-tick
       frame); the fresh bake then lands over it as one atomic swap
       (the old-frame-then-atomic posture the day tick keeps, now real
       across deep sleep). With no usable frame saved (the very first
       boot after a fresh flash wipes the file with the spiffs image)
       the disk stays hidden (the "moon unavailable" caption, the
       honest pre-frame state) until the fresh bake lands and unhides
       it (:doc:`the knob display
       <../implementation/knob-display>`)
   * - ``KNOB_MOON_TEST_EPOCH``
     - ``1794175200``
     - Frozen UTC instant for bench builds (used **only** under
       ``KNOB_TIME_USE_TEST_EPOCH``); what keeps the K7b/K7c
       acceptance epochs reproducible
       (:doc:`the knob display <../implementation/knob-display>`)
   * - ``KNOB_DEMO_MODE``
     - ``n``
     - Bench demo tour (the knob half of
       :doc:`demo mode <../verification/demo-mode>`): after the boot
       presentation the producer walks 8 canonical phases of the
       current synodic month + a live-now step, holding each
       ``KNOB_DEMO_PHASE_SEC``; the power ladder stays held (no dim,
       no deep sleep), every step logs a ``phase=`` marker, and the
       caption names the phase in the legacy view (under the shared
       home the log marker carries it)
   * - ``KNOB_DEMO_PHASE_SEC``
     - ``15`` (5..600)
     - Seconds per demo phase step (``KNOB_DEMO_MODE`` only)
   * - ``KNOB_TIME_USE_TEST_EPOCH``
     - ``n``
     - Bench only: treat ``KNOB_MOON_TEST_EPOCH`` as trusted "now"
       and never start SNTP. Production leaves it ``n``: SNTP truth
       or ``no time``. (In ``knob_ui``'s ``Kconfig`` since the
       ``knob_time`` component dissolved 2026-12-02; the boot-fix
       window it once paired with is the family's
       ``CLOCK_NTP_TIMEOUT_MS``, pinned 20 s in the knob defconfig,
       and the caption TZ key retired with the legacy own-screen
       build — the caption inherits the CLOCK's zone)
   * - ``POWER_DIM_AFTER_S``
     - ``15`` (0..3600)
     - Seed for the dim rung (0 = never): since P2 the light-sleep
       screen's roller (``settings.txt`` ``idle_timeout_sec``) drives
       the rung live and this value only applies while the store
       holds 0
   * - ``POWER_DIM_DUTY``
     - ``64`` (1..254)
     - LEDC duty while dimmed (full = 255). 64 = the P1 dim-parity
       value: 25 %, the clocks' light-sleep panel; the shared clock
       widget drops to ``UI_CLOCK_ALPHA_PCT`` alongside it
   * - ``POWER_ALARM_TIMER_WAKE``
     - ``y``
     - Deep sleep arms the S3 internal RTC timer for the next fixed
       alarm rule next to the injected wake pads (the user's
       alarm-across-deep-sleep choice). ``n`` = GPIO-only sleep,
       alarms fire only while awake
   * - ``POWER_ALARM_GRACE_S``
     - ``300`` (30..900)
     - A TIMER wake within ± this of the recomputed rule **is** the
       alarm (silent alarm visual); the RC-drift window
   * - ``POWER_ALARM_LATE_MAX_S``
     - ``900`` (300..7200)
     - Early wakes within this hold at 1 Hz until the rule (never an
       early ring); anything further off (either way) is a stale
       fire → normal dial wake
   * - ``POWER_ALARM_MAX_SLEEP_GAP_S``
     - ``82800`` (3600..172800)
     - Beyond this distance to the next rule (weekday-mask holes like
       Friday→Monday) the sleep is GPIO-only; a rule inside 60 s
       **defers** the sleep for the awake esp_timer instead
   * - ``POWER_SLEEP_TIMEOUT_S``
     - ``60`` (0..36000)
     - Seed for the deep-sleep countdown (0 = never sleep): since P2
       the deep-sleep screen's roller (``settings.txt``
       ``deep_sleep_countdown_sec``) drives it live and this value
       only applies while the store holds 0. Sleep is additive —
       one countdown AFTER the dim rung, both from the last
       activity; the boot arm and the opening act HOLD the ladder,
       and the shared ``clock``/``epoch`` snapshot is saved first
   * - ``POWER_TOUCH_WAKE``
     - ``y``
     - Also arm EXT1 ANY_LOW on the board's touch INT pad (the knob:
       the CST816S INT, GPIO 9): a screen tap wakes like a dial
       detent; a pending INT pulse is cleared by the injected touch
       read before sleeping, a rejected pad degrades to
       primary-pad-only
   * - ``POWER_SLEEP_ALLOW``
     - ``y``
     - ``n`` = the sanctioned log-only bench mode: the would-be sleep
       and the EXT0 RTCIO verdict are logged and the device stays
       reachable over USB-JTAG. Production ships ``y``
   * - ``BATTERY_GAUGE``
     - ``y``
     - The battery gauge: an ``adc_oneshot`` read on GPIO 1 rendered
       as an **iPhone-style battery icon** (outline + nub +
       proportional fill) at the bottom centre of the shared home —
       the docked fill takes the theme's moon color (the seconds-arc
       ink, not the reference green), red at or below
       ``BATTERY_LOW_PCT``, bolt when docked (knob-side overlay,
       minute refresh). ``n`` leaves every entry point inert — no
       ADC init, no icon
       (:doc:`the knob display <../implementation/knob-display>`)
   * - ``BATTERY_ADC_CHANNEL``
     - ``0`` (0..7)
     - ADC_UNIT_1 channel for the sense line — GPIO 1 is ADC1_CH0;
       ADC1 only, ADC2 is unusable while the radio runs
   * - ``BATTERY_DIV_NUM`` / ``_DEN``
     - ``2`` / ``1``
     - Cell = sense × NUM / DEN across the 10K/10K divider — the
       **placeholder** pair: half-rail maths until the multimeter
       settles cell vs VBUS on the top rail
   * - ``BATTERY_MV_EMPTY``
     - ``3300`` (2500..3800)
     - Cell mV at 0 % — LiPo **placeholder**, linear scale
   * - ``BATTERY_MV_FULL``
     - ``4200`` (3600..4500)
     - Cell mV at 100 % — LiPo **placeholder**; the percentage is
       clamped between the pair
   * - ``BATTERY_CHARGING_MV``
     - ``4400`` (0..5200)
     - The bolt heuristic: the board has no charge-state line, but
       docked the sense line reads the USB rail (bench signature
       ~4522 mV, far above the 4200 mV cell ceiling) — at or above
       this cell-mV read the icon takes its docked look (theme-color
       fill + bolt). ``0`` = bolt off
   * - ``BATTERY_LOW_PCT``
     - ``20`` (1..99)
     - iOS-style low-battery red: at or below this percent the fill
       turns red; decorative until the multimeter session settles the
       placeholder calibration
   * - ``KNOB_DIAG_FRAME_TRACE``
     - ``n`` (bench)
     - Bench-only: log flush start/complete, swap apply begin/end,
       and every leg of the fade + atomic
       screen switch, so a frozen board's LAST log line names the
       stuck section
   * - ``KNOB_DIAG_PANIC_AT_FRAME``
     - ``0`` (bench)
     - Black-box self-test: ``abort()`` the producer after N
       published frames (the hook rides the static boot bake —
       there, ``1`` is the meaningful value); the boot after MUST
       print the gasp line and the
       flash coredump must be readable — proves the crash witness
       end to end; ``0`` = dead (production)
   * - ``KNOB_TEST_CLASSIFY_STRESS``
     - ``0`` (bench)
     - The deterministic repro of the tick-ISR crash family: the
       ``moon_task`` hammers a fresh event-classify signature N
       times (a swept epoch per pass), each pass preceded by a
       ``settings_store_save()`` — the spiffs write that drops the
       cache and is what turned the field crash on. Red on a
       PSRAM-backed bake task stack (the IDF
       ``esp_task_stack_is_sane_cache_disabled()`` assert), green on
       the internal-RAM stack the producer boots with today;
       logs progress every 50 passes and ``classify-stress: PASS N``
       on survival (:doc:`the knob display
       <../implementation/knob-display>`)
