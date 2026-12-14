/**
 * Moon phase UI (device side of components/moon).
 *
 * Runtime model (see components/moon/include/moon.h for the portable core):
 *   - one 8-bit grayscale bake (moon_bake) of the lit disk in the FIXED
 *     Earth viewport, only when the phase changes (~daily) or when the
 *     tilt moves the orbit (sphere model, below);
 *   - the home screen shows the finished frame as a STATIC image with
 *     plain LVGL. The burn-in spin that used to rotate the frame in
 *     place (direct panel writes at 8 fps) was removed 2026-11-13 --
 *     its compositing machinery caused the clock-row flicker family
 *     and cost more than the burn-in duty it served.
 *
 * Boot (the boot-bake section): a core-1 producer takes the first
 * frame. With a TF card that holds stored hours (the hourly refresh's
 * cache) it publishes the NEWEST stored hour as the old frame -- ONE
 * atomic whole-frame show -- and then bakes the live current phase in
 * the same bounce and lands the now-frame as ONE atomic whole-panel
 * flush over it. With no card / no stored hour the panel sits black
 * (the honest pre-frame state) while the now-frame bakes; the day-tick
 * re-bake takes the first frame whenever the clock syncs. While the
 * now-frame bakes the COMPUTE section (user decision 2026-11-24,
 * docs/implementation/compute-progress) shows the computation INSTEAD
 * of the result: the home seconds arc doubles as a progress bar driven
 * by the producer's rows-completed watermark (the wifi screen has no
 * arc). Demo mode and a failed task spawn bake the current phase
 * synchronously in moon_ui_start; the tick displays it whole. The
 * retired boot movie and boot sweep are in docs/project/history.rst.
 *
 * Display invariant (the "no top-to-bottom" rule): every frame the
 * pipeline produces -- orbit sweep frame, re-bake, the hourly refresh,
 * the boot producer's first frame, and even a screen switch -- is
 * displayed as ONE
 * atomic whole-frame / whole-panel lv_refr_now under the buffer mutex.
 * A frame must never be left for LVGL's async refresh to drain in
 * 25-row strips (that is the visible top-to-bottom crawl), and no
 * pending full-screen invalidation (e.g. a screen-load animation) may
 * ride along in one of these flushes -- a screen switch is a plain
 * lv_scr_load + one atomic whole-panel flush
 * (moon_ui_screen_switched). The ONE sanctioned exception: the
 * hardware brightness fade (UI_SCREEN_SWITCH_FADE) -- a
 * panel-brightness ramp that writes no pixels, whose one atomic flush
 * of the new frame runs while the panel is dimmed to black. (The
 * second flow that once rode this exception -- the hourly's
 * fade-to-black + the strip-by-strip bake reveal -- is retired
 * 2026-11-24: the compute progress above replaces it; the hourly never
 * dims, and in-flight bakes write only the PSRAM bounce, so every
 * resting panel state is a complete frame.)
 *
 * Once per hour the home's moon refreshes (the hourly section): a
 * core-1 task produces the current-phase frame at the HOUR CENTRE (the
 * TF hour cache serves it when the card has it, else a full bake with
 * write-through store), and the finished frame lands as ONE atomic
 * whole-panel flush -- into the BRIGHT panel: the old frame stays up
 * the whole bake (user 2026-11-24) and the seconds arc sweeps the
 * progress in its place. Nothing animates on 0x51 -- the clock, the
 * alarm row and the seconds keep running, and the refresh is skipped
 * while the device is idle, on a moon-less screen, or while another
 * pipeline / 0x51 ramp owns the buffers.
 *
 * Tilt input: the on-board QMI8658 (components/imu) is the ONLY input
 * to the moon (touch is the core-UI wake input, never a moon input).
 * The moon keeps the FIXED Earth viewport (the sub-Earth point is up,
 * posangle applied); the tilt changes only which side of the sphere the
 * camera sees (there is no in-plane rotation input):
 *
 *   - out-of-plane orbit (the sphere model): the angle between the
 *     screen normal and vertical, asin(-gz) in screen coordinates --
 *     0 deg when the device is vertical (wall mount: the DEFAULT
 *     viewport), 90 deg flat on a table. It rotates the camera around
 *     the moon, so the dark side can be peeked at (on a near-full moon
 *     that reveals the unilluminated limb). The chip's z axis is the
 *     out-of-screen axis (calibrated (0, 0, -1) at rest), so the raw
 *     reading is used as-is. The orbit is low-passed
 *     (UI_MOON_ORBIT_LPF_ALPHA), dead-zoned (UI_MOON_ORBIT_DEADZONE_DEG,
 *     above the measured at-rest jitter floor), clamped to +/-
 *     UI_MOON_ORBIT_MAX_DEG (default 30) and quantized to
 *     UI_MOON_ORBIT_STEP_DEG (default 1); only the quantized target
 *     triggers a re-bake.
 *
 * With the IMU absent or UI_IMU_ENABLE off the moon is static. The IMU
 * angle sign is a Kconfig knob (UI_IMU_ANGLE_SIGN) because the board's
 * IMU mounting orientation is not known at code level; it applies to
 * the orbit and to the tilt activity/wake threshold.
 *
 * The orbit re-bake: changing the camera basis cannot be gathered in
 * place, so the current phase is baked again with the basis pre-rotated
 * (moon_orbit_geometry rotates the (right, up, E) basis; the core
 * bake is unchanged and stays gate-safe). A dedicated task bakes the
 * whole frame off screen (~1.7-2.4 s with the relief DEM, row by row
 * so a cancel is honored quickly); when it is done, the tick sweeps
 * the finished frame into the display as ONE atomic whole-frame flush
 * (MOON_ORBIT_BATCH = MOON_NSTRIPS strips), so the viewport change
 * lands as one ~150 ms frame instead of a progressive top-to-bottom
 * wipe over the bake.
 * Latest-wins: a target that moves mid-bake starts a fresh bake right
 * after.
 *
 * Tilt is also the activity/wake input: a 1 Hz monitor measures the
 * DEPARTURE of the current pose from a settled-pose reference (a slow
 * EMA that keeps absorbing the pose while settled -- it tracks the
 * measured at-rest drift, so at rest the departure stays ~0.2 deg or
 * less, far below either threshold) and reports sustained departure
 * to the idle system,
 * which holds the idle timer while the user manipulates the ball
 * (departure above UI_IMU_ACTIVITY_DEG while awake) and wakes from
 * sleep (departure above UI_IMU_WAKE_DEG, the deliberate-pick-up bar;
 * both gated by a two-consecutive-sample streak).
 *
 * All buffers are octal PSRAM. The bake is the expensive pass (one
 * equirect texture sample + Lambert per pixel) and runs off the UI tick
 * only when needed.
 *
 * Display-pipeline constraint (measured on this board): the LVGL draw
 * buffer is PSRAM, and octal PSRAM is NOT DMA-capable for SPI2_HOST
 * (esp_ptr_dma_capable() is false below SOC_DMA_LOW=0x3FC88000). So
 * esp_driver_spi's setup_priv_desc stages every flush strip into an
 * internal-RAM DMA copy, and an S3 SPI DMA transaction is capped at
 * 32 KiB (SPI_LL_DMA_MAX_BIT_LEN). The vendored BSP therefore uses
 * buffer_height=25 rows (466*25*2 = 23.3 KiB strips) and streams each
 * strip as 8-row chunks (max_transfer_sz 7,456 B, CS held between them):
 * every chunk stages its own internal copy, so the contiguous block a
 * write needs is the chunk, far under the ~19-31 KiB the internal DMA
 * heap offers (a 50-row strip's 32 KiB chunk once failed every
 * full-panel flush with ESP_ERR_NO_MEM; a whole-strip chunk still failed
 * after every Wi-Fi session, issue #8).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "esp_lcd_panel_interface.h"    /* the full vtable struct (s_panel->draw_bitmap) */
#include "esp_lcd_panel_io_interface.h" /* esp_lcd_panel_io_t (the io base struct, for the trans-done witness chain) */
#include "esp_lcd_panel_ops.h"

#include "board_display.h"
#include "bsp/display.h"

#include "clock.h"
#include "clock_idle.h"
#include "clock_timer.h"
#include "clock_tz.h"
#include "imu.h"
#include "moon.h"
#include "moon_assets.h"
#include "moon_consts.h"
#include "moon_ui.h"
#include "moon_yield.h"
#include "settings_store.h"
#if CONFIG_UI_MOON_TFCACHE
#include "freertos/queue.h"
#include "moon_tfcache.h" /* the hourly producer's fetch/store (hour keys) */
#endif
#if CONFIG_UI_MARS_ENABLE
#include "mars_assets.h" /* the Mars asset seam (device: the partition) */
#include "mars_consts.h" /* MARS_ALB_W/H -- the Mars arm's bake dims */
#include "mars_event.h"  /* the Mars event classifier */
#endif

static const char *TAG = "moon_ui";

/* The moon image is a disk (radius MOON_PX / 2, the asset pipeline's native
 * size on the S3) centered on the panel with a black margin -- 26% less
 * bake/rotate/display traffic than baking the whole panel. The disk fills
 * 85.8% of the panel on the S3 (400/466) and 90.3% on the P4 (650/720 --
 * the P4 default: gap ~= half the seconds-arc thickness to the ring), so
 * the moon stays proportional. Everything below derives from MOON_PX +
 * the panel size (BSP_LCD_H_RES), so the portable core (which takes
 * size/radius as arguments) is untouched. The bake/rotate math works in
 * image coordinates (center MOON_PX/2); the touch math works in panel
 * coordinates (center MOON_CX -- the same point, so the drag math is
 * unchanged). */
#if defined(CONFIG_BOARD_P4)
#define MOON_PX 650
#else
#define MOON_PX 400
#endif
#define MOON_IMG_POS ((BSP_LCD_H_RES - MOON_PX) / 2)
#define MOON_CX (BSP_LCD_H_RES / 2)
#define MOON_CY (BSP_LCD_V_RES / 2)
/* The bake/rotate sphere radius = the image half (the disk touches all four
 * edges): 200 = 400/2 on the S3 (the asset's native MOON_DISK_RADIUS_PX),
 * 325 = 650/2 on the P4 -- so this generalizes with no S3 change. */
#define MOON_R ((float)MOON_PX / 2.0f)
#define MOON_TICK_MS 50
/* Animation display strip = the rows per panel write. S3: 25 rows (= the BSP
 * QSPI draw-buffer height; one invalidated strip = one draw buffer + one
 * QSPI transfer; 16 strips tile the 400 px moon). P4: 130 rows (5 strips
 * tile the 650 px moon) -- the MIPI-DSI panel has no S3 32 KiB SPI-DMA
 * cap, so the strip height is a pacing choice, not a hard limit. (The
 * display strips here only pace LVGL invalidations; the flush itself
 * always writes the BSP's 50-row buffer strips.) */
#if defined(CONFIG_BOARD_P4)
#define MOON_STRIP_ROWS 130
#else
#define MOON_STRIP_ROWS 25
#endif
#define MOON_NSTRIPS (MOON_PX / MOON_STRIP_ROWS)
#if (MOON_PX % MOON_STRIP_ROWS) != 0
#error "MOON_PX must be a multiple of MOON_STRIP_ROWS"
#endif

#ifndef CONFIG_UI_SCREEN_SWITCH_FADE
#define CONFIG_UI_SCREEN_SWITCH_FADE 0
#endif
#ifndef CONFIG_UI_IMU_ENABLE
#define CONFIG_UI_IMU_ENABLE 1
#endif
#ifndef CONFIG_UI_IMU_ANGLE_SIGN
#define CONFIG_UI_IMU_ANGLE_SIGN 1
#endif
/* Fallback 0, NOT 1: a Kconfig "n" leaves the macro UNDEFINED in
 * sdkconfig.h, so a #define-to-1 fallback would silently re-enable a
 * feature the build turned off. The
 * orbit (the ~2 s relief-DEM re-bake at the tilt-driven cadence) cannot
 * be served on the ESP32-S3 -- disabled by default; re-enable on the
 * ESP32-P4 via CONFIG_UI_MOON_ORBIT_ENABLE=y. */
#ifndef CONFIG_UI_MOON_ORBIT_ENABLE
#define CONFIG_UI_MOON_ORBIT_ENABLE 0
#endif
#ifndef CONFIG_UI_MOON_ORBIT_MAX_DEG
#define CONFIG_UI_MOON_ORBIT_MAX_DEG 30
#endif
#ifndef CONFIG_UI_MOON_ORBIT_STEP_DEG
#define CONFIG_UI_MOON_ORBIT_STEP_DEG 1
#endif
#ifndef CONFIG_UI_MOON_ORBIT_DEADZONE_DEG
#define CONFIG_UI_MOON_ORBIT_DEADZONE_DEG 2
#endif
#ifndef CONFIG_UI_MOON_ORBIT_LPF_ALPHA
#define CONFIG_UI_MOON_ORBIT_LPF_ALPHA 30
#endif
/* Observer view (the observer-view section): the north-up baked frame is
 * gathered through the in-plane rotation at the Moon's parallactic angle
 * for the ACTIVE timezone's reference city (moon_viewport_rot_deg, the
 * clock_tz zone table). The 0 fallback for ENABLE follows the
 * n-undefined rule (the Kconfig default is y). SIGN follows the
 * UI_IMU_ANGLE_SIGN precedent: the screen handedness is not known at
 * code level. DEADBAND: below it the plain LUT pass runs (a sub-degree
 * gather would resample the frame for no visible tilt). */
#ifndef CONFIG_UI_MOON_OBSERVER_ENABLE
#define CONFIG_UI_MOON_OBSERVER_ENABLE 0
#endif
#ifndef CONFIG_UI_MOON_OBSERVER_SIGN
#define CONFIG_UI_MOON_OBSERVER_SIGN 1
#endif
#ifndef CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG
#define CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG 2
#endif
/* Once-per-hour moon refresh (the hourly section). All four fall back to
 * 0/off so a Kconfig "n" (which leaves the macro UNDEFINED) can never
 * re-enable a feature the build turned off -- the rule the orbit note
 * above documents. HOURLY_TFCACHE gates the producer's TF hour-cache
 * leg. (The old FADE_MS option retired 2026-11-24 with the hourly's
 * fade-to-black: the old frame now stays up while the producer bakes,
 * and the new frame lands atomically over it in the bright panel.) */
#ifndef CONFIG_UI_MOON_HOURLY_ENABLE
#define CONFIG_UI_MOON_HOURLY_ENABLE 0
#endif
#ifndef CONFIG_UI_MOON_HOURLY_TFCACHE
#define CONFIG_UI_MOON_HOURLY_TFCACHE 0
#endif
#ifndef CONFIG_TEST_HOURLY_FORCE_S
#define CONFIG_TEST_HOURLY_FORCE_S 0
#endif
#ifndef CONFIG_UI_DEEP_SLEEP_COUNTDOWN_SEC
#define CONFIG_UI_DEEP_SLEEP_COUNTDOWN_SEC 30
#endif

/* The countdown is a runtime setting (the deep-sleep settings screen
 * overrides it and persists it); the Kconfig macro is only the
 * build-time default. (The store's dusk/boot animation flags are
 * legacy no-ops since 2026-11-13 -- nothing reads them.) */
/* Perf A/B hook (unset bools are absent from sdkconfig.h; fall back to
 * 0 = relief ON, the normal path). */
#ifndef CONFIG_TEST_BAKE_NO_RELIEF
#define CONFIG_TEST_BAKE_NO_RELIEF 0
#endif
static uint8_t *s_frame;      /* 8-bit baked frame, MOON_PX^2 */
static uint16_t *s_rgb;       /* RGB565 display buffer, MOON_PX^2 */
static lv_image_dsc_t s_dsc;  /* (MOON_PX), points at s_rgb */
static lv_obj_t *s_images[8]; /* 4 moon screens today; headroom for more */
static int s_n_images;
static lv_obj_t *s_moon_roots[8];          /* the screen root each image was created in */
static volatile bool s_moon_screen = true; /* the active screen carries a moon image */
static lv_timer_t *s_tick;
static bool s_ready;
static bool s_started; /* moon_ui_start() called; ticks may run */

/* The displayed body (multi-body, Phase 3): BODY_MOON by default;
 * moon_ui_init seeds it from the settings store (body = moon|mars) and
 * the body switch (moon_ui_set_body) changes it commit-on-show. Every
 * producer path reads it through the body seam (the seam section, after
 * the tilt monitor); with UI_MARS_ENABLE=n it is always BODY_MOON (the
 * Mars arms compile out with the roller + the settings read). */
static body_id_t s_body = BODY_MOON;

static int64_t s_baked_day;   /* calendar day of the last static bake */
static int s_baked_event;     /* moon_event_signature of the last static bake's epoch */
static int64_t s_baked_hour;  /* utc/3600 of the last static bake (the blood-moon hour re-bake) */
static int64_t s_orbit_epoch; /* utc the last static bake was for (0 = none) */

/* Out-of-plane orbit (sphere model) state. The quantized target is what
 * drives re-bakes; the smoothed angle is what the in-plane hold tracks.
 * The task publishes (epoch_ms, rows_done) like the anim pipeline. */
static volatile bool s_orbit_baking;    /* bake task running */
static volatile bool s_orbit_cancel;    /* stop the running bake */
static volatile bool s_orbit_sweeping;  /* the tick is showing the baked frame's strips */
static volatile int32_t s_orbit_target; /* quantized orbit angle, deg (signed) */
static volatile int32_t s_orbit_baked;  /* orbit angle the on-screen frame was last baked at */
static volatile uint32_t s_orbit_pub;   /* rows fully converted (0..MOON_PX) */
static volatile int s_orbit_strip_shown;
static TaskHandle_t s_orbit_task;
static float s_orbit_lpf; /* low-passed orbit angle, rad */
static bool s_orbit_have; /* s_orbit_lpf holds a value */

/* Strips (25 rows) displayed per tick by the orbit sweep consumer
 * (MOON_NSTRIPS of them per atomic whole frame), so a tilt viewport
 * change lands as one atomic lv_refr_now frame (~175 ms measured for
 * the full 400-row frame, comfortably under the 5 s Task WDT). */
#define MOON_ORBIT_BATCH MOON_NSTRIPS
static SemaphoreHandle_t s_rgb_mtx; /* guards s_rgb (+ s_frame while baking) */

/* The panel vtable's draw_bitmap member (this IDF exposes the vtable
 * struct but no typedef for its member) -- the wrapper's type and the
 * saved original's type. */
typedef esp_err_t (*moon_panel_draw_t)(esp_lcd_panel_t *panel, int x_start, int y_start, int x_end, int y_end,
                                       const void *color_data);

static SemaphoreHandle_t s_panel_mtx;  /* every panel write: flush strips, 0x51 ramps, probes */
static esp_lcd_panel_handle_t s_panel; /* the CO5300 panel handle */
static moon_panel_draw_t s_orig_draw;  /* the panel's real draw_bitmap (the wrapper's callee) */
static volatile bool s_panel_wrap;     /* the draw_bitmap wrapper is installed */
/* Forward decl: the screen-switch fade / dim ramps (defined later) hold this
 * flag while their 0x51 brightness ramp runs, so the ramps are mutually
 * exclusive on the panel io (the fade section). */
static volatile bool s_fade_busy;
/* Forward decl: the hold arm's LVGL-task check (defined below). */
static bool moon_on_lvgl(void);
/* Forward decls (the fade section, defined after the tick + pause): the
 * hourly refresh's completion legs run on the tick (moon_tick_cb via
 * moon_hourly_service) and on sleep entry (moon_ui_pause), both ahead of
 * the fade machinery. fade_ramp took an explicit ms leg-time so the
 * hourly fade can pace independently of the screen-switch fade.
 * s_panel_pct / s_fade_pending are the fade section's panel bookkeeping
 * that the hourly probe / service gate on; tentative decls here, defined
 * (with the initializer) below. */
static void fade_ramp(int from_pct, int to_pct, int ms);
static void moon_hourly_finish(int show_new);
static bool s_fade_pending;
static volatile int s_panel_pct;

/* The sync-storm panel-traffic hold (moon_ui.h). The wake path's on-demand
 * WiFi sync brings the radio up HERE: esp_wifi_init loads the full
 * firmware into RAM and runs RF calibration -- a ~300 ms storm on a
 * prio-23 core-0 driver task, concurrent with live panel traffic (the
 * 10 ms tick flushes). The storm takes the completion
 * of an in-flight QSPI DMA: a lost completion parks the GPSPI bus lock
 * forever and the panel-io watchdog restarts the board ~6 s into the
 * wake (bench evidence, task #29: deterministic wake+6.29 s PANEL IO
 * STUCK on both DEEP tilt-wakes; boot -- where the storm lands before
 * LVGL exists -- never stalls). Writers are DROPPED, never blocked:
 * blocking a writer is the wake-freeze regression 0c35dd7 cured. LVGL
 * keeps drawing into its buffers, and the release queues a whole-screen
 * repaint that heals everything the dropped writes left behind.
 *
 * The LVGL flushes drop at a swapped-out flush_cb (hold_flush_cb), NOT
 * at the draw_bitmap wrapper: the esp_lvgl_adapter's double_direct
 * flush completes its LVGL hand only through the real transaction's
 * trans-done notify (its error path still blocks in the notify take),
 * so dropping a flush inside the wrapper leaves disp->flushing set and
 * wedges the LVGL task in wait_for_flushing forever -- IDLE0 WDT spam,
 * frozen screen (found by the task #29 proof hammer). Swapping the
 * flush_cb is the only seam that drops pixels without breaking the
 * hand, and the adapter is managed_components (public API only). */
#define PANEL_TRAFFIC_HOLD_MS 15000
/* Releasing at the sync task's END used to be the design -- the proof
 * hammer showed why it cannot be: the STA stays ASSOCIATED after
 * "sync complete" (the airplane hand-off never deinited), and the
 * connected modem's ~300 ms DTIM beacon wake steals QSPI DMA
 * completions just like the init storm does (cycle 1: the first
 * post-release flush lost its completion ~4 s past sync-complete,
 * stall signature exactly 3+3 s later). The sync task now brings the
 * radio fully DOWN (wifi_manager_deinit) BEFORE stamping this tail,
 * so the tail covers what its name claims: the driver teardown churn
 * the stop/deinit kicks off (bench: ~0.6-3.5 s). */
#define PANEL_TRAFFIC_TAIL_MS 4000
static volatile bool s_panel_hold;
static volatile TickType_t s_panel_hold_until;
static volatile bool s_panel_hold_release; /* sync ended, tail draining */
static volatile bool s_panel_repaint;      /* a whole-screen repaint is queued */

/* The hold's LVGL flush guard: renders complete, nothing hits the bus.
 * DROPPED flushes are counted and (first four) logged with their area:
 * this is the field evidence for the hold/heal bookkeeping (task #32) --
 * which pixels the panel never saw, and whether the restore repaint is
 * the only thing between that and a permanently stale screen. */
static volatile uint32_t s_hold_flush_drops;
static volatile uint32_t s_hold_flush_drops2; /* seam-2 (draw_wait) drops, same cap/log */
static volatile bool s_hold_pass_switch;      /* the atomic switch-frame window */
static lv_display_flush_cb_t s_flush_cb_real; /* captured at moon_ui_init */
/* The switch-frame pass (user 2026-11-16: "cannot enter settings from the
 * wifi screen with touch" -- bench RED 3/3, hub opened in LVGL in 20 ms
 * but the panel never showed it). Dropping the SCREEN-SWITCH frame was
 * never the hold's job: a screen switch is user presence, and freezing it
 * strands the panel on the stale frame until the release repaint -- the
 * bench measured 7 s (sync + 4 s tail), the user's "takes more than 2s /
 * does not work". moon_ui_screen_switched brackets its atomic lv_refr_now
 * legs with the flag below; the periodic repaints (seconds arc, clock
 * row) stay dropped and self-heal at the release repaint as designed.
 * The passed frame rides the storm bus -- the sanctioned-exception family
 * (0x51 ramp steps already do): task #31's bounded flush wait, task #32's
 * drain witness and the panel-io watchdog own a lost completion, one
 * frame per user action. */
static volatile uint32_t s_hold_pass_flushes;
static volatile bool s_hold_pass_pending; /* forwarded strips await their drain witness */
static void hold_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    if (s_hold_pass_switch && s_flush_cb_real) {
        const uint32_t n = ++s_hold_pass_flushes;
        if (n <= 4)
            ESP_LOGI(TAG, "flush PASSED (hold): switch frame strip (%ld,%ld)-(%ld,%ld)", (long)area->x1, (long)area->y1,
                     (long)area->x2, (long)area->y2);
        s_hold_pass_pending = true;          /* the strip goes to the bus: its drain
                                              * witness must run (rule 2 amendment) */
        s_flush_cb_real(disp, area, px_map); /* drives flushing/ready itself */
        return;
    }
    (void)px_map;
    const uint32_t n = ++s_hold_flush_drops;
    if (n <= 4)
        ESP_LOGI(TAG, "flush DROPPED (hold) #%u: (%ld,%ld)-(%ld,%ld)", (unsigned)n, (long)area->x1, (long)area->y1,
                 (long)area->x2, (long)area->y2);
    lv_display_flush_ready(disp);
}

/* Probe wrapper around the adapter's flush: logs every flush that really
 * goes to the bus, with the hold flag as seen at entry. A real flush at
 * hold=1 is the unguarded pre-arm window (an arm from a non-LVGL task
 * leaves the guard swap one tick late -- while the LVGL task is busy in
 * exactly this flush); a drop at hold=1 with no later restore+repaint is
 * a screen the panel never got. */
static void flush_cb_probe(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    ESP_LOGI(TAG, "flush: (%ld,%ld)-(%ld,%ld) hold=%d", (long)area->x1, (long)area->y1, (long)area->x2, (long)area->y2,
             (int)s_panel_hold);
    if (s_flush_cb_real)
        s_flush_cb_real(disp, area, px_map);
}

/* Bounded, yielding replacement for LVGL's unbounded flush wait
 * (task #31, the 2026-11-12 "touch is very unresponsive on the AMOLED").
 * The hold guard covers flushes it sees, but disp->flushing can already
 * be set when it swaps in: the sync screen's own pre-arm switch flush
 * loses its trans-done hand to the very radio session the hold was
 * armed for (bench: failed boot sync into a marginal AP -- the atomic
 * switch flush completed at the DRIVER level, the adapter's LVGL hand
 * never landed). LVGL's default wait_for_flushing then spins without
 * yielding on whichever task enters it -- the LVGL task (its indev
 * poll dies with it: touch goes dead) and, until the boot sweep
 * retired, the sweep task (lv_refr_now at frame show). No mutex is
 * held, so the panel watchdog is blind;
 * the task WDT only prints, it cannot free the board.
 *
 * The replacement gates on what actually matters: ALL panel traffic
 * (adapter flushes, 0x51 ramp steps, drain probes) serializes under
 * s_panel_mtx
 * and moon_panel_draw_wait consumes the trans-done INSIDE it -- so a
 * free mutex means the flush physically landed, wherever the LVGL
 * hand above the seam went. Return (LVGL clears disp->flushing itself
 * when a wait cb is installed and returns) and the refr pass
 * continues into flush_cb -- under a hold that is the stub, so the
 * screen self-heals exactly like the sync-storm design intends. The
 * 2 s cap only fires on a genuinely stuck bus, where it logs and lets
 * LVGL proceed (the panel-io watchdog keeps owning the true-stall
 * case: still s_panel_mtx-stuck, still 3 s). On the normal path this
 * callback never even runs: wait_for_flushing calls it only when
 * disp->flushing is still set, which it never is when the adapter
 * keeps up. */
#define FLUSH_WAIT_TIMEOUT_MS 2000
static void moon_flush_wait_cb(lv_display_t *disp) {
    (void)disp; /* LVGL clears disp->flushing itself once we return */
    if (!s_panel_mtx) {
        return; /* pre-init: nothing to gate on */
    }
    if (xSemaphoreTake(s_panel_mtx, pdMS_TO_TICKS(FLUSH_WAIT_TIMEOUT_MS)) == pdTRUE) {
        xSemaphoreGive(s_panel_mtx); /* observed quiescence only */
        return;                      /* the flush physically landed */
    }
    ESP_LOGE(TAG,
             "panel flush wait: bus still busy >%d ms (lost trans-done hand, the "
             "task #29/#30 completion-thief class); proceeding",
             FLUSH_WAIT_TIMEOUT_MS);
}

static bool panel_hold_live(void) {
    if (!s_panel_hold)
        return false;
    if ((int32_t)(xTaskGetTickCount() - s_panel_hold_until) >= 0) {
        bool drained = s_panel_hold_release; /* normal tail drain vs missed release */
        s_panel_hold = false;
        s_panel_hold_release = false;
        s_panel_repaint = true;
        s_hold_pass_pending = false; /* never carry a passed strip into a later hold */
        if (drained)
            ESP_LOGI(TAG, "panel traffic hold OFF (radio tail drained, repaint queued)");
        else
            ESP_LOGW(TAG, "panel traffic hold expired (missed release); writes resume");
        return false;
    }
    return true;
}

/* Extended arm/release: the self-heal cap and the release tail are
 * parameters so the WiFi-scan session (screens.c) can arm with a cap
 * that covers its 0-AP four-retry worst case (~25 s) and release TAIL-
 * FREE: the scan task has fully stopped/deinited the radio before it
 * completes -- no associated station is left to steal completions, so
 * the 4 s DTIM-beacon guard the sync path needs would only delay the
 * scan-result reveal. tail_ms = 0 releases on the next UI tick. */
/* Sessions may overlap (a wake/hourly sync arming while the user's scan
 * still runs): each arm takes a reference and a release drops one, so
 * the shorter session's release cannot end the hold while the longer
 * session still owns it. */
static volatile int s_panel_hold_refs;
void moon_ui_panel_traffic_hold_ext(bool hold, int cap_ms, int tail_ms) {
    if (hold) {
        const TickType_t want = xTaskGetTickCount() + pdMS_TO_TICKS(cap_ms);
        const bool was_live = panel_hold_live(); /* expiry self-heals */
        s_panel_hold_refs++;
        if (was_live) {
            /* Another session holds the bus frozen already: extend the
             * deadline and undo a stamped release (a live session needs
             * the freeze; its own release will stamp later). */
            if ((int32_t)(want - s_panel_hold_until) > 0)
                s_panel_hold_until = want;
            s_panel_hold_release = false;
            return;
        }
        ESP_LOGI(TAG, "panel traffic hold ON (%d ms cap)", cap_ms);
        s_hold_flush_drops = 0;
        s_hold_flush_drops2 = 0;
        s_hold_pass_pending = false; /* the hold always starts with a clean drain debt */
        s_panel_hold_release = false;
        s_panel_hold_until = want;
        s_panel_hold = true;
        /* Arm QUIESCE (the task #29 hammer's first cycle: a lost
         * completion despite the flags being set -- the victim was a
         * DMA already IN FLIGHT at arm time). A flush strip queued up to
         * 125 ms earlier completes asynchronously AFTER its wrapper left
         * the mutex, so the hold flags cannot drop it; and the guard
         * swap in the tick poll is one tick late, leaving the sync
         * screen's own switch flush able to queue into the storm. On the
         * LVGL task (every caller today) install the flush guard HERE --
         * that switch flush completed synchronously in this tick's
         * lv_refr_now before the arm -- then hold the panel mutex for
         * one DMA drain so whoever queued last completes on the
         * still-quiet bus before the kickoff's esp_wifi_init. A
         * non-LVGL arm keeps the one-tick guard latency. */
        if (s_ready && moon_on_lvgl()) {
            lv_display_t *d = lv_display_get_default();
            if (d && s_flush_cb_real && lv_display_get_flush_cb(d) != hold_flush_cb)
                lv_display_set_flush_cb(d, hold_flush_cb);
        }
        if (s_panel_mtx && xSemaphoreTake(s_panel_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(20)); /* one DMA drain, bus quiet */
            xSemaphoreGive(s_panel_mtx);
        }
    } else {
        if (s_panel_hold_refs > 0)
            s_panel_hold_refs--;
        if (s_panel_hold_refs > 0)
            return; /* another session still owns the hold */
        if (s_panel_hold && !s_panel_hold_release) {
            /* Session ended: keep the freeze through the radio tail (the
             * completion-thieving teardown/churn runs AFTER the last
             * activity); the UI-tick poll resumes writes at the deadline
             * (the expiry path clears the hold and queues the repaint). */
            s_panel_hold_release = true;
            TickType_t tail = xTaskGetTickCount() + pdMS_TO_TICKS(tail_ms);
            if ((int32_t)(tail - s_panel_hold_until) < 0)
                s_panel_hold_until = tail;
            ESP_LOGI(TAG, "panel traffic hold: release stamped, %d ms radio tail", tail_ms);
        }
    }
}

void moon_ui_panel_traffic_hold(bool hold) {
    moon_ui_panel_traffic_hold_ext(hold, PANEL_TRAFFIC_HOLD_MS, PANEL_TRAFFIC_TAIL_MS);
}

bool moon_ui_panel_repaint_pending(void) {
    /* LVGL task (the UI tick): drives the flush guard swap, then hands
     * out the queued whole-screen repaint. Swapping only here keeps all
     * flush_cb mutation on the task that runs the flushes; the arm
     * latency is one tick (~10 ms) after the hold ON, comfortably ahead
     * of the storm's first concurrent flush (the driver task starts
     * ~100 ms after the kickoff). */
    lv_display_t *d = lv_display_get_default();
    if (!d || !s_flush_cb_real)
        return false;
    if (panel_hold_live()) {
        if (lv_display_get_flush_cb(d) != hold_flush_cb)
            lv_display_set_flush_cb(d, hold_flush_cb);
        return false;
    }
    if (lv_display_get_flush_cb(d) == hold_flush_cb) {
        lv_display_set_flush_cb(d, flush_cb_probe); /* restore */
        ESP_LOGI(TAG, "flush guard restored (%u flushes dropped by the hold)", (unsigned)s_hold_flush_drops);
        s_panel_repaint = true;
    }
    if (!s_panel_repaint)
        return false;
    s_panel_repaint = false;
    return true;
}

/* The panel-io watchdog. Every QSPI panel write goes through the panel io's
 * ONE spi_device and the GPSPI bus lock: if a queued DMA transfer's
 * completion is ever lost (the CO5300 + QSPI driver has lost one on this
 * board -- the deterministic repro raced the old spin's strip writes
 * against a whole-panel flush), the bus lock's background (REQ/PEND) bit
 * is never cleared, and EVERY later spi_device_acquire_bus -- LVGL's
 * flushes, the 0x51 brightness writes -- blocks forever
 * in dev_wait (portMAX_DELAY), with the mutex still held: a silent,
 * no-WDT, permanent freeze (two tasks parked on one bus lock, no holder).
 * s_panel_mtx is held only inside a write (a strip ~10 ms, the boot or
 * whole-panel refresh flush <500 ms), so a hold longer
 * than the limit below can ONLY mean the bus is stuck -- no legitimate
 * path waits that long (the holders are the LVGL task's flushes and
 * atomics, the drain probes and the 0x51 ramp steps, none for seconds).
 * The watchdog takes the mutex and, when the
 * wait overruns, restarts: a clean reboot instead of a dead screen. */
#define PANEL_IO_WATCHDOG_LIMIT_MS 3000
static TaskHandle_t s_panel_watchdog;
static volatile bool s_panel_watchdog_armed; /* moon_ui_init succeeded */

/* The storm-pressure NO_MEM family (field 2026-11-17, the wifi-screen wedge):
 * the flush strip is a PSRAM buffer, so spi_master's setup_priv_desc bounces
 * every chunk through a CONTIGUOUS internal-RAM DMA block (then the whole
 * 23,300-B strip; since issue #8 an 8-row 7,456-B chunk). While
 * esp_wifi_init loaded the radio firmware the largest free DMA block dropped
 * under the strip size (bench: 100×ESP_ERR_NO_MEM, largest-DMA 20,480 B) and
 * every strip was rejected at the door -- while the bus itself stays provably
 * healthy (each attempt's CASET/RASET polling commands land; only the bounce
 * allocation dies). The old loop burned its 100 attempts (~1.5 s/strip) with
 * the mutex held, tripped the 3 s watchdog, and the board restarted under
 * the false "a DMA completion was lost" diagnosis. NO_MEM is transient:
 * retry out the storm (radio init/cal/connect/teardown) instead, and while
 * this flag names the reason the watchdog LOGS instead of restarting -- a
 * truly wedged queue (any other error, or no progress after the budget)
 * still owns the restart. */
#define PANEL_NO_MEM_RETRY_MS 8000
/* Give-up cap: three strips may ride a storm out (the normal case is ONE
 * long ride ending at the radio teardown; three covers staggered memory
 * return). The fourth give-up means the memory is not coming back -- the
 * classic 100-attempt cap and the watchdog restart resume, and the hold's
 * release repaint heals the gaps. Cleared by the next accepted strip. */
#define PANEL_NO_MEM_GIVEUP_CAP 3
static volatile bool s_panel_no_mem;
static volatile uint32_t s_nomem_giveups;

/* The draw_bitmap wrapper (installed on the panel vtable at init):
 * LVGL's flushes (and the moon pipeline's own lv_refr_now paths)
 * reach the panel here. Under the panel mutex it calls the real
 * draw_bitmap (via the accept-retry below). The buffer arrives in PANEL
 * byte order: the adapter bridge (ESP_LV_ADAPTER_PANEL_IF_OTHER) calls
 * lv_draw_sw_rgb565_swap on the flush buffer before draw_bitmap. This
 * is what keeps every panel writer -- LVGL's flushes, the drain probes,
 * the 0x51 ramp steps -- serialized on ONE lock at the panel boundary. */
/* The real draw_bitmap, retried until the panel accepts the write. The P4's
 * DPI panel copies each strip with an ASYNC DMA2D (its draw semaphore is
 * held until the copy lands): back-to-back calls return
 * ESP_ERR_INVALID_STATE ("previous draw operation is not finished") and the
 * strip is DROPPED. The S3's QSPI panel writes synchronously, so the first
 * attempt always succeeds and the retry costs nothing there. Callers must
 * hold s_panel_mtx. */
/* Last-accepted-write witness (lost-completion family): when a write
 * finally gives up, the stuck depth-1 queue slot belongs to whoever was
 * accepted LAST, not to the task that notices it. Logging the victim
 * (task + y) alone sent two captures chasing the wrong writer; the
 * accepted-write line names the culprit -- and the drain-verify pixel
 * is unmistakable in it (y 465..466). Plain statics: log-only, a torn
 * read across the writers costs nothing. */
static volatile uint32_t s_last_accept_tick;
static char s_last_accept_desc[40];

/* strict=true (drain probes only): submit to the bus even under a live
 * hold. A drain has already decided the queue must be exercised; under
 * a hold the write simply queues behind the storm's traffic, and the
 * hold shortcut would turn the probe into a phantom (accepted without
 * ever touching the bus -- the capture-8 hold series). */
static esp_err_t moon_panel_draw_wait(esp_lcd_panel_t *panel, int x_start, int y_start, int x_end, int y_end,
                                      const void *color_data, bool strict) {
    if (!strict && panel_hold_live() && !s_hold_pass_switch) {
        /* Seam-2 field evidence. The switch-frame pass (s_hold_pass_switch,
         * screen_switched's atomic window) is exempt: a screen switch is
         * user presence -- dropping its frame strands the panel on the
         * stale frame until the release repaint (the user's "touch does
         * nothing"). A switch strip dying here would be the anomaly --
         * the gate excludes the pass window, so it cannot (the bus-side
         * failure it would have caught is the rejected-attempt log
         * below). */
        if (s_hold_flush_drops2 < 4)
            ESP_LOGI(TAG, "strip dropped at draw_wait (hold) #%u: task %s (%d,%d)-(%d,%d)",
                     (unsigned)(s_hold_flush_drops2 + 1), pcTaskGetName(NULL), x_start, y_start, x_end, y_end);
        s_hold_flush_drops2++;
        return ESP_OK; /* dropped: the sync storm owns the bus (the hold) */
    }
    /* Diagnostic tally (wifi-sync wedge hunt): which esp_err_t the io
     * layer ACTUALLY returned is the discriminator between the two
     * suspected families -- ESP_ERR_NO_MEM from setup_priv_desc's
     * internal-RAM DMA bounce (radio storm squeezes internal heap) vs
     * ESP_ERR_INVALID_STATE from the "previous polling transaction not
     * terminated" check / a truly parked depth-1 slot (the lost
     * completion family). The give-up log names the codes + counts. */
    esp_err_t tally_code[4] = {0};
    uint32_t tally_n[4] = {0};
    int tally_cnt = 0;
    const uint32_t wait_t0 = lv_tick_get();
    s_panel_no_mem = false;
    for (int attempt = 0; attempt < 100 || s_panel_no_mem; attempt++) {
        esp_err_t r = s_orig_draw(panel, x_start, y_start, x_end, y_end, color_data);
        if (r == ESP_OK) {
            s_panel_no_mem = false;
            s_nomem_giveups = 0; /* the bus is flowing again: fresh storm budget */
            snprintf(s_last_accept_desc, sizeof(s_last_accept_desc), "%s y%d..%d", pcTaskGetName(NULL), y_start, y_end);
            s_last_accept_tick = lv_tick_get();
            return ESP_OK;
        }
        {
            int i;
            for (i = 0; i < tally_cnt; i++)
                if (tally_code[i] == r) {
                    tally_n[i]++;
                    break;
                }
            if (i == tally_cnt && tally_cnt < 4) {
                tally_code[i] = r;
                tally_n[i] = 1;
                tally_cnt++;
            }
        }
        /* Storm-pressure NO_MEM is transient (see PANEL_NO_MEM_RETRY_MS):
         * ride it out past the 100-attempt cap and keep the watchdog off
         * the restart path while it is the named reason. ANY other error
         * (the not-terminated-polling check, a truly parked depth-1 slot)
         * drops the flag and leaves the loop under the classic cap -- the
         * drain witness / heal / restart ladder owns those. */
        s_panel_no_mem = (r == ESP_ERR_NO_MEM) && s_nomem_giveups < PANEL_NO_MEM_GIVEUP_CAP &&
                         ((int32_t)(lv_tick_get() - wait_t0) < PANEL_NO_MEM_RETRY_MS);
        if (r == ESP_ERR_NO_MEM) {
            static uint32_t s_nomem_log;
            const uint32_t now = lv_tick_get();
            if (now - s_nomem_log >= 2000) {
                s_nomem_log = now;
                ESP_LOGW(TAG,
                         "strip bounce no-mem (storm pressure): task %s (y %d..%d), largest-DMA %u B -- riding out",
                         pcTaskGetName(NULL), y_start, y_end,
                         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
            }
        }
        if (attempt == 0) {
            /* Anomaly-only attribution (2026-11-13 wake wedge): a FIRST
             * attempt that fails means the depth-1 flush queue slot is
             * already held -- the previous strip's trans-done has not
             * landed (legitimately in flight, or lost). Task + y tell the
             * wedge timeline apart; P4's async DMA2D rejects are routine
             * here, so the line is rate-limited, not per-strip. */
            static uint32_t s_reject0_log;
            const uint32_t now = lv_tick_get();
            if (now - s_reject0_log >= 5000) {
                s_reject0_log = now;
                ESP_LOGW(TAG, "panel draw rejected attempt 0: task %s (y %d..%d)", pcTaskGetName(NULL), y_start, y_end);
            }
        }
        vTaskDelay(1); /* a full tick: pdMS_TO_TICKS(1) = 0 ticks at HZ=100
                        * made this a 100-attempt tight spin, not a backoff */
    }
    /* ~100 ms is stale: each rejected attempt costs the io onFly poll
     * (~10 ms) plus the delay tick, so the loop is ~2 s per strip. */
    s_panel_no_mem = false; /* give-up: the watchdog owns the case again */
    if (tally_code[0] == ESP_ERR_NO_MEM)
        s_nomem_giveups++; /* the ride-out cap counts NO_MEM give-ups only */
    ESP_LOGW(TAG,
             "panel draw not accepted: task %s (y %d..%d); last accepted: %s @ %lu ms ago (the culprit); "
             "io errors: %d×0x%x %d×0x%x %d×0x%x %d×0x%x; largest-DMA %u B",
             pcTaskGetName(NULL), y_start, y_end, s_last_accept_desc,
             (unsigned long)(lv_tick_get() - s_last_accept_tick), (int)tally_n[0], (int)tally_code[0], (int)tally_n[1],
             (int)tally_code[1], (int)tally_n[2], (int)tally_code[2], (int)tally_n[3], (int)tally_code[3],
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    return ESP_ERR_TIMEOUT;
}

/* The wrapper body with the panel mutex ALREADY TAKEN by the caller.
 * moon_panel_drain_verify holds s_panel_mtx across its whole
 * submit+witness window so the probe's transaction descriptor is the
 * only io traffic while its completion is pending -- concurrent
 * writers could recycle it (the driver memsets the pool slot before
 * reuse) and silently eat the per-transaction completion flag before
 * the ISR-side post_cb reads it. strict passes through to draw_wait. */
static esp_err_t moon_panel_draw_bitmap_locked(esp_lcd_panel_t *panel, int x_start, int y_start, int x_end, int y_end,
                                               const void *color_data, bool strict) {
    (void)panel;
    return moon_panel_draw_wait(panel, x_start, y_start, x_end, y_end, color_data, strict);
}

static esp_err_t moon_panel_draw_bitmap(esp_lcd_panel_t *panel, int x_start, int y_start, int x_end, int y_end,
                                        const void *color_data) {
    /* No hold gate HERE: a vtable caller (the adapter's blit) expects the
     * transaction's trans-done notify, so a drop at this seam breaks its
     * hand. LVGL flushes drop at hold_flush_cb instead; during a hold
     * nothing reaches this wrapper except the switch-frame pass
     * (s_hold_pass_switch -- screen_switched's atomic window). */
    xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
    esp_err_t r = moon_panel_draw_bitmap_locked(panel, x_start, y_start, x_end, y_end, color_data, false);
    xSemaphoreGive(s_panel_mtx);
    return r;
}

/* The trans-done witness (lost-completion family, task #32 finale).
 * A drain probe's ACCEPT proves the previous write (a depth-1 queue
 * accepts only when empty) but can never prove the probe pixel's own
 * completion, and no chain of probes can: the next writer that would
 * prove a tail pixel is itself the frozen victim. Capture 5 proved
 * exactly that -- the wake flush's strip 1 froze on the preflush
 * probe's own pending pixel ("last accepted: lvgl y465..466 ... (the
 * culprit)"), three boots, same signature. The proof must therefore
 * come from the driver: the io's on_color_trans_done is the very
 * completion whose loss starts the family. It is a single slot, and
 * the esp_lvgl_adapter bridge (PANEL_IF_OTHER's default branch) owns
 * it from bsp_display_start -- its handler IS this display's
 * flush-ready in NONE tear-avoid mode (display_bridge_v9_handle_vsync
 * -> display_manager_flush_ready -> lv_display_flush_ready;
 * dummy-draw off, no TE), so REPLACING it wedges LVGL's refr loop.
 * moon_ui_init runs after the adapter, so instead of replacing, the
 * witness CHAINS: it reads the bridge's {fn, ctx} off the io,
 * registers its own counting callback, and forwards every completion
 * into the bridge's handler untouched. The witness counts every color
 * completion on the single QSPI spi_device -- the drain's depth-1
 * FIFO argument then makes "an increment after my post-accept
 * snapshot" equivalent to "my own done landed": any later writer's
 * accept required my completion first, and its completion callback
 * is itself the increment. */
#if !defined(CONFIG_BOARD_P4)
/* The private half of esp_lcd_panel_io_spi_t (IDF v5.5.1,
 * components/esp_lcd/spi/esp_lcd_panel_io_spi.c) -- the driver stores
 * the registered callback pair there and the public API offers no
 * read-back. These two fields are only READ (registration still goes
 * through esp_lcd_panel_io_register_event_callbacks). The layout is
 * pinned by the IDF v5.5.1 checkout the builds use; drift shows up
 * LOUD, never silently: moon_panel_witness_arm's boot-time arm test
 * either fails to see a single increment (witness disabled, drain
 * falls back to accept-only) or faults immediately at boot -- both on
 * the bench, never in the field. */
typedef struct {
    esp_lcd_panel_io_t base;
    void *spi_dev; /* spi_device_handle_t */
    size_t spi_trans_max_bytes;
    int dc_gpio_num;
    esp_lcd_panel_io_color_trans_done_cb_t on_color_trans_done; /* the bridge's handler */
    void *user_ctx;                                             /* ...and its impl ctx */
} moon_panel_io_spi_view_t;

static volatile uint32_t s_panel_done_cnt;
static esp_lcd_panel_io_color_trans_done_cb_t s_prev_trans_done;
static void *s_prev_trans_done_ctx;
static bool s_panel_witness; /* armed by moon_panel_witness_arm() */

static bool IRAM_ATTR moon_panel_trans_done_cb(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata,
                                               void *user_ctx) {
    (void)user_ctx;
    s_panel_done_cnt++;
    if (s_prev_trans_done)
        return s_prev_trans_done(io, edata, s_prev_trans_done_ctx);
    return false;
}

static void moon_panel_witness_arm(void) {
    esp_lcd_panel_io_handle_t io = board_panel_io();
    if (!io) {
        ESP_LOGW(TAG, "trans-done witness: no panel io handle (drain stays accept-only)");
        return;
    }
    const moon_panel_io_spi_view_t *v = (const moon_panel_io_spi_view_t *)io;
    s_prev_trans_done = v->on_color_trans_done; /* the adapter bridge's handler */
    s_prev_trans_done_ctx = v->user_ctx;
    static const esp_lcd_panel_io_callbacks_t witness_cbs = {
        .on_color_trans_done = moon_panel_trans_done_cb,
    };
    if (esp_lcd_panel_io_register_event_callbacks(io, &witness_cbs, NULL) != ESP_OK) {
        ESP_LOGW(TAG, "trans-done witness: registration failed (drain stays accept-only)");
        return;
    }
    /* Arm test: one drain-ROW write must bump the counter ITSELF --
     * proving struct view, slot ownership and ISR reachability at
     * BOOT, where failure is a log line, not a sleep transition. Capture 6
     * proved the old "any increment counts" test worthless: ambient
     * LVGL flushes carried it while the probe pixel itself never
     * completed. The row is DMA-capable DRAM, single chunk -- the
     * exact shape whose completion the witness must trust. Serialized
     * exactly like the drain (mutex across submit+poll, strict submit):
     * an ambient flush racing in here could recycle the descriptor and
     * eat the completion, failing the arm on a healthy chain. */
    static DRAM_ATTR uint16_t s_arm_row[BSP_LCD_H_RES];
    xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
    const uint32_t before = s_panel_done_cnt;
    vTaskDelay(pdMS_TO_TICKS(20));
    esp_err_t arm =
        moon_panel_draw_bitmap_locked(s_panel, 0, BSP_LCD_H_RES - 1, BSP_LCD_H_RES, BSP_LCD_H_RES, s_arm_row, true);
    bool arm_seen = false;
    if (arm == ESP_OK) {
        for (int i = 0; i < 30 && !arm_seen; i++) {
            vTaskDelay(pdMS_TO_TICKS(10));
            arm_seen = (s_panel_done_cnt != before);
        }
    }
    xSemaphoreGive(s_panel_mtx);
    if (arm != ESP_OK) {
        ESP_LOGW(TAG, "trans-done witness: arm write rejected (drain stays accept-only)");
        return;
    }
    if (!arm_seen) {
        ESP_LOGE(TAG, "trans-done witness: arm row never completed (drain stays accept-only)");
        return;
    }
    s_panel_witness = true;
    ESP_LOGI(TAG, "panel trans-done witness armed (chained through the LVGL adapter bridge)");
}
#endif /* !CONFIG_BOARD_P4 */

/* Drain recovery (task #32, lost-completion family). A drain loss means
 * the depth-1 flush queue holds a write whose trans-done will never
 * land: the alternative to recovering HERE is the next writer pinned at
 * ~2 s per strip (capture 2: the LVGL task after the wake flush;
 * capture 3: the spin task 120 ms after "sweep 5/5 shown") until the
 * panel watchdog restarts -- naming the VICTIM, not the flush that lost
 * the hand. So restart at the site. The RTC_NOINIT budget survives
 * esp_restart (warm restarts keep RTC fast memory; a cold boot reads
 * garbage, caught by the magic): if a regression ever turns the witness
 * into a deterministic boot loop, restarts stop after the budget and
 * the boot proceeds degraded -- a working clock beats a restart storm,
 * and the field log still carries every loss line. */
#define DRAIN_RESTART_BUDGET 3
#define DRAIN_BOOT_MAGIC 0xD2A1CE00u
static RTC_NOINIT_ATTR struct {
    uint32_t magic;
    uint32_t used;
} s_drain_boot;

static void drain_recovery(const char *site, int probe, const char *why) {
    if (s_drain_boot.magic != DRAIN_BOOT_MAGIC) { /* cold boot: contents are garbage */
        s_drain_boot.magic = DRAIN_BOOT_MAGIC;
        s_drain_boot.used = 0;
    }
    if (s_drain_boot.used >= DRAIN_RESTART_BUDGET) {
        ESP_LOGE(TAG,
                 "drain verify after %s (probe %d): %s -- restart budget (%d) exhausted this boot; "
                 "continuing degraded (the panel watchdog only catches a stuck BUS, not this)",
                 site, probe, why, DRAIN_RESTART_BUDGET);
        return;
    }
    s_drain_boot.used++;
    ESP_LOGE(TAG,
             "drain verify after %s (probe %d): %s; recovering here instead of pinning the next writer "
             "[restart %u/%u this boot]",
             site, probe, why, (unsigned long)s_drain_boot.used, DRAIN_RESTART_BUDGET);
    vTaskDelay(pdMS_TO_TICKS(100)); /* let the log flush out the UART */
    esp_restart();                  /* never returns while budget remains */
}

/* Drain-verify after a sanctioned atomic whole-panel flush. lv_refr_now
 * returns with the LAST strip's DMA still in flight -- and when that one
 * trans-done is lost, the depth-1 flush queue stays occupied invisibly
 * until the NEXT writer hits it. One full-width 1-row drain write at the
 * AMOLED's bottom edge (y 465: outside the moon window -- mirror
 * untouched -- outside every widget, black on AMOLED black) forces that
 * hand to be consumed NOW, at the flush site; the 20 ms lead-in makes
 * the healthy path an attempt-0 accept (a strip DMAs in ~10 ms). The
 * probe's OWN completion is then witnessed through the chained io
 * callback above: accepted-but-never-completed is exactly the family
 * signature, and it is now visible. S3 only: the lost-completion family
 * is the GPSPI driver's; the P4 DSI path keeps its proven behaviour
 * untouched.
 *
 * Three hardening rules, each bought with a bench capture:
 *
 * 1. SHAPE (capture 7): the probe must be a DMA-capable single-chunk
 *    write. The original 2-byte flash (DROM) probe pixel was the ONLY
 *    color write on the bus whose completion never fired at ALL sites
 *    and boots (strips 19/19 per frame, probe 0/2) -- spi_master
 *    heap-bounces a flash buffer per write and the io color callback
 *    then never reaches us. The row (DRAM, 466 px, 932 B, one chunk --
 *    the exact strip shape) completes. The arm test (above) demands the
 *    row's own completion at BOOT, where failure is a log line.
 *
 * 2. HOLD (capture 8): under a live panel hold, the flush the drain
 *    follows was itself DROPPED (hold_flush_cb / draw_wait's shortcut
 *    never touched the bus) -- there is no hand to consume, and probing
 *    anyway rides draw_wait's hold shortcut into a phantom accept
 *    ("accepted" without ever queuing; counter cannot move; four boots
 *    logged it at switch fade-in / screen switch). The drain no-ops
 *    while the hold is live; the hold's heal repaint owns display
 *    recovery. Probes that start healthy submit STRICT (bypass the
 *    shortcut) so a hold beginning mid-drain can never phantom-accept.
 *
 * 3. SERIALIZATION (captures 6-9): the probe's transaction descriptor
 *    must be the ONLY io traffic while its completion is pending. The
 *    per-transaction completion flag lives in the depth-1 pool
 *    descriptor and the next writer memsets that slot before reuse
 *    (esp_lcd_panel_io_spi.c, en_trans_done_cb); a concurrent writer
 *    slipping in during the probe's ~10 ms flight -- a fade-ramp 0x51
 *    tx_param, an LVGL strip -- recycles the descriptor
 *    under the ISR and silently eats the flag. That is the impossible
 *    triangle resolved: the probe is genuinely accepted (the accept
 *    bookkeeping is desynced by the recycle path), its own callback
 *    never fires, and the following writer is fine. Captures 6-9 froze
 *    exactly the drains whose sites share the bus with other writers,
 *    and only there; the RTC-FAST mirror + throttled ISR log (capture 9)
 *    proved the callback side, not the poller, is dead. So the drain
 *    now holds s_panel_mtx across the WHOLE submit+witness window (no
 *    drain call site holds it -- audited 2026-11-13); the hold is a few
 *    tens of ms (bench note below), a fraction of the 3 s + 3 s panel
 *    watchdog. Serialization still does NOT prevent the loss
 *    (it lives inside the GPSPI/io driver -- see the heal branch), but
 *    it makes the witness AIRTIGHT: with the queue exclusive, an
 *    accepted probe whose own completion stays silent is the driver
 *    eating its flag -- healed in place; a probe that cannot even be
 *    accepted is a wedged queue -- restarted at the site (budget
 *    above).
 *
 *    The anomaly is the NORMAL case, not the rare one (bench
 *    2026-11-15, bake-reveal trace): every probe that follows a
 *    multi-strip lv_refr_now freezes its own completion -- 6/6 on the
 *    reveal legs, and the capture-7-era boot logs already carried
 *    "strips 19/19 per frame, probe 0/2". The old ladder burned two
 *    300 ms poll windows (a de-facto ~640 ms per verified flush) before
 *    the same heal; the witness now grants ONE 30 ms grace (a genuinely
 *    delivered completion lands within ~1-10 ms, per the arm-row test)
 *    and heals straight away -- ~50 ms. The second probe's
 *    disambiguation (a depth-1 accept as proof the first completed) is
 *    moot: the heal is the driver's own drain loop, a safe no-op over
 *    bookkeeping that in fact completed; a merely-LATE completion is
 *    reaped by that loop instead of ending in a false "swallowed" log. */
static void moon_panel_drain_verify(const char *site) {
#if !defined(CONFIG_BOARD_P4)
    static DRAM_ATTR uint16_t s_drain_row[BSP_LCD_H_RES];
    /* Rule 2 (amended 2026-11-16 with the switch-frame pass): under a live
     * hold the preceding flush was dropped -- UNLESS it was a switch frame
     * that passed the guard (s_hold_pass_pending: forwarded at hold_flush_cb,
     * released at draw_wait). A passed strip has a REAL trans-done hand to
     * consume, so the witness runs; a dropped one has none (the capture-8
     * phantom accept). */
    if (!s_hold_pass_pending && panel_hold_live())
        return; /* rule 2: the preceding flush never reached the bus */
    s_hold_pass_pending = false;
    xSemaphoreTake(s_panel_mtx, portMAX_DELAY); /* rule 3, see audit note above */
    /* One probe, one short grace, straight to the heal (see the header
     * note: post-flush probes swallow deterministically). */
    /* 20 ms lead-in: a strip DMAs in ~10 ms, so a healthy queue is
     * free by the time the probe reaches it (attempt-0 accept). */
    vTaskDelay(pdMS_TO_TICKS(20));
    /* s_panel, NOT NULL: the wait loop calls the real draw_bitmap
     * (s_orig_draw) on this handle -- a NULL here is a core-0
     * LoadProhibited (EXCVADDR 0x2c, the co5300 panel ops deref), which
     * is what the first drain-verify build did on its very first dusk
     * frame. The direct-write seam always passes the real handle.
     * strict: see rule 2 -- no phantom accepts under a late hold. */
    esp_err_t drain =
        moon_panel_draw_bitmap_locked(s_panel, 0, BSP_LCD_H_RES - 1, BSP_LCD_H_RES, BSP_LCD_H_RES, s_drain_row, true);
    if (drain != ESP_OK) {
        drain_recovery(site, 0, "the pending write never released the depth-1 queue");
        xSemaphoreGive(s_panel_mtx); /* only reached on budget exhaustion */
        return;
    }
    if (!s_panel_witness) {
        xSemaphoreGive(s_panel_mtx);
        return; /* witness not armed: accept-only, the capture-4 behaviour */
    }
    const uint32_t c0 = s_panel_done_cnt;
    for (int i = 0; i < 3 && s_panel_done_cnt == c0; i++)
        vTaskDelay(pdMS_TO_TICKS(10));
    if (s_panel_done_cnt != c0) {
        xSemaphoreGive(s_panel_mtx);
        return; /* this probe's own completion was witnessed */
    }
    /* The queue-exclusive probe was accepted yet its own callback
     * stayed silent. The driver's own arithmetic then pins the
     * loss: ret_queue delivery and post_cb run back-to-back in the
     * ISR (spi_master.c, spi_intr: post then send), so "no
     * callback" cannot mean "no completion" -- what died is the
     * per-transaction en_trans_done_cb flag, memset by the io
     * driver's unconditional pool[0] recycle
     * (esp_lcd_panel_io_spi.c:224) whenever a stale ret_queue
     * entry (the polling-command double-post -- the GPSPI ISR has
     * no host->polling guard) let the inflight bookkeeping run
     * ahead. That is the lost-trans-done family, and it lives
     * below anything the public API can reach: co5300's per-draw
     * CASET/RASET/RAMWR polling is the trigger, IDF-internal the
     * bug. Recover IN PLACE instead of restarting: the stale
     * entries are just the io's bookkeeping -- a no-op
     * tx_param(-1) runs the driver's own drain loop over ALL
     * inflight entries and re-arms the flush queue clean. (If a
     * completion were ever truly undelivered that call parks in
     * get_trans_result under the panel mutex and the panel
     * watchdog restarts in 3 s + 3 s -- the honest fallback for
     * a wedge, with the log below naming the site.) */
    const moon_panel_io_spi_view_t *v = (const moon_panel_io_spi_view_t *)board_panel_io();
    ESP_LOGW(TAG,
             "drain verify after %s: completion swallowed (counter frozen at %lu; slot %s "
             "(fn %p ctx %p, mine %p), last accepted %s); healing the flush-queue bookkeeping",
             site, (unsigned long)c0, (v && v->on_color_trans_done == moon_panel_trans_done_cb) ? "MINE" : "STOLEN",
             v ? (const void *)v->on_color_trans_done : NULL, v ? v->user_ctx : NULL,
             (const void *)moon_panel_trans_done_cb, s_last_accept_desc);
    esp_err_t heal = esp_lcd_panel_io_tx_param(board_panel_io(), -1, NULL, 0);
    if (heal != ESP_OK) {
        drain_recovery(site, 0, "completion swallowed AND the heal was rejected");
    }
    xSemaphoreGive(s_panel_mtx);
#else
    (void)site;
#endif
}

static volatile bool s_frame_stale; /* s_frame/s_rgb left mid-bake by an
                                     * abort; a completed bake clears it.
                                     * A wake with the flag set defers a
                                     * re-bake instead of showing a
                                     * half-baked frame. */

/* Deferred wake re-bake (2026-11-10). The wake path and the day-tick
 * re-bake ~1.3 s of moon_bake_epoch -- on the LVGL task that froze the
 * just-woken UI (old panel frame + dead touch) for a second and more.
 * The bake now runs on core 1 like the other pipelines; off the LVGL
 * task moon_convert_to_rgb cannot flush (the 3.5 KB stack rule), so the
 * task sets s_rebake_show and the tick displays the finished frame as
 * ONE atomic whole-panel flush. While the frame is PARTIAL (a mid-bake
 * abort) the flag is never set, so a half-baked frame never reaches the
 * panel. */
static volatile bool s_rebake_baking; /* deferred bake task running */
static volatile bool s_rebake_again;  /* a newer epoch arrived mid-bake */
static volatile bool s_rebake_show;   /* bake finished on core 1: the tick displays it */
static volatile int64_t s_rebake_epoch;
static TaskHandle_t s_rebake_task;

/* Once-per-hour moon refresh (UI_MOON_HOURLY_ENABLE, the hourly section).
 * Producer/consumer split, exactly like the deferred re-bake: the LVGL task
 * is never blocked on a bake. The minute path (moon_ui_day_tick ->
 * moon_hourly_probe) records the INTENT (s_hourly_start + the hour-centre
 * epoch); the tick (moon_hourly_service, LVGL task) spawns the core-1
 * producer; the producer fills s_hourly_gray (TF hour fetch or a full
 * bake), then in ONE s_rgb_mtx block memcpy's it over s_frame and rebuilds
 * s_rgb, and sets s_hourly_done; the tick's done leg shows the frame as ONE
 * atomic whole-panel flush. The panel NEVER dims (user 2026-11-24): the old
 * frame stays up the whole bake; the seconds arc sweeps the progress
 * (moon_ui_compute_progress) in its place. The clock, alarm row and
 * seconds keep running throughout. */
#define HOURLY_BUDGET_MS 5000                 /* producer wall-clock budget */
static volatile bool s_hourly_start;          /* the probe armed a cycle; the tick fades + spawns */
static volatile bool s_hourly_baking;         /* core-1 producer running */
static volatile bool s_hourly_done;           /* producer filled s_rgb: the tick shows it */
static volatile bool s_hourly_failed;         /* producer could not produce: old frame stays up */
static volatile int64_t s_hourly_epoch;       /* the hour/day-centre epoch being produced */
static volatile bool s_hourly_force;          /* the Mars ev_change arm: force the bake
                                               * (a stored day frame carries the OLD event
                                               * tint; a fetch hit here would show it) */
static volatile int s_hourly_event_sig;       /* signature to commit on show (s_baked_event) */
static volatile int s_hourly_src;             /* 1 = TF hour cache, 0 = baked (log only) */
static volatile int64_t s_hourly_deadline_ms; /* esp_timer ms; the 5 s budget */
static TaskHandle_t s_hourly_task;
static uint8_t *s_hourly_gray; /* PSRAM MOON_PX^2 fetch/bake bounce */
#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
static bool s_tf_ready; /* tfcache_init ran once (producer; TF hour leg only) */
#endif
static int64_t s_last_hourly_ms; /* esp_timer ms of the last arm (TEST cadence) */

/* Boot first frame (the boot-bake section below the hourly one, user
 * decision 2026-11-28 -- the flash-resident boot movie and the B/W flat
 * phase disc retired): the core-1 producer owns the first frame from
 * spawn until its now-frame has shown. It publishes the NEWEST stored
 * TF hour (the old frame, ONE atomic show) when the card has one, bakes
 * the live current phase in the shared s_hourly_gray bounce, and lands
 * the now-frame as ONE atomic whole-panel flush over it (no card: the
 * panel's boot black is the old frame). Same producer/consumer split as
 * the hourly refresh -- the producer publishes s_frame/s_rgb under
 * s_rgb_mtx and NEVER touches the panel; the tick lands each published
 * frame as ONE atomic whole-panel flush with its drain witness. No
 * fade: the brightness never moves (boot's black is the panel's boot
 * black, not a dim). The flags compile unconditionally (cheap) so the
 * gates and moon_ui_replaying() exist even where the producer is not
 * spawned (demo mode, whose scripted tour owns the display, and the
 * sync-bake fallback). FLAG OWNERSHIP: s_replay_presenting covers the
 * producer's spawn..exit; s_replay_show is set by the producer and
 * consumed by the tick (pause/screen-leave may clear it as "will never
 * show"); s_replay_end is set by the producer on exit and consumed by
 * the tick's ladder re-arm (once the pending show landed). */
#define REPLAY_FRAME_WAIT_MS                                                                                           \
    2000                                  /* bounded show handshake: a paused tick must                                \
                                           * never wedge the producer (the abort flag or this                          \
                                           * bound releases it)                                    */
static volatile bool s_replay_presenting; /* the boot producer owns the buffers + ladder */
static volatile bool s_replay_show;       /* a published frame awaits the tick's atomic show */
static volatile bool s_replay_final;      /* the pending show is the FINAL (now-bake) frame  */
static volatile bool s_replay_end;        /* producer exited: the tick re-arms the ladder */
static volatile bool s_replay_abort;      /* pause / screen-left: stop, skip the final publish */
static TaskHandle_t s_replay_task;        /* the producer (old frame + now-bake + final publish) */

/* True while the boot producer owns the buffers and the power ladder:
 * gates the hourly probe/spawn, the day tick, the orbit and every idle
 * re-arm. Includes the pending show/end so the minute path cannot slip
 * a refresh (or strand the ladder re-arm) between the producer's exit
 * and the tick's final show. */
bool moon_ui_replaying(void) { return s_replay_presenting || s_replay_show || s_replay_end; }

/* The LVGL task's handle, cached on the first tilt-monitor tick (which
 * runs on the LVGL task). The synchronous atomic displays (a whole
 * 466x466 lv_refr_now) need the 8 KB LVGL task stack; the boot path
 * (app_main / task main) has only a 3.5 KB stack and a full render
 * there overflows it -- the boot loadScreen and the boot day-tick
 * re-bake both land on that small stack. So the sync flush runs only
 * when we are on the LVGL task; off it we invalidate and let the LVGL
 * task's async refresh paint it (a crawl is acceptable at boot, before
 * the moon matters). */
static TaskHandle_t s_lvgl_task;
static bool moon_on_lvgl(void) { return s_lvgl_task && s_lvgl_task == xTaskGetCurrentTaskHandle(); }

/* ---------------- body selection seam (multi-body, Phase 3) ----------------
 *
 * Every producer path picks the geometry function, the asset seam, the
 * bake model, the albedo dims and the event classifier from s_body
 * through these helpers. With UI_MARS_ENABLE=n the Mars arms compile
 * out and s_body is always BODY_MOON, so the Moon path -- and its
 * rendered bytes -- are untouched (the Moon keeps passing the NULL
 * bake model: resolve_model in moon_bake.c builds it from the exact
 * MOON_* defines).
 *
 * The switch task (the pipeline after the hourly section) points s_body
 * at the target for the cycle's duration -- every other pipeline is
 * gated off while a switch runs (the spawn + hold-off gates below), so
 * the seam's reads are race-free by construction; a failed cycle
 * restores the old body. */

#if CONFIG_UI_MARS_ENABLE
static body_id_t body_from_settings(void) { return (strcmp(settings_body(), "mars") == 0) ? BODY_MARS : BODY_MOON; }
#else
static body_id_t body_from_settings(void) { return BODY_MOON; }
#endif

static void body_geometry(int64_t epoch, moon_geom_t *g) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS) {
        mars_geometry(epoch, g);
        return;
    }
#endif
    moon_geometry(epoch, g);
}

static const uint8_t *body_albedo(void) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS)
        return mars_albedo();
#endif
    return moon_albedo();
}

static const moon_grel_t *body_relief(void) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS)
        return mars_relief();
#endif
    return moon_relief();
}

/* NULL = the Moon default (the byte-identical path); the Mars model
 * otherwise. */
static const body_model_t *body_model(void) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS)
        return mars_body_model();
#endif
    return NULL;
}

static void body_alb_dims(int *w, int *h) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS) {
        *w = MARS_ALB_W;
        *h = MARS_ALB_H;
        return;
    }
#endif
    *w = MOON_ALB_W;
    *h = MOON_ALB_H;
}

/* The event classifier dispatch (the day-scan worker protocol in
 * moon_event_classify_here below wraps it; the per-body day caches live
 * in the classifiers themselves -- moon_event.c's full_moments and
 * mars_event.c's opposition searches key on the calendar day, and a
 * body switch resets the UI's warm-day flag so the new body's first
 * scan goes through the worker like any cold day). */
static void body_event_classify(int64_t epoch, moon_event_t *ev) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS) {
        mars_event_classify(epoch, ev);
        return;
    }
#endif
    moon_event_classify(epoch, ev);
}

/* Release the CURRENT body's assets (the switch task calls this on the
 * outgoing body before the incoming one loads -- exclusive PSRAM
 * loading; the S3's 8 MB pool cannot hold both bodies). */
static void body_deinit_current(void) {
#if CONFIG_UI_MARS_ENABLE
    if (s_body == BODY_MARS) {
        ESP_LOGI(TAG, "body switch: released mars assets (albedo + relief cache)");
        mars_deinit();
        return;
    }
#endif
    ESP_LOGI(TAG, "body switch: released moon assets (albedo + relief cache)");
    moon_deinit();
}

/* The body switch's state (the pipeline itself is after the hourly
 * section -- it reuses moon_bake_progress + the publish shape). The
 * flags live here because moon_ev_scan_allowed (the event section) and
 * the probe gates read them. One cycle at a time; commit-on-show. */
#define SWITCH_BUDGET_MS                                                                                               \
    15000                                /* deinit + load (albedo + the whole-DEM                                      \
                                            relief build) + bake: the relief build                                     \
                                            alone is ~1-3 s, the bake ~1.3-2.4 s */
static volatile bool s_switch_start;     /* the roller armed a cycle */
static volatile bool s_switch_baking;    /* core-1 switch task running */
static volatile bool s_switch_done;      /* produced: the tick shows + commits */
static volatile bool s_switch_failed;    /* the cycle failed: old body stays */
static volatile body_id_t s_switch_body; /* the target body */
static volatile int s_switch_event_sig;  /* signature to commit on show */
static volatile int64_t s_switch_epoch;  /* the instant the frame was baked for */
static volatile int64_t s_switch_deadline_ms;
static TaskHandle_t s_switch_task;

/* Sky-event classification, day-scan-guarded (2026-11-09). The once-a-
 * calendar-day full_moments search inside moon_event_classify (~40
 * ephemeris evaluations, ~2 s on the S3; the grid scan before 0dbe416e
 * took ~460 and 15-20 s) must never run on
 * the LVGL task: it hijacks the task mid-frame, freezing the minute
 * roll animation between the two pairs (observed on the panel: stuck
 * half-way 18:34 -> 18:35) and starving IDLE0 into a 5 s task-WDT
 * storm (no panic -- CONFIG_ESP_TASK_WDT_PANIC is off, so the device
 * looked like it was "crash looping" on the console). The CPU-1
 * pipeline tasks (orbit / re-bake -- both pinned to core 1, where
 * IDLE1 is unwatched, and all 12 KB-stacked for this scan) classify
 * their own epochs directly; every other caller asks the worker below
 * to warm the day cache and gets a plain (all-false) event until that
 * day's scan completed -- the one untinted bake self-heals, because
 * the next day-tick probe sees the signature change and re-bakes. */
static volatile int64_t s_ev_warm_day = -1; /* day whose full_moments scan completed */
static volatile int64_t s_ev_want_day = -1; /* day the worker was asked to scan */
static TaskHandle_t s_event_task;

/* The tasks that may run the day scan in place: the core-1 pipeline
 * tasks and the event worker itself. Everything else (the LVGL task,
 * the boot task) is guarded by moon_event_classify_here. */
static bool moon_ev_scan_allowed(void) {
    const TaskHandle_t me = xTaskGetCurrentTaskHandle();
    return me == s_orbit_task || me == s_event_task || me == s_rebake_task || me == s_hourly_task ||
           me == s_replay_task || me == s_switch_task; /* s_replay_task: the core-1 boot producer;
                                                        * s_switch_task: the core-1 body switch */
}

static void moon_event_task(void *arg) {
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        int64_t now;
        if (clock_get_utc_epoch(&now) != ESP_OK)
            continue;
        const int64_t want = s_ev_want_day;
        moon_event_t ev;
        body_event_classify(now, &ev); /* the day's scan, on core 1 (body-dispatched) */
        if (now / 86400 == want)
            s_ev_warm_day = want;
    }
}

/* body_event_classify (the per-body dispatch), but never on the LVGL
 * task with a cold day cache (see above). Returns false when the
 * epoch's day has not been scanned yet: ev is zeroed (a plain event --
 * byte-identical to an all-false classify) and the worker was asked to
 * warm that day. The per-body classifiers carry their own day caches
 * (moon_event.c's full_moments, mars_event.c's opposition search). */
static bool moon_event_classify_here(int64_t epoch, moon_event_t *ev) {
    const int64_t day = epoch / 86400;
    if (moon_ev_scan_allowed()) {
        body_event_classify(epoch, ev); /* core-1 pipeline context: the scan is its own */
        s_ev_warm_day = day;
        return true;
    }
    if (day != s_ev_warm_day) {
        s_ev_want_day = day;
        if (s_event_task)
            xTaskNotifyGive(s_event_task);
        memset(ev, 0, sizeof *ev);
        return false;
    }
    body_event_classify(epoch, ev); /* warm day: the cheap path (the geometry evals only) */
    return true;
}

static void moon_invalidate_all(void) {
    for (int i = 0; i < s_n_images; i++)
        lv_obj_invalidate(s_images[i]);
}

/* ---------------- computation progress (user decision 2026-11-24,
 * docs/implementation/compute-progress) --
 *
 * The current-phase bake (the hourly cold-bake leg, the boot producer's
 * now-frame leg: ~1.3 s S3 / ~2.4 s P4) is too slow to yield its
 * result iteratively, so the computation is shown INSTEAD of the result:
 * the producer bakes the PSRAM bounce strip by strip (moon_bake_rows --
 * the row API the core always exposed for exactly this) and publishes a
 * rows-completed watermark; the home/wifi screens' seconds arc (range
 * 0..60) is driven from that watermark as a progress bar (the seam:
 * moon_ui_compute_active / moon_ui_compute_progress, read by the
 * screens' tick every 10 ms -- plain LVGL invalidates, never the whole-
 * panel flush). If a computed frame IS up (the hourly cold bake, the
 * boot producer's old frame), it stays up for the whole bake and the
 * finished frame lands over it as the done leg's ONE atomic whole-panel
 * flush in the bright panel -- the bake never fades to black (the
 * 2026-11-14 fade choreography and the strip-by-strip reveal that rode
 * it are retired; the B/W dummy disc that filled the boot's pre-frame
 * dark window retired 2026-11-28 -- there the old frame is a stored
 * hour when one is on the card, and boot black when it is not).
 *
 * s_frame is NEVER the partial side: only the bounce is written strip
 * by strip, so every resting state of the panel is a COMPLETE frame --
 * the old frame or the finished bake (each landed atomically through
 * its existing show path). There is no half-revealed state, so there is
 * nothing to heal. Single owner: the existing probes keep hourly /
 * boot-producer / orbit / re-bake mutually exclusive. The flags compile
 * unconditionally (cheap) so the hang-context dump shows them.
 *
 * Watermark strip height: 40 steps on the S3 400 (40 x 10), 50 on the
 * P4 650 (50 x 13) -- the arc updates ride the strips, so the progress
 * bar moves in 40/50 "reasonable update steps" across the bake. */
enum { COMPUTE_NONE = 0, COMPUTE_HOURLY, COMPUTE_REPLAY_FINAL, COMPUTE_SWITCH };
static volatile int s_compute_owner;    /* whose bake is in flight (the watermark's owner) */
static volatile uint32_t s_compute_pub; /* rows fully baked into the bounce */
static volatile bool s_compute_stop;    /* finish/pause asked the producer to stop */
#if defined(CONFIG_BOARD_P4)
#define MOON_COMPUTE_ROWS 13
#else
#define MOON_COMPUTE_ROWS 10
#endif
#if (MOON_PX % MOON_COMPUTE_ROWS) != 0
#error "MOON_PX must be a multiple of MOON_COMPUTE_ROWS"
#endif

/* ---------------- observer view (UI_MOON_OBSERVER_ENABLE) ----------------
 *
 * The bake stays NORTH-UP (gate-validated, the TF hour cache is zone-
 * agnostic gray); the gray->RGB565 leg gathers it through the in-plane
 * rotation by the Moon's parallactic angle at the ACTIVE timezone's
 * reference city -- the moon as seen standing in that city (the crescent
 * lies down at dusk, stands up at midnight, and follows the zone's
 * local time). moon_fill_rgb_from_frame(epoch) is the single s_rgb build
 * leg now: every path that publishes s_frame -> s_rgb (convert,
 * hourly/replay publish, orbit) runs it with the epoch the frame was
 * baked for, so any frame the pipeline lands carries the tilt. The
 * gather therefore runs ONLY at publish, never mid-strip: the in-flight
 * compute bakes (the hourly cold-bake leg, the replay final) write
 * NORTH-UP rows into the bounce and the single guarded publish block
 * gathers the finished frame -- a mid-bake display could never show
 * unbaked-tilt strips (the 2026-11-24 compute repurpose retired the
 * strip drip, so the publish leg is the one display leg).
 * moon_ui_tz_changed() re-gathers the resting frame when the zone
 * changes without a re-bake.
 */

/* The observer tilt for one UTC epoch: false when the feature is off,
 * the epoch is unset (no time yet), the active zone carries no
 * reference city (a custom POSIX zone), or |q| sits inside the dead-
 * band (the plain LUT pass is exact there; the gather would resample
 * the frame for no visible tilt). q is deg, sign already folded
 * through CONFIG_UI_MOON_OBSERVER_SIGN (screen handedness knob). */
static bool moon_observer_theta(int64_t epoch, float *deg) {
    if (!CONFIG_UI_MOON_OBSERVER_ENABLE || epoch <= 0)
        return false;
    float lat, lon;
    if (!clock_tz_observer(&lat, &lon))
        return false;
    /* The body-dispatched parallactic angle: the Moon's (moon_viewport)
     * or Mars's (mars_viewport -- the same formula, geocentric only;
     * Mars's parallax is ~0.0017 deg, far below the dead band). */
    float q_body;
#if CONFIG_UI_MARS_ENABLE
    q_body = (s_body == BODY_MARS) ? mars_viewport_rot_deg(epoch, lat, lon) : moon_viewport_rot_deg(epoch, lat, lon);
#else
    q_body = moon_viewport_rot_deg(epoch, lat, lon);
#endif
    float q = (float)CONFIG_UI_MOON_OBSERVER_SIGN * q_body;
    float aq = (q < 0.0f) ? -q : q;
    if (aq <= (float)CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG)
        return false;
    *deg = q;
    return true;
}

/* Fill s_rgb from s_frame: the plain gray->565 LUT pass, or the
 * observer gather when the zone's city carries a tilt at this epoch.
 * moon_rotate rides the same gray->565 LUT internally (event tint
 * included) and blacks the corners the rotation pulls in from outside
 * the square (the disk margin makes that invisible). CALLER HOLDS
 * s_rgb_mtx (non-reentrant, like every other s_rgb writer). */
static void moon_fill_rgb_from_frame(int64_t epoch) {
    float q;
    if (moon_observer_theta(epoch, &q)) {
        const float rad = q * (float)M_PI / 180.0f;
        const int32_t c15 = (int32_t)lroundf(cosf(rad) * 32768.0f);
        const int32_t s15 = (int32_t)lroundf(sinf(rad) * 32768.0f);
        moon_rotate(s_frame, MOON_PX, s_rgb, MOON_PX, MOON_PX / 2, MOON_PX / 2, MOON_PX / 2, MOON_PX / 2, c15, s15);
        return;
    }
    for (int i = 0; i < MOON_PX * MOON_PX; i++)
        s_rgb[i] = moon_gray565(s_frame[i]);
}

/* The in-flight compute bake (core-1 producer side -- the hourly task,
 * the replay task's final leg): bake the PSRAM bounce strip by strip,
 * publishing the rows-completed watermark under the buffer mutex after
 * every strip so the screens' progress-bar read and the watermark never
 * race (the orbit rule). The finished bounce is exactly what moon_bake
 * would have produced (same rows, same dark_zero/dk_sup, same event
 * occlusion) -- everything downstream (TF write-through, publish,
 * commit-on-show) is unchanged. The panel never dims or clears for the
 * bake: the old frame (or the boot dummy) stays up, and the finished
 * frame lands as the done leg's one atomic whole-panel flush.
 * abort_flag rides the replay's s_replay_abort (NULL for the hourly leg,
 * which is bounded by the 5 s cycle budget). NEVER touches the panel;
 * NEVER touches s_frame -- every resting state of the panel is a
 * complete frame, so there is nothing to heal on an abort. */
static void moon_bake_progress(int owner, const moon_geom_t *g, const uint8_t *alb, const moon_grel_t *grel,
                               const moon_bake_ev_t *bev, const volatile bool *abort_flag) {
    /* The body seam: the albedo dims + the bake model follow s_body
     * (the caller resolved alb/grel for the same body; the switch task
     * points s_body at its target for the cycle's duration). */
    int alb_w, alb_h;
    body_alb_dims(&alb_w, &alb_h);
    const body_model_t *model = body_model();
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    s_compute_owner = owner;
    s_compute_pub = 0;
    s_compute_stop = false;
    xSemaphoreGive(s_rgb_mtx);
    const int64_t t0 = esp_timer_get_time();
    int64_t last_yield = t0;
    int y = 0;
    while (y < MOON_PX) {
        if (s_compute_stop || (abort_flag && *abort_flag))
            break;
        int y1 = y + MOON_COMPUTE_ROWS;
        if (y1 > MOON_PX)
            y1 = MOON_PX;
        moon_bake_rows(g, alb, grel, s_hourly_gray, MOON_PX, MOON_R, (float)(MOON_PX / 2), (float)(MOON_PX / 2), alb_w,
                       alb_h, y, y1, /*dark_zero=*/1, /*dk_sup=*/0.0f, bev, model);
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        s_compute_pub = (uint32_t)y1; /* the mutex orders the watermark against
                                       * the screens' reads (the orbit rule) */
        xSemaphoreGive(s_rgb_mtx);
        y = y1;
        moon_yield_budget(&last_yield); /* IDLE1 + TWDT oxygen on a 200 ms budget: a
                                         * per-strip vTaskDelay(1) cost up to 10 ms x 40
                                         * strips at the S3's 100 Hz tick */
    }
    /* The owner clears LAST and under the same mutex the watermark is
     * published with: a reader sees either (owner set, progress rising)
     * or (owner NONE, progress ignored) -- never a torn pair. */
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    s_compute_owner = COMPUTE_NONE;
    xSemaphoreGive(s_rgb_mtx);
    ESP_LOGI(TAG, "compute: %d/%d rows in %lld ms (owner %d)", y, MOON_PX,
             (long long)((esp_timer_get_time() - t0) / 1000), owner);
}

/* The seam the home/wifi screens' tick reads (the seconds arc as the
 * compute progress bar, docs/implementation/compute-progress): active
 * while a bake is in flight, progress 0..100 from the rows-completed
 * watermark. Plain flag reads (the watermark only moves up within one
 * bake; the owner flips back to COMPUTE_NONE under s_rgb_mtx after the
 * last strip and before any next arm, so no lock is owed). */
bool moon_ui_compute_active(void) { return s_compute_owner != COMPUTE_NONE; }

int32_t moon_ui_compute_progress(void) {
    if (s_compute_owner == COMPUTE_NONE)
        return 0;
    return (int32_t)(((uint64_t)s_compute_pub * 100) / (uint64_t)MOON_PX);
}

/* Display of the baked frame: the 8-bit bake maps to the RGB565 buffer
 * through the LUT -- or through the observer-view gather when the
 * ACTIVE timezone's city tilts this frame (s_orbit_epoch, the observer-
 * view section; the bake itself stays north-up). Used for the first
 * display and after every re-bake (day rollover / wake).
 * Under the buffer mutex like every other s_rgb writer, so it cannot
 * race a pipeline's row-wise rewrite. The fresh frame is DISPLAYED
 * here, atomically (one whole-panel flush): the invalidate alone would
 * leave it to LVGL's async refresh, which drains the 400-row image in
 * 25-row QSPI strips -- a visible top-to-bottom crawl of every
 * re-bake. */
static void moon_convert_to_rgb(void) {
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    moon_fill_rgb_from_frame(s_orbit_epoch);
    moon_invalidate_all();
    /* Atomic flush only on the LVGL task (8 KB stack). This runs on the
     * 3.5 KB main task at boot (moon_ui_start -> moon_bake_epoch), where
     * a synchronous whole-panel lv_refr_now overflows the stack; off the
     * LVGL task the invalidated frame is painted by the LVGL task's
     * async refresh instead (the pre-atomic behavior, safe at boot).
     * The flush is inlined (not a helper) because we already hold
     * s_rgb_mtx, which is non-reentrant. */
    if (moon_on_lvgl())
        lv_refr_now(NULL);
    xSemaphoreGive(s_rgb_mtx);
    if (moon_on_lvgl())
        moon_panel_drain_verify("re-bake");
}

/* Sphere-model camera: rotate the camera basis about the right
 * (screen-horizontal) axis by the orbit angle -- "move the camera around
 * the sphere" (the moon is fixed in the body frame, so equivalently
 * rotate the moon sphere the way the device tilts it). E is the body
 * direction the camera looks at, so the orbit mixes (up, E) and leaves
 * right unchanged; the light source S stays put (body frame), so the lit
 * side of the moon does not move -- only which side of the disk the
 * camera sees, which is what reveals the dark limb.
 *
 * Sign convention (verified against the device frame, screen coords x
 * right / y down / z toward the viewer, gravity calibrated (0,0,-1) at
 * rest): orbit angle = asin(-gz) = 0 deg vertical (wall, default
 * viewport), positive when the top of the device tilts away from the
 * viewer (toward the table side) -- then the BOTTOM limb of the moon
 * moves toward the viewer and the visible pole moves to -up, i.e.
 * E_new = cos(o) E - sin(o) up (and up_new = cos(o) up + sin(o) E).
 * The moon keeps the fixed Earth viewport (no in-plane rotation), so
 * this basis rotation is the only tilt-driven view change.
 * UI_IMU_ANGLE_SIGN is applied to the quantized target, so this takes
 * the target in radians as-is. */
static void moon_orbit_geometry(const moon_geom_t *src, float orbit_rad, moon_geom_t *dst) {
    *dst = *src;
    float c = cosf(orbit_rad), s = sinf(orbit_rad);
    float e[3], u[3];
    e[0] = c * src->E[0] - s * src->up[0];
    e[1] = c * src->E[1] - s * src->up[1];
    e[2] = c * src->E[2] - s * src->up[2];
    u[0] = c * src->up[0] + s * src->E[0];
    u[1] = c * src->up[1] + s * src->E[1];
    u[2] = c * src->up[2] + s * src->E[2];
    dst->E[0] = e[0];
    dst->E[1] = e[1];
    dst->E[2] = e[2];
    dst->up[0] = u[0];
    dst->up[1] = u[1];
    dst->up[2] = u[2];
    /* right unchanged (orbit axis). */
}

static void moon_bake_epoch(int64_t epoch) {
    moon_geom_t g;
    int64_t t0 = esp_timer_get_time();
    body_geometry(epoch, &g);
    int64_t t1 = esp_timer_get_time();
    s_orbit_epoch = epoch; /* orbit re-bakes reuse the same phase */
    s_orbit_baked = 0;     /* a static bake shows the default viewport */
    const uint8_t *alb = body_albedo();
    if (!alb) {
        ESP_LOGE(TAG, "no albedo; moon stays black");
        return;
    }
    const moon_grel_t *grel = CONFIG_TEST_BAKE_NO_RELIEF ? NULL : body_relief(); /* perf A/B hook */
    if (!grel)
        ESP_LOGW(TAG, "no relief cache; baking relief-free");
    /* Sky events (moon_event.c / mars_event.c, the pre-calculated
     * display tints; the classifier dispatches by body): classify this
     * epoch's instant and select the matching LUT -- the rebuild is a
     * no-op when it already matches (a no-op on an ordinary day,
     * multipliers 1.0). The blood occlusion (the eclipse "bite") is
     * passed per-pixel into the bake; an all-false event bakes as NULL
     * (byte-identical). Mars's events are the opposition super/micro
     * bits (no blood: Mars has no Earth-shadow eclipses). */
    moon_event_t ev;
    moon_event_classify_here(epoch, &ev); /* never the day scan on the LVGL task */
    moon_gray565_set_event(&ev);
    const moon_bake_ev_t *bev = moon_event_any(&ev) ? &ev : NULL;
    s_baked_event = moon_event_signature(&ev); /* the day-tick change detector */
    s_baked_hour = epoch / 3600;
    int alb_w, alb_h;
    body_alb_dims(&alb_w, &alb_h);
    /* Under the buffer mutex: this re-bake replaces the WHOLE frame
     * (s_frame + the s_rgb display) in one guarded block, so no reader
     * ever sees a half-written frame. */
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    moon_bake(&g, alb, grel, s_frame, MOON_PX, MOON_R, (float)(MOON_PX / 2), (float)(MOON_PX / 2), alb_w, alb_h, 1,
              0.0f,               /* dk_sup 0.0f = the plain d < 0 terminator */
              bev, body_model()); /* the blood-moon umbra occlusion (NULL on ordinary days);
                                   * the body model (NULL = the Moon default) */
    xSemaphoreGive(s_rgb_mtx);
    s_frame_stale = false; /* a complete, consistent frame is in s_frame */
    int64_t t2 = esp_timer_get_time();
    /* (The relief-free vs with-DEM split that ran here while diagnosing
     * the old ~2.3 s bake settled the question: the per-pixel 4-neighbor
     * DEM gather was the dominant cost, ~1.2 s of the ~1.9 s frame at
     * 2048x1024. It is now precomputed once into the relief gradient
     * cache (moon_relief / moon_relief_build) -- the bake reads ONE
     * packed 16-bit cache cell per pixel; the bake is ~1.3 s on this
     * board.) */
    ESP_LOGI(TAG, "bake | phase %.1f%% illum, subsolar (%.1f, %.1f) | geo %lldms bake %lldms", g.illum * 100.0f,
             g.subsolar_lon, g.subsolar_lat, (long long)((t1 - t0) / 1000), (long long)((t2 - t1) / 1000));
    moon_convert_to_rgb();
    int64_t t3 = esp_timer_get_time();
    ESP_LOGI(TAG, "bake | rgb565 %lldms (total %lldms)", (long long)((t3 - t2) / 1000), (long long)((t3 - t0) / 1000));
}

/* Deferred wake re-bake (see the rebake flags above): the
 * core-1 bake task. moon_bake_epoch owns the buffer mutex for the
 * bake; on completion the task sets s_rebake_show and the tick's
 * rebake leg displays the frame as ONE atomic whole-panel flush; a newer
 * epoch arriving mid-bake re-runs it (latest-wins, like the orbit).
 * 12 KB stack: the task's bake runs the geometry era chain, and
 * moon_event_classify_here is allowed here (core-1 pipeline context,
 * moon_ev_scan_allowed), so the day's full_moments scan may run on
 * THIS task -- exactly where it belongs. */
static void moon_rebake_task(void *arg) {
    (void)arg;
    for (;;) {
        moon_bake_epoch(s_rebake_epoch);
        if (!s_rebake_again)
            break;
        s_rebake_again = false;
    }
    s_rebake_baking = false;
    s_rebake_show = true; /* the tick shows the finished frame atomically */
    ESP_LOGI(TAG, "deferred re-bake done");
    vTaskDelete(NULL);
}

/* Ask for a current-phase re-bake OFF the LVGL task. While one is in
 * flight the newer epoch simply replaces the pending one (the task
 * re-runs). If the task cannot be created, bake inline -- correctness
 * beats responsiveness, and this is the rare OOM path. */
static void moon_rebake_request(int64_t epoch) {
    s_rebake_epoch = epoch;
    if (s_rebake_baking) {
        s_rebake_again = true;
        return;
    }
    s_rebake_again = false;
    s_rebake_baking = true;
    if (xTaskCreatePinnedToCore(moon_rebake_task, "moon_rebake", 12288, NULL, configMAX_PRIORITIES - 3, &s_rebake_task,
                                1) != pdPASS) {
        ESP_LOGW(TAG, "deferred re-bake task failed; baking inline");
        s_rebake_baking = false;
        moon_bake_epoch(epoch);
    }
}

/* ---------------- once-per-hour moon refresh (UI_MOON_HOURLY_ENABLE) -----
 *
 * The fade-to-black redraw (the file header + UI_MOON_HOURLY_ENABLE help).
 * Three roles, never on the same task at once:
 *   - the minute path moon_hourly_probe() (from moon_ui_day_tick) gates and
 *     arms: it records the hour-centre epoch + s_hourly_start, doing NO
 *     panel work (it may run on any task);
 *   - the tick moon_hourly_service() (LVGL task) spawns the producer and
 *     lands the finished frame as ONE atomic flush. The panel NEVER dims
 *     (user 2026-11-24): the old frame stays up the whole bake and the
 *     producer's rows watermark drives the seconds arc as the progress
 *     bar -- the cycle owns no 0x51 traffic at all;
 *   - the producer moon_hourly_task() (core 1) fills the PSRAM bounce
 *     (TF hour fetch, else a full bake with write-through) and publishes
 *     s_frame + s_rgb in ONE s_rgb_mtx block. It NEVER touches the panel.
 * The hour-centre epoch (hour*3600+1800) is a stable key: byte-identical
 * across boots and boards (so the TF hour cache hits), and at most 30 min
 * stale at the show. s_baked_hour / s_baked_event commit on SHOW, not on
 * produce, so a cycle that never shows leaves the next hour still due. */

#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
/* The last NEW MOON at or before utc_epoch (defined in the boot-bake
 * section together with the cache policy it feeds). Forward-declared
 * for the hourly producer's cache-policy leg below -- both legs (this
 * and the boot producer's) sit under the same TF guard, so the
 * function exists exactly where it has users. */
static int64_t new_moon_epoch(int64_t utc_epoch);
/* The memoized floor for the cache-policy leg (see the definition in
 * the boot-bake section): both producers ask this, not new_moon_epoch
 * directly. */
static int64_t new_moon_epoch_cached(int64_t utc_epoch);
#endif

/* The core-1 producer: produce the hour-centre frame into s_hourly_gray and
 * publish it. 12 KB stack (the bake's era chain + the allowed in-place day
 * scan), core 1 (IDLE1 unwatched), same shape as moon_rebake_task. A no-
 * albedo produce leaves the on-screen frame untouched and reports failure. */
static void moon_hourly_task(void *arg) {
    (void)arg;
    bool produced = false;
    const int64_t epoch = s_hourly_epoch;
#if CONFIG_UI_MARS_ENABLE
    /* The Mars cycle rides this producer at the DAY centre (the day tick
     * arms it): the TF key space is then days, not hours (the Mars day
     * cache). */
    const bool mars = (s_body == BODY_MARS);
#else
    const bool mars = false;
#endif
    const int64_t key = mars ? epoch / 86400 : epoch / 3600; /* TF key: day | hour */
    int64_t t0 = esp_timer_get_time();
    /* Classify the hour-centre instant: this sets the gray->RGB565 tint LUT
     * the publish below reads AND yields the blood-moon occlusion for a
     * cold bake. Allowed to run the day scan in place (core-1 pipeline --
     * moon_ev_scan_allowed). The LUT is stable for this fixed epoch. */
    moon_event_t ev;
    moon_event_classify_here(epoch, &ev);
    moon_gray565_set_event(&ev);
    s_hourly_event_sig = moon_event_signature(&ev);
    const moon_bake_ev_t *bev = moon_event_any(&ev) ? &ev : NULL;

    bool fetched = false;
#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
    if (!s_tf_ready) { /* lazy: the card mounts on the first producer to run
                        * (the boot producer when it runs; the hourly
                        * refresh otherwise) -- never on the boot task
                        * itself */
        s_tf_ready = true;
        int abw, abh;
        body_alb_dims(&abw, &abh); /* the body's albedo width rides meta.txt */
        tfcache_init(MOON_PX, MOON_PX, abw, body_relief() != NULL);
        if (tfcache_ready())
            tfcache_fetch_buf_alloc();
    }
    if (tfcache_ready()) {
        /* Cache policy every cycle (user 2026-11-14 for the hours; the
         * Mars day cache rides the same legs with day keys): everything
         * older than the body's floor is cleared, on top of the
         * one-synodic-cycle cap. The ephemeris scan runs HERE (core 1)
         * so a board that never reboots still prunes at the crossing --
         * the Moon's is memoized across the synodic month (see
         * new_moon_epoch_cached: the old ~8.2 s scan on EVERY cycle blew
         * the 5 s budget every hour, bench 2026-11-14); the Mars
         * opposition scan is one golden-section bracket (cheap -- called
         * straight); the meta rewrite behind the setters fires only on
         * the crossing itself. */
#if CONFIG_UI_MARS_ENABLE
        if (mars) {
            tfcache_set_mars_floor(mars_opposition_before(epoch) / 86400);
            tfcache_evict_days(key);
        } else
#endif
        {
            tfcache_set_new_moon_floor(new_moon_epoch_cached(epoch) / 3600);
            tfcache_evict(key);
        }
    }
    if (tfcache_ready() && !s_hourly_force) {
#if CONFIG_UI_MARS_ENABLE
        if (mars)
            fetched = tfcache_fetch_day(key, s_hourly_gray, MOON_PX);
        else
#endif
            fetched = tfcache_fetch(key, s_hourly_gray, MOON_PX);
    }
    /* gray8 is LUT-independent; the tint LUT above covers it */
#endif
    if (!fetched) {
        moon_geom_t g;
        body_geometry(epoch, &g);
        const uint8_t *alb = body_albedo();
        if (!alb) {
            ESP_LOGE(TAG, "hourly: no albedo; keeping the old frame");
            s_hourly_baking = false;
            s_hourly_failed = true;
            vTaskDelete(NULL);
        }
        const moon_grel_t *grel = CONFIG_TEST_BAKE_NO_RELIEF ? NULL : body_relief();
        /* The compute-progress watermark (the compute section): the same
         * bake, strip by strip with a rows watermark the seconds arc reads
         * as the progress bar. The panel never dims -- the old frame stays
         * up the whole bake, and the observer gather runs at publish
         * (moon_fill_rgb_from_frame), so the strip loop is the one path
         * for every cold bake. */
        moon_bake_progress(COMPUTE_HOURLY, &g, alb, grel, bev, NULL);
        if (s_compute_stop) { /* sleep entry stopped the strip loop:
                               * s_hourly_gray is PARTIAL -- it must never
                               * reach the publish leg (and it must not be
                               * stored as a TF hour either). The wake's
                               * day-tick re-arms the cycle (s_baked_hour
                               * was never committed on show). */
            ESP_LOGI(TAG, "hourly: stopped before publish (sleep hand-off)");
            s_hourly_baking = false;
            s_hourly_failed = true;
            vTaskDelete(NULL);
        }
#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
        if (tfcache_ready()) {
#if CONFIG_UI_MARS_ENABLE
            if (mars) {
                tfcache_store_day(key, s_hourly_gray, MOON_PX); /* write-through */
                tfcache_evict_days(key);                        // drop days older than the window
            } else
#endif
            {
                tfcache_store(key, s_hourly_gray, MOON_PX); /* write-through */
                tfcache_evict(key);                         // drop hours older than the window
            }
        }
#endif
    }
    /* Publish: ONE guarded block replaces the whole frame (s_frame + s_rgb),
     * so no reader ever sees a half-written frame (same rule as
     * moon_bake_epoch). s_rgb_mtx held; no flush here (the tick shows it).
     * The observer gather runs at the hour centre (the epoch this frame
     * was baked for) -- the tilt belongs to the frame, not the moment. */
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    memcpy(s_frame, s_hourly_gray, (size_t)MOON_PX * MOON_PX);
    moon_fill_rgb_from_frame(epoch);
    xSemaphoreGive(s_rgb_mtx);
    s_frame_stale = false;
    s_orbit_epoch = epoch; /* a later orbit peek re-bakes this same phase */
    produced = true;
    s_hourly_baking = false;
    s_hourly_done = produced; /* the tick's done leg shows + commits on show */
    ESP_LOGI(TAG, "hourly frame: %s %lld src=%s %lldms", mars ? "day" : "hour", (long long)key, fetched ? "tf" : "bake",
             (long long)((esp_timer_get_time() - t0) / 1000));
    vTaskDelete(NULL);
}

/* The minute path's once-per-hour trigger. Returns true when it took the
 * hour (so moon_ui_day_tick skips the competing re-bake for it). Cheap flag
 * work only -- the tick performs the fade + spawn on the LVGL task. */
static bool moon_hourly_probe(int64_t now) {
    /* Mars: the hourly refresh stays Moon-only -- the Mars phase moves
     * ~0.46 deg/day, so the day-tick's daily re-bake (day rollover +
     * event-signature change) is its cadence (multi-body plan §4). */
    if (!CONFIG_UI_MOON_HOURLY_ENABLE || s_body == BODY_MARS || s_hourly_start || s_hourly_baking || s_hourly_done ||
        s_hourly_failed || s_switch_start || s_switch_baking)
        return false;
    const int64_t hour = now / 3600;
    const int64_t now_ms = esp_timer_get_time() / 1000;
    bool due;
    if (CONFIG_TEST_HOURLY_FORCE_S > 0)
        due = (s_last_hourly_ms == 0) || (now_ms - s_last_hourly_ms >= (int64_t)CONFIG_TEST_HOURLY_FORCE_S * 1000);
    else
        due = (hour != s_baked_hour);
    if (!due)
        return false;
    /* Not while idle (light sleep), a moon-less screen is up, another
     * pipeline owns s_frame/s_rgb (the boot producer presents: it rides
     * the SAME s_hourly_gray bounce and the TF one-shot init -- two
     * producers must never run at once), or a 0x51 ramp / screen-switch
     * fade owns the panel. */
    if (!s_moon_screen || clock_is_idle() || s_orbit_baking || s_orbit_sweeping || s_rebake_baking || s_fade_pending ||
        s_fade_busy || moon_ui_replaying())
        return false;
    if (!s_hourly_gray) {
        /* Degraded (the PSRAM bounce never allocated): a plain deferred
         * re-bake still refreshes the phase this hour, just without the
         * fade and without the TF leg. */
        moon_rebake_request(hour * 3600 + 1800);
        return true;
    }
    s_hourly_epoch = hour * 3600 + 1800; /* the hour centre: a stable TF key */
    s_last_hourly_ms = now_ms;
    s_hourly_start = true;
    return true;
}

/* The tick's hourly legs (LVGL task), called at the head of moon_tick_cb.
 * Start leg: the probe armed a cycle -- spawn the producer. The panel
 * NEVER dims (user 2026-11-24): the old frame stays up while the producer
 * bakes (its rows watermark drives the seconds-arc progress bar), so the
 * cycle owns no 0x51 traffic at all. Done leg: the producer filled s_rgb
 * -- show it as ONE atomic whole-panel flush. Failed leg (or a blown
 * deadline): nothing to restore -- the old frame is still what s_rgb
 * held. A late producer that lands after the deadline still shows on its
 * own done leg. */
static void moon_hourly_service(void) {
    if (s_hourly_start) {
        s_hourly_start = false;
        if (!s_hourly_baking && !s_hourly_done && !s_hourly_failed && !s_orbit_baking && !s_orbit_sweeping &&
            !s_rebake_baking && s_moon_screen && !s_fade_pending && !s_fade_busy && !moon_ui_replaying()) {
            s_hourly_deadline_ms = esp_timer_get_time() / 1000 + HOURLY_BUDGET_MS;
            s_hourly_baking = true;
            if (xTaskCreatePinnedToCore(moon_hourly_task, "moon_hourly", 12288, NULL, configMAX_PRIORITIES - 3,
                                        &s_hourly_task, 1) != pdPASS) {
                ESP_LOGW(TAG, "hourly: producer task failed to start; keeping the old frame");
                s_hourly_baking = false;
                s_hourly_failed = true; /* the failed leg below is a log line now */
            }
        }
    }
    if (s_hourly_baking && !s_hourly_done && !s_hourly_failed && esp_timer_get_time() / 1000 > s_hourly_deadline_ms) {
        ESP_LOGW(TAG, "hourly: producer overran %d ms; the old frame stays up", HOURLY_BUDGET_MS);
        s_hourly_failed = true; /* the producer, if it lands, only updates s_rgb late */
    }
    if (s_hourly_done) {
        s_hourly_done = false;
        s_hourly_baking = false;
        moon_hourly_finish(1);
    } else if (s_hourly_failed) {
        s_hourly_failed = false;
        s_hourly_baking = false;
        moon_hourly_finish(0);
    }
}

/* ---------------- body switch (multi-body, Phase 3) ----------------
 *
 * The settings roller's commit (moon_ui_set_body, LVGL task) arms a
 * core-1 switch cycle -- the hourly's producer/publish shape: the OLD
 * frame stays up the whole time (no 0x51 traffic, no black window; the
 * compute section's rows watermark rides the bake when the bounce is
 * available), and the tick lands the finished frame as ONE atomic
 * whole-panel flush, committing s_body on show (commit-on-show: a
 * failed switch keeps the old body + the old frame).
 *
 * The assets are EXCLUSIVE (the S3's 8 MB pool cannot hold both
 * bodies): the task deinits the OUTGOING body's albedo + relief cache
 * FIRST, then loads the incoming one (the seams load lazily -- the
 * touch here runs the albedo copy + the whole-DEM relief build on core
 * 1, while every other pipeline is gated off). A failed load (no
 * partition / no PSRAM / no clock) RESTORES the outgoing body's assets
 * (the seams reload lazily) and fails the cycle.
 *
 * The trigger (the settings-hub roller) lands with the Phase 4 UI
 * sweep -- the hub's 8-icon ring is at its measured chord clearance,
 * so a 9th entry needs the ring re-tuned + the three-panel visual
 * check that ride with it. Until then the cycle is reachable through
 * moon_ui_set_body, and the BOOT path seeds s_body from the settings
 * store directly (body = moon|mars), which exercises the load + bake +
 * publish legs on a Mars boot.
 *
 * 12 KB stack (the era chain + the allowed in-place day scan for the
 * new body's first classify), core 1 (IDLE1 unwatched), the hourly's
 * priority -- the same shape as every other producer.
 */
static void moon_switch_task(void *arg) {
    (void)arg;
    const body_id_t target = s_switch_body;
    const body_id_t old = s_body;
    int64_t t0 = esp_timer_get_time();

    int64_t now = 0;
    const bool have_time = (clock_get_utc_epoch(&now) == ESP_OK);

    /* 1. Exclusive PSRAM loading: free the OUTGOING body's assets
     * first (the incoming one's albedo + relief cache will not fit
     * beside them). body_deinit_current dispatches on s_body, so this
     * runs BEFORE s_body is repointed at the target -- deiniting after
     * the repoint freed nothing and left the outgoing body resident,
     * which on the S3's 8 MB pool failed the incoming relief cache and
     * baked relief-free frames instead. */
    body_deinit_current();

    /* The seams below read s_body: point it at the target for the
     * cycle's duration (every other pipeline is gated off while the
     * switch runs -- the spawn + hold-off gates), and restore it on
     * any failure (the failed leg keeps the old body). */
    s_body = target;

    /* 2. Load the INCOMING body's assets. */
    const uint8_t *alb = body_albedo();
    const moon_grel_t *grel = CONFIG_TEST_BAKE_NO_RELIEF ? NULL : body_relief();
    if (!alb || !have_time) {
        /* Failed: drop any partial load of the INCOMING body (s_body is
         * still the target -- body_deinit_current reads it), then
         * RESTORE the outgoing body's assets (the seams reload lazily,
         * now that s_body is back on the old body) so its future
         * re-bakes still work. The tick's failed leg logs; the old
         * frame stays up. */
        body_deinit_current();
        s_body = old;
        body_albedo();
        body_relief();
        s_switch_baking = false;
        s_switch_failed = true;
        ESP_LOGW(TAG, "body switch to %s failed (assets/clock); keeping %s", target == BODY_MARS ? "mars" : "moon",
                 old == BODY_MARS ? "mars" : "moon");
        vTaskDelete(NULL);
    }
    if (!grel)
        ESP_LOGW(TAG, "no relief cache; switch bake relief-free");

    /* 3. Classify the target's event at the instant + tint LUT (the
     * day scan may run in place -- the task is a core-1 pipeline). */
    moon_event_t ev;
    moon_event_classify_here(now, &ev);
    moon_gray565_set_event(&ev);
    const moon_bake_ev_t *bev = moon_event_any(&ev) ? &ev : NULL;
    s_switch_event_sig = moon_event_signature(&ev);

    /* 4. Bake the current instant into the bounce with the compute
     * watermark (the old frame stays up; the seconds arc shows the
     * progress when the bounce exists). */
    moon_geom_t g;
    body_geometry(now, &g);
    int alb_w, alb_h;
    body_alb_dims(&alb_w, &alb_h);
    if (s_hourly_gray) {
        moon_bake_progress(COMPUTE_SWITCH, &g, alb, grel, bev, NULL);
        if (s_compute_stop) { /* sleep entry stopped the strip loop:
                               * the bounce is PARTIAL -- never publish;
                               * drop the target's load, restore the old
                               * body (the seam reload), fail the cycle
                               * (the wake's day-tick re-bakes). */
            body_deinit_current();
            s_body = old;
            body_albedo();
            body_relief();
            s_switch_baking = false;
            s_switch_failed = true;
            ESP_LOGI(TAG, "body switch stopped before publish (sleep hand-off)");
            vTaskDelete(NULL);
        }
        /* Publish: ONE guarded block replaces the whole frame (s_frame
         * + s_rgb), the hourly's shape. */
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        memcpy(s_frame, s_hourly_gray, (size_t)MOON_PX * MOON_PX);
        moon_fill_rgb_from_frame(now);
        xSemaphoreGive(s_rgb_mtx);
    } else {
        /* Degraded (no bounce): bake straight into s_frame under the
         * mutex (the moon_bake_epoch posture) -- no progress watermark,
         * the panel still shows the old s_rgb until the publish fill. */
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        moon_bake(&g, alb, grel, s_frame, MOON_PX, MOON_R, (float)(MOON_PX / 2), (float)(MOON_PX / 2), alb_w, alb_h, 1,
                  0.0f, bev, body_model());
        moon_fill_rgb_from_frame(now);
        xSemaphoreGive(s_rgb_mtx);
    }
    s_frame_stale = false;
    s_switch_epoch = now;
    s_switch_baking = false;
    s_switch_done = true; /* the tick shows it + commits on show */
    ESP_LOGI(TAG, "body switch produced: %s in %lld ms", target == BODY_MARS ? "mars" : "moon",
             (long long)((esp_timer_get_time() - t0) / 1000));
    vTaskDelete(NULL);
}

/* Arm a switch cycle (the roller's commit; LVGL task). One cycle at a
 * time: a commit while one runs is ignored (the store keeps the value;
 * the done leg re-arms from the store if it moved on). No-op before
 * moon_ui_start -- the boot seeds the body from the store directly. */
void moon_ui_set_body(body_id_t body) {
    if (!s_ready || !s_started)
        return;
#if CONFIG_UI_MARS_ENABLE
    if (body == s_body && !s_switch_start && !s_switch_baking)
        return; /* already there */
    if (s_switch_start || s_switch_baking || s_switch_done || s_switch_failed) {
        ESP_LOGW(TAG, "body switch: a cycle is live; commit ignored (the store keeps the value)");
        return;
    }
    s_switch_body = body;
    s_switch_start = true;
    ESP_LOGI(TAG, "body switch armed: %s -> %s", s_body == BODY_MARS ? "mars" : "moon",
             body == BODY_MARS ? "mars" : "moon");
#else
    (void)body; /* a Moon-only build keeps the Moon */
#endif
}

/* The tick's switch legs (LVGL task), called after moon_hourly_service.
 * Start leg: spawn the producer when the buffers are clear -- the arm
 * STAYS SET until the spawn (a gated-out tick retries; the user's
 * commit is never silently dropped). Done leg: commit-on-show (s_body
 * becomes the target, the bookkeeping resets so the cadence re-bakes
 * for the new body, the warm-day cache clears -- the new body's first
 * scan goes through the worker) + the atomic whole-panel flush when
 * the moon is on screen. Failed leg: the old body + frame stay (the
 * task already restored them). */
static void moon_switch_service(void) {
    if (s_switch_start && !s_switch_baking && !s_switch_done && !s_switch_failed && !s_orbit_baking &&
        !s_orbit_sweeping && !s_rebake_baking && !s_hourly_baking && !s_hourly_start && !moon_ui_replaying() &&
        !s_fade_pending && !s_fade_busy) {
        s_switch_start = false;
        s_switch_deadline_ms = esp_timer_get_time() / 1000 + SWITCH_BUDGET_MS;
        s_switch_baking = true;
        if (xTaskCreatePinnedToCore(moon_switch_task, "moon_switch", 12288, NULL, configMAX_PRIORITIES - 3,
                                    &s_switch_task, 1) != pdPASS) {
            ESP_LOGW(TAG, "body switch: producer task failed to start; keeping the old body");
            s_switch_baking = false;
            s_switch_failed = true;
        }
    }
    if (s_switch_baking && !s_switch_done && !s_switch_failed && esp_timer_get_time() / 1000 > s_switch_deadline_ms) {
        /* The producer overran: log; a late one still shows on its own
         * done leg (the hourly's posture). */
        ESP_LOGW(TAG, "body switch: producer overran %d ms", SWITCH_BUDGET_MS);
        s_switch_failed = true;
    }
    if (s_switch_done) {
        s_switch_done = false;
        s_switch_baking = false;
        /* Commit-on-show: the frame is up. */
        s_body = s_switch_body;
        s_ev_warm_day = -1; /* the new body's day scan is cold */
        s_ev_want_day = -1;
        s_orbit_epoch = s_switch_epoch; /* orbit peeks re-bake this phase */
        s_orbit_baked = 0;
        s_baked_day = s_switch_epoch / 86400;
        s_baked_hour = s_switch_epoch / 3600;
        s_baked_event = s_switch_event_sig;
        if (s_moon_screen && !s_fade_pending && !s_fade_busy && !panel_hold_live()) {
            moon_invalidate_all();
            xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
            lv_refr_now(NULL);
            xSemaphoreGive(s_rgb_mtx);
            moon_panel_drain_verify("body switch");
        }
        ESP_LOGI(TAG, "body switch committed: %s (frame %s)", s_body == BODY_MARS ? "mars" : "moon",
                 s_moon_screen ? "flushed" : "deferred to the screen switch");
#if CONFIG_UI_MARS_ENABLE
        /* A commit that arrived while the cycle ran (the store moved
         * on): the frame above is the TARGET's -- re-arm for the
         * store's value if it differs. */
        const body_id_t want = body_from_settings();
        if (want != s_body && !s_switch_start && !s_switch_baking) {
            s_switch_body = want;
            s_switch_start = true;
            ESP_LOGW(TAG, "body switch: the store moved to %s during the cycle; re-arming",
                     want == BODY_MARS ? "mars" : "moon");
        }
#endif
    } else if (s_switch_failed) {
        s_switch_failed = false;
        s_switch_baking = false;
        ESP_LOGW(TAG, "body switch failed; the old body + frame stay");
    }
}

/* ---------------- boot first frame (the boot-bake section) --
 *
 * Boot (user decision 2026-11-28; the 2026-11-25 boot movie and the
 * 2026-11-24 B/W flat phase disc retired -- "remove everywhere"): the
 * core-1 producer moon_boot_bake_task owns the first frame. With a TF
 * card that holds stored hours (the hourly refresh's cache -- one
 * synodic month of neutral hour frames, cleared on each new moon) the
 * NEWEST stored hour publishes as the old frame (one atomic whole-
 * panel show; the 2026-11-14 old-frame-then-atomic posture), and the
 * live current phase then bakes in the same bounce and lands as the
 * now-frame over it (one atomic whole-panel flush). With no card / no
 * stored hour the panel keeps its boot black (the honest pre-frame
 * state; the day-tick re-bake takes the first frame once the clock
 * syncs). While the now-frame bakes the compute section shows the
 * computation instead of the result: the seconds arc sweeps the bake's
 * rows-completed watermark as the progress bar.
 *
 * Roles (the hourly split, reused): the tick leg in moon_tick_cb shows
 * every published frame as ONE atomic whole-panel flush with its drain
 * witness (no fade -- the brightness never moves) and re-arms the idle
 * ladder on the end leg; the core-1 producer owns the card and the
 * buffers. The producer and the hourly producer NEVER run at once (the
 * probe + spawn gates hold off while moon_ui_replaying()) -- they share
 * the s_hourly_gray bounce, the TF one-shot init, and tfcache's
 * single-caller contract. The whole presentation (idle hold included)
 * is boot-only; wakes stay static. Demo mode boots without it (its
 * scripted tour owns the display), and a failed task spawn falls back
 * to the synchronous boot bake (moon_ui_start).
 */

#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
/* The last NEW MOON before utc_epoch -- the cache policy's floor
 * (restored 2026-11-14; the original died with the boot sweep in
 * c0034b4). The search lives in the core (moon_new_moon_before,
 * moon_event.c: a bracketed golden-section search around the mean
 * lunation, ~18 ephemeris evaluations; host_sim/scan_test pins it to
 * the old 29.5-day grid scan, which took ~155 -- ~8 s on the S3). The
 * knob's cache policy calls the same function. Never on the LVGL task:
 * ~1 s of ephemeris on the S3. A failed search (never seen) falls back
 * to the one-synodic-month cap, which tfcache_evict enforces anyway. */
static int64_t new_moon_epoch(int64_t utc_epoch) {
    const int64_t nm = moon_new_moon_before(utc_epoch);
    return (nm >= 0) ? nm : utc_epoch - (int64_t)(29.53 * 86400);
}
/* The cache-policy floor, memoized (bench 2026-11-14): the raw scan costs
 * ~8.2 s on the S3 (~155 ephemeris evals) -- re-running it on EVERY hourly
 * cycle blew the 5 s producer budget every hour (measured: hit cycles
 * landed at a constant 8.2 s, black window + restore + late show each
 * time). The floor only MOVES at a new-moon crossing, so one scan serves
 * the whole synodic month: reuse while the query stays within 30 d of the
 * cached floor (30 > every real lunation, so a reuse can never point at a
 * floor that a crossing already invalidated; a crossing that just happened
 * at most delays the prune by the next query's span check -- and the
 * policy is non-authoritative anyway: tfcache_evict enforces the
 * one-synodic-month cap ephemeris-free). Clock-backwards jumps (query
 * below the cached floor) re-scan. Plain statics are safe: the two
 * callers are the hourly and boot producers, which NEVER run at once
 * (the probe + spawn gates). */
static bool s_nm_valid;
static int64_t s_nm_floor; /* the cached last new moon at or before the query */
static int64_t new_moon_epoch_cached(int64_t utc_epoch) {
    if (s_nm_valid && utc_epoch >= s_nm_floor && utc_epoch - s_nm_floor < (int64_t)(30.0 * 86400))
        return s_nm_floor;
    s_nm_floor = new_moon_epoch(utc_epoch);
    s_nm_valid = true;
    return s_nm_floor;
}
#endif /* TF cache policy users */

#if !CONFIG_UI_DEMO_MODE
/* The producer's single-frame publish (the old frame and the final
 * now-frame share it): the bounded show handshake FIRST -- wait until
 * the PREVIOUS published frame has landed on the panel (single
 * in-flight, so the tick never races a publish with its lv_refr_now)
 * or the abort flag trips; REPLAY_FRAME_WAIT_MS releases a paused /
 * starved tick so the producer never wedges (publishing anyway is
 * atomic and safe: the tick's next show flushes whatever s_rgb holds).
 * Then ONE guarded block replaces the whole frame (s_frame + the s_rgb
 * convert), the hourly publish shape. `center` is the instant the
 * frame was baked for (the observer gather rides it, so a stored hour
 * tilts the way the city saw it then). The gray565 tint LUT must
 * already be right -- the caller sets it (neutral for the historic old
 * frame, the bake's event for the now-frame; the producer is the sole
 * LUT writer of the presentation). NO orbit epoch / day bookkeeping
 * here -- the final publish does that, and the historic old frame must
 * not (an orbit peek after an aborted presentation must not re-bake a
 * stored phase). Returns false only on abort. */
static bool boot_publish(int64_t center) {
    const int64_t t0 = esp_timer_get_time() / 1000;
    while (s_replay_show) {
        if (s_replay_abort)
            return false;
        if (esp_timer_get_time() / 1000 - t0 > REPLAY_FRAME_WAIT_MS) {
            ESP_LOGW(TAG, "boot: show handshake stalled; the next frame lands over what is up");
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    memcpy(s_frame, s_hourly_gray, (size_t)MOON_PX * MOON_PX);
    moon_fill_rgb_from_frame(center);
    xSemaphoreGive(s_rgb_mtx);
    s_frame_stale = false;
    s_replay_show = true; /* the tick shows the frame atomically */
    return true;
}

#define BOOT_MAX_HOURS 709       /* mirrors tfcache's TF_MAX_HOURS cap */
#define BOOT_MAX_DAYS 800        /* mirrors tfcache's TF_MAX_DAYS cap (the Mars day cache) */
#define BOOT_CLOCK_WAIT_MS 30000 /* cold-boot clock wait (the day-tick is the backstop) */

/* The core-1 boot producer: the first frame + the live now-bake (the
 * boot-bake section, user 2026-11-28). 12 KB stack (the era chain +
 * the whitelisted in-place day scan for the new-moon leg), pinned to
 * core 1 (IDLE1 unwatched), the hourly/rebake priority. It NEVER
 * touches the panel -- every frame goes out through s_rgb_mtx and the
 * tick's atomic show. Sequence:
 *   1. The OLD frame: the newest stored TF frame (the Moon's hour cache
 *      -- one synodic month of neutral hour frames; the Mars day cache's
 *      newest day), published as ONE atomic whole-panel show (the
 *      2026-11-14 old-frame-then-atomic posture: a complete historic
 *      frame, never a partial one). The card mounts LAZILY here (a
 *      card-less boot pays ~1 s of probe timeout -- the only boot path
 *      that touches the SD bus); with no card / no stored frame the
 *      panel keeps its boot black. The cache policy rides on it (the
 *      body's floor + evict, memoized for the Moon; it prunes the card
 *      for the NEXT boot and persists into meta.txt).
 *   2. The NOW-frame: the current phase baked into the SAME bounce
 *      (moon_bake_progress strips + the rows watermark the seconds
 *      arc reads as the progress bar -- the compute section). No
 *      trustworthy clock yet (RTC unset / no NTP): a bounded wait,
 *      then a degraded exit -- the day-tick re-bake takes the first
 *      frame once the clock lands.
 *   3. The final publish: the now-frame over the old frame (or the
 *      boot black), ONE atomic whole-panel flush, bookkeeping commit
 *      (s_baked_day/hour/event + the orbit epoch). An aborted / failed
 *      run leaves s_baked_day = 0 (the minute day-tick queues the
 *      corrective re-bake) and s_frame_stale = true (the wake
 *      re-bakes), with s_frame still holding a COMPLETE frame -- the
 *      panel rests on it, nothing to heal. */
static void moon_boot_bake_task(void *arg) {
    (void)arg;
    const int64_t t0 = esp_timer_get_time();
    bool have_old = false;
#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
    /* 1. the old frame (the newest stored TF frame -- the Moon's hour
     * cache, the Mars day cache; one key space per body, "d"-prefixed
     * days beside the bare hour files). The card mounts LAZILY here (a
     * card-less boot pays ~1 s of probe timeout -- the only boot path
     * that touches the SD bus); with no card / no stored frame the panel
     * keeps its boot black. */
    if (!s_tf_ready) { /* lazy: the card mounts on the first producer to
                        * run -- never on the boot task itself */
        s_tf_ready = true;
        int abw, abh;
        body_alb_dims(&abw, &abh); /* the body's albedo width rides meta.txt */
        tfcache_init(MOON_PX, MOON_PX, abw, body_relief() != NULL);
        if (tfcache_ready())
            tfcache_fetch_buf_alloc();
    }
    if (tfcache_ready() && s_hourly_gray) {
        bool mars = false;
#if CONFIG_UI_MARS_ENABLE
        mars = (s_body == BODY_MARS);
#endif
        int64_t newest = 0;
        if (mars) {
            int64_t *days = heap_caps_malloc(BOOT_MAX_DAYS * sizeof(int64_t), MALLOC_CAP_SPIRAM);
            const int n = days ? tfcache_list_days(days, BOOT_MAX_DAYS) : 0;
            for (int i = 0; i < n; i++)
                if (days[i] > newest)
                    newest = days[i];
            free(days);
        } else {
            int64_t *hours = heap_caps_malloc(BOOT_MAX_HOURS * sizeof(int64_t), MALLOC_CAP_SPIRAM);
            const int n = hours ? tfcache_list_hours(hours, BOOT_MAX_HOURS) : 0;
            for (int i = 0; i < n; i++)
                if (hours[i] > newest)
                    newest = hours[i];
            free(hours);
        }
        if (newest > 0) {
            moon_gray565_set_event(NULL); /* neutral LUT: stored grays are
                                           * event-independent; the final
                                           * publish re-sets the bake's LUT */
            const bool got = mars ? tfcache_fetch_day(newest, s_hourly_gray, MOON_PX)
                                  : tfcache_fetch(newest, s_hourly_gray, MOON_PX);
            if (got && boot_publish(mars ? newest * 86400 + 43200 : newest * 3600 + 1800)) {
                have_old = true;
                ESP_LOGI(TAG, "boot: old frame up (stored %s %lld, %lld ms)", mars ? "day" : "hour", (long long)newest,
                         (long long)((esp_timer_get_time() - t0) / 1000));
            } else {
                ESP_LOGW(TAG, "boot: stored %s %lld unfetchable; boot black", mars ? "day" : "hour", (long long)newest);
            }
            /* Cache policy at the crossing (the hourly producer's leg,
             * memoized): prune for the next boot + persist into meta.
             * Only when the clock already landed (list_hours clamps to
             * the same floor without one). It runs AFTER the old frame is
             * up: a cold new_moon_epoch_cached was a ~8 s ephemeris scan
             * (now ~1 s), and running it first held the stored hour off
             * the panel that long (bench 2026-12-01: 8.9 s S3, 6.4 s P4). The
             * newest hour is already in s_hourly_gray, so an evict of it
             * cannot pull the frame. */
            int64_t now0 = 0;
            if (clock_get_utc_epoch(&now0) == ESP_OK) {
#if CONFIG_UI_MARS_ENABLE
                if (mars) {
                    tfcache_set_mars_floor(mars_opposition_before(now0) / 86400);
                    tfcache_evict_days(now0 / 86400);
                } else
#endif
                {
                    tfcache_set_new_moon_floor(new_moon_epoch_cached(now0) / 3600);
                    tfcache_evict(now0 / 3600);
                }
            }
        }
    }
#endif
    /* 2. the now-frame: wait for a trustworthy instant. */
    int64_t now = 0;
    bool have_time = (clock_get_utc_epoch(&now) == ESP_OK);
    while (!have_time && !s_replay_abort && esp_timer_get_time() / 1000 - t0 / 1000 < BOOT_CLOCK_WAIT_MS) {
        vTaskDelay(pdMS_TO_TICKS(500));
        have_time = (clock_get_utc_epoch(&now) == ESP_OK);
    }
    bool final_landed = false;
    if (have_time && !s_replay_abort && body_albedo() != NULL && s_hourly_gray) {
        moon_event_t ev;
        moon_event_classify_here(now, &ev); /* core-1 pipeline task: the
                                             * day scan may run in place
                                             * (moon_ev_scan_allowed) */
        const moon_bake_ev_t *bev = moon_event_any(&ev) ? &ev : NULL;
        moon_geom_t g;
        body_geometry(now, &g);
        const moon_grel_t *grel = CONFIG_TEST_BAKE_NO_RELIEF ? NULL : body_relief();
        /* The compute-progress watermark rides the bake (the compute
         * section): the old frame (or the boot black with none) stays
         * up the whole bake and the rows watermark drives the seconds
         * arc while the real frame computes -- no black window, no
         * dummy. */
        moon_bake_progress(COMPUTE_REPLAY_FINAL, &g, body_albedo(), grel, bev, &s_replay_abort);
        if (!s_replay_abort) {
            /* 3. the final publish: the now-frame over the old frame,
             * ONE atomic whole-panel flush. The tint LUT is the bake's
             * (set HERE -- the producer is the sole LUT writer) and
             * the bookkeeping commits with the frame (the day-tick
             * must not queue a second bake for this day). */
            moon_gray565_set_event(&ev);
            s_replay_final = true; /* rides WITH the pending show: the
                                    * tick consumes both and ends
                                    * moon_ui_replaying() */
            if (boot_publish(now)) {
                s_orbit_epoch = now; /* orbit peeks re-bake this same phase */
                s_orbit_baked = 0;   /* the static bake shows the default viewport */
                s_baked_hour = now / 3600;
                s_baked_event = moon_event_signature(&ev);
                s_baked_day = now / 86400;
#if CONFIG_UI_MOON_TFCACHE && CONFIG_UI_MOON_HOURLY_TFCACHE
                if (tfcache_ready()) {
                    tfcache_set_new_moon_floor(new_moon_epoch_cached(now) / 3600);
                    tfcache_evict(now / 3600);
                }
#endif
                final_landed = true;
            }
        }
    }
    if (!final_landed && !s_replay_abort) {
        /* Degraded (no clock by the wait budget / no albedo / no bounce
         * / aborted mid-bake -- the bounce is partial and must never
         * publish): the day-tick's re-bake (or the hourly probe) takes
         * the frame once the presentation exits. */
        s_frame_stale = true;
    }
    s_replay_presenting = false; /* spawn..exit, producer-owned */
    s_replay_end = true;         /* the tick re-arms the ladder (once any pending show landed) */
    ESP_LOGI(TAG, "boot: %s%s in %lld ms", have_old ? "old frame + " : "", final_landed ? "now-frame" : "degraded",
             (long long)((esp_timer_get_time() - t0) / 1000));
    vTaskDelete(NULL);
}
#endif /* !DEMO_MODE */

/* Forward decl: defined in the orbit section below (the orbit pipeline
 * must be cancelled before a re-bake takes over s_frame/s_rgb). */
static void moon_orbit_interrupt(void);

/* ---------------- out-of-plane orbit (sphere model) ---------------- */

/* Bake the current phase at the given orbit angle -- the WHOLE frame,
 * off screen (row by row, per-row critical sections so a cancel is
 * honored quickly). When it is done the tick displays the finished frame
 * as one atomic whole frame (MOON_ORBIT_BATCH = MOON_NSTRIPS strips in
 * one lv_refr_now), so the viewport change lands as one ~150 ms frame
 * instead of a progressive top-to-bottom wipe over the ~2.4 s bake. The
 * task owns s_frame and s_rgb's row content, but never the images'
 * validity. */
static void moon_orbit_task(void *arg) {
    (void)arg;
    int64_t epoch = s_orbit_epoch;
    const uint8_t *alb = body_albedo();
    const moon_grel_t *grel = CONFIG_TEST_BAKE_NO_RELIEF ? NULL : body_relief(); /* perf A/B hook */
    if (!alb) {
        ESP_LOGE(TAG, "no albedo; orbit bake aborted");
        s_orbit_baking = false;
        vTaskDelete(NULL);
    }
    if (!grel)
        ESP_LOGW(TAG, "no relief cache; orbit bake relief-free");
    int32_t target_deg = s_orbit_target;
    /* The target is signed (UI_IMU_ANGLE_SIGN applied at quantization),
     * so the basis rotation takes it as-is. */
    float orbit = (float)target_deg * (float)M_PI / 180.0f;
    moon_geom_t g;
    body_geometry(epoch, &g);
    moon_orbit_geometry(&g, orbit, &g);
    /* The orbit re-bake is the same phase as the last static bake
     * (s_orbit_epoch), so it carries the same sky event: classify it for
     * the blood occlusion (the tint LUT was already set by
     * moon_bake_epoch at that epoch). */
    moon_event_t ev;
    moon_event_classify_here(epoch, &ev); /* orbit task (core 1): scans in place */
    const moon_bake_ev_t *bev = moon_event_any(&ev) ? &ev : NULL;
    int64_t t0 = esp_timer_get_time();
    int64_t last_yield = t0;
    int alb_w, alb_h;
    body_alb_dims(&alb_w, &alb_h);
    const body_model_t *model = body_model();
    for (int y = 0; y < MOON_PX && !s_orbit_cancel; y++) {
        /* One lock per row: this replaces the WHOLE frame (s_frame first,
         * then s_rgb in the single convert block below), so every reader
         * that blocks on the mutex sees each new row only after it is
         * complete. The short per-row critical sections also keep the
         * bake yielding often, so a cancel is honored quickly. */
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        moon_bake_rows(&g, alb, grel, s_frame, MOON_PX, MOON_R, (float)(MOON_PX / 2), (float)(MOON_PX / 2), alb_w,
                       alb_h, y, y + 1, 1, 0.0f, bev, model); /* dark_zero (T3); dk_sup 0.0f = the plain d < 0
                                                              terminator (the true orbit phase); bev = the
                                                              blood-moon occlusion (same phase as the last
                                                              static bake); model = the body model */
        xSemaphoreGive(s_rgb_mtx);
        moon_yield_budget(&last_yield); /* a FULL tick on a 200 ms budget
                                         * (moon_yield.h): pdMS_TO_TICKS(1)
                                         * rounds to 0 ticks at HZ=100 -- a
                                         * no-op that starved IDLE1 */
    }
    int64_t t1 = esp_timer_get_time();
    if (!s_orbit_cancel) {
        /* Convert the finished frame in ONE guarded block: the observer
         * gather samples the WHOLE s_frame, so it must not run while
         * rows are still being baked (the old per-row straight convert
         * could not gather -- the s_rgb content it wrote is identical
         * when no tilt applies, the plain LUT pass runs then). The tick
         * sweep only starts once s_orbit_pub opens below. */
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        moon_fill_rgb_from_frame(epoch);
        xSemaphoreGive(s_rgb_mtx);
        s_orbit_pub = MOON_PX;      /* the tick sweeps the finished frame in */
        s_orbit_baked = target_deg; /* the on-screen frame IS this viewport */
        s_frame_stale = false;      /* the frame is complete and consistent */
    } else {
        s_frame_stale = true; /* cancelled mid-bake: partial frame */
    }
    s_orbit_baking = false;
    ESP_LOGI(TAG, "orbit %+d deg %s in %lldms (sweep follows)", target_deg, s_orbit_cancel ? "interrupted" : "baked",
             (long long)((t1 - t0) / 1000));
    vTaskDelete(NULL);
}

/* Kick off the orbit bake for s_orbit_target (latest-wins: the task
 * reads s_orbit_target at its start, so a target that moved mid-bake
 * starts a fresh bake right after the running one finishes). */
static void moon_orbit_start(void) {
    int64_t epoch = s_orbit_epoch;
    if (epoch <= 0)
        return; /* nothing baked yet (anim running or no time) */
    /* The ownership flags BEFORE the task exists: the task may start
     * baking s_rgb rows immediately, and the tick's display guard (the
     * atomic whole-frame flush must not land over a half-baked frame)
     * only stops once the flags are up. */
    s_orbit_baking = true;
    s_orbit_sweeping = true;
    s_orbit_strip_shown = 0;
    s_orbit_pub = 0;
    /* 12 KB, not 8: the task's moon_event_classify (the 60-day full-moon
     * S . E scan, §5.5) adds ~400 B of frames on top of the era chain the
     * bake already runs (moon_geometry -> eraEpv00/eraMoon98). */
    if (xTaskCreatePinnedToCore(moon_orbit_task, "moon_orbit", 12288, NULL, configMAX_PRIORITIES - 3, &s_orbit_task,
                                1) != pdPASS) {
        ESP_LOGE(TAG, "orbit task allocation failed; viewport stays at the last bake");
        s_orbit_baking = false;
        s_orbit_sweeping = false;
        return;
    }
    /* Hold the idle->sleep timer for the bake+sweep (~3 s) so the device
     * cannot sleep into the middle of a viewport change. */
    if (!clock_is_idle())
        clock_idle_set_enabled(false);
}

/* Start a bake if the quantized target is set and no bake is in
 * flight. Called from the tick (cheap flag checks); latest-wins falls
 * out of the target being read at task start. The orbit is only
 * meaningful once a static bake exists (s_orbit_epoch > 0, set by the
 * first bake) -- it bakes THE current phase at a peeked viewport. */
static void moon_orbit_drain(void) {
    /* The hourly producer owns s_frame/s_rgb while it is armed or baking,
     * and the boot producer owns them from spawn until its last frame
     * has shown (an orbit bake starting mid-presentation would race the
     * publish memcpy -- and an orbit peek before the first frame is up
     * is moot anyway: moon_ui_start cancelled the orbit for the boot). */
    if (!CONFIG_UI_MOON_ORBIT_ENABLE || !s_started || s_orbit_epoch <= 0 || s_orbit_baking || s_orbit_sweeping ||
        s_hourly_baking || s_hourly_start || moon_ui_replaying() || s_switch_start || s_switch_baking)
        return;
    if (s_orbit_target == 0 || s_orbit_target == s_orbit_baked)
        return; /* default viewport, or the on-screen frame is this viewport */
    moon_orbit_start();
}

/* Cancel the running orbit bake/sweep and leave a clean default-viewport
 * state. Called on the sleep transition and when the boot animation
 * (re)starts, both of which take over s_frame/s_rgb. */
static void moon_orbit_interrupt(void) {
    /* Joining the orbit task makes sure no writer is still mid-row in
     * s_rgb when the state is reset and the buffers go to the next
     * pipeline (the re-bake task may block on the orbit's per-row
     * mutex): that matters once the moon has started. Before
     * moon_ui_start there is no other writer, and the boot bake runs on
     * the display core before the task is ever spawned, so a
     * still-running orbit task cannot race it. */
    if (s_started && s_orbit_baking) {
        s_orbit_cancel = true;
        int waited = 0;
        /* The task exits at its next yield (~one row, a few ms). */
        while (s_orbit_baking && waited < 400) {
            vTaskDelay(pdMS_TO_TICKS(10));
            waited += 10;
        }
        if (s_orbit_baking) {
            ESP_LOGW(TAG, "orbit task did not exit within 400 ms; forcing state clear");
            s_frame_stale = true; /* it may still be mid-row in the buffers */
        }
    }
    s_orbit_cancel = false;
    s_orbit_baking = false;
    s_orbit_sweeping = false;
    s_orbit_strip_shown = 0;
    s_orbit_pub = 0;
    s_orbit_target = 0; /* sleep shows the default viewport */
    /* Never re-arm the ladder underneath the boot producer:
     * moon_ui_start calls THIS on the boot path right before spawning
     * the producer, and the producer holds the ladder itself until its
     * end leg runs (moon_tick_cb). */
    if (!clock_is_idle() && !moon_ui_replaying())
        clock_idle_set_enabled(true);
}

/* The tilt drives the moon's OUT-OF-PLANE orbit (sphere model; there is
 * no in-plane animation any more -- the tilt is an orbit input and an
 * activity/wake signal, nothing else). The
 * orbit comes from the gravity vector: angle from vertical asin(-gz)
 * (chip z is the out-of-screen axis,
 * calibrated (0,0,-1) at rest), low-passed, dead-zoned, clamped to
 * +/- UI_MOON_ORBIT_MAX_DEG, quantized to UI_MOON_ORBIT_STEP_DEG --
 * only a moved quantized target triggers a re-bake. */
static void moon_imu_tick(void) {
    if (!CONFIG_UI_IMU_ENABLE || !CONFIG_UI_MOON_ORBIT_ENABLE)
        return;
    float g[3];
    if (!imu_read_gravity(g))
        return;
    /* Orbit angle from the wall (vertical) position (rad): 0 when the
     * screen is vertical (wall-mounted: the DEFAULT viewport), 90 deg
     * flat on a table (clamped to the max). The chip's z axis is the
     * out-of-screen axis, so gravity-z is -cos of that angle. UI_IMU_ANGLE_SIGN
     * flips the direction with the board's mounting orientation.
     *
     * The driver's |g| band (0.5-1.5) does not bound the COMPONENTS:
     * near-flat (g[2] ~ -0.998) a single sample can read |g[2]| just
     * over 1, and asinf(|x| > 1) is NaN, which would poison the EMA
     * below for the rest of the boot. Clamp the argument instead. */
    float gz = -g[2];
    if (gz > 1.0f)
        gz = 1.0f;
    else if (gz < -1.0f)
        gz = -1.0f;
    float raw = CONFIG_UI_IMU_ANGLE_SIGN * asinf(gz);
    /* Low-pass (EMA) at the 20 Hz UI tick: kills sensor stutter. */
    if (s_orbit_have)
        s_orbit_lpf += (float)CONFIG_UI_MOON_ORBIT_LPF_ALPHA / 100.0f * (raw - s_orbit_lpf);
    else {
        s_orbit_lpf = raw;
        s_orbit_have = true;
    }
    int32_t deg = (int32_t)lrintf(s_orbit_lpf * 57.29577951308232f);
    int32_t sgn = (deg < 0) ? -1 : 1;
    int32_t mag = (deg < 0) ? -deg : deg;
    /* Dead zone: inside the band the viewport is the default one (the
     * measured at-rest jitter floor cannot walk it around). */
    if (mag <= (int32_t)CONFIG_UI_MOON_ORBIT_DEADZONE_DEG)
        mag = 0;
    else if (mag > (int32_t)CONFIG_UI_MOON_ORBIT_MAX_DEG)
        mag = CONFIG_UI_MOON_ORBIT_MAX_DEG; /* clamp: "not act above 30 deg" */
    /* Quantize to the re-bake step, then restore the sign: a negative
     * target peeks the opposite limb. */
    int32_t step = CONFIG_UI_MOON_ORBIT_STEP_DEG;
    int32_t target = (mag / step) * step;
    if (target > 0)
        target = sgn * target;
    if (target != s_orbit_target) {
        int32_t old = s_orbit_target;
        s_orbit_target = target;
        moon_orbit_drain(); /* starts a bake if none in flight; a bake in
                             * flight re-reads the target at its start */
        ESP_LOGI(TAG, "orbit viewport %+d -> %+d deg (smoothed %.1f)", old, target, s_orbit_lpf * 57.29577951308232f);
    }
}

/* Tilt activity / wake monitor (1 Hz). Tilt is the moon's input, so
 * sustained device motion must count as user activity: hold the idle
 * timer while the user manipulates the ball, and wake from sleep (touch
 * is the core-UI wake input, but a tilt-only session must not strand
 * the device asleep).
 *
 * Motion test (activity / wake): the DEPARTURE (deg) of the current
 * pose from a settled-pose reference, NOT the delta between two raw
 * samples. The raw per-sample delta (the old test) amplifies per-sample
 * noise: on this board the at-rest noise floor (1 Hz, device on a
 * table) has p90 ~3.3 deg with a long tail, and a streak of two raw
 * deltas above UI_IMU_ACTIVITY_DEG (5) still fired 3-9 s after sleep
 * entry ("wakes right after entering sleep"). The fix is a reference:
 * s_pose_g is a fast EMA of the raw gravity (the current pose, per-
 * sample noise suppressed) and s_rest_g is a SLOW EMA of it (the
 * settled pose). At rest the departure therefore sits ~1.5 deg or less
 * (measured 2026-10-27), far below every threshold; only a deliberate
 * move produces a large departure.
 *
 * Reference tracking is gated on POSE VELOCITY, not on the departure:
 * the device counts as at rest when the change of the fast pose EMA
 * between two 1 Hz samples (s_pose_prev -> s_pose_g, both unit, so
 * deg/s) is below UI_IMU_REST_VELOCITY_DEG (default 3 deg/s). The
 * departure gate was the old tracker and it DEADLOCKED: s_rest_g moved
 * only while the departure was below the activity bar (5 deg) -- i.e.
 * only while within 5 deg of the reference itself -- so a sustained
 * re-pose (the device tilted 90 deg and left there) pinned the
 * departure at ~90 deg forever, the reference could never catch up,
 * and the monitor never settled again. Field consequences: the tilt
 * held the idle timer every second (the device never slept after a
 * re-pose) and the screen-orientation home reference (actions.c
 * re-tracks only while settled) stayed locked to the stale pose, so a
 * tilt during a WiFi sync was "applied wrongly" afterwards. The
 * velocity gate closes the loop: a deliberate move has a velocity far
 * above the bar (no tracking; activity/wake fire on departure exactly
 * as before), and a still hold -- at ANY pose -- comes to rest within
 * ~1 s, the reference adopts the new resting pose and the departure
 * collapses to ~0, so the device is free to sleep again.
 *
 * The reference EMA ceiling is the bar x alpha / (1 - alpha) of drift:
 * 5 deg x 0.2 / 0.8 = 1.25 deg/s -- a first-order EMA lags a ramp by
 * (1 - alpha) / alpha of the drift velocity, so drift above the ceiling
 * pins the pose ~4 deg from the reference (still below the activity bar
 * with the 0.2 alpha, which was chosen against the measured 0.4-0.7
 * deg/s at-rest drift, faster when warm after a long bake; the original
 * alpha 0.1 left no margin). The velocity bar (3 deg/s) sits well above
 * that same drift and the EMA-smoothed at-rest noise (~2 deg/s p90).
 *
 * Two thresholds:
 *   - awake (hold the idle timer while the user manipulates the ball):
 *     UI_IMU_ACTIVITY_DEG (default 5 deg) -- a gentle manipulation
 *     clears it; a still hold settles and the reference follows, so a
 *     held-still device is free to sleep.
 *   - asleep (the wake bar): UI_IMU_WAKE_DEG (default 20 deg) -- a
 *     deliberate pick-up / tilt clears it; table vibration and the
 *     at-rest drift cannot.
 * A STREAK of two consecutive qualifying samples gates both, so a
 * single residual spike cannot fire. 1 Hz is plenty: a hand tilt that
 * should wake the device moves far more than the bar in a second, and
 * the wake is all-or-nothing so per-second granularity is fine.
 *
 * This callback lives on its own timer (not the moon tick) because the
 * moon tick is PAUSED in sleep -- the wake path must run there too. */
#ifndef CONFIG_UI_IMU_ACTIVITY_DEG
#define CONFIG_UI_IMU_ACTIVITY_DEG 5
#endif
#ifndef CONFIG_UI_IMU_WAKE_DEG
#define CONFIG_UI_IMU_WAKE_DEG 20
#endif
#ifndef CONFIG_UI_IMU_REST_VELOCITY_DEG
#define CONFIG_UI_IMU_REST_VELOCITY_DEG 3
#endif
#define MOON_TILT_SMOOTH_ALPHA 0.5f /* fast EMA: the current pose */
#define MOON_TILT_REST_ALPHA 0.2f   /* slow EMA: the settled reference (see the ceiling note above) */
static float s_pose_g[3];           /* fast EMA of the raw gravity, unit vector */
static float s_rest_g[3];           /* slow EMA, updated only while at rest, unit */
static float s_pose_prev[3];        /* the previous fast-EMA pose (the velocity gate) */
static bool s_have_g;
static int s_motion_streak; /* consecutive samples above the active bar */
static bool s_tilt_settled; /* the monitor's at-rest state (pose velocity below
                             * the bar, regardless of the departure) -- see
                             * moon_ui_tilt_settled */

/* Normalize a gravity vector (the magnitude wanders around 1 g; the
 * departure test is an angle, so keep both EMAs unit). */
static void moon_unit3(float v[3]) {
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n > 1e-4f) {
        v[0] /= n;
        v[1] /= n;
        v[2] /= n;
    }
}

/* The WoM event consumer (the sleep-side of the tilt wake): while the
 * chip is in WoM mode (armed only at the dark-sleep transition, see
 * imu_wom_arm) its INT2 line (GPIO21) toggles per motion event -- the
 * ISR only sets a flag; here, in the LVGL task, the event is
 * acknowledged (imu_wom_event_take reads STATUS1, clearing the bit and
 * resetting the line) and the SAME wake call the 1 Hz monitor makes on a
 * wake-bar hit is fired: in dark sleep s_is_in_idle_mode stays true, so
 * it fires clock_trigger_idle_wake -> action_wake_screen, which disarms
 * WoM. An lv_timer (not an esp_timer): the wake tail manipulates LVGL
 * and must run in the LVGL task; it is never paused, like the 1 Hz
 * monitor (LVGL timers run in dark sleep). Cost while armed: one
 * volatile read per 50 ms; while disarmed: imu_wom_event_take returns
 * false with zero I2C. */
static void moon_wom_event_cb(lv_timer_t *timer) {
    (void)timer;
    if (imu_wom_event_take())
        clock_idle_notify_tilt_activity();
}

static void moon_tilt_monitor_cb(lv_timer_t *timer) {
    (void)timer;
    /* This timer runs on the LVGL task and is never paused, so it is the
     * reliable early point to cache the LVGL task's handle (see
     * moon_on_lvgl). The boot path (app_main / task main) has a 3.5 KB
     * stack and must not run a synchronous whole-panel lv_refr_now. */
    s_lvgl_task = xTaskGetCurrentTaskHandle();
    if (!CONFIG_UI_IMU_ENABLE)
        return; /* the moon ignores the IMU (orbit off too); the task
                 * handle cache above is the only reason the timer keeps
                 * running in that case */
#if defined(CONFIG_UI_IMU_WOM_ENABLE)
    if (imu_wom_active())
        return; /* the chip is in WoM mode (dark sleep): the accel
                 * registers hold frozen samples, so the poll/EMA/mean
                 * would compute on stale data -- the WoM interrupt IS
                 * the wake path (zero I2C). This skip is also the
                 * documented fallback's opposite: when an arm FAILED
                 * the chip is never armed, so the monitor keeps
                 * polling and the 1 Hz wake bar works as today. */
#endif
    float dep_deg = -1.0f;
    float g[3];
    if (imu_read_gravity(g)) {
        if (!s_have_g) {
            /* First sample seeds both EMAs and the velocity baseline:
             * zero departure, zero velocity. */
            s_pose_g[0] = g[0];
            s_pose_g[1] = g[1];
            s_pose_g[2] = g[2];
            s_rest_g[0] = g[0];
            s_rest_g[1] = g[1];
            s_rest_g[2] = g[2];
            s_pose_prev[0] = g[0];
            s_pose_prev[1] = g[1];
            s_pose_prev[2] = g[2];
            s_have_g = true;
            s_tilt_settled = true; /* zero departure at the seed */
        } else {
            /* Fast EMA: the current pose, per-sample noise suppressed. */
            s_pose_g[0] += MOON_TILT_SMOOTH_ALPHA * (g[0] - s_pose_g[0]);
            s_pose_g[1] += MOON_TILT_SMOOTH_ALPHA * (g[1] - s_pose_g[1]);
            s_pose_g[2] += MOON_TILT_SMOOTH_ALPHA * (g[2] - s_pose_g[2]);
            moon_unit3(s_pose_g);
            /* Velocity: the change of the fast pose EMA since the last
             * sample (1 Hz samples, so deg/s). The tracker gate (below),
             * NOT the activity/wake decision. */
            float cv = s_pose_prev[0] * s_pose_g[0] + s_pose_prev[1] * s_pose_g[1] + s_pose_prev[2] * s_pose_g[2];
            if (cv < -1.0f)
                cv = -1.0f;
            else if (cv > 1.0f)
                cv = 1.0f;
            float vel_deg = acosf(cv) * 57.29577951308232f;
            s_pose_prev[0] = s_pose_g[0];
            s_pose_prev[1] = s_pose_g[1];
            s_pose_prev[2] = s_pose_g[2];
            /* Departure of the pose from the settled reference. */
            float c = s_pose_g[0] * s_rest_g[0] + s_pose_g[1] * s_rest_g[1] + s_pose_g[2] * s_rest_g[2];
            if (c < -1.0f)
                c = -1.0f;
            else if (c > 1.0f)
                c = 1.0f;
            dep_deg = acosf(c) * 57.29577951308232f;
            if (vel_deg < (float)CONFIG_UI_IMU_REST_VELOCITY_DEG) {
                /* At rest -- regardless of the distance from the (possibly
                 * stale) reference: the slow reference absorbs the current
                 * pose (and any slow at-rest drift), so a still hold at ANY
                 * pose settles and the departure collapses to ~0. The
                 * velocity gate, not the departure, is the tracker: a
                 * departure-gated tracker deadlocked on a sustained re-pose
                 * (see the file comment). */
                s_rest_g[0] += MOON_TILT_REST_ALPHA * (s_pose_g[0] - s_rest_g[0]);
                s_rest_g[1] += MOON_TILT_REST_ALPHA * (s_pose_g[1] - s_rest_g[1]);
                s_rest_g[2] += MOON_TILT_REST_ALPHA * (s_pose_g[2] - s_rest_g[2]);
                moon_unit3(s_rest_g);
                s_motion_streak = 0;
                s_tilt_settled = true; /* the clock-roll correction's "at rest" gate */
            } else if (dep_deg >= (float)CONFIG_UI_IMU_WAKE_DEG || !clock_is_idle()) {
                /* Above the bar for this state -- awake: the activity
                 * bar (holds the idle timer while the user manipulates
                 * the ball); asleep: the wake bar. Streak gate: two
                 * consecutive samples. */
                if (++s_motion_streak >= 2)
                    clock_idle_notify_tilt_activity();
                s_tilt_settled = false; /* deliberately in motion */
            } else {
                /* Asleep, between the activity and wake bars: below the
                 * wake bar -- neither wake nor hold. */
                s_motion_streak = 0;
                s_tilt_settled = false; /* moving (below the wake bar) */
            }
        }
    }
}

/* The monitor's settled state (see moon_ui_tilt_settled): the clock-roll
 * correction tracks its "at rest" reference only while this is true, so
 * at-rest drift cannot rotate the text. */
bool moon_ui_tilt_settled(void) { return s_tilt_settled; }

/* ---------------- tick ---------------- */

static void moon_tick_cb(lv_timer_t *timer) {
    (void)timer;
    if (!s_ready || !s_started)
        return;
    moon_hourly_service(); /* once-per-hour: produce / show legs (head, owns the 0x51) */
    moon_switch_service(); /* body switch: produce / show legs (the hourly's shape) */
    /* Boot-producer show legs (the boot-bake section): every frame the
     * core-1 producer published (the stored-hour old frame, the final
     * now-frame) lands as ONE atomic whole-panel flush, drain-witnessed
     * like every sanctioned show (a lost completion would otherwise pin
     * the NEXT show ~2 s/strip). No fade: the brightness never moves.
     * The end leg re-arms the idle ladder the presentation held (the
     * orbit-completion leg below is the precedent); skipped while a
     * moon-less screen is up -- settings/sleep own their ladder
     * lifecycle and re-arm on their own way back. */
    if (s_replay_show) {
        s_replay_show = false;
        /* final rides WITH the pending show (the producer sets it before
         * show) and dies with it: consuming both here is what ends
         * moon_ui_replaying() -- a stale final would strand the gates
         * (hourly probe / day tick / orbit) shut for the boot. */
        const bool final_frame = s_replay_final;
        s_replay_final = false;
        if (s_moon_screen && !s_fade_pending && !s_fade_busy && !panel_hold_live()) {
            moon_invalidate_all();
            xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
            lv_refr_now(NULL);
            xSemaphoreGive(s_rgb_mtx);
            moon_panel_drain_verify(final_frame ? "boot now-frame" : "boot old frame");
        }
    }
    if (s_replay_end && !s_replay_show) { /* after the pending show landed */
        s_replay_end = false;
        if (s_moon_screen && !clock_is_idle()) {
            clock_idle_set_enabled(true);
            clock_idle_reset_timer();
        }
    }
    /* Deferred re-bake display leg: the core-1 bake task filled s_rgb
     * off the LVGL task (where moon_convert_to_rgb must not flush -- the
     * 3.5 KB stack rule), so the tick lands the finished frame as ONE
     * atomic whole-panel flush. Waits out any pipeline that is mid-read
     * of s_rgb (the strips it would interrupt belong to that pipeline). */
    if (s_rebake_show && !s_orbit_sweeping) {
        s_rebake_show = false;
        moon_invalidate_all();
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        lv_refr_now(NULL);
        xSemaphoreGive(s_rgb_mtx);
        moon_panel_drain_verify("rebake");
    }
    /* Orbit sweep consumer: show the strips of the freshly baked frame
     * the task has fully converted, top to bottom, so the new viewport
     * sweeps in instead of popping in. The drain below is the only s_rgb
     * reader while the sweep runs -- every other writer is gated on the
     * orbit flags. */
    if (s_orbit_sweeping) {
        int strips_ready = (int)((uint32_t)s_orbit_pub / MOON_STRIP_ROWS);
        if (strips_ready > MOON_NSTRIPS)
            strips_ready = MOON_NSTRIPS;
        int show = strips_ready - s_orbit_strip_shown;
        if (show > MOON_ORBIT_BATCH)
            show = MOON_ORBIT_BATCH; /* the atomic whole-frame display */
        if (show > 0) {
            int last = s_orbit_strip_shown + show;
            for (int s = s_orbit_strip_shown; s < last; s++) {
                lv_area_t a = {.x1 = (lv_coord_t)MOON_IMG_POS,
                               .y1 = (lv_coord_t)(MOON_IMG_POS + s * MOON_STRIP_ROWS),
                               .x2 = (lv_coord_t)(MOON_IMG_POS + MOON_PX - 1),
                               .y2 = (lv_coord_t)(MOON_IMG_POS + (s + 1) * MOON_STRIP_ROWS - 1)};
                for (int i = 0; i < s_n_images; i++)
                    lv_obj_invalidate_area(s_images[i], &a);
            }
            s_orbit_strip_shown = last;
            /* The mutex-guarded drain: pixels out of s_rgb into LVGL's
             * draw buffers before the next strip may be reused. */
            xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
            lv_refr_now(NULL);
            xSemaphoreGive(s_rgb_mtx);
            /* The batch right before the orbit's last one is the frame
             * the next writer will follow -- catch a lost hand here. */
            moon_panel_drain_verify("orbit batch");
        }
        if (s_orbit_strip_shown >= MOON_NSTRIPS) {
            s_orbit_sweeping = false; /* the orbit frame is fully on screen */
            if (!clock_is_idle())
                clock_idle_set_enabled(true);
        }
    }
    moon_imu_tick();    /* tilt drives the orbit target (no-op without an IMU) */
    moon_orbit_drain(); /* latest-wins: start a pending orbit bake */
}

/* ---------------- public API ---------------- */

/* The panel-io watchdog task (see the s_panel_mtx block): take the panel
 * mutex with a finite timeout -- a normal take returns in <100 ms (a
 * single strip or a whole-panel flush), so a wait that overruns the
 * limit means the current holder is stuck inside a panel-io write on a
 * bus that will never free. Log and restart: the device comes back
 * clean (the moon re-bakes from the RTC) instead
 * of freezing. Priority 3; the take is the ONLY work, so it cannot
 * starve anything. */
static void moon_panel_watchdog_task(void *arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PANEL_IO_WATCHDOG_LIMIT_MS));
        if (!s_panel_watchdog_armed)
            continue;
        TickType_t t0 = xTaskGetTickCount();
        BaseType_t r = xSemaphoreTake(s_panel_mtx, pdMS_TO_TICKS(PANEL_IO_WATCHDOG_LIMIT_MS));
        if (r == pdTRUE) {
            xSemaphoreGive(s_panel_mtx);
            continue;
        }
        /* Still held after PANEL_IO_WATCHDOG_LIMIT_MS of waiting, on top
         * of PANEL_IO_WATCHDOG_LIMIT_MS of idle. First ask the holder
         * what it is waiting for: a flush strip riding out the storm's
         * internal-RAM squeeze (every rejected attempt was NO_MEM -- the
         * polling commands land, the bounce just cannot get its chunk of
         * contiguous DMA bytes right now) is NOT a wedged bus; restarting
         * there traded a few seconds of late pixels for a full reboot
         * (field 2026-11-17). Anything else -- the holder parked inside
         * spi_device_acquire_bus on a bus lock that will never clear --
         * restarts so the user gets a working clock instead of a dead
         * one; the log marks it unambiguously for the field. */
        if (s_panel_no_mem) {
            ESP_LOGW(TAG,
                     "panel mutex held %lu ms by task %s riding out a no-mem strip bounce (storm pressure, "
                     "bus healthy) -- not restarting",
                     (unsigned long)(xTaskGetTickCount() - t0) * portTICK_PERIOD_MS,
                     pcTaskGetName(xSemaphoreGetMutexHolder(s_panel_mtx)));
            continue;
        }
        ESP_LOGE(TAG,
                 "PANEL IO STUCK: panel mutex held %lu ms after a %lu ms wait by task %s -- the QSPI "
                 "bus lock is stuck (a DMA completion was lost); restarting",
                 (unsigned long)(xTaskGetTickCount() - t0) * portTICK_PERIOD_MS,
                 (unsigned long)PANEL_IO_WATCHDOG_LIMIT_MS, pcTaskGetName(xSemaphoreGetMutexHolder(s_panel_mtx)));
        vTaskDelay(pdMS_TO_TICKS(100)); /* let the log flush out the UART */
        esp_restart();
    }
}

void moon_ui_init(void) {
    if (s_ready)
        return;

    /* The displayed body: seeded from the settings store (body =
     * moon|mars; the store loaded before ui_init -- app_main's order).
     * A Moon-only build (UI_MARS_ENABLE=n) keeps BODY_MOON. */
    s_body = body_from_settings();
    ESP_LOGI(TAG, "body: %s (settings)", s_body == BODY_MARS ? "mars" : "moon");

    s_frame = heap_caps_malloc(MOON_PX * MOON_PX, MALLOC_CAP_SPIRAM);
    s_rgb = heap_caps_malloc((size_t)MOON_PX * MOON_PX * 2, MALLOC_CAP_SPIRAM);
    if (!s_frame || !s_rgb) {
        ESP_LOGE(TAG, "allocation failed (PSRAM); moon disabled");
        return;
    }
    if (CONFIG_UI_MOON_HOURLY_ENABLE) {
        /* The hourly producer's PSRAM bounce (fetch target / bake output),
         * kept separate from s_frame so the on-screen frame stays intact
         * until the publish memcpy. A failed alloc degrades the hourly to a
         * plain re-bake (moon_hourly_probe falls back), not a failure. */
        s_hourly_gray = heap_caps_malloc((size_t)MOON_PX * MOON_PX, MALLOC_CAP_SPIRAM);
        if (!s_hourly_gray)
            ESP_LOGW(TAG, "hourly bounce buffer failed; the hourly refresh degrades to a plain re-bake");
    }
    /* Report the RAM budget. The display path (esp_lcd_panel_io_spi ->
     * spi_master setup_priv_desc) stages every PSRAM color strip into an
     * internal-RAM DMA copy (PSRAM is not DMA-capable for SPI2_HOST): one
     * ~23.3 KB copy per 25-row strip (see the file header), up to
     * CONFIG_BSP_LCD_TRANS_QUEUE_DEPTH in flight. The internal free heap
     * must stay above that peak or the flush returns ESP_ERR_NO_MEM. */
    ESP_LOGI(TAG, "heap internal: total %u, used %u, free %u, largest %u",
             (unsigned)heap_caps_get_total_size(MALLOC_CAP_INTERNAL),
             (unsigned)(heap_caps_get_total_size(MALLOC_CAP_INTERNAL) - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    ESP_LOGI(TAG, "heap psram: free %u, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    /* Eagerly load the albedo + build the relief gradient cache HERE, on
     * the main task, before ui_init / moon_ui_start can spawn a bake task
     * (orbit/re-bake). The build is the one slow, non-idempotent op (one 4 MB
     * packed PSRAM array from a one-shot whole-DEM read +
     * moon_relief_build); running it once up front means the later
     * moon_bake_epoch / orbit moon_relief() calls are cheap
     * pointer returns with no concurrent-build race (two tasks both
     * seeing relief_built == false and double-allocating the array). */
    if (!body_albedo() || !body_relief())
        ESP_LOGW(TAG, "%s assets unavailable: moon will bake relief-free or stay blank",
                 s_body == BODY_MARS ? "mars" : "moon");
    memset(s_frame, 0, MOON_PX * MOON_PX);
    memset(s_rgb, 0, (size_t)MOON_PX * MOON_PX * 2);

    s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_dsc.header.flags = 0;
    s_dsc.header.w = MOON_PX;
    s_dsc.header.h = MOON_PX;
    s_dsc.header.stride = MOON_PX * 2;
    s_dsc.data_size = (uint32_t)MOON_PX * MOON_PX * 2;
    s_dsc.data = (const uint8_t *)s_rgb;

    s_tick = lv_timer_create(moon_tick_cb, MOON_TICK_MS, NULL);
    lv_timer_pause(s_tick);
    /* Sync: a buffer mutex serializing every s_rgb / s_frame
     * reader+writer (the orbit's row sweep, the static LUT convert, the
     * re-bake pipeline), and a PANEL mutex serializing every panel
     * write (LVGL's flush strips, the 0x51 ramp steps, the drain
     * probes) -- which reach the panel through the draw_bitmap wrapper
     * installed below (every LVGL flush funnels through
     * esp_lcd_panel_draw_bitmap, proven by the adapter's flush path). */
    s_rgb_mtx = xSemaphoreCreateMutex();
    s_panel_mtx = xSemaphoreCreateMutex();
    if (!s_rgb_mtx || !s_panel_mtx) {
        ESP_LOGE(TAG, "sync allocation failed; moon disabled");
        s_ready = false;
        return;
    }
    /* The panel handle + the draw_bitmap wrapper (the serialization
     * point with LVGL). bsp_display_start runs before moon_ui_init
     * (app_main), so the handle is valid. */
    s_panel = board_panel();
    if (s_panel) {
        s_orig_draw = s_panel->draw_bitmap;
        s_panel->draw_bitmap = moon_panel_draw_bitmap;
        s_panel_wrap = true;
        ESP_LOGI(TAG, "panel draw_bitmap wrapper installed (panel mutex + drain accounting)");
    } else {
        ESP_LOGE(TAG, "panel handle unavailable; panel wrapper off");
    }
    /* Capture the adapter's flush_cb for the sync-storm hold's guard swap
     * (bsp_display_start ran first, so the adapter has installed it). */
    lv_display_t *ldisp = lv_display_get_default();
    if (ldisp) {
        s_flush_cb_real = lv_display_get_flush_cb(ldisp);
        /* Everything that runs with the "real" flush now goes through the
         * probe (the hold swaps between hold_flush_cb and the probe). */
        lv_display_set_flush_cb(ldisp, flush_cb_probe);
        /* Bound the flush wait (lost trans-done hand = frozen touch;
         * see moon_flush_wait_cb). */
        lv_display_set_flush_wait_cb(ldisp, moon_flush_wait_cb);
    }
    /* 1 Hz tilt activity/wake monitor; runs in every screen state
     * because the moon tick itself is paused in deep sleep. It also
     * caches the LVGL task handle (moon_on_lvgl), so the timer is
     * created even when UI_IMU_ENABLE is off (see the callback). */
    lv_timer_create(moon_tilt_monitor_cb, 1000, NULL);
#if defined(CONFIG_UI_IMU_WOM_ENABLE)
    /* The WoM event consumer (see moon_wom_event_cb): the 50 ms poll of
     * the flag the QMI8658C's INT2 interrupt set -- the sleep-side of
     * the tilt wake. Never paused; the cost while disarmed is one
     * static check per 50 ms. */
    lv_timer_create(moon_wom_event_cb, 50, NULL);
#endif
    /* The panel-io watchdog (the restart guard for the lost-DMA-completion
     * bus stall; the panel handle exists, so its lock is the one to watch).
     * Low priority on core 0: it sleeps 3 s at a time and needs only a few
     * instructions to test the mutex, so the LVGL task (also core 0) and
     * the core-1 pipeline tasks are never starved by it. */
    if (s_panel) {
        if (xTaskCreatePinnedToCore(moon_panel_watchdog_task, "panel_wdg", 4096, NULL, 3, &s_panel_watchdog, 0) !=
            pdPASS) {
            ESP_LOGW(TAG, "panel watchdog task failed to start");
        } else {
            s_panel_watchdog_armed = true;
            ESP_LOGI(TAG, "panel-io watchdog armed (%lu ms stuck limit)", (unsigned long)PANEL_IO_WATCHDOG_LIMIT_MS);
        }
    }
#if !defined(CONFIG_BOARD_P4)
    /* The io trans-done witness (the drain probe's own-completion proof;
     * moon_panel_witness_arm chains the LVGL adapter bridge's handler,
     * which registered first -- bsp_display_start precedes moon_ui_init). */
    moon_panel_witness_arm();
#endif
    /* The sky-event day-scan worker (see moon_event_classify_here):
     * core 1 (IDLE1 is not WDT-watched, so its ~2 s search can never
     * trip the watchdog), below the bake tasks in priority, and 12 KB
     * of stack -- the era chain needs the headroom
     * (2026-11-04 lesson). */
    if (xTaskCreatePinnedToCoreWithCaps(moon_event_task, "moon_event", 12288, NULL, configMAX_PRIORITIES - 4,
                                        &s_event_task, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGW(TAG, "event worker task failed to start; day scans stay on the pipeline tasks");
    }
    s_ready = true;
    ESP_LOGI(TAG, "moon UI ready (frame=%p rgb=%p)", (void *)s_frame, (void *)s_rgb);
}

lv_obj_t *moon_ui_create_image(lv_obj_t *parent) {
    if (!s_ready)
        return NULL;
    /* The static moon image: the MOON_PX disk at the buffer's native
     * size -- no animation scales or rotates it any more. */
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_pos(img, MOON_IMG_POS, MOON_IMG_POS);
    lv_obj_set_size(img, MOON_PX, MOON_PX);
    lv_image_set_src(img, &s_dsc);
    lv_obj_set_clickable(img, false);
    if (s_n_images < 8) {
        s_images[s_n_images] = img;
        s_moon_roots[s_n_images] = parent;
        s_n_images++;
    }
    return img;
}

void moon_ui_refresh(void) { moon_invalidate_all(); }

void moon_ui_bake_now(int64_t utc_epoch) {
    if (!s_ready)
        return;
    s_baked_day = utc_epoch / 86400;
    moon_bake_epoch(utc_epoch);
}

void moon_ui_tz_changed(void) {
    /* The observer-view re-gather on a zone change (the settings_tz
     * commit, LVGL task): the phase did not move, only the city the
     * frame is shown FROM -- re-fill s_rgb from the resting s_frame at
     * its own epoch (which also heals the other direction: a tilted
     * frame from the old zone falls back to the plain LUT pass when the
     * new zone's q sits in the dead-band). */
    if (!CONFIG_UI_MOON_OBSERVER_ENABLE || !s_ready || !s_started)
        return;
    /* A pipeline owns s_frame/s_rgb (or its result is still owed its
     * atomic show / a heal): its publish leg already gathers with the
     * ACTIVE zone -- the producers re-read it at produce time -- so
     * nothing is owed here. Bail rather than tear its buffers. */
    if (s_orbit_epoch <= 0 || s_frame_stale || s_orbit_baking || s_orbit_sweeping || s_rebake_baking ||
        s_hourly_start || s_hourly_baking || s_hourly_done || s_hourly_failed || moon_ui_replaying() ||
        s_switch_start || s_switch_baking ||
        s_compute_owner != COMPUTE_NONE) /* a compute bake in flight owns the bounce */
        return;
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    moon_fill_rgb_from_frame(s_orbit_epoch);
    moon_invalidate_all();
    /* The atomic whole-panel flush only when the moon is what the panel
     * actually shows (the commit rides the settings screen -- there the
     * refreshed image rides the screen-switch's atomic flush on the way
     * back to home, and lv_refr_now would pay a full drain for pixels
     * behind another screen). */
    const bool flush = s_moon_screen && moon_on_lvgl() && !panel_hold_live() && !s_fade_pending && !s_fade_busy;
    if (flush)
        lv_refr_now(NULL);
    xSemaphoreGive(s_rgb_mtx);
    if (flush)
        moon_panel_drain_verify("tz re-gather");
    ESP_LOGI(TAG, "tz re-gather: observer view re-applied (%s)", flush ? "flushed" : "deferred to switch");
}

void moon_ui_start(void) {
    if (!s_ready || s_started)
        return;
    s_started = true;
    int64_t now = 0;
    const bool have_time = (clock_get_utc_epoch(&now) == ESP_OK);
#if !CONFIG_UI_DEMO_MODE
    /* Boot first frame (the boot-bake section): the core-1 producer
     * moon_boot_bake_task publishes the newest stored TF hour (the old
     * frame, one atomic show; boot black when the card has none) and
     * then bakes the live current phase and lands the now-frame as ONE
     * atomic whole-panel flush over it -- while it bakes, the compute
     * section's rows watermark drives the seconds-arc progress bar. It
     * owns s_frame/s_rgb (the orbit is cancelled below) and holds the
     * idle->sleep ladder (the boot re-armed it via action_wake_screen
     * right before this call -- a 60 s idle timeout must not sleep into
     * the bake window); the tick's end leg re-arms it when the
     * presentation is over. No black window and no dummy: the old
     * frame (or the honest boot black) stays up the whole bake. */
    moon_orbit_interrupt(); /* the producer owns the buffers */
    s_replay_abort = false;
    s_replay_presenting = true;
    if (!clock_is_idle())
        clock_idle_set_enabled(false);
    if (xTaskCreatePinnedToCore(moon_boot_bake_task, "moon_boot", 12288, NULL, configMAX_PRIORITIES - 3, &s_replay_task,
                                1) == pdPASS) {
        lv_timer_resume(s_tick);
        return;
    }
    /* Producer could not start: restore the ladder and fall through to
     * the synchronous boot bake below. */
    ESP_LOGW(TAG, "boot producer task failed; baking the current phase inline");
    s_replay_presenting = false;
    if (!clock_is_idle())
        clock_idle_set_enabled(true);
#endif
    if (!have_time) {
        /* No trustworthy time (RTC not set / no NTP): show nothing rather
         * than a wrong phase -- the moon starts on the black screen the
         * init cleared and STAYS black. The daily day-tick (re-bake)
         * picks it up once the clock syncs. (The boot producer, when
         * spawned, holds the panel the same way while it waits out the
         * clock on core 1.) */
        ESP_LOGW(TAG, "no UTC time yet; moon stays blank until the clock syncs");
        lv_timer_resume(s_tick);
        return;
    }
    /* Boot (demo mode / task-create fallback): bake the CURRENT phase
     * directly. moon_bake_epoch commits the orbit epoch (s_orbit_epoch)
     * and the day (s_baked_day below, so the minute path does not queue
     * a second bake); the frame lands on the async boot-task paint (the
     * 3.5 KB stack rule) and the tick's refresh shows it. */
    moon_orbit_interrupt(); /* the boot bake owns the buffers */
    s_baked_day = now / 86400;
    moon_bake_epoch(now);
    lv_timer_resume(s_tick);
}

void moon_ui_day_tick(void) {
    /* Guarded on s_started, not just s_ready: at boot the main-screen
     * handler runs BEFORE moon_ui_start (its one first bake: the
     * one-time gradient-cache build + the ~1.3 s bake), and a
     * valid RTC would otherwise re-bake here (s_baked_day is 0) -- a
     * duplicate boot bake. The day-tick is for "the day rolled over while
     * we slept"; the first bake is moon_ui_start's alone. */
    if (!s_ready || !s_started)
        return;
    int64_t now;
    if (clock_get_utc_epoch(&now) != ESP_OK)
        return;
    int64_t day = now / 86400;
    bool new_day = day != s_baked_day;
    /* Sky-event + hourly probe (runs every minute, from the minute
     * tick): a lunar eclipse starts and ends at the hour it happens,
     * NOT at the UTC midnight the date change sees, and the harvest /
     * blue / super tints only make sense when the day is actually full
     * (the is_full test's ±18 h window around F). Re-bake when the event's
     * 5-bit signature changes (blood turns on as the Moon enters the
     * shadow, off at the exit) -- the re-bake picks up the per-pixel
     * occlusion and the tint LUT. The once-per-hour refresh
     * (moon_hourly_probe, the hourly section) subsumes the old per-hour
     * blood-moon re-bake: while a blood moon is up the hour-centre bake
     * already carries the occlusion, so the hourly refresh tracks the
     * bite's drift across the disk on its own. The probe is two
     * moon_geometry calls plus the blue-moon back-step, cached per
     * calendar day in moon_event.c (one ~350-step scan per day, not per
     * minute -- taken on the event worker / a pipeline task, never on
     * the LVGL task; see moon_event_classify_here). */
    if (s_orbit_baking || s_orbit_sweeping || s_hourly_baking || s_hourly_start || moon_ui_replaying() ||
        s_switch_start || s_switch_baking) {
        /* A pipeline owns s_frame/s_rgb until it finishes (the boot
         * producer included -- it commits s_baked_day only when the
         * now-frame lands, so deferring here costs nothing); defer
         * (do NOT advance s_baked_day) so the next tick re-tries and the
         * bakes never race on the buffers. The guard sits BEFORE the
         * classify probe on purpose: while a pipeline task runs, that
         * task classifies its own epoch and warms the day cache -- the
         * LVGL task never pays for the scan here
         * (moon_event_classify_here). */
        return;
    }
    moon_event_t ev;
    if (!moon_event_classify_here(now, &ev))
        return; /* cold day: the event worker (core 1) takes the scan;
                 * the probe continues on a later tick, once warm */
    const bool ev_change = moon_event_signature(&ev) != s_baked_event;
    /* Once-per-hour refresh: on the hour it fades to black and redraws
     * (the blood bite rides the hour-centre bake). Taking the hour here
     * skips the competing day/event re-bake for it. */
    const bool hourly = moon_hourly_probe(now);
#if CONFIG_UI_MARS_ENABLE
    /* Mars: the daily cycle IS the cadence (multi-body plan §4) -- the
     * day rollover or the event-signature change arms the hourly
     * machinery's producer at the DAY CENTRE epoch; its TF legs are
     * day-keyed (the Mars day cache). An ev_change-only arm force-bakes:
     * a stored day frame carries the OLD event tint, and a fetch hit here
     * would show it instead of the new one. The gates mirror the hourly
     * probe's (a moon screen, awake, no other pipeline); without the
     * bounce or with a gate up the cycle falls through to the plain
     * deferred re-bake, exactly like the Moon's non-hourly path. */
    const bool mars_daily = (s_body == BODY_MARS) && (new_day || ev_change) && s_hourly_gray && s_moon_screen &&
                            !clock_is_idle() && !s_orbit_baking && !s_orbit_sweeping && !s_rebake_baking &&
                            !s_fade_pending && !s_fade_busy;
    if (mars_daily)
        s_hourly_force = !new_day;
#endif
    if (!new_day && !ev_change && !hourly
#if CONFIG_UI_MARS_ENABLE
        && !mars_daily
#endif
    )
        return;
    ESP_LOGI(TAG, "deferring moon re-bake (new day=%d event sig=%d->%d)", new_day, s_baked_event,
             moon_event_signature(&ev));
    s_baked_day = day;
#if CONFIG_UI_MARS_ENABLE
    if (mars_daily) {
        s_hourly_epoch = day * 86400 + 43200; /* the day centre: the stable TF day key */
        s_hourly_start = true;                /* the tick's start leg spawns the producer */
    } else
#endif
        if (!hourly)
        moon_rebake_request(now);
}

void moon_ui_pause(bool pause) {
    if (!s_tick)
        return;
    if (pause) {
        /* An hourly cycle caught mid-flight hands the sleep screens the
         * panel it always had: the panel never dims (user 2026-11-24), so
         * there is nothing to restore -- just drop the pending legs and
         * ask a still-running producer to stop its strip loop. The
         * producer writes only the s_hourly_gray bounce while baking, so
         * s_frame/s_rgb still hold the last COMPLETE frame; a stopped
         * producer deletes itself without publishing, and a late one
         * updates s_rgb only -- harmless while the tick is paused, and
         * the wake shows it through its own done leg (the day-tick
         * commits s_baked_hour when it finally shows). */
        if (s_hourly_start || s_hourly_baking || s_hourly_done || s_hourly_failed) {
            s_hourly_start = s_hourly_done = s_hourly_failed = s_hourly_baking = false;
            s_compute_stop = true;
            ESP_LOGI(TAG, "sleep entry mid-hourly: legs dropped, producer stop requested");
        }
        /* A body-switch cycle caught mid-flight by a sleep entry: the
         * arm/done/failed legs are dropped; a RUNNING producer observes
         * s_compute_stop at its next strip boundary and fails cleanly
         * (restoring the old body's assets) -- its flags stay up until
         * it exits, so no other pipeline races it. s_compute_stop is
         * set unconditionally below: the switch bake rides the same
         * strip loop. */
        if (s_switch_start || s_switch_done || s_switch_failed) {
            s_switch_start = s_switch_done = s_switch_failed = false;
            ESP_LOGI(TAG, "sleep entry mid-switch: pending legs dropped");
        }
        s_compute_stop = true; /* stop any in-flight compute bake (the
                                * next moon_bake_progress resets it) */
        /* The boot producer caught mid-flight by a sleep entry / the
         * alarm screen: abort it and drop the un-shown frames (no
         * brightness is owed -- the presentation never fades). The
         * producer is still parked on core 1 (card fetch, the show
         * handshake or the now-bake): it observes the abort, skips the
         * final publish (the wake's day-tick re-bake covers the stale
         * frame via the untouched s_baked_day = 0), and it -- NOT us --
         * clears presenting on exit. The ladder is owned by the sleep
         * path from here; the wake re-arms it as always. */
        if (moon_ui_replaying()) {
            s_replay_abort = true; /* the final "now" bake (if in flight)
                                    * observes it at the next strip
                                    * boundary and skips its publish: the
                                    * panel keeps whatever COMPLETE frame
                                    * it already shows (the stored old
                                    * frame, or boot black if the bake is
                                    * the only thing that landed). */
            s_replay_show = false;
            s_replay_final = false;
            /* s_replay_end stays as the producer left it: the tick's end
             * leg re-arms only on a moon screen while not idle, so the
             * sleep path is never re-armed underneath -- and a race with
             * the wake's own re-arm is idempotent. */
            ESP_LOGI(TAG, "sleep entry mid-boot: the first-frame presentation was aborted");
        }
        /* Sleep entry (and the alarm screen): interrupt the orbit
         * (sleep shows the last baked viewport), then pause the tick.
         * The on-screen frame simply stays as it is under the sleep
         * screens -- the static dim IS the whole sleep transition now
         * (the dusk pole spin retired 2026-11-13). The join is bounded
         * and runs in the LVGL task, so the display stays live the
         * whole way. */
        moon_orbit_interrupt(); /* sleep shows the last baked viewport */
        lv_timer_pause(s_tick);
    } else {
        /* Wake (any input: touch, tilt, alarm dismiss): a mid-bake
         * abort (a sleep transition that landed on an in-flight bake)
         * left s_frame/s_rgb partial -- re-bake the current phase,
         * DEFERRED: the frame stays flagged stale (a completed bake
         * clears it) and the tick's rebake leg displays the fresh
         * frame as ONE atomic whole-panel flush once the core-1 bake
         * lands it (~1.3 s, off the LVGL task, the UI stays live). The
         * rolled-over-day re-bake is moon_ui_day_tick's, which
         * action_wake_screen runs right after this. */
        if (s_frame_stale && s_started) {
            int64_t now;
            if (clock_get_utc_epoch(&now) == ESP_OK) {
                ESP_LOGI(TAG, "frame was mid-bake at sleep; deferring the wake re-bake");
                s_baked_day = now / 86400;
                moon_rebake_request(now);
            }
        }
        lv_timer_resume(s_tick);
    }
}

/* A screen switch happened (the plain lv_scr_load in loadScreen):
 * display the new screen's contents -- the moon image included -- as
 * ONE atomic whole-panel flush, the same atomic rule every pipeline
 * frame obeys. lv_scr_load invalidates the whole new screen; without
 * this immediate flush LVGL's async 25-row strip drain would repaint it
 * top-to-bottom over ~a second (the wake artifact).
 *
 * The flush is safe whenever s_rgb holds a complete frame -- the steady
 * state (s_rgb holds the last complete frame) and an orbit sweep in
 * flight (s_rgb fully converted, the tick is draining its strips). It
 * is unsafe ONLY while a bake task is actively rewriting s_rgb row by
 * row (s_orbit_baking): that leaves a temporarily
 * mixed frame (new top rows over old bottom rows) that a full flush
 * would put on screen. Skip in that case: the bake's completion display
 * (or another pipeline's completion leg) lands the new screen atomically.
 *
 * Must be on the LVGL task (8 KB stack) -- a whole-panel lv_refr_now
 * overflows the 3.5 KB main task at boot; off it the invalidated screen
 * is painted by the LVGL task's async refresh (a boot crawl is
 * acceptable, the moon is not baked yet anyway). */

/* Does the screen just loaded carry a moon image? The images persist
 * (created once at boot); only the ACTIVE screen matters. This is the
 * pipelines' display gate: frames are only produced and shown while a
 * moon-carrying screen is active (a bake on a moon-less screen would
 * park on the withheld display handshake). */
static bool moon_screen_has_image(void) {
    lv_obj_t *active = lv_screen_active();
    for (int i = 0; i < s_n_images; i++) {
        if (s_moon_roots[i] == active)
            return true;
    }
    return false;
}

/* ---------------- screen-switch fade (UI_SCREEN_SWITCH_FADE) ----------------
 *
 * EVERY screen switch dims the WHOLE PANEL to black and back
 * (moon_ui_fade_out in loadScreen BEFORE lv_scr_load; the fade-in leg
 * in moon_ui_screen_switched). The ONE exception is the both-moon
 * switch (airplane / wifi / the sleep screens share the one moon
 * image): a fade there would only dim the moon, which is the same
 * disk on both screens. The dimming is the CO5300's OWN brightness
 * control (command 0x51,
 * bsp_display_brightness_set -- the same hardware dimming the
 * deep-sleep backlight off/on uses), so the fade writes NO pixels: it
 * scales everything on screen at once (the moon, the labels) with no
 * overlay to composite and no per-step
 * re-render. The old overlay fade charged one full-screen lv_refr_now
 * per step (~175 ms of QSPI strip traffic each, 4 steps per leg) and
 * the panel's left-to-right strip fill showed as a slow crawl on every
 * switch; here a fade step is one ~100 us SPI param transaction, so
 * the steps are many and short.
 *
 *   fade-out: the brightness ramps 100 -> 0 in FADE_STEPS steps of
 *   CONFIG_UI_SCREEN_SWITCH_FADE / FADE_STEPS ms. Nothing animates --
 *   the static panel simply dims. s_fade_pending is left set for the
 *   fade-in.
 *
 *   fade-in: the new screen is displayed as ONE atomic whole-panel
 *   lv_refr_now while the panel is STILL BLACK (invisible -- the
 *   invariant's atomic display, off the visible path), then the
 *   brightness ramps 0 -> 100 and the fully rendered new screen comes
 *   up at once.
 *
 * Both-moon switches (airplane / wifi / the sleep screens) and
 * switches while a bake pipeline owns the buffers keep the plain
 * atomic whole-panel switch. Must run on the LVGL task. */
#define FADE_STEPS 12
static bool s_fade_pending;       /* the fade-out dimmed the panel; the fade-in is owed */
static volatile bool s_fade_busy; /* a 0x51 ramp is running: the other
                                      brightness writers hold off and the LVGL
                                      task is between flushes, so the ramp's
                                      0x51 writes are the ONLY panel-io traffic
                                      in flight */

/* The panel's current hardware brightness (0..100 %), tracked here because
 * every brightness write in the project funnels through
 * moon_ui_panel_brightness_set: the fade-out ramp starts from the ACTUAL
 * level (not a hard-coded 100 -- after the light-sleep dim the panel sits
 * at UI_LIGHT_SLEEP_DIM_PCT, and a 100 -> 0 ramp would flash it brighter
 * first), and the dim ramp (moon_ui_panel_dim_ramp) is a no-op when the
 * panel is already at its target. The backlight paths write it; the ramps
 * read it (LVGL task). Benign int, no lock. */
static volatile int s_panel_pct = 100;

/* Ramp the panel's hardware brightness from `from_pct` to `to_pct`
 * (0..100) in FADE_STEPS steps, paced `ms / FADE_STEPS` ms between steps.
 * Callers pass the leg time: the screen-switch fade / the dim ramp pass
 * CONFIG_UI_SCREEN_SWITCH_FADE. Each step is one 0x51 SPI param
 * transaction (~100 us): the ramp is free, so the steps are many and
 * short (the luminance steps stay small enough not to read as
 * discrete steps). Each write takes the panel mutex: a 0x51 write must
 * not land in the middle of a whole-panel flush (the
 * panel-io driver's bus lock serializes them, but a 0x51 queued behind
 * a queued strip that never completes parks the ramp's writer forever --
 * the freeze this project hit). The ramp runs on the LVGL task between
 * the atomic flushes, and s_fade_busy makes the 0x51 ramps mutually
 * exclusive, so in practice the mutex is free when the ramp runs. */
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

/* The hourly refresh's completion (LVGL task), called from
 * moon_hourly_service and from moon_ui_pause's sleep hand-off.
 * show_new=1 (the producer landed a frame): display it as ONE atomic
 * whole-panel flush -- into the BRIGHT panel the whole time (user
 * 2026-11-24: the old frame stayed up during the bake, no 0x51 traffic)
 * -- and commit s_baked_hour / s_baked_event now that the frame is
 * actually up (commit-on-show). show_new=0 (a failed or blown-deadline
 * cycle, or the sleep hand-off): nothing to do -- s_rgb still holds the
 * last complete frame, which is exactly what the panel shows. */
static void moon_hourly_finish(int show_new) {
    s_hourly_force = false; /* the force-bake flag lives for one cycle (a
                             * failed one must not leak it into the next) */
    if (!show_new)
        return;
    moon_invalidate_all();
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    lv_refr_now(NULL);
    xSemaphoreGive(s_rgb_mtx);
    moon_panel_drain_verify("hourly");
    s_baked_hour = s_hourly_epoch / 3600; /* commit-on-show */
    s_baked_event = s_hourly_event_sig;
}

/* Dim the panel to black ahead of a screen switch (LVGL task;
 * loadScreen calls it before lv_scr_load on every switch except the
 * both-moon one). No pixels are written; the 0x51 ramp is the only
 * panel-io traffic in flight (s_fade_busy -- the other brightness ramps
 * hold off) so a lost-DMA-completion stall cannot strand it
 * behind a queued strip (~240 ms of dark panel while the switch
 * completes). The fade-in leg (moon_ui_screen_switched)
 * displays the new screen while the panel is still black and ramps the
 * brightness back. No-op when the fade is off, the moon UI is not
 * ready, or a bake pipeline owns the buffers. */
void moon_ui_fade_out(void) {
    if (!s_ready || !moon_on_lvgl() || CONFIG_UI_SCREEN_SWITCH_FADE <= 0 || s_orbit_baking)
        return;
    int from = s_panel_pct;
    s_fade_pending = true; /* the fade-in (0 -> 100) is owed either way */
    if (from > 0) {
        s_fade_busy = true; /* the other 0x51 writers hold off until the
                             * screen switch (moon_ui_screen_switched) */
        fade_ramp(from, 0, CONFIG_UI_SCREEN_SWITCH_FADE);
    }
    ESP_LOGI(TAG, "screen switch fade-out: panel brightness %d -> 0 (%d ms)", from, CONFIG_UI_SCREEN_SWITCH_FADE);
}

/* Does the screen with this id carry a moon image (loadScreen's fade
 * decision: every switch fades except the both-moon one, which stays
 * atomic)? */
bool moon_ui_screen_is_moon(enum ScreensEnum id) {
    lv_obj_t *root = ((lv_obj_t **)&objects)[id - 1];
    if (!root)
        return false;
    for (int i = 0; i < s_n_images; i++)
        if (s_moon_roots[i] == root)
            return true;
    return false;
}

/* The panel's hardware brightness (0..100%), serialized with every other
 * panel-io consumer: a 0x51 write must not be queued behind a whole-panel
 * flush's in-flight strip DMA -- the panel-io driver's bus lock
 * would serialize it anyway, and if one of those DMAs never completes the
 * queued 0x51 parks this caller forever (the settings-entry freeze). The
 * fade ramp (same file) and the LVGL flushes (s_panel_mtx) are the
 * other users of the lock; this is the one for the wake / deep-sleep /
 * boot backlight paths (actions.c, main.cpp). When the moon UI is not
 * ready the BSP call runs directly (the panel is quiet at boot).
 *
 * The mutex keeps the 0x51 from QUEUEING behind a strip; it does not make
 * it the only traffic IN FLIGHT -- and a 0x51 interleaved with strip DMAs
 * is the one ingredient common to every lost-DMA-completion
 * stall (the wake-repro hammer: PANEL IO STUCK ~6 s after a DEEP wake,
 * while the wake's 0x51 restore raced LVGL's flushes). So this caller
 * obeys the fade's rule too: hold s_fade_busy across the write so the
 * other 0x51 writers (fade/dim ramps) hold off (the LVGL flushes are
 * already serialized by the mutex). If a real fade/dim ramp already owns
 * the flag, take/restore nothing (the held check
 * also keeps a nested call from clearing a fade's flag early). */
esp_err_t moon_ui_panel_brightness_set(int pct) {
    esp_err_t r;
    if (s_ready && panel_hold_live())
        return ESP_OK; /* storm: the 0x51 would ride the same bus; the wake
                        * restored the level BEFORE the hold arms, so nothing
                        * is owed -- and s_panel_pct stays truthful */
    if (s_ready && s_panel_mtx) {
        bool held = s_fade_busy;
        if (!held)
            s_fade_busy = true; /* the 0x51 rides alone (the fade's rule) */
        xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
        r = bsp_display_brightness_set(pct);
        xSemaphoreGive(s_panel_mtx);
        if (!held)
            s_fade_busy = false;
    } else {
        r = bsp_display_brightness_set(pct);
    }
    if (r == ESP_OK)
        s_panel_pct = pct; /* the fade/dim ramps start from the ACTUAL level */
    return r;
}

/* Ramp the panel's hardware brightness to `to_pct` (0..100 %) from the
 * current tracked level (s_panel_pct), paced like the screen-switch fade
 * (UI_SCREEN_SWITCH_FADE ms, FADE_STEPS steps). LVGL task. This is the
 * light-sleep dim: the entry ramps DOWN to CONFIG_UI_LIGHT_SLEEP_DIM_PCT
 * and the wake / an alarm ring ramp back to 100. The ramp holds
 * s_fade_busy WITHOUT s_fade_pending -- the other 0x51 writers hold off
 * for the ramp's duration (the 0x51 steps must be the only panel-io
 * traffic in flight, the fade's rule) but no fade-in is owed afterwards:
 * the next screen switch paints plain (s_fade_pending is untouched).
 * The sleep frame is static -- there is nothing displaying behind the
 * ramp to resume. No-op when
 * the panel is already at the target -- the call sites are unconditional
 * (the wake and alarm paths also run on a fully-lit panel). Non-LVGL /
 * not-ready: the instant set. */
void moon_ui_panel_dim_ramp(int to_pct) {
    int from = s_panel_pct;
    if (from == to_pct)
        return;
    if (!s_ready || !moon_on_lvgl()) {
        moon_ui_panel_brightness_set(to_pct);
        return;
    }
    if (panel_hold_live())
        return;                                            /* storm: skipped whole (fade_ramp drops its steps anyway;
                                                            * s_panel_pct stays truthful -- the panel never moved) */
    s_fade_busy = true;                                    /* the other 0x51 writers hold off for the ramp */
    fade_ramp(from, to_pct, CONFIG_UI_SCREEN_SWITCH_FADE); /* also tracks s_panel_pct */
    s_fade_busy = false;
    ESP_LOGI(TAG, "panel dim ramp: brightness %d -> %d%% (%d ms)", from, to_pct, CONFIG_UI_SCREEN_SWITCH_FADE);
}

void moon_ui_screen_switched(void) {
    if (s_ready && moon_on_lvgl()) {
        /* Track whether the active screen carries a moon image (the
         * pipelines' display gate: rendering on a moon-less screen
         * would park on the withheld display handshake). */
        s_moon_screen = moon_screen_has_image();
        /* Left the moon screen mid-presentation (settings, an alarm
         * hand-off): abort the producer and drop the un-shown frames --
         * showing the first frame on a non-moon screen is moot and would
         * burn panel traffic. The producer observes the abort, skips its
         * final publish (s_baked_day stays 0 -> the day-tick re-bakes
         * the current phase once the user is home), and clears
         * presenting on exit; the end leg re-arms the ladder only if
         * the moon screen is back up by then, else the airplane-screen
         * entry does it. */
        if (!s_moon_screen && moon_ui_replaying()) {
            s_replay_abort = true;
            s_replay_show = false;
            s_replay_final = false;
            ESP_LOGI(TAG, "screen left mid-boot: the first-frame presentation was aborted");
        }
    }
    if (!s_ready || !moon_on_lvgl() || s_orbit_baking) {
        if (s_fade_pending && s_panel_pct == 0) {
            /* A starved fade-in: the fade-out ramp LANDED physically
             * (the panel sits at true black, s_panel_pct says so), but
             * this branch paints the new screen without the fade-in
             * ramp. The bake flag won the race between
             * moon_ui_fade_out() and here -- the boot bake sets it
             * before the switch completes -- and without this rescue
             * the panel strands BLACK with a fully live app (P4 bench,
             * 2026-11-13). Restore now, holding s_panel_mtx per the
             * 0x51 rule; s_fade_busy was set by the fade-out and
             * clears at the tail below. Ignore
             * the hold here: strand-black outranks one 0x51 riding the
             * storm bus -- the wake path makes the same write. */
            if (s_ready && s_panel_mtx) {
                xSemaphoreTake(s_panel_mtx, portMAX_DELAY);
                bsp_display_brightness_set(100);
                xSemaphoreGive(s_panel_mtx);
            } else {
                bsp_display_brightness_set(100);
            }
            s_panel_pct = 100;
            ESP_LOGI(TAG, "screen switch: fade-in starved by the bake guard, brightness 0 -> 100");
        }
        s_fade_pending = false; /* a plain async paint shows the new screen */
        s_fade_busy = false;
        return;
    }
    if (s_fade_pending && CONFIG_UI_SCREEN_SWITCH_FADE > 0) {
        /* The fade-in leg: the new screen's ONE atomic whole-panel
         * flush runs while the panel is STILL BLACK (invisible -- the
         * invariant's atomic display, off the visible path), then the
         * hardware brightness ramps back to full and the fully
         * rendered screen comes up at once. The flush strips take the
         * panel mutex in the draw_bitmap wrapper (per strip -- taking
         * it here as well would self-deadlock: the mutex is
         * non-reentrant and the wrapper IS the flush's panel path),
         * and the ramp's 0x51 writes take it per step. s_fade_busy
         * keeps the other 0x51 writers off, so the only panel-io
         * traffic in flight is the flush's own. */
        s_fade_pending = false;
        s_hold_pass_switch = true; /* the switch frame passes the hold guard */
        xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
        lv_refr_now(NULL);
        xSemaphoreGive(s_rgb_mtx);
        s_hold_pass_switch = false;
        moon_panel_drain_verify("switch fade-in");
        fade_ramp(0, 100, CONFIG_UI_SCREEN_SWITCH_FADE);
        s_fade_busy = false; /* the other 0x51 writers may run again */
        ESP_LOGI(TAG, "screen switch fade-in: panel brightness 0 -> 100 (%d ms)", CONFIG_UI_SCREEN_SWITCH_FADE);
        return;
    }
    s_hold_pass_switch = true; /* the switch frame passes the hold guard */
    xSemaphoreTake(s_rgb_mtx, portMAX_DELAY);
    lv_refr_now(NULL);
    xSemaphoreGive(s_rgb_mtx);
    s_hold_pass_switch = false;
    moon_panel_drain_verify("screen switch");
}

/* Hang-diagnostic context dump (TEST_HANG_WATCH only; the hang-watcher in
 * app_main calls it when the LVGL heartbeat goes stale). Prints the volatile
 * pipeline flags around the fade / flush path, so the task-state dump
 * (which names the BLOCKED tasks) can be cross-referenced with the pipeline
 * state to identify WHICH portMAX_DELAY take a stuck task is parked on. The
 * only project locks on that path are s_rgb_mtx (buffer) and s_panel_mtx
 * (panel); a deadlock must involve one of them (or the panel io's internal
 * SPI lock). Safe from any task (volatile reads only). */
void moon_ui_dump_hang_context(void) {
    ESP_LOGE(TAG, "  flags: ready=%d moon_screen=%d fade_pending=%d", (int)s_ready, (int)s_moon_screen,
             (int)s_fade_pending);
    ESP_LOGE(TAG, "  flags: panel_pct=%d fade_busy=%d", (int)s_panel_pct, (int)s_fade_busy);
    ESP_LOGE(TAG, "  flags: orbit_baking=%d orbit_sweep=%d frame_stale=%d", (int)s_orbit_baking, (int)s_orbit_sweeping,
             (int)s_frame_stale);
    ESP_LOGE(TAG, "  flags: rebake_baking=%d rebake_show=%d panel_wrap=%d", (int)s_rebake_baking, (int)s_rebake_show,
             (int)s_panel_wrap);
    ESP_LOGE(TAG, "  flags: hourly start=%d baking=%d done=%d failed=%d", (int)s_hourly_start, (int)s_hourly_baking,
             (int)s_hourly_done, (int)s_hourly_failed);
    ESP_LOGE(TAG, "  flags: boot presenting=%d show=%d final=%d end=%d abort=%d", (int)s_replay_presenting,
             (int)s_replay_show, (int)s_replay_final, (int)s_replay_end, (int)s_replay_abort);
    ESP_LOGE(TAG, "  flags: compute owner=%d pub=%u stop=%d", (int)s_compute_owner, (unsigned)s_compute_pub,
             (int)s_compute_stop);
    ESP_LOGE(TAG, "  flags: switch start=%d baking=%d done=%d failed=%d body=%d", (int)s_switch_start,
             (int)s_switch_baking, (int)s_switch_done, (int)s_switch_failed, (int)s_body);
}
