/**
 * @file power.h
 * @brief Power posture: the idle ladder active -> backlight dim ->
 *        deep sleep, woken by the board's injected wake pads (the knob
 *        arms EXT0 on the dial detent + EXT1 on the touch INT).
 *
 * The ladder is device-neutral: the board-specific sinks (backlight
 * setter, wake pads, touch-INT clear) are injected from the entry
 * point through the power_set_* calls below — the same pattern as the
 * LVGL lock pair and the dim observer. The knob's entry point is
 * main/main_knob.c (dial detent on encoder-A GPIO 8, active-LOW, tap
 * on the CST816S INT GPIO 9); another board injects its own pads and
 * sinks (the Moon v1 track's PCF85063A ALM0 + charge-IRQ).
 *
 * The supervisor owns the only esp_deep_sleep_start() in the firmware.
 * "Activity" = a touch contact or a dial detent (pushed), plus the
 * presentation hold: while the cold-boot bake presents the display
 * must not nap (the clock's idle-hold-during-presentation posture;
 * the boot sweep that once set it retired 2026-11-14).
 *
 * EXT0 caveat (the knob, documented, bench-verified): the EC1 detents
 * pulse ONE channel each, alternating A/B -- a detent that happens to
 * pulse only B (GPIO 7, not the wake pad) is MISSED; the next detent
 * in either direction pulses A and wakes. One missed first detent,
 * never a dead device. The power button is a hardware rail switch
 * (back of the board), not a firmware input.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h" /* must precede semphr.h (IDF rule) */
#include "freertos/semphr.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Start the idle-ladder supervisor (call once from app_main,
 *         after the backlight and the dial exist; the board sinks
 *         injected below must be set before this). */
void power_init(void);

/** @brief Mark "the user just did something": resets the idle timer and
 *         un-dims. Cheap -- callable from the touch read callback. */
void power_notify_activity(void);

/** @brief Presentation hold (the boot bake, the demo tour): while held,
 *         the ladder freezes (and the panel stays un-dimmed); on
 *         release the idle clock restarts from now. */
void power_set_hold(bool hold);

/** @brief Ladder dim/undim observer (legacy own-screen path): called
 *         with true when the ladder dims the backlight to
 *         POWER_DIM_DUTY and with false when activity brings it back up
 *         (supervisor task context). main_knob.c registers
 *         knob_render_set_home_dim so the legacy home clock dims its
 *         opacity alongside the backlight. The shared-UI path does not
 *         use it — the family sleep screens carry the dimmed look.
 *         NULL (default) = backlight dim only. */
typedef void (*power_dim_cb_t)(bool dimmed);
void power_set_dim_cb(power_dim_cb_t cb);

/** @brief Inject the board's backlight setter (duty 0..255) for the
 *         legacy own-screen path: the shared-UI rungs ride the seam's
 *         moon_ui_panel_* brightness sets instead, so this is only
 *         consulted there. NULL (default) = no direct backlight writes. */
typedef void (*power_backlight_fn)(int duty);
void power_set_backlight(power_backlight_fn fn);

/** @brief Inject the deep-sleep wake pads: the EXT0 pad (primary wake,
 *         active-LOW) and the EXT1 bitmask (secondary wake, 0 = none).
 *         Board GPIOs, so the ladder does not know them; the runtime
 *         accept from esp_sleep_enable_{ext0,ext1}_wakeup is still the
 *         bench verdict (a rejected pad logs and degrades to the
 *         remaining pads, never strands the display). Call before
 *         power_init. */
void power_set_wake_pads(int ext0_gpio, uint64_t ext1_mask);

/** @brief Inject the touch-INT clear: one touch-controller read that
 *         drops a pending INT pulse before the EXT1 arm (a stale low
 *         would re-wake the boot instantly -- the boot-loop guard).
 *         NULL (default) = no clear. */
typedef void (*power_touch_clear_fn)(void);
void power_set_touch_clear(power_touch_clear_fn fn);

/** @brief Hand the ladder the UI's LVGL lock/unlock pair (shared-UI
 *         path): the light/deep-sleep rungs load the family sleep
 *         screens from the supervisor task and take it around the
 *         screen load so the screen_switched atomic flush + the object
 *         writes are one critical section. It MUST be the reentrant
 *         wrapper pair (knob_ui_lvgl_lock / knob_ui_lvgl_unlock), NOT a
 *         raw mutex take: a FreeRTOS mutex is not recursively takable,
 *         so a raw take here + the same task's re-take through the
 *         seam inside loadScreen (moon_ui_screen_switched) parks the
 *         supervisor on its own lock forever — the board then freezes
 *         on the home frame with the LVGL task parked on the mutex, no
 *         panic (bench 2026-11-28). The functions are passed in
 *         instead of requiring knob_ui because knob_ui already
 *         REQUIRES power (the component cycle); main wires the
 *         wrapper pair before the ladder runs. Legacy own-screen path
 *         (KNOB_UI_ENABLE=n): not needed (NULL pair = no-op). */
typedef void (*power_lvgl_lock_fn)(void);
void power_set_lvgl_lock(power_lvgl_lock_fn lock, power_lvgl_lock_fn unlock);

/** @brief Epoch arithmetic for the fixed-time alarm rule (the TIMER
 *         deep-sleep arm and the wake arbitration share this one truth).
 *         Fills prev (last rule occurrence at or before now_epoch) and/or
 *         next (first occurrence after it) with LOCAL-time-correct
 *         epochs (mktime, tm_isdst=-1 — the scheduler's own mirror).
 *         @return false when no fixed rule is loaded (interval/pomodoro
 *         only) or the weekday mask is empty; outputs stay 0. */
bool power_rule_epochs_around(int64_t now_epoch, int64_t *prev, int64_t *next);

#ifdef __cplusplus
}
#endif
