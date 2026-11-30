/**
 * @file knob_moon.h
 * @brief The knob's moon display core (K7, task #24): the clock's portable
 *        moon core (components/moon/core, verbatim) + the ESP partition asset
 *        backend, wrapped for the knob. Physics-only -- no lvgl/esp_lcd in
 *        here (the lv_image glue is knob_ui), so the frame path stays
 *        identical to the host gate (host_sim --target knob).
 *
 * Event policy lives HERE, not in the view: the view never includes a core
 * header (the moon_bake_ev_t type stays private), it only drives
 * display_begin()/classify_signature()/bake_display(). That mirrors the
 * clock's LUT authority (the sweep-era name): classify the display epoch
 * ONCE, arm the gray->565 tint LUT, then let every frame convert through
 * it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Eagerly load the assets (albedo to PSRAM, relief gradient cache
 *        built from the moon_assets partition) and report readiness.
 *
 * Call from app_main BEFORE the LVGL task is created (the proven
 * moon_esp_assets.c posture: one eager build on the main task, no
 * concurrent-build race). Idempotent -- the backend caches internally.
 *
 * @return false if the partition is missing/too small or PSRAM failed
 *         (the view then shows its "moon unavailable" caption instead
 *         of a wrong moon).
 */
bool knob_moon_init(void);

/**
 * @brief Arm the display epoch's sky event (the LUT authority, K7c).
 *
 * Classifies the instant, sets the gray->RGB565 tint LUT
 * (moon_gray565_set_event) and remembers the event so bake_display()
 * passes the eclipse occlusion on it. The producer arms it before the
 * opening presentation and the day tick re-arms it when the signature
 * changes.
 *
 * @return the event's 5-bit signature (0 = an ordinary instant)
 */
int knob_moon_display_begin(int64_t utc_epoch);

/**
 * @brief The instant's event signature WITHOUT touching the LUT
 *        (moon_event_signature of a fresh classification). The day tick
 *        polls this at 1 Hz and re-arms via display_begin() on change
 *        (an eclipse starts at the hour it happens, not at UTC
 *        midnight).
 */
int knob_moon_classify_signature(int64_t utc_epoch);

/**
 * @brief Bake one display frame crisp at `size` (the only posture since
 *        the boot sweep retired 2026-11-14): gray bake (relief-displaced
 *        Lambert, COMPUTED backlit dark side, dk_sup 0 -- the wake/home
 *        posture), then the OBSERVER gather: the north-up gray frame is
 *        rotated in-plane by Q15.15 cos15/sin15 through the armed LUT
 *        (moon_rotate -- the LUT pass is its identity, cos = 32768,
 *        sin = 0) into out. The caller owns the angle: knob_ui computes
 *        the Moon's parallactic angle for the active timezone's
 *        reference city (the clocks' UI_MOON_OBSERVER_* posture) and
 *        passes the identity when the tilt is off/dead-banded.
 *
 * The armed event always passes (every frame here is a current-phase or
 * canonical-demo frame; the sweep's past-phase intermediates that baked
 * without the occlusion are gone). Row-by-row bake (moon_bake_rows) with
 * a yield every 16 rows keeps the idle/WDT fed.
 *
 * @param out         size*size RGB565 (caller-owned PSRAM)
 * @param size        square edge in px (360 on this panel)
 * @param radius      disk radius in px
 * @param cx,cy       disk center in px
 * @param utc_epoch   UTC seconds since 1970 (the caller owns the time
 *                    source: KNOB_MOON_TEST_EPOCH until knob_time, K7d)
 * @param cos15,sin15 the in-plane gather angle, Q15.15 (32768/0 = the
 *                    identity / fixed north-up viewport)
 * @param bake_ms_out optional, filled with the bake wall time
 * @return false on allocation failure (out then undefined)
 *
 * Every frame logs the bake line the bench acceptance reads
 * (illum/ss/dist).
 */
bool knob_moon_bake_display(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch, int32_t cos15,
                            int32_t sin15, int64_t *bake_ms_out);

/**
 * @brief The watermark bake (user decision 2026-11-24,
 *        docs/implementation/compute-progress): the SAME frame as
 *        bake_display (same rows, same armed event, same gather angle,
 *        same bake log line) built WITH A rows-completed watermark.
 *
 * Each gray row is baked before the watermark advances (rows fully
 * baked), and the finished gray frame is then gathered row-band by
 * row-band through the in-plane rotation -- the screens' seconds-arc
 * progress bar (the compute-progress seam) reads [0, *pub_rows) at any
 * time (fenced like the frame counter; the producer writes, the seam
 * only reads). Nothing DISPLAYS the partial prefix (the retired strip
 * reveal was that consumer); the watermark is the progress source, and
 * the finished buffer is applied as one atomic whole-panel flush by the
 * publish. The math and the final pixels are bake_display's; only the
 * phase order changes.
 *
 * @param pub_rows    the watermark the producer advances (caller-owned,
 *                    volatile, gray rows fully baked)
 */
bool knob_moon_bake_display_progress(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch,
                                     volatile uint32_t *pub_rows, int32_t cos15, int32_t sin15, int64_t *bake_ms_out);

/**
 * @brief Re-gather the LAST baked gray frame through the in-plane
 *        rotation at (cos15, sin15) into `out` -- the observer-view
 *        RE-GATHER on a zone change (knob_ui_tz_regather): the phase did
 *        not move, only the city the frame is shown FROM, so the
 *        north-up gray scratch is re-rotated (and re-converted through
 *        the armed LUT) instead of re-baked. The rotation is about the
 *        last bake's disk center, exactly the bake's own gather leg.
 *        The identity angle IS the fixed north-up viewport, which also
 *        heals the other direction: a tilted frame falls back to
 *        north-up when the new zone's q sits in the dead band.
 *
 * PRODUCER-ONLY: the gray scratch is producer-owned (no mutex, no fence
 * -- the knob_ui producer task is the sole caller), so the re-gather
 * rides the normal publish/swap handshake instead of an in-place write.
 *
 * @param out      size*size RGB565 (caller-owned; the producer's back
 *                 buffer on a re-gather)
 * @param size     square edge in px (must match the last bake's size)
 * @param cos15,sin15 the in-plane gather angle, Q15.15
 * @return false if no frame was ever baked or the size mismatches the
 *         last bake (the caller then falls back to a re-bake)
 */
bool knob_moon_regather(uint16_t *out, int size, int32_t cos15, int32_t sin15);

/**
 * @brief The last NEW MOON at or before utc_epoch: coarse 6 h then fine
 *        20 min illumination-minimum scan over one synodic month (the
 *        clock's new_moon_epoch, verbatim logic). ~hundreds of
 *        moon_geometry calls; yields periodically. The demo tour's only
 *        helper (the boot sweep, its other user, retired 2026-11-14).
 */
int64_t knob_moon_new_moon_epoch(int64_t utc_epoch);

#ifdef __cplusplus
}
#endif
