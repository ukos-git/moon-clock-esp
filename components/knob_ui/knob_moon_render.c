/**
 * @file knob_moon_render.c
 * @brief The P1 render seam: the moon_ui.h API implemented over the
 *        proven knob_ui producer/swap core (the plan's D-seam).
 *
 * The shared screens (components/ui screens.c/ui.c/actions.c) call the
 * moon_ui.h surface unchanged. On the two AMOLED clocks that surface is
 * moon_ui.c: PSRAM buffers, orbit, the dormant TF cache, 0x51 fades.
 * The knob is a backlit LCD with no IMU, no codec and no
 * direct-panel-write path, so most of that machinery has no analogue --
 * the honest mapping:
 *
 *   buffers/images/refresh  -> knob_ui double buffer + attach list
 *   bake-now                -> knob_ui producer (already family-correct)
 *   day tick                -> NO-OP: the knob producer runs the day tick
 *                              itself on CPU1 (1 Hz UTC check; the clock's
 *                              LVGL-task probe was the S3 minute-freeze
 *                              root cause -- the knob never puts it there)
 *   pause                   -> NO-OP (a static moon needs no parking)
 *   tilt settled            -> true (no IMU: always at rest)
 *   fade / dim / brightness -> LEDC ramps (no 0x51 to wedge: the backlight
 *                              is a GPIO PWM, safe from any task)
 *   screen_switched         -> ONE atomic lv_refr_now (the family rule;
 *                              LVGL partial flush carries it to the panel)
 *
 * Exactly two lv_refr_now owners stay true: the knob swap task and this
 * seam (the clock's screen-switch path). Settings screens (moon-less)
 * never receive moon-frame refreshes -- the swap task only ever touches
 * the attached moon images.
 */
#include "moon_ui.h"

#include "actions.h"

#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "knob_board.h"
#include "knob_ui.h"

static const char *TAG = "knob_render";

/* #ifndef-seeded (repo invariant: Kconfig 'n'/absent leaves the macro
 * UNDEFINED; these seed the Kconfig defaults, never redefine them). */
#ifndef CONFIG_UI_SCREEN_SWITCH_FADE
#define CONFIG_UI_SCREEN_SWITCH_FADE 240
#endif
#ifndef CONFIG_UI_CLOCK_ALPHA_PCT
#define CONFIG_UI_CLOCK_ALPHA_PCT 20
#endif

#define FADE_RAMP_STEP_MS 10
#define BRIGHT_STEPS 100 /* LEDC duty quantisation for percent math */

static bool s_ready;              /* buffers + descriptor up (moon_ui_init) */
static bool s_started;            /* moon_ui_start seen (log parity only) */
static volatile int s_duty;       /* LEDC mirror 0..255 (single writer per ramp) */
static bool s_fade_pending;       /* fade_out ran; screen_switched ramps back */
static lv_obj_t *s_moon_roots[8]; /* screen roots that carry a moon image */
static int s_n_roots;

/* ---- LEDC brightness (the knob's answer to the clocks' 0x51 paths) --- */

static void ramp_to(int target_duty) {
    const int from = s_duty;
    if (from == target_duty) {
        return;
    }
    const int steps = (CONFIG_UI_SCREEN_SWITCH_FADE + FADE_RAMP_STEP_MS - 1) / FADE_RAMP_STEP_MS;
    if (steps <= 1 || CONFIG_UI_SCREEN_SWITCH_FADE == 0) {
        (void)knob_board_backlight_set((uint8_t)target_duty);
        s_duty = target_duty;
        knob_ui_gasp_backlight(s_duty, s_fade_pending);
        return;
    }
    for (int i = 1; i <= steps; i++) {
        const int d = from + ((target_duty - from) * i) / steps;
        (void)knob_board_backlight_set((uint8_t)d);
        s_duty = d;
        knob_ui_gasp_backlight(s_duty, s_fade_pending);
        vTaskDelay(pdMS_TO_TICKS(FADE_RAMP_STEP_MS));
    }
    s_duty = target_duty;
    (void)knob_board_backlight_set((uint8_t)target_duty);
    knob_ui_gasp_backlight(s_duty, s_fade_pending);
}

esp_err_t moon_ui_panel_brightness_set(int pct) {
    if (pct < 0) {
        pct = 0;
    }
    if (pct > 100) {
        pct = 100;
    }
    const int duty = (pct * 255 + 50) / 100;
    (void)knob_board_backlight_set((uint8_t)duty);
    s_duty = duty;
    knob_ui_gasp_backlight(s_duty, s_fade_pending);
    return ESP_OK;
}

/* The sync-storm panel-traffic hold (moon_ui.h): the QSPI lost-DMA guard the
 * AMOLED clocks need. The knob's backlight is LEDC and its panel path has no
 * shared bus lock to wedge, so there is nothing to protect -- accept and
 * forget (the shared actions.c arms/releases around every sync kickoff). */
void moon_ui_panel_traffic_hold(bool hold) { (void)hold; }
void moon_ui_panel_traffic_hold_ext(bool hold, int cap_ms, int tail_ms) {
    (void)hold;
    (void)cap_ms;
    (void)tail_ms;
}

bool moon_ui_panel_repaint_pending(void) { return false; }

/* The boot producer (moon_ui.h, the boot-bake section) is the clocks'
 * core-1 first-frame producer: with a TF card it publishes the newest
 * stored hour as the old frame before the fresh now-bake lands. The knob
 * has no SD socket and its boot keeps the saved frame (KNOB_UI_LAST_FRAME)
 * up -- or the disk hidden under the honest pre-frame caption -- until the
 * fresh bake lands, so it is never "replaying": the shared actions.c
 * ladder-re-arm sites (wake / WiFi hand-off) never defer to a
 * presentation that cannot exist. */
bool moon_ui_replaying(void) { return false; }

/* The compute-progress seam (moon_ui.h, user decision 2026-11-24,
 * docs/implementation/compute-progress): the shared home's seconds arc
 * reads these every tick while the knob producer's bake runs. They are
 * one-line forwards to the producer's rows-completed watermark
 * (knob_ui's s_compute_active / s_compute_pub -- the per-row fences
 * order the pixels ahead of the watermark, so the seam's plain reads
 * need no lock: the arc sees either (active, rising) or (inactive,
 * ignored)). The arc snaps back to the real seconds on the next tick
 * after the finished frame lands. */
bool moon_ui_compute_active(void) { return knob_ui_compute_active(); }

int32_t moon_ui_compute_progress(void) { return knob_ui_compute_progress(); }

void moon_ui_panel_dim_ramp(int to_pct) {
    if (to_pct < 0) {
        to_pct = 0;
    }
    if (to_pct > 100) {
        to_pct = 100;
    }
    const int duty = (to_pct * 255 + 50) / 100;
    if (duty == s_duty) {
        return; /* "no-op when already at the target" (moon_ui.h) */
    }
    ESP_LOGI(TAG, "panel dim ramp %d%% -> %d%% (%d ms, LEDC)", (s_duty * 100 + 127) / 255, to_pct,
             (int)CONFIG_UI_SCREEN_SWITCH_FADE);
    ramp_to(duty);
}

void moon_ui_fade_out(void) {
    if (!s_ready || CONFIG_UI_SCREEN_SWITCH_FADE == 0) {
        return;
    }
    const int from = s_duty;
    if (from == 0) {
        s_fade_pending = true;
        knob_ui_gasp_backlight(s_duty, true);
        return;
    }
    ESP_LOGI(TAG, "screen switch fade-out: backlight %d -> 0 (%d ms)", from, (int)CONFIG_UI_SCREEN_SWITCH_FADE);
    ramp_to(0);
    s_fade_pending = true;
    knob_ui_gasp_backlight(s_duty, true);
}

/* ---- screens + frames ------------------------------------------------- */

void moon_ui_init(void) {
    s_ready = knob_ui_alloc_frames();
    /* The shared home has no bottom caption row to reserve (the clock
     * row owns the daily text): centre the disk INSIDE the seconds arc,
     * like the clocks' MOON_PX one (task #48, 2026-11-14 -- user: "the
     * moon extends over the seconds arc. it should be inside the
     * seconds arc, same as the p4 and the s3 amoled"). The home arc is
     * a full-panel object with UI_PX(10) pad -> get_center radius
     * (360 - 2*7)/2 = 173, which lv_arc treats as the stroke's OUTER
     * edge (lv_draw_sw_arc bands INWARD from it); the theme's DPX-12
     * stroke (LV_DPX_CALC(130, 15)) therefore inks 162..173. The
     * clocks park the lunar limb 12 px (S3: limb 200 vs ink inner
     * 212) / 9 px (P4: 325 vs 334) inside the ink -- r 150 at cy 180
     * reproduces the S3's 12 px relationship exactly, and the battery
     * gauge / gated progress row simply
     * overlap the frame's black surround (the #35 rule: never push the
     * disk off centre). */
    knob_ui_set_disk_geom(150.0f, KNOB_LCD_H_RES / 2);
    ESP_LOGI(TAG, "moon render seam %s (buffers %s)", s_ready ? "ready" : "DEGRADED",
             s_ready ? "up" : "failed (moon-less screens)");
}

/* The shared home's honesty caption (task #28): the legacy own-screen
 * view owned its caption row; on the shared home the seam owns one --
 * the top band, gated to the honest failure states ("no time", "moon
 * unavailable"; the daily text belongs to the clock row). The sweep's
 * "sweeping n/N" clause and its press-abort handler retired with the
 * sweep 2026-11-14. */
static lv_obj_t *s_caption_lbl;

lv_obj_t *moon_ui_create_image(lv_obj_t *parent) {
    if (!s_ready) {
        return NULL;
    }
    lv_obj_t *img = knob_ui_attach_moon_image(parent);
    if (!img) {
        return NULL;
    }
    bool seen = false;
    for (int i = 0; i < s_n_roots; i++) {
        seen |= s_moon_roots[i] == parent;
    }
    if (!seen) {
        if (parent == objects.modem_sleep && !s_caption_lbl) {
            /* Proven legacy box (montserrat 16, 240 px, DOT, centred),
             * mirrored to the TOP band: the foot belongs to the battery
             * gauge (knob_battery_ui -UI_PX(26)) and the middle to the
             * clock column. Starts hidden -- the gated swap writer
             * reveals it only while the text is a real state. */
            lv_obj_t *lbl = lv_label_create(parent);
            lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, 0);
            lv_obj_set_width(lbl, 240);
            lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 28);
            lv_obj_set_clickable(lbl, false);
            lv_obj_set_hidden(lbl, true);
            s_caption_lbl = lbl;
            knob_ui_bind_caption(lbl);
        }
    }
    if (s_n_roots < (int)(sizeof(s_moon_roots) / sizeof(s_moon_roots[0]))) {
        s_moon_roots[s_n_roots++] = parent;
    }
    return img;
}

bool moon_ui_screen_is_moon(enum ScreensEnum id) {
    lv_obj_t *root = ((lv_obj_t **)&objects)[id - 1];
    if (!root) {
        return false;
    }
    for (int i = 0; i < s_n_roots; i++) {
        if (s_moon_roots[i] == root) {
            return true;
        }
    }
    return false;
}

void moon_ui_screen_switched(void) {
    /* ONE atomic whole-panel flush of the freshly loaded screen (the
     * family rule; on the knob LVGL's own partial drain carries it --
     * there is no direct-write path to race). Then the fade-in back,
     * while the new screen is already correct on the back buffer. */
    knob_ui_gasp(KNOB_GASP_SWITCH_ENTER);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
    ESP_LOGI(TAG, "switched: enter (invalidate)");
#endif
    knob_ui_invalidate_all();
    knob_ui_gasp(KNOB_GASP_SWITCH_LOCK);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
    ESP_LOGI(TAG, "switched: taking lock for atomic refr");
#endif
    knob_ui_lvgl_lock();
    lv_refr_now(NULL);
    knob_ui_lvgl_unlock();
#if CONFIG_KNOB_DIAG_FRAME_TRACE
    ESP_LOGI(TAG, "switched: refr done, fade_pending=%d", (int)s_fade_pending);
#endif
    if (s_fade_pending) {
        s_fade_pending = false;
        knob_ui_gasp_backlight(s_duty, false);
        knob_ui_gasp(KNOB_GASP_SWITCH_RAMP);
        ramp_to(255); /* the clock ramps back after the atomic flush */
        knob_ui_gasp(KNOB_GASP_IDLE);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
        ESP_LOGI(TAG, "switched: fade-in ramp complete");
#endif
    }
}

void moon_ui_refresh(void) { knob_ui_invalidate_all(); }

void moon_ui_bake_now(int64_t utc_epoch) { (void)knob_ui_show_moon(utc_epoch); }

void moon_ui_tz_changed(void) {
    /* The observer-view re-gather (the clocks' moon_ui_tz_changed over
     * the producer core): the phase did not move, only the city the
     * frame is shown FROM. The knob's gray scratch is producer-owned
     * (no clock-style in-place re-fill under a frame mutex), so the
     * commit arms a flag and the day tick re-rotates the resting frame
     * through the ACTIVE zone at the frame's own epoch, publishing
     * through the normal atomic swap (knob_ui_tz_regather -- <= 1 s
     * commit-to-glass, no re-bake). The settings_tz roller commit
     * applies + persists the zone through the clock component first. */
    knob_ui_tz_regather();
}

void moon_ui_start(void) {
    s_started = true;
    ESP_LOGI(TAG, "moon started (static posture; the boot arm owns the phase)");
}

void moon_ui_day_tick(void) {
    /* NO-OP by design: the knob producer task runs the 1 Hz day/event
     * probe on CPU1 (knob_ui moon_task). The clock's variant of this
     * call once froze the minute roll by running the ERFA day scan on
     * the LVGL task (fixed 2026-11-09 by the worker offload) -- the
     * knob keeps the scan off the render core by construction. */
}

void moon_ui_pause(bool pause) { (void)pause; /* a static frame parks itself */ }

bool moon_ui_tilt_settled(void) { return true; } /* no IMU: always at rest */

void moon_ui_dump_hang_context(void) {
    ESP_LOGI(TAG, "hang ctx: ready=%d started=%d shown=%d duty=%d fade_pending=%d roots=%d", (int)s_ready,
             (int)s_started, (int)knob_ui_shown(), s_duty, (int)s_fade_pending, s_n_roots);
}

/* ---- home-screen dim parity (the knob power ladder's UI half) ---------
 * The clocks' dim look = hardware 25 % panel + the shared clock widget at
 * UI_CLOCK_ALPHA_PCT (20 %). knob_power owns the LEDC rung; this is the
 * object rung for the home screen (the same application point as the
 * shared light-sleep entry, actions.c, applied to the home container). */
void knob_render_set_home_dim(bool dimmed) {
    if (!objects.modem_sleep_clock) {
        return;
    }
#if CONFIG_KNOB_DIAG_FRAME_TRACE
    ESP_LOGI(TAG, "home_dim(%d): taking lock", (int)dimmed);
#endif
    knob_ui_lvgl_lock();
    lv_obj_set_style_opa(objects.modem_sleep_clock,
                         dimmed ? (lv_opa_t)(LV_OPA_MAX * CONFIG_UI_CLOCK_ALPHA_PCT / 100) : LV_OPA_COVER, 0);
    /* The seconds arc is a SIBLING of the clock container (screens.c
     * create_screen_modem_sleep), so the container's opa never cascades
     * to it -- it ticked at full brightness straight through the dim
     * phase (user 2026-11-11: "still shows the seconds tick arc in light
     * sleep"). The clocks PAUSE the seconds timer at their light-sleep
     * entry (actions.c); the knob has no light-sleep screen, so the dim
     * rung hides the arc — hiding also erases the ticking itself. */
    if (objects.arc_clock_seconds_modem) {
        lv_obj_set_hidden(objects.arc_clock_seconds_modem, dimmed);
    }
    knob_ui_lvgl_unlock();
}

/* The knob has no demo tour (no harness, no camera story): the shared
 * actions.c calls this unguarded on several paths, and on the clock
 * boards the production demo.c answers with false -- the same honest
 * answer lives here, since the knob build excludes demo.c. */
bool action_demo_active(void) { return false; }
