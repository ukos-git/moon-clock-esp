#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "clock_types.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#define MAX_ALARM_RULES 10

/* The rule-kind bits shared by clock_alarm_rule_types() (which kinds are
 * loaded) and clock_alarm_next_rule_kind() (which kind produced the
 * cached next alarm -- at a fire, before the reschedule, that is the kind
 * that just fired). */
#define ALARM_RULE_KIND_INTERVAL 0x01 /* star-slash-N minutes (the pomodoro) */
#define ALARM_RULE_KIND_FIXED 0x02    /* HH:MM on the selected days */
#define ALARM_RULE_KIND_HOURLY 0x04   /* :MM of every hour (the church bell, "0 * * * *") */

/**
 * @brief Alarm rule structure (cron-like)
 */
typedef struct {
    int minute;          // 0-59, or -1 for wildcard
    int hour;            // 0-23, or -1 for wildcard
    int minute_interval; // For */N syntax: trigger every N minutes (0 = disabled)
    int hour_interval;   // For */N syntax: trigger every N hours (0 = disabled)
    uint8_t day_mask;    // Bit mask for days: bit 0 = Sunday, bit 1 = Monday, etc.
    bool all_days;       // True if alarm should trigger every day
} alarm_rule_t;

/**
 * @brief Initialize alarm scheduler from SPIFFS
 *
 * Reads alarm.txt from SPIFFS and loads alarm rules.
 *
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_scheduler_init(void);

/**
 * @brief Calculate and set the next alarm based on loaded rules
 *
 * Finds the next alarm time from current time based on all loaded rules,
 * and programs it into the RTC.
 *
 * @param current_time Current time to calculate next alarm from
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_schedule_next(const clock_time_t *current_time);

/**
 * @brief Get the number of loaded alarm rules
 *
 * @return int Number of alarm rules
 */
int clock_alarm_get_rule_count(void);

/**
 * @brief Get the next scheduled alarm time
 *
 * Returns the cached next alarm time that was scheduled.
 *
 * @param time Pointer to store the next alarm time
 * @return esp_err_t ESP_OK on success, ESP_ERR_NOT_FOUND if no alarm scheduled
 */
esp_err_t clock_alarm_get_next_scheduled(clock_time_t *time);

/**
 * @brief Write the alarm file (/spiffs/alarm.txt) with the given content
 *
 * The file is re-parsed by clock_alarm_scheduler_reload() after writing;
 * the writers below (set_pomodoro_interval / set_clock_alarm /
 * deactivate_all) do both in one call. All on the LVGL task, like the
 * RTC alarm poll -- no lock needed.
 *
 * @param content NUL-terminated cron rules (5 fields: minute hour dom month dow)
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_scheduler_write(const char *content);

/**
 * @brief Re-parse the alarm file and reschedule the next alarm
 *
 * A file with no valid rules disarms the RTC alarm (the PCF85063A's
 * ALM register persists on the RTC, so a stale armed time would
 * otherwise fire a phantom alarm).
 *
 * @return esp_err_t ESP_OK on success (incl. 0 rules -> disarmed)
 */
esp_err_t clock_alarm_scheduler_reload(void);

/**
 * @brief Bitmask of the kinds of loaded alarm rules
 *
 * Bit 0 (ALARM_RULE_KIND_INTERVAL): an interval rule (star-slash-N
 * minutes -- the pomodoro timer).
 * Bit 1 (ALARM_RULE_KIND_FIXED): a fixed-time rule (HH:MM on selected
 * days).
 * Bit 2 (ALARM_RULE_KIND_HOURLY): an hourly rule (a fixed minute with a
 * wildcard hour -- the church bell's "0 * * * *").
 *
 * @return uint8_t 0 when no rules are loaded
 */
uint8_t clock_alarm_rule_types(void);

/**
 * @brief The kind of the rule behind the cached next alarm
 *
 * The ALARM_RULE_KIND_* bit of the rule that produced the scheduled next
 * alarm. At a fire the trigger callback runs BEFORE the reschedule, so
 * the kind read there is the kind that just fired -- the fire path rings
 * the church-bell loop when it reads ALARM_RULE_KIND_HOURLY (the bell
 * option IS the sound, independent of the selected alarm sound).
 *
 * @return uint8_t the kind bit, 0 when nothing is scheduled
 */
uint8_t clock_alarm_next_rule_kind(void);

/**
 * @brief Get the interval of the loaded star-slash-N minutes rule
 *
 * @return int The interval in minutes, or -1 when no interval rule is loaded
 */
int clock_alarm_get_interval_rule(void);

/**
 * @brief Get the loaded fixed-time rule (hour, minute, day mask)
 *
 * @param hour     out 0..23
 * @param minute   out 0..59
 * @param dow_mask out day mask (0x7F for an all-days rule)
 * @return esp_err_t ESP_OK when a fixed-time rule is loaded
 */
esp_err_t clock_alarm_get_fixed_rule(int *hour, int *minute, uint8_t *dow_mask);

/**
 * @brief Set the pomodoro timer: ring every N minutes (whole-day grid)
 *
 * Writes the star-slash-N minutes cron rule to the alarm file and reloads.
 *
 * @param minutes_total 1..1440
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_set_pomodoro_interval(int minutes_total);

/**
 * @brief Set a real alarm: fixed time of day on selected weekdays
 *
 * Writes "MM HH * * <dow>" to the alarm file and reloads.
 *
 * @param hour    0..23
 * @param minute  0..59
 * @param dow_mask Bits 0..6 (Sunday..Saturday); 0x7F = every day
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_set_clock_alarm(int hour, int minute, uint8_t dow_mask);

/**
 * @brief Set the church bell: ring at every full hour
 *
 * Writes the "0 * * * *" hourly cron rule (minute 0, wildcard hour, all
 * days) to the alarm file and reloads -- like the two setters above it
 * replaces the whole file, so exactly one kind of rule ever exists. The
 * fire rings the church-bell loop (ALARM_SOUND_CHURCH_BELL), not the
 * selected alarm sound.
 *
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_set_hourly_bell(void);

/**
 * @brief Deactivate all alarms
 *
 * Writes a comment-only alarm file and disarms the RTC alarm on reload.
 *
 * @return esp_err_t ESP_OK on success
 */
esp_err_t clock_alarm_deactivate_all(void);

#ifdef __cplusplus
}
#endif
