#include "clock_idle.h"
#include "clock_cb.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "sdkconfig.h"
#include "settings_store.h"

static const char *TAG = "clock_idle";

// Idle state
static uint64_t s_last_activity_time_ms = 0;
static uint64_t s_idle_entered_ms = 0; /* when the current idle episode started (0 = not idle) */
static bool s_is_in_idle_mode = false;
static bool s_idle_monitoring_enabled = true;
/* An intentional park (the alarm ring parks the ladder for the ring's
 * duration): a transient holder's clock_idle_set_enabled(true) -- the
 * moon bake hold re-arms on its end leg, which landed 15 ms after the
 * fire's own park on the bench -- must NOT lift it. Only clock_idle_park
 * (false) unparks. */
static bool s_idle_parked = false;

// Configuration from Kconfig (the default; the runtime settings store
// can override it via clock_idle_set_timeout_ms before/at boot and from
// the light-sleep settings screen).
#ifndef CONFIG_CLOCK_IDLE_TIMEOUT_SEC
#define CONFIG_CLOCK_IDLE_TIMEOUT_SEC 10
#endif
static uint64_t s_idle_timeout_ms = (uint64_t)CONFIG_CLOCK_IDLE_TIMEOUT_SEC * 1000ULL;

void clock_idle_set_timeout_ms(uint64_t timeout_ms) {
    if (timeout_ms < 60ULL * 1000ULL)
        timeout_ms = 60ULL * 1000ULL; /* match the Kconfig/settings range 60..1800 s */
    if (timeout_ms > 1800ULL * 1000ULL)
        timeout_ms = 1800ULL * 1000ULL;
    s_idle_timeout_ms = timeout_ms;
    ESP_LOGI(TAG, "Idle timeout set to %llu ms", (unsigned long long)timeout_ms);
}

void clock_idle_mark_awake(void) {
    s_is_in_idle_mode = false;
    s_idle_entered_ms = 0;
    s_last_activity_time_ms = esp_timer_get_time() / 1000;
    ESP_LOGI(TAG, "Idle flag cleared (active-state entry, no wake callback)");
}

void clock_idle_park(bool park) {
    s_idle_parked = park;
    /* "%s" + argument, not a ternary as the format: the app's ESP_LOGI
     * stub concatenates the format string. */
    ESP_LOGI(TAG, "%s", park ? "Idle monitoring parked (active state)" : "Idle monitoring unparked");
}

/**
 * @brief Input device read callback to detect user activity
 */
static void indev_read_cb(lv_event_t *e) {
    lv_indev_t *indev = lv_event_get_target(e);

    // Check if input device is currently pressed/active
    if (lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED) {
        ESP_LOGI(TAG, "User activity detected (touch)");

        // Update last activity time
        s_last_activity_time_ms = esp_timer_get_time() / 1000;

        // Only trigger wake callback if we were in idle mode
        // (This prevents triggering on every touch when already on main screen)
        if (s_is_in_idle_mode) {
            uint64_t in_idle_ms = esp_timer_get_time() / 1000 - s_idle_entered_ms;
            ESP_LOGI(TAG, "Waking from idle mode after %llu ms in sleep", (unsigned long long)in_idle_ms);
            s_is_in_idle_mode = false;
            s_idle_entered_ms = 0;
            clock_trigger_idle_wake();
        } else {
            ESP_LOGD(TAG, "touch while active (no wake)");
        }
    }
}

esp_err_t clock_idle_init(void) {
    ESP_LOGI(TAG, "Initializing idle timer (timeout: %llu ms)", (unsigned long long)s_idle_timeout_ms);

    // Initialize last activity time to now
    s_last_activity_time_ms = esp_timer_get_time() / 1000;
    s_is_in_idle_mode = false;

    // Register callback on input device to detect touch activity
    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (indev) {
        lv_indev_add_event_cb(indev, indev_read_cb, LV_EVENT_PRESSED, NULL);
        lv_indev_add_event_cb(indev, indev_read_cb, LV_EVENT_PRESSING, NULL);
        ESP_LOGI(TAG, "Input device event callbacks registered");
    } else {
        ESP_LOGE(TAG, "Failed to get input device");
        return ESP_FAIL;
    }

    return ESP_OK;
}

void clock_idle_reset_timer(void) {
    s_last_activity_time_ms = esp_timer_get_time() / 1000;
    ESP_LOGD(TAG, "Idle timer reset");
}

/* Tilt (IMU) is the moon's input, so sustained device motion counts as
 * user activity: it holds the idle timer while the user is manipulating
 * the ball, and it is the wake path from sleep for a device operated by
 * tilt rather than touch (touch was the only wake input before; the RTC
 * alarm was the only thing that could recover a tilt-only device from
 * sleep). Called at most once per second by the moon UI's tilt monitor. */
void clock_idle_notify_tilt_activity(void) {
    s_last_activity_time_ms = esp_timer_get_time() / 1000;
    if (s_is_in_idle_mode) {
        uint64_t in_idle_ms = s_last_activity_time_ms - s_idle_entered_ms;
        ESP_LOGI(TAG, "Waking from idle mode via tilt after %llu ms in sleep", (unsigned long long)in_idle_ms);
        s_is_in_idle_mode = false;
        s_idle_entered_ms = 0;
        clock_trigger_idle_wake();
    } else {
        ESP_LOGD(TAG, "tilt activity while active (no wake)");
    }
}

void clock_idle_check_cb(lv_timer_t *timer) {
    // Don't check if idle monitoring is disabled (e.g., on alarm screen)
    // or intentionally parked (an active state owns the panel)
    if (!s_idle_monitoring_enabled || s_idle_parked) {
        return;
    }

    // The idle rung is switched off in the light-sleep settings screen
    // (the power-off toggle): the store flag is read LIVE each check, so
    // the transition stops firing on the very next tick (and a re-enable
    // resumes it with no re-arm -- the touch that flipped the toggle
    // already reset s_last_activity_time_ms).
    if (!settings_idle_timeout_enable()) {
        return;
    }

    // Don't check if already in idle mode
    if (s_is_in_idle_mode) {
        return;
    }

    uint64_t current_time_ms = esp_timer_get_time() / 1000;
    uint64_t idle_duration_ms = current_time_ms - s_last_activity_time_ms;

    // Check if idle timeout has been reached
    if (idle_duration_ms >= s_idle_timeout_ms) {
        ESP_LOGI(TAG, "Idle timeout reached after %llu ms", (unsigned long long)idle_duration_ms);

        s_is_in_idle_mode = true;
        s_idle_entered_ms = current_time_ms;

        // Trigger idle timeout callback
        clock_trigger_idle_timeout();
    }
}

bool clock_is_idle(void) { return s_is_in_idle_mode; }

uint64_t clock_idle_last_activity_ms(void) { return (uint64_t)(esp_timer_get_time() / 1000) - s_last_activity_time_ms; }

void clock_idle_set_enabled(bool enabled) {
    s_idle_monitoring_enabled = enabled;
    if (enabled) {
        ESP_LOGI(TAG, "Idle monitoring enabled");
        // Reset timer when re-enabling
        s_last_activity_time_ms = esp_timer_get_time() / 1000;
    } else {
        ESP_LOGI(TAG, "Idle monitoring disabled");
    }
}
