#pragma once

/**
 * @file settings_store.h
 * @brief Runtime settings persistence (/spiffs/settings.txt)
 *
 * The Kconfig values are the defaults; the settings screens (light-sleep,
 * deep-sleep) can change them at runtime and persist them across boots.
 * The file is RUNTIME-OWNED: it must not exist in spiffs/ (it would be
 * baked into storage.bin and clobbered on every full flash; a flash
 * resets the settings to the Kconfig defaults, which is the accepted
 * flow).
 *
 * File format: one "key = value" per line, '#' comments, blank lines and
 * unknown keys ignored (the same tolerance as the alarm.txt parsing).
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/**
 * @brief Load the settings from /spiffs/settings.txt
 *
 * Missing file / parse failure: the Kconfig-seeded defaults are kept and
 * ESP_ERR_NOT_FOUND / ESP_ERR_INVALID_DATA is returned. Call once at
 * boot, after the SPIFFS mount (wifi_manager_init) and before the
 * runtime consumers (clock_idle_set_timeout_ms, the countdown sites).
 */
esp_err_t settings_store_load(void);

/**
 * @brief Persist the current settings to /spiffs/settings.txt
 */
esp_err_t settings_store_save(void);

/** Idle timeout (main operation -> light sleep), seconds. Kconfig
 * CLOCK_IDLE_TIMEOUT_SEC, range 60-1800. */
uint32_t settings_idle_timeout_sec(void);

/** Set the idle timeout (seconds, 60-1800). */
void settings_set_idle_timeout_sec(uint32_t sec);

/** Deep-sleep countdown (light sleep -> deep sleep), seconds. Kconfig
 * UI_DEEP_SLEEP_COUNTDOWN_SEC, range 60-1800. */
uint32_t settings_deep_sleep_countdown_sec(void);

/** Set the deep-sleep countdown (seconds, 60-1800). */
void settings_set_deep_sleep_countdown_sec(uint32_t sec);

/** Per-timer kill switches (the sleep screens' power-off toggle): when
 * false, the transition never fires (the idle timeout is never reached;
 * the deep-sleep countdown is never armed -- the clocks stay in light
 * sleep, the knob never deep-sleeps) and the screen's minutes roller is
 * locked (the value cannot be altered until re-enabled). Pure user
 * settings (Kconfig stays out): default enabled = the historical
 * behaviour, so a settings.txt written before the flags existed simply
 * lacks the lines and keeps both timers running. */
bool settings_idle_timeout_enable(void);

/** Set the idle-timeout kill switch (true = the timer runs). */
void settings_set_idle_timeout_enable(bool on);

/** The deep-sleep-countdown kill switch (see settings_idle_timeout_enable). */
bool settings_deep_sleep_countdown_enable(void);

/** Set the deep-sleep-countdown kill switch (true = the timer is armed). */
void settings_set_deep_sleep_countdown_enable(bool on);

/** Timezone selection: the IANA zone name of the clock_tz table
 * (clock_tz.h), persisted as "timezone = Europe/Berlin". The name is the
 * stable key (a zone list edit never shifts the stored choice). Legacy
 * migration on load: a settings.txt that still carries the numeric
 * "timezone_idx" line from before the 2026-11-17 rework maps the old
 * Europe/Berlin entry (idx 53) to the name; the retired generic UTC
 * offsets (old 0..52) fall back to the Kconfig default zone. */
const char *settings_timezone(void);

/** Set the timezone to an IANA zone name (clock_tz table). */
void settings_set_timezone(const char *name);

/** Alarm sound selection, the index into the alarm_audio sound table
 * (components/ui/alarm_audio.h's ALARM_SOUND_COUNT: 0..4 = two-tone,
 * beep, bell, arpeggio, church bell; default 0). Validated to 0..4 on
 * set. */
int settings_alarm_sound_id(void);

/** Set the alarm sound (0..4, validated). */
void settings_set_alarm_sound_id(int id);

/** The alarm auto-dismiss duration in seconds (10..1800, default 1800 =
 * the UI_ALARM_RING_MAX_MIN cap's own duration): the fired alarm screen
 * hands over to the home screen once this long has elapsed without a
 * press, the ring stopping with it (the device's ui_tick cap branch and
 * the live app's tick both read it; the Kconfig cap bounds it from
 * above). The settings-alarm-auto entry's roller writes it. */
int settings_alarm_auto_dismiss_sec(void);

/** Set the alarm auto-dismiss duration (10..1800 s, validated). */
void settings_set_alarm_auto_dismiss_sec(int sec);

/** The church bell's arm flag (0/1). While set, a star-slash-N interval
 * rule fires as the CHURCH BELL -- N passes of the
 * church-bell loop per fire, the strike count from the fire time, and
 * the auto-dismiss riding the strike count -- instead of the pomodoro
 * timer's loop-until-dismiss. The other setters (pomodoro, fixed alarm,
 * deactivate-all) clear it; the church-bell screen's release sets it. */
int settings_church_bell(void);
void settings_set_church_bell(int on);

/** The church bell's period in minutes: one of the divisors of 60
 * (1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30, 60) so every fire lands on a
 * whole strike count; default 60 (the hourly bell). Validated on set. */
int settings_church_bell_min(void);
void settings_set_church_bell_min(int min);

/** Display base-orientation trim in degrees, 0..359, clockwise, default 0
 * (the settings hub's rotate entry). ADDED on top of the board's Kconfig
 * UI_ORI_BASE_V10 mount offset: the 90-degree-step orientation pipeline
 * treats the pose held at the 2 s press (or the settled boot pose) as
 * home and displays it rotated by base+trim -- for a clock hung on a
 * wall whose "up" is neither 0 nor 90 degrees. */
int settings_display_rotation_deg(void);

/** Set the display rotation trim (normalised into 0..359; negative wraps). */
void settings_set_display_rotation_deg(int deg);

/** The displayed body: "moon" or "mars" (the multi-body selector,
 * persisted as ``body = moon|mars``). Default "moon" -- a settings.txt
 * written before the key existed (or carrying an unknown value) keeps
 * the Moon. The store keeps the NAME (the clock component does not
 * depend on the moon component's body_id_t); the UI maps it. */
const char *settings_body(void);

/** Set the displayed body ("moon" or "mars"; any other value is
 * ignored). */
void settings_set_body(const char *body);

#ifdef __cplusplus
}
#endif
