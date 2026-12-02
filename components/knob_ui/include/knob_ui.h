/**
 * @file knob_ui.h
 * @brief The knob's single view (K7b static + K7c day tick + K7d real
 *        time): the physical moon disk + a caption row. Glue only — the
 *        bake core lives in knob_ui.c's moon-bake section (the verbatim
 *        ported core, folded in from the standalone knob_moon component
 *        2026-12-02), the wall clock in the shared clock component; the
 *        dial stays idle
 *        until K7e (settings/power) gives it a job. The cold-boot
 *        synodic sweep retired 2026-11-14 — every boot and wake arms
 *        the static current phase.
 *
 * Threading (K7c): a producer task bakes into the back PSRAM buffer and
 * publishes a frame counter; a swap task (holding the LVGL mutex handed
 * in via knob_ui_set_lvgl_lock) swaps the image descriptor, runs ONE
 * atomic lv_refr_now and acks. The producer never touches a buffer the
 * panel might still be reading (it waits for the ack before reusing).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h" /* must precede semphr.h (IDF rule) */
#include "freertos/semphr.h"
#include "lvgl.h" /* lv_obj_t for the P1 attach API */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Eagerly load the moon assets (albedo to PSRAM, relief gradient
 *        cache built from the moon_assets partition) and report
 *        readiness.
 *
 * Call from app_main BEFORE the LVGL task is created (the proven
 * moon_esp_assets.c posture: one eager build on the main task, no
 * concurrent-build race). Idempotent -- the backend caches internally.
 *
 * @return false if the partition is missing/too small or PSRAM failed
 *         (the view then shows its "moon unavailable" caption instead
 *         of a wrong moon).
 */
bool knob_ui_init_moon_assets(void);

/** @brief Hand the view the mutex that guards LVGL (the one lvgl_task
 *         holds around lv_timer_handler in main.c), BEFORE knob_ui_create.
 *         The swap task takes it around every descriptor swap + flush. */
void knob_ui_set_lvgl_lock(SemaphoreHandle_t mux);

/** @brief Build the screen (image objects + caption), before the LVGL task
 *         starts — same context as the old K1 test screen. Allocates the
 *         PSRAM double buffer; the caption reads "moon unavailable" until
 *         the first frame lands. */
void knob_ui_create(void);

/** @brief The honest pre-frame state (K7d): assets loaded, no trusted
 *         time yet — caption "no time", disk stays hidden. A no-op once
 *         a frame path is armed or the buffers failed (the caption then
 *         already names the real failure). */
void knob_ui_show_no_time(void);

/**
 * @brief Show one UTC instant statically and drop into the idle day-tick
 *        loop (1 Hz UTC check; re-bakes on date change or event-signature
 *        change, K7c). The one opening act for EVERY boot and wake
 *        (the clock's wake policy — the knob's own cold-boot sweep
 *        retired 2026-11-14).
 *
 * Arms only: the classify + crisp bake run on the producer task (the
 * ~20 s core scan must never touch a TWDT-registered task), so the
 * caller returns at once and the producer + swap tasks are up. Calling
 * it again while armed (the K7d SNTP hook: a real time landing late)
 * re-bakes the current phase within a second.
 *
 * @return false if PSRAM or the assets failed (caption stays honest)
 */
bool knob_ui_show_moon(int64_t utc_epoch);

/**
 * @brief Arm the observer-view re-gather after a TIMEZONE commit (LVGL
 *        task, the knob's answer to the clock's moon_ui_tz_changed):
 *        the phase did not move, only the city the frame is shown FROM.
 *        The gray scratch is producer-owned (no clock-style in-place
 *        re-fill under a frame mutex), so this only sets a flag -- the
 *        day tick (1 Hz) re-rotates the resting gray frame through the
 *        ACTIVE zone's angle at the frame's own epoch and publishes it
 *        through the normal atomic swap. A no-op until a frame path is
 *        armed; a commit racing an in-flight bake lands with the new
 *        city either way (that bake reads the active zone at publish
 *        time).
 */
void knob_ui_tz_regather(void);

/* ---- P1 render-seam surface (used by knob_moon_render.c) --------------
 * The shared home screen (components/ui screens.c moon_screen_prepare)
 * hosts the moon lv_image; the producer/swap core above drives it through
 * the SAME descriptor path as the K7 own-screen view. All attach calls
 * share the one PSRAM double buffer, exactly like the clocks'
 * moon_ui_create_image across its four moon screens. */

/** @brief Allocate the PSRAM double buffer + descriptor without building
 *         any LVGL objects (shared-UI mode: the screens come from
 *         ui_init/create_screens; knob_ui_create stays the legacy
 *         own-screen path). @return false on PSRAM failure. */
bool knob_ui_alloc_frames(void);

/** @brief Create one moon lv_image on parent pointing at the shared
 *         descriptor (hidden until the first frame lands, visible
 *         immediately if a frame is already up). Returns NULL when the
 *         buffers never came up or the attach list is full (8). */
lv_obj_t *knob_ui_attach_moon_image(lv_obj_t *parent);

/** @brief Invalidate every attached moon image (LVGL task; the clock's
 *         moon_ui_refresh posture for external reparent/visibility
 *         changes). */
void knob_ui_invalidate_all(void);

/** @brief Attach the shared home's progress row to the producer's
 *         caption staging (task #28): the swap task writes it under the
 *         LVGL lock exactly like the legacy caption label, but GATED --
 *         it reveals itself only while the staged text is an honest
 *         failure state ("no time", "moon unavailable"); the shared
 *         clock row owns the daily text there. (Task #28's sweep-progress
 *         clause retired with the sweep 2026-11-14.) The render seam
 *         owns the label; passing it also enables the gated visibility
 *         (NULL detaches). */
void knob_ui_bind_caption(lv_obj_t *label);

/** @brief Override the baked disk geometry (task #35, 2026-11-13). The
 *         legacy own-screen view bakes r 150 at cy 168 — its bottom
 *         caption row owns the foot band. The SHARED home has no bottom
 *         caption (the clock row owns the daily text), so its render
 *         seam centres the disk at r 150 -- limb 17 px inside the
 *         seconds arc ink, the clocks' MOON_PX/2-to-arc containment
 *         (task #48, 2026-11-14) -- and lets the battery gauge /
 *         progress row overlap the black surround. Set
 *         before the first bake (the seam does it in moon_ui_init). */
void knob_ui_set_disk_geom(float r, int cy);

/** @brief True once the first frame has been applied to the panel. */
bool knob_ui_shown(void);

/* ---- compute progress (user decision 2026-11-24,
 * docs/implementation/compute-progress) -------------------------------
 * The knobs of moon_ui.h's compute-progress seam, over the producer's
 * rows-completed watermark (the bake publishes it row by row as it
 * runs; the shared home's seconds arc reads these from its tick). The
 * render seam implements moon_ui_compute_active /
 * moon_ui_compute_progress as one-line forwards to these. */

/** @brief True while the producer's bake is in flight. */
bool knob_ui_compute_active(void);

/** @brief Bake progress 0..100 (rows-completed watermark / rows; 0
 *         while no bake is in flight). */
int32_t knob_ui_compute_progress(void);

/** @brief [BF] bench probe (KNOB_DIAG_FRAME_TRACE only): log the hidden
 *         state of every attached moon image (named by the screen it
 *         sits on), the active screen, and the frame state (shown /
 *         pub / applied / descriptor target). The 2026-11-22
 *         black-flash capture ("the moon goes away right before
 *         entering the wifi screen") needs to see, at each boundary
 *         the flash crosses, WHICH image is hidden and WHERE the
 *         descriptor points. Takes the LVGL lock itself (recursive
 *         mux; the caller may already hold it). */
void knob_ui_bf_probe(const char *where);

/** @brief Take/give the LVGL mutex handed in via knob_ui_set_lvgl_lock
 *         (the seam's own object writes ride the same lock; recursive
 *         take from the LVGL task itself is fine — IDF mutexes are). */
void knob_ui_lvgl_lock(void);
void knob_ui_lvgl_unlock(void);

/** @brief Dim parity with the clocks' dusk (P1): drop the shared clock
 *         widget to CONFIG_UI_CLOCK_ALPHA_PCT opacity alongside the
 *         board's 25 % LEDC backlight, restore on activity. Registered
 *         as the power ladder's dim observer; takes the LVGL lock
 *         itself, so it is safe from the supervisor task. No-op on the
 *         legacy own-screen view (no shared objects were ever created). */
void knob_render_set_home_dim(bool dimmed);

/* ---- last-gasp black box (field-crash witness) -------------------------
 * The 2026-11-11 sweep-phase TG0WDT panic reset drained the USB-CDC TX
 * FIFO before any backtrace flushed: the crash was physically unwitness-
 * able (three reproduced-free bench sessions confirmed the freeze cannot
 * be provoked on demand). The gasp marker is 24 bytes of RTC_NOINIT mem-
 * ory updated with single atomic word/byte stores on the producer/swap/
 * seam/flush hot path, so the board reports WHERE it was when the last
 * crash hit, on the boot after. Reported once (magic cleared) and only
 * for crash reset reasons, so deep-sleep/dial wakes stay quiet. */
typedef enum {
    KNOB_GASP_IDLE = 0,
    KNOB_GASP_BAKE = 10,         /* producer inside bake_px (moon core) */
    KNOB_GASP_WAIT_ACK = 11,     /* producer waiting for the swap to ack */
    KNOB_GASP_PUBLISH = 12,      /* producer between bake return and s_pub++ */
    KNOB_GASP_REGATHER = 13,     /* producer inside the tz re-gather (moon core) */
    KNOB_GASP_SWAP_LOCK = 20,    /* swap blocked taking the LVGL lock */
    KNOB_GASP_SWAP_REFR = 21,    /* swap inside lv_refr_now (panel drain) */
    KNOB_GASP_SWAP_DONE = 22,    /* swap released the lock, frame visible */
    KNOB_GASP_SWITCH_ENTER = 30, /* seam: screen_switched entry */
    KNOB_GASP_SWITCH_LOCK = 31,  /* seam: taking lock for atomic refr */
    KNOB_GASP_SWITCH_RAMP = 32,  /* seam: LEDC fade-in ramp */
    KNOB_GASP_FLUSH = 40,        /* draw_bitmap call issued */
    KNOB_GASP_FLUSH_DONE = 41,   /* GPSPI trans-done ISR (frame streamed) */
} knob_gasp_stage_t;

/** @brief Record the executing section (hot path: one byte store). */
void knob_ui_gasp(knob_gasp_stage_t stage);

/** @brief Refresh the frame/publish mirrors (producer + swap call sites). */
void knob_ui_gasp_frames(uint32_t pub, uint32_t applied);

/** @brief Refresh the backlight mirrors (seam's LEDC paths). */
void knob_ui_gasp_backlight(int duty, bool fade_pending);

/** @brief Print the gasp marker + reset reason exactly once, on a boot
 *         whose reset reason is a crash (WDT/panic/int-wdt); no-op for
 *         power-on/dial/tap/deep-sleep wakes. Call from app_main once
 *         logging is up. */
void knob_ui_gasp_boot_report(void);

#ifdef __cplusplus
}
#endif
