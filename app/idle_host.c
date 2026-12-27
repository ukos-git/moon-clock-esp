/* idle_host.c -- the host-shaped legs of the device's idle ladder.
 *
 * The device runs its ladder in actions.c: the idle timeout enters the
 * light-sleep screen (the dimmed clock), an RTC countdown then arms the
 * deep-sleep rung (the clock-hidden screen, the panel off), and touch or
 * tilt wakes to the home screen. The device's watcher
 * (components/clock/clock_idle.c) compiles VERBATIM into the app -- it is
 * portable (esp_timer_get_time from app/esp_timer.h, the LVGL indev, the
 * settings store) -- and its indev activity callbacks fire from the host
 * indev read; this file is the host shape of the legs around it:
 *
 *   - idle timeout  -> the light-sleep entry (the dimmed clock, the same
 *                      alpha the snapshot path mirrors);
 *   - the countdown -> the device's RTC alarm, here a software deadline
 *                      armed at the light-sleep entry and checked once a
 *                      second (live_idle_tick);
 *   - expiry        -> deep sleep: the clock-hidden screen plus
 *                      `xset dpms force off`, the closest honest analogue
 *                      of the device's panel-off (the glass truly goes
 *                      dark; X wakes on the next touch). Wake returns to
 *                      the home screen and forces DPMS back on (a no-op
 *                      while awake).
 *
 * Tilt wake has no host analogue (no IMU on the box): touch is the only
 * wake input, as it was before the device's IMU wake landed.
 *
 * The triggers clock_idle.c calls (clock_trigger_idle_timeout /
 * clock_trigger_idle_wake, declared in clock_cb.h) are defined HERE: the
 * device defines them in clock_cb.c, which stays device-only.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "clock_cb.h"
#include "clock_idle.h"
#include "lvgl.h"
#include "screens.h"
#include "settings_store.h"
#include "ui.h"

#ifndef CONFIG_UI_CLOCK_ALPHA_PCT
#define CONFIG_UI_CLOCK_ALPHA_PCT 20
#endif

static int64_t s_deep_deadline_ms = -1; /* < 0: no countdown armed */

static uint32_t host_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void idle_spawn_xset(const char *force) {
    char cmd[64];
    snprintf(cmd, sizeof cmd, "xset dpms force %s >/dev/null 2>&1", force);
    system(cmd); /* fire-and-forget: system() reaps the child; no display -> no-op */
}

/* The light-sleep entry (actions.c's shape: the dimmed clock, and the
   countdown armed only when the store arms it). */
static void idle_enter_light_sleep(void) {
    loadScreen(SCREEN_ID_LIGHT_SLEEP);
    lv_obj_set_style_opa(objects.light_sleep_clock, LV_OPA_MAX * CONFIG_UI_CLOCK_ALPHA_PCT / 100, 0);
    if (settings_deep_sleep_countdown_enable()) {
        const uint32_t sec = settings_deep_sleep_countdown_sec();
        s_deep_deadline_ms = (int64_t)host_mono_ms() + (int64_t)sec * 1000;
        printf("[idle] light sleep; deep-sleep countdown %u s armed\n", sec);
    } else {
        s_deep_deadline_ms = -1;
        printf("[idle] light sleep (countdown disabled: staying dimmed)\n");
    }
}

/* The deep-sleep entry (countdown expiry): the clock-hidden screen and a
   dark panel. */
static void idle_enter_deep_sleep(void) {
    loadScreen(SCREEN_ID_DEEP_SLEEP);
    lv_obj_set_hidden(objects.deep_sleep_clock, true);
    s_deep_deadline_ms = -1;
    idle_spawn_xset("off");
    printf("[idle] deep sleep: the panel is dark (dpms force off)\n");
}

void clock_trigger_idle_timeout(void) { idle_enter_light_sleep(); }

void clock_trigger_idle_wake(void) {
    s_deep_deadline_ms = -1; /* a spent countdown never fires after a wake */
    idle_spawn_xset("on");
    loadScreen(SCREEN_ID_MODEM_SLEEP);
    ui_tick();
    printf("[idle] wake -> the home screen\n");
}

void live_idle_boot(void) {
    /* Seed the timeout from the store (the device seeds from the store at
       boot too) and register the indev activity callbacks; the once-a-
       second check runs from live_idle_tick. */
    clock_idle_set_timeout_ms((uint64_t)settings_idle_timeout_sec() * 1000ULL);
    clock_idle_init();
}

void live_idle_tick(void) {
    /* The device's watcher check -- its lv_timer on the device, the
       once-a-second host hook here: the idle timeout fires
       clock_trigger_idle_timeout from inside. */
    clock_idle_check_cb(NULL);
    if (s_deep_deadline_ms >= 0 && (int64_t)host_mono_ms() >= s_deep_deadline_ms)
        idle_enter_deep_sleep();
}

bool live_idle_countdown_armed(void) { return s_deep_deadline_ms >= 0; }
