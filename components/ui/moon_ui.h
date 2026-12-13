#ifndef MOON_UI_H
#define MOON_UI_H

#include <stdbool.h>

#include "esp_err.h"
#include "lvgl.h"

#include "body.h" /* body_id_t -- the multi-body selector */
#include "screens.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Moon phase UI layer (device side of components/moon).
 *
 * Owns the PSRAM frame buffers, the shared lv_image_dsc_t the moon screens
 * display (shown STATIC by plain LVGL -- the old in-plane burn-in spin and
 * its direct-panel-write compositing were removed 2026-11-13), the
 * tilt-driven
 * out-of-plane orbit (QMI8658 IMU sphere model),
 * and the tilt activity/wake monitor (the light-sleep "dusk" pole spin
 * was removed 2026-11-13 -- light sleep is a static dim frame now, and
 * the deep-sleep countdown is armed at the light-sleep entry itself).
 * Every frame the
 * pipeline produces is displayed as one atomic whole-frame / whole-panel
 * lv_refr_now (never LVGL's async 25-row strip drain), which is the "no
 * top-to-bottom redraw" rule.
 *
 * Call order (app_main, under the display lock, before ui_init):
 *   moon_ui_init()   -- PSRAM buffers + shared image descriptor + timers
 *   create_screens() -- each moon screen calls moon_ui_create_image(parent)
 *                       FIRST so the moon sits below the clock (z-order)
 *   moon_ui_start()  -- mark started and hand the boot first frame to
 *                       the core-1 producer (the boot-bake section):
 *                       the newest stored TF hour as the old frame
 *                       (boot black when the card has none), then the
 *                       computed current phase as the final frame;
 *                       while the now-frame computes the seconds arc
 *                       sweeps the bake's rows-completed watermark as
 *                       the progress bar (the compute section, user
 *                       2026-11-24). In demo mode -- or when the task
 *                       cannot spawn -- it bakes the CURRENT phase
 *                       synchronously (boot is static from the first
 *                       frame).
 */

/** Allocate buffers, build the image descriptor, start the tick timer. */
void moon_ui_init(void);

/**
 * Create the moon lv_image (400x400 disk centered on the 466x466 panel,
 * black outside the disk) pointed at the shared PSRAM buffer. Must be the
 * first child of the screen so the clock/arc render on top of it.
 */
lv_obj_t *moon_ui_create_image(lv_obj_t *parent);

/** Invalidate the moon image on every attached screen (after a bake/rotate). */
void moon_ui_refresh(void);

/** Bake + display the moon for the given UTC epoch. */
void moon_ui_bake_now(int64_t utc_epoch);

/**
 * The timezone selection changed (settings_tz roller commit; LVGL task):
 * re-gather the resting frame through the observer-view rotation for the
 * NEW zone's reference city (UI_MOON_OBSERVER_ENABLE -- no-op with it
 * off). The phase is unchanged, so there is no re-bake: s_rgb is filled
 * from s_frame at the frame's own epoch and shown as one atomic flush
 * when the moon is on screen (otherwise the screen-switch's atomic flush
 * carries it). While a pipeline owns the buffers nothing is owed: its
 * publish leg already gathers with the active zone (producers re-read it
 * at produce time).
 */
void moon_ui_tz_changed(void);

/**
 * The displayed body changed (the settings roller's commit; LVGL task):
 * arm a core-1 switch cycle -- the OUTGOING body's assets are freed
 * first (exclusive PSRAM loading: the two bodies' albedo + relief cache
 * never coexist), the incoming body's load + a current-instant bake run
 * with the OLD frame up (the hourly-refresh posture: no 0x51 traffic,
 * no black window), and the finished frame lands as ONE atomic
 * whole-panel flush, committing the body on show (commit-on-show: a
 * failed switch -- no partition, no PSRAM, no clock -- keeps the old
 * body and the old frame). One cycle at a time; a commit while one
 * runs is ignored (the store keeps the value; the done leg re-arms
 * from it). No-op before moon_ui_start (the boot seeds the body from
 * the settings store directly) and with UI_MARS_ENABLE=n (a Moon-only
 * build keeps the Moon).
 */
void moon_ui_set_body(body_id_t body);

/** Start the moon: the core-1 boot producer (the newest stored TF hour,
 *  then the live now-frame) or, in demo mode / on a task-create
 *  failure, a synchronous bake of the current phase (static boot). */
void moon_ui_start(void);

/**
 * True while the boot producer owns the frame buffers and the
 * idle->sleep ladder: the producer running, a frame owed its atomic
 * show, or the end leg waiting for the tick. Callers that would re-arm
 * idle monitoring (actions.c wake/sync paths) must skip while this is
 * true -- the tick's end leg re-arms when the presentation ends.
 */
bool moon_ui_replaying(void);

/**
 * Compute-progress seam (user decision 2026-11-24,
 * docs/implementation/compute-progress): while the current-phase bake
 * is in flight (the hourly cold-bake leg, the boot producer's now-frame
 * leg) the home/wifi screens' seconds arc doubles as a progress
 * bar. The moon layer implements these over the producer's
 * rows-completed watermark; the knob's moon_ui implementation reads its
 * own row fence. Screens read them every tick (plain volatile flag
 * reads, never a lock): ACTIVE while a bake is in flight, PROGRESS
 * 0..100 (the watermark's rows / total rows). The arc snaps back to the
 * real seconds on the next tick after the finished frame lands.
 */
bool moon_ui_compute_active(void);
int32_t moon_ui_compute_progress(void);

/**
 * Cheap day-change probe (call at most once per minute, e.g. from the clock
 * display update): re-bakes when the calendar day rolls over.
 */
void moon_ui_day_tick(void);

/**
 * Pause/resume the moon tick (sleep screens show a static moon). A pause
 * interrupts the orbit; the frame
 * on screen simply stays under the sleep screens (the dusk pole spin
 * that used to run here was removed 2026-11-13). A wake resumes the
 * tick and, if a bake was still mid-flight when the sleep entry joined
 * it (s_frame_stale), defers a current-phase re-bake to core 1 -- the
 * tick's rebake leg displays the fresh frame atomically.
 */
void moon_ui_pause(bool pause);

/**
 * The tilt monitor's settled state: true while the measured departure of
 * the current pose from the settled-pose reference is below the activity
 * bar (the device is at rest / slowly drifting), false while it is
 * deliberately in motion. The clock-roll correction (actions.c) uses it
 * as its "at rest" gate (the settled reference tracks only while settled,
 * so at-rest drift cannot walk the text).
 */
bool moon_ui_tilt_settled(void);

/**
 * Display the new screen's contents (moon image included) as ONE
 * atomic whole-panel flush after a plain lv_scr_load. Must run in the
 * LVGL task context. No-op while a pipeline owns the buffer (a bake
 * completion then displays the screen atomically itself).
 * When a screen-switch fade-out dimmed the panel (s_fade_pending,
 * loadScreen), the new screen's atomic flush runs while the panel is
 * still black and the hardware brightness then ramps back
 * (UI_SCREEN_SWITCH_FADE).
 */
void moon_ui_screen_switched(void);

/**
 * Dim the panel's OWN hardware brightness to black ahead of a screen
 * switch (LVGL task; loadScreen calls it before lv_scr_load on EVERY
 * switch except the both-moon one). Writes no pixels; the static panel
 * simply dims. No-op when the fade is off, the
 * moon UI is not ready, or a bake pipeline owns the buffers.
 */
void moon_ui_fade_out(void);

/** Does the screen with this id carry a moon image (loadScreen's
 * fade decision: every switch fades, the both-moon switch stays
 * atomic). */
bool moon_ui_screen_is_moon(enum ScreensEnum id);

/**
 * Set the panel's own hardware brightness (0..100 %), serialized with
 * LVGL's flushes (the one QSPI bus the panel
 * io owns). The wake / deep-sleep / boot backlight paths use it IN PLACE
 * OF bsp_display_brightness_set()/bsp_display_backlight_on/off() so a 0x51
 * write is never queued behind a strip DMA that could stall the bus.
 * Safe from any task; direct BSP call while the moon UI is not ready.
 */
esp_err_t moon_ui_panel_brightness_set(int pct);

/**
 * Ramp the panel's hardware brightness from its current level to `to_pct`
 * (0..100 %), paced like the screen-switch fade (UI_SCREEN_SWITCH_FADE ms).
 * LVGL task (the light-sleep entry / wake / alarm call sites); non-LVGL /
 * not-ready callers get the instant set. Holds off the other 0x51 writers
 * for the ramp's duration (the 0x51 steps must be the only panel-io traffic
 * in flight) but owes NO fade-in afterwards (s_fade_pending is untouched).
 * No-op when the panel is already at the target. The light-sleep dim uses
 * it (down to CONFIG_UI_LIGHT_SLEEP_DIM_PCT, back to 100 on wake / an
 * alarm ring); the screen-switch fade keeps moon_ui_fade_out.
 */
void moon_ui_panel_dim_ramp(int to_pct);

/**
 * Freeze the panel's io traffic while the wake path's on-demand WiFi sync
 * storm runs. esp_wifi_init loads the full Wi-Fi firmware into RAM and
 * calibrates the RF; the storm takes in-flight QSPI DMA completions
 * (bench-verified on the S3 AMOLED: a wake sync with live tick flushes
 * stalls the GPSPI bus lock ~6 s into the wake -- lost
 * completion, panel-io watchdog restart). While held, EVERY panel write
 * is DROPPED, not blocked (LVGL flush strips, 0x51
 * brightness writes; fade/dim ramps are skipped whole): writers never
 * park and LVGL keeps drawing into its buffers.
 * The LVGL flushes complete their hand through the hold's stub flush_cb
 * (swapped in/out by the UI-tick poll in moon_ui_panel_repaint_pending):
 * dropping a flush inside the panel draw_bitmap wrapper instead would
 * strand the adapter's flush wait forever.
 * action_start_wifi_sync arms it right before wifi_sync_kickoff; on the
 * LVGL task the arm additionally QUIESCES -- it installs the flush guard
 * immediately (a tick early, so the sync screen's own switch flush rides
 * the bus before the storm, never into it) and drains one in-flight DMA
 * under the panel mutex (an already-queued flush strip is the storm's
 * victim; the hold flags cannot drop it).
 * wifi_sync_task_fn first takes the radio fully DOWN (wifi_manager_deinit
 * -- an ASSOCIATED station's ~300 ms DTIM beacon wake steals completions
 * just like the init storm; the airplane screen means modem-down), then
 * releases it on BOTH outcomes (and the kickoff's task-create-failure
 * branch) -- but the release only STAMPS a 4 s radio-tail drain (the
 * driver teardown churn that deinit kicks off), which the UI-tick poll
 * then unfreezes at; a 15 s deadline self-heals a missed release. On
 * release a whole-screen repaint is queued -- the screen self-heals.
 * No-op seam on the knob (LEDC backlight, no
 * shared bus lock to wedge).
 */
void moon_ui_panel_traffic_hold(bool hold);

/** Hold variant with an explicit self-heal cap and release tail (ms).
 *  The wake-sync path uses the defaults above. The WiFi-scan session
 *  (screens.c, task #30) arms with a cap covering the 0-AP four-retry
 *  scan and releases with a teardown tail from the GENERIC ui tick's
 *  poll (screens_wifi_scan_hold_poll, actions.c) once the scan task is
 *  done -- the hold follows the radio session, not the screen that
 *  started it, so leaving mid-scan cannot cut the guard; the tail covers
 *  the esp_wifi_stop/deinit churn the same way the sync path's does.
 *  Refcounted: nested arms (list re-entry while an older hold is live)
 *  extend the cap; one release per arm, the cap self-heals a leak. */
void moon_ui_panel_traffic_hold_ext(bool hold, int cap_ms, int tail_ms);

/** Consume the queued whole-screen repaint after a traffic-hold release
 * (LVGL task; clears the flag, true once). Call from the UI tick: on
 * true, lv_obj_invalidate(lv_screen_active()) and let the tick repaint. */
bool moon_ui_panel_repaint_pending(void);

/**
 * Hang-diagnostic context dump: print the volatile pipeline flags around
 * the fade / flush path (TEST_HANG_WATCH aid; safe from any task).
 * Cross-reference with the task-state dump to identify which lock a stuck
 * task is parked on.
 */
void moon_ui_dump_hang_context(void);

#ifdef __cplusplus
}
#endif

#endif /* MOON_UI_H */
