/**
 * @file moon_yield.h
 * @brief Wall-clock yield budget for the core-1 bake loops (device only).
 *
 * A long bake on core 1 must leave the CPU now and then: the IDLE1 task
 * feeds the task watchdog (the knob watches IDLE1 with a panic) and frees
 * deleted task memory. A yield is vTaskDelay(1), a FULL tick -- up to
 * 10 ms at the S3/knob's 100 Hz tick -- so yielding per strip cost the
 * S3's 40-strip bake up to 0.4 s. The budget yields only after
 * MOON_YIELD_BUDGET_US of compute: the 5 s watchdog window keeps a wide
 * margin, and the bake pays a few ticks instead of dozens.
 *
 * Not part of the portable core: the host simulator never includes it.
 */
#pragma once

#include <stdint.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/** Compute time between two yields of a bake loop (200 ms). */
#define MOON_YIELD_BUDGET_US (200 * 1000)

/**
 * @brief Yield one tick once the loop has computed for the budget.
 *
 * @param last_us The loop's last-yield timestamp (esp_timer_get_time()).
 *                Seed it with the loop's start time; the call updates it.
 */
static inline void moon_yield_budget(int64_t *last_us) {
    const int64_t now = esp_timer_get_time();
    if (now - *last_us >= MOON_YIELD_BUDGET_US) {
        vTaskDelay(1);
        *last_us = esp_timer_get_time();
    }
}
