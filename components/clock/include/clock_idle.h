#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

/**
 * @brief Callback function type for idle timeout
 *
 * Called when the idle timeout period expires without user interaction
 */
typedef void (*clock_idle_timeout_cb_t)(void);

/**
 * @brief Initialize the idle timer system
 *
 * This sets up activity monitoring and idle timeout checking.
 *
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_idle_init(void);

/**
 * @brief Reset the idle timer (called on user activity)
 *
 * This is automatically called by the display event handler,
 * but can be called manually if needed.
 */
void clock_idle_reset_timer(void);

/**
 * @brief Notify the idle system of tilt (IMU) activity
 *
 * The moon is operated by device tilt, not touch, so sustained motion
 * must hold the idle timer and wake from sleep. Safe to call from the
 * LVGL task context at most a few times per second; only a genuine
 * transition logs at INFO level.
 */
void clock_idle_notify_tilt_activity(void);

/**
 * @brief LVGL timer callback for idle checking
 *
 * This should be called periodically to check if idle timeout has expired.
 *
 * @param timer LVGL timer handle (unused)
 */
void clock_idle_check_cb(lv_timer_t *timer);

/**
 * @brief Check if currently in idle state
 *
 * @return true if in idle state (deep sleep screen showing)
 */
bool clock_is_idle(void);

/**
 * @brief Milliseconds since the last user activity (touch or tilt)
 *
 * Returns the elapsed wall time (ms) since the idle system last saw
 * user activity -- a touch (indev event) or a sustained tilt
 * (clock_idle_notify_tilt_activity). The moon spin uses this to decide
 * between its active (ball-in-hand) rate and its phase-true coast:
 * "used within the last N seconds" = active.
 *
 * @return ms since last activity; a large value if no activity yet.
 */
uint64_t clock_idle_last_activity_ms(void);

/**
 * @brief Enable or disable idle monitoring
 *
 * When disabled, idle timeout will not trigger. Useful for screens
 * that should remain active indefinitely (e.g., alarm screen).
 *
 * @param enabled true to enable idle monitoring, false to disable
 */
void clock_idle_set_enabled(bool enabled);

/**
 * @brief Set the idle timeout at runtime (the runtime settings store
 * overrides the Kconfig default, and the light-sleep settings screen
 * changes it live).
 *
 * Clamped to the Kconfig range (10-300 s).
 *
 * @param timeout_ms new timeout in milliseconds
 */
void clock_idle_set_timeout_ms(uint64_t timeout_ms);

/**
 * @brief Clear the idle episode WITHOUT firing the wake callback
 *
 * For an entry into an active state that is not a touch/tilt wake -- the
 * alarm fire is one: the panel lights and the alarm screen shows, so the
 * device is awake whether or not a finger said so. The episode flag only
 * ever cleared in the wake callbacks, so an alarm firing from light/deep
 * sleep stayed flagged idle for the whole ring and every idle-gated leg
 * of it (the auto-dismiss's screen hand-over, the awake touch-dismiss)
 * stayed switched off until a touch woke it. Clears the flag and the
 * episode stamp and re-stamps the activity; the caller owns the screen.
 */
void clock_idle_mark_awake(void);

/**
 * @brief Park or unpark the idle check (an intentional park)
 *
 * The alarm ring parks the ladder for the ring's duration: the alarm
 * screen is an active state and no sleep transition may land mid-ring.
 * Unlike clock_idle_set_enabled(false), a park survives a transient
 * holder's re-enable -- the moon bake hold re-arms monitoring on its end
 * leg, which on the bench landed 15 ms after the fire's own park. Only
 * clock_idle_park(false) lifts it; the dismiss paths call it alongside
 * the re-arm.
 *
 * @param park true to park the check, false to unpark
 */
void clock_idle_park(bool park);

#ifdef __cplusplus
}
#endif
