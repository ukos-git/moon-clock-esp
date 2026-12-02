/**
 * @file knob_moon.c
 * @brief The knob's moon display core (K7b bake path + K7c event
 *        plumbing) over the verbatim ported clock core.
 *
 * The bake call sequence mirrors host_sim/main.c render_one() (the gate's
 * own path) 1:1 -- moon_geometry, then row-by-row moon_bake_rows (the
 * yield variant, same per-pixel math) with the relief gradient cache,
 * then the OBSERVER GATHER: the north-up gray frame is rotated in-plane
 * through moon_rotate_rows at the caller's Q15.15 angle and converted
 * through the armed LUT (the gather consults the EXACT LUT table the
 * plain moon_gray565 pass is; the identity angle, cos(0) = 32768 /
 * sin(0) = 0, gathers exactly (x, y), so the fixed north-up viewport is
 * the identity gather and every frame path is the one rotate path --
 * K7c's acceptance by construction, not hope). The caller owns the
 * angle: knob_ui computes the Moon's parallactic angle for the active
 * timezone's reference city (the clocks' UI_MOON_OBSERVER_* posture) or
 * passes the identity when the tilt is off or dead-banded. The dark side
 * is the COMPUTED backlit surface
 * (dark_zero = 1, the clock's wake/home posture; dk_sup stays 0.0f --
 * that bound is dusk-only).
 *
 * K7c event policy (the clock's LUT authority, verbatim -- the sweep-era
 * name): the producer classifies the display instant ONCE via
 * display_begin(), which arms the global 256-entry tint LUT before the
 * first frame; bake_display() passes the eclipse OCCLUSION on the armed
 * event. (The sweep's past-phase intermediates -- baked without the
 * occlusion so they matched the pre-event bake -- retired with the boot
 * sweep 2026-11-14.)
 */
#include "knob_moon.h"

#include <stdlib.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "moon.h"
#include "moon_assets.h"
#include "moon_consts.h"
#include "moon_event.h"
#include "moon_yield.h"

static const char *TAG = "knob_moon";

/* Bake scratch (the 8-bit gray frame), PSRAM, kept for the LARGEST edge
 * ever asked for (the panel's 360; the realloc only ever happens
 * upward). */
static uint8_t *s_gray;
static int s_gray_size;

/* The armed sky event (K7c): display_begin writes it, bake_display reads
 * it on pass_event. Single-writer discipline: only the boot core before
 * the producer task starts, then only the producer task. */
static moon_event_t s_ev;
static bool s_ev_armed;

/* The LAST bake's geometry: the re-gather (knob_moon_regather, the
 * observer-view zone-change path) re-rotates the gray scratch about the
 * SAME disk center the frame was baked at. Written by bake_frame, read
 * by knob_moon_regather (LVGL task) -- one int each, no tearing. */
static int s_last_size;
static int s_last_cx;
static int s_last_cy;

bool knob_moon_init(void) {
    const uint8_t *alb = moon_albedo();      /* loads + logs (partition -> PSRAM) */
    const moon_grel_t *grel = moon_relief(); /* builds + logs the cache */
    if (!alb || !grel || !grel->pack) {
        ESP_LOGE(TAG, "moon assets unavailable (albedo %s, relief %s) -- moon view will not render",
                 alb ? "ok" : "MISSING", grel && grel->pack ? "ok" : "MISSING");
        return false;
    }
    ESP_LOGI(TAG, "moon assets ready: albedo %dx%d, relief %dx%d, PSRAM free %d KB", MOON_ALB_W, MOON_ALB_H, MOON_DEM_W,
             MOON_DEM_H, (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    return true;
}

static bool ensure_gray(int edge) {
    if (s_gray && s_gray_size >= edge) {
        return true;
    }
    free(s_gray);
    s_gray = heap_caps_malloc((size_t)edge * edge, MALLOC_CAP_SPIRAM);
    s_gray_size = s_gray ? edge : 0;
    if (!s_gray) {
        ESP_LOGE(TAG, "PSRAM bake scratch (%d KB) failed", (int)((size_t)edge * edge / 1024));
        return false;
    }
    return true;
}

int knob_moon_display_begin(int64_t utc_epoch) {
    moon_event_classify(utc_epoch, &s_ev);
    moon_gray565_set_event(&s_ev);
    s_ev_armed = true;
    const int sig = moon_event_signature(&s_ev);
    ESP_LOGI(TAG, "display epoch %lld armed: sig 0x%02x%s%s%s%s%s", (long long)utc_epoch, sig,
             s_ev.blood ? " blood" : "", s_ev.harvest ? " harvest" : "", s_ev.blue ? " blue" : "",
             s_ev.super_moon ? " super" : "", s_ev.micro_moon ? " micro" : "");
    return sig;
}

int knob_moon_classify_signature(int64_t utc_epoch) {
    moon_event_t ev;
    moon_event_classify(utc_epoch, &ev);
    return moon_event_signature(&ev);
}

/* The shared bake frame builder (both public bakes): guards, geometry,
 * the armed event, the gray row loop, the observer gather, the bench
 * acceptance log. With pub_rows the rows-completed watermark advances
 * after every gray row (rows fully baked), so the compute-progress seam
 * (knob_ui's rows watermark, user 2026-11-24) can read any completed
 * prefix while the bake runs; nothing DISPLAYS the partial prefix (the
 * strip reveal that was its consumer retired 2026-11-24), and `out` is
 * written only by the gather -- so no per-row fence is owed anymore
 * (the s_pub fence in knob_ui's bake_publish orders the finished buffer
 * ahead of the publish counter, as before). Row-by-row bake_rows with a
 * vTaskDelay every 16 rows keeps the idle task + TWDT fed either way. */
static bool bake_frame(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch,
                       volatile uint32_t *pub_rows, int32_t cos15, int32_t sin15, int64_t *bake_ms_out) {
    const uint8_t *alb = moon_albedo();
    const moon_grel_t *grel = moon_relief();
    if (!out || size <= 0 || !alb || !grel || !grel->pack) {
        return false;
    }
    if (!ensure_gray(size)) {
        return false;
    }

    /* The re-gather's geometry source: record where THIS frame's disk
     * sits (the rotation is about the disk center, never the frame
     * center -- the legacy own-screen view bakes 12 px below centre). */
    s_last_size = size;
    s_last_cx = cx;
    s_last_cy = cy;

    moon_geom_t g;
    moon_geometry(utc_epoch, &g);
    const moon_bake_ev_t *bev = (s_ev_armed && moon_event_any(&s_ev)) ? &s_ev : NULL;
    const int64_t t0 = esp_timer_get_time();
    int64_t last_yield = t0;
    /* Phase 1: the north-up gray bake, row by row. */
    if (pub_rows) {
        *pub_rows = 0;
    }
    for (int y = 0; y < size; y++) {
        moon_bake_rows(&g, alb, grel, s_gray, size, radius, (float)cx, (float)cy, MOON_ALB_W, MOON_ALB_H, y, y + 1,
                       /*dark_zero=*/1, /*dk_sup=*/0.0f, bev);
        if (pub_rows) {
            *pub_rows = (uint32_t)(y + 1);
        }
        moon_yield_budget(&last_yield); /* feed IDLE1 + TWDT on a 200 ms budget
                                         * (moon_yield.h; the clock bake's cadence) */
    }
    /* Phase 2: the observer gather: north-up gray -> RGB565 through the
     * in-plane rotation at the caller's Q15.15 angle (the identity angle
     * IS the fixed north-up viewport -- the plain LUT pass reduced to it)
     * and the armed LUT inside the gather (the event tint rides). 8-row
     * bands; the whole tail is short against the 5 s TWDT window, so a
     * single mid-point yield feeds IDLE1 (a larger panel would not be). */
    for (int y = 0; y < size; y += 8) {
        const int y1 = (y + 8 > size) ? size : y + 8;
        moon_rotate_rows(s_gray, size, out, size, cx, cy, cx, cy, cos15, sin15, y, y1);
        if (y + 8 == size / 2) {
            vTaskDelay(1);
        }
    }
    /* Bench acceptance line (illum must match the day's published
     * phase): every frame -- boot/wake static, day tick, demo phase --
     * logs its bake. */
    ESP_LOGI(TAG, "bake %dx%d r=%.0f in %lld ms (illum %.1f%%, ss=(%.2f,%.2f), dist %.0f km)", size, size, radius,
             (long long)((esp_timer_get_time() - t0) / 1000), g.illum * 100.0, (double)g.subsolar_lon,
             (double)g.subsolar_lat, (double)g.distance_km);
    if (bake_ms_out) {
        *bake_ms_out = (esp_timer_get_time() - t0) / 1000;
    }
    return true;
}

bool knob_moon_bake_display(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch, int32_t cos15,
                            int32_t sin15, int64_t *bake_ms_out) {
    return bake_frame(out, size, radius, cx, cy, utc_epoch, NULL, cos15, sin15, bake_ms_out);
}

bool knob_moon_regather(uint16_t *out, int size, int32_t cos15, int32_t sin15) {
    if (!out || size <= 0 || !s_gray || s_last_size != size) {
        return false;
    }
    /* Rotate about the LAST bake's disk center (never the frame center
     * -- the legacy own-screen view bakes 12 px below centre), the same
     * anchor its own gather leg used. */
    moon_rotate(s_gray, s_last_size, out, size, s_last_cx, s_last_cy, s_last_cx, s_last_cy, cos15, sin15);
    return true;
}

bool knob_moon_bake_display_progress(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch,
                                     volatile uint32_t *pub_rows, int32_t cos15, int32_t sin15, int64_t *bake_ms_out) {
    return bake_frame(out, size, radius, cx, cy, utc_epoch, pub_rows, cos15, sin15, bake_ms_out);
}

/* The last NEW MOON at or before utc_epoch -- the clock's new_moon_epoch
 * (components/ui/moon_ui.c) verbatim: coarse 6 h grid backwards over at
 * most one synodic month brackets the illumination minimum, the fine
 * 20 min pass refines only the coarse minimum and its two neighbors
 * (a full 20-min grid over 29.53 d would be ~2200 ephemeris calls). The
 * 1e-6 slack keeps a flat/tied coarse step from drifting the fine pass
 * to a neighboring cycle's minimum. Returns < utc_epoch by construction;
 * the caller clamps the span. Yields every 32 calls (the clock joins its
 * scan the same way). */
int64_t knob_moon_new_moon_epoch(int64_t utc_epoch) {
    moon_geom_t g;
    int64_t best = utc_epoch - (int64_t)(29.53 * 86400);
    float best_illum = 1.0f;
    int n = 0;
    for (int64_t e = utc_epoch - (int64_t)(6 * 3600); e >= utc_epoch - (int64_t)(29.53 * 86400); e -= 6 * 3600) {
        if (++n >= 32) {
            n = 0;
            vTaskDelay(1);
        }
        /* moon_geometry() is void and no-ops on the (never-seen) ephemeris
         * failure: preset illum so a failed call can never win. */
        g.illum = 1.0f;
        moon_geometry(e, &g);
        if (g.illum < best_illum - 1e-6f) {
            best_illum = g.illum;
            best = e;
        }
    }
    int64_t fine_best = best;
    float fine_illum = best_illum;
    n = 0;
    for (int64_t e = best + 6 * 3600; e >= best - 6 * 3600; e -= 20 * 60) {
        if (++n >= 32) {
            n = 0;
            vTaskDelay(1);
        }
        g.illum = 1.0f;
        moon_geometry(e, &g);
        if (g.illum < fine_illum - 1e-6f) {
            fine_illum = g.illum;
            fine_best = e;
        }
    }
    return fine_best;
}
