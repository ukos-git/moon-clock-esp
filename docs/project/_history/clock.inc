Ship no alarms by default
   A fresh flash must not arm an unasked-for ring: the project default became comments-only (``# no alarms``) in :commit:`dadfc2c5`.
   See :doc:`/reference/spiffs-store`.

S3's alarm interrupt gated on the rule cache
   The S3's ALM0 interrupt fired on the RTC's latched AF flag.
   A latched AF with no rule scheduled is a stale latch (for example, after the last rule was deleted), so :commit:`08645912` gated the fire path on the scheduler's cache (``clock_alarm_get_next_scheduled``), matching the P4 parity.
   See :doc:`/implementation/clock-sleep`.

0-rule alarm reload fires the update callback
   Deactivating the last rule reloaded the scheduler with zero rules but did not fire the same alarm-update callback a rule write does, so the home's alarm row kept showing the deactivated time from a stale cache (on the PCF85063A boards the cache clear was even compiled out).
   :commit:`94806f03` dropped the cached next-alarm time on **every** board and fired the callback on the 0-rule reload too, so the row goes to ``--:--`` immediately.
   See :doc:`/ui/settings-alarm`.

Wake syncs failed on a stopped DHCP client
   The radio teardown stops the DHCP client while the radio is still up, so the RELEASE goes out over a live softmac.
   Nothing restarted it: the default connect handler took the netif for a static-IP one (``invalid static ip``), and every sync after the boot one timed out without an address on the S3 and the P4 (bench 2026-12-01).
   :commit:`a9f734bb` re-arms the client in ``wifi_manager_init``; the wake syncs then got an IP in ~2.4 s (S3) and ~4.5 s (P4).
   See :doc:`/implementation/display`.

settings.txt saved two keys under each other's names
   The save format listed ``idle_timeout_enable`` before ``deep_sleep_countdown_sec`` while the arguments passed the countdown first, so a reboot read the countdown back as its default and the idle kill switch as always on.
   :commit:`28e256c8` matched the format to the arguments, and :commit:`8b3c4996` added the host round trip (``host_sim/settings_test.c``) that catches it.
   See :doc:`/reference/spiffs-store`.

The legacy animation keys left settings.txt
   ``boot_anim_enable`` and ``dusk_anim_enable`` outlived the boot sweep and the dusk (removed 2026-11-13): the store parsed and re-saved them so an old card round-tripped, no screen wrote them and nothing read them.
   The user dropped them (issue #5, 2026-12-01). The parser already skips unknown lines, so an old card still loads; its next save writes the seven live keys only.
   See :doc:`/reference/spiffs-store`.

Every boot ran a second Wi-Fi sync
   ``main.cpp`` tears the radio down right after the boot NTP, so the wake handler's "connected and fresh" shortcut never fired at boot.
   Every boot therefore ran a redundant on-demand sync (~2.4 s on the S3) and showed the Wi-Fi screen.
   That broke the decision that the Wi-Fi screen never shows on the boot success path.
   Its internal-heap squeeze also raced the boot producer's 12 KB stack ("boot producer task failed; baking the current phase inline") and the first flush strips.
   :commit:`ebe9d039` adds ``action_boot_clock_fresh``.
   ``main.cpp`` calls it when the boot NTP succeeded, and the boot wake goes straight to the home screen.
   See :doc:`/reference/build-system`.

The knob's own time component and timezone key
   Until 2026-12-02 the knob carried a ``knob_time`` component with its own boot-sync window, and its caption read a private ``KNOB_TZ`` zone.
   :commit:`a7a20357` dissolved ``knob_time``.
   Its one-time NVS migration became a static function in ``main/main_knob.c``, the bench frozen-epoch key moved to ``knob_ui`` (``KNOB_TIME_USE_TEST_EPOCH``), and the boot-sync window became the family key ``CLOCK_NTP_TIMEOUT_MS``, pinned to 20000 in ``sdkconfig.defaults.knob``.
   ``KNOB_TZ`` retired with the legacy own-screen build: the caption inherits the clock's zone.
   The same commit renamed ``knob_battery`` and ``knob_power`` to the device-neutral ``battery`` and ``power``.
   See :doc:`/devices/knob`.
