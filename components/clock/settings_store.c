/**
 * @file settings_store.c
 * @brief Runtime settings persistence (/spiffs/settings.txt)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "settings_store.h"

static const char *TAG = "settings_store";
#ifndef SETTINGS_PATH /* the host round-trip test (verify/settings_test.c) points it at a temp file */
#define SETTINGS_PATH "/spiffs/settings.txt"
#endif

/* The two transition timeouts are user-facing in MINUTES (the settings
 * screens show a 1..30 minute picker). Stored internally in seconds:
 * 1 min .. 30 min = 60 .. 1800 s, default 1 min (60 s). */
#define SETTINGS_TIMEOUT_MIN_SEC 60
#define SETTINGS_TIMEOUT_MAX_SEC 1800

/* Kconfig-seeded defaults (#ifndef fallbacks for the Kconfig-`n`-leaves-
 * the-macro-undefined gotcha). */
#ifndef CONFIG_CLOCK_IDLE_TIMEOUT_SEC
#define CONFIG_CLOCK_IDLE_TIMEOUT_SEC 60
#endif
#ifndef CONFIG_UI_DEEP_SLEEP_COUNTDOWN_SEC
#define CONFIG_UI_DEEP_SLEEP_COUNTDOWN_SEC 60
#endif

/* Alarm sound selection: the index into the alarm_audio sound table
 * (components/ui/alarm_audio.h's ALARM_SOUND_COUNT — 0..4 incl. the
 * church bell, default 0, the two-tone). The store keeps its own copy
 * of the range so the clock component does not depend on ui (ui already
 * requires clock); keep it in step with ALARM_SOUND_COUNT. */
#define SETTINGS_ALARM_SOUND_MAX 5
#define SETTINGS_ALARM_SOUND_DEFAULT 0

/* Alarm auto-dismiss duration, seconds: the fired alarm screen hands over
 * to the home screen after this long without a press (the ring stops with
 * it). The UI_ALARM_RING_MAX_MIN Kconfig cap bounds it from above; 10..1800
 * s, default 1800 (the cap's own duration -- the pre-setting behaviour). */
#define SETTINGS_ALARM_AUTO_DISMISS_MIN 10
#define SETTINGS_ALARM_AUTO_DISMISS_MAX 1800
#define SETTINGS_ALARM_AUTO_DISMISS_DEFAULT 1800

/* The church bell's period: one of the divisors of 60 so every fire of
 * the star-slash-N grid lands on a whole strike count (NN:MM fires
 * MM/N times; NN:00 fires the 12-hour clock number). Default 60 (the
 * hourly bell). */
#define SETTINGS_CHURCH_BELL_MIN_DEFAULT 60

// True when m is one of the divisor-of-60 presets the roller offers.
static bool settings_church_bell_min_ok(int m) {
    static const int ok[] = {1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30, 60};
    for (unsigned i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        if (ok[i] == m) {
            return true;
        }
    }
    return false;
}

/* Display base-orientation trim (the hub's rotate screen): whole degrees
 * CW, stored 0..359, default 0 = exactly the board's Kconfig mount
 * offset. The store owns the range; the ui reads it at orientation init
 * and after every RELEASED drag (components/ui/actions.c). */
#define SETTINGS_DISPLAY_ROT_DEFAULT 0

static uint32_t s_idle_timeout_sec = CONFIG_CLOCK_IDLE_TIMEOUT_SEC;
static uint32_t s_deep_sleep_countdown_sec = CONFIG_UI_DEEP_SLEEP_COUNTDOWN_SEC;
/* The per-timer kill switches (the sleep screens' power-off toggle).
 * Default enabled = the historical behaviour: a settings.txt written
 * before the flags existed lacks the lines and both timers keep
 * running; nothing else reads the values but the two engine gates
 * (clock_idle_check_cb, the countdown arm site, the knob supervisor). */
static bool s_idle_timeout_enable = true;
static bool s_deep_sleep_countdown_enable = true;
/* The timezone selection: the IANA name of a clock_tz table zone (see
 * clock_tz.h), seeded with the Kconfig default. The old numeric
 * timezone_idx (generic UTC offsets + one Berlin entry) was retired
 * 2026-11-17 together with the offset options -- the moon observer view
 * needs a named zone with a reference city. */
static char s_timezone[40] = CONFIG_CLOCK_DEFAULT_TIMEZONE;
static int s_alarm_sound_id = SETTINGS_ALARM_SOUND_DEFAULT;
static int s_alarm_auto_dismiss_sec = SETTINGS_ALARM_AUTO_DISMISS_DEFAULT;
static int s_church_bell = 0;
static int s_church_bell_min = SETTINGS_CHURCH_BELL_MIN_DEFAULT;
static int s_display_rotation_deg = SETTINGS_DISPLAY_ROT_DEFAULT;
/* The displayed body (multi-body, Phase 3): "moon" or "mars". The store
 * keeps the NAME (the clock component does not depend on the moon
 * component's body_id_t); the UI maps it. A settings.txt written before
 * the key existed lacks the line and keeps the default (the Moon). */
static char s_body[8] = "moon";

/* Parse one "key = value" line into a numeric field; returns true when
 * the line is recognized (the value is validated by the caller). */
static bool parse_kv(const char *line, const char *key, long *out) {
    char k[32];
    const char *eq = strchr(line, '=');
    if (!eq || (size_t)(eq - line) >= sizeof(k))
        return false;
    memcpy(k, line, (size_t)(eq - line));
    k[eq - line] = 0;
    /* Trim trailing spaces in the key, leading spaces in the value. */
    size_t len = strlen(k);
    while (len > 0 && k[len - 1] == ' ')
        k[--len] = 0;
    if (strcmp(k, key) != 0)
        return false;
    char *end;
    long v = strtol(eq + 1, &end, 10);
    *out = v;
    return true;
}

/* Parse one "key = value" line into a string field (value trimmed of
 * surrounding spaces and trailing newline; truncated at outsz-1). */
static bool parse_kv_str(const char *line, const char *key, char *out, size_t outsz) {
    char k[32];
    const char *eq = strchr(line, '=');
    if (!eq || (size_t)(eq - line) >= sizeof(k))
        return false;
    memcpy(k, line, (size_t)(eq - line));
    k[eq - line] = 0;
    size_t len = strlen(k);
    while (len > 0 && k[len - 1] == ' ')
        k[--len] = 0;
    if (strcmp(k, key) != 0)
        return false;
    const char *v = eq + 1;
    while (*v == ' ')
        v++;
    size_t n = strcspn(v, "\r\n");
    while (n > 0 && v[n - 1] == ' ')
        n--;
    if (n == 0 || n >= outsz)
        return false;
    memcpy(out, v, n);
    out[n] = 0;
    return true;
}

/* Legacy migration for the retired numeric timezone_idx (the pre-2026-11-17
 * option list: 0..52 = generic UTC offsets, 53 = Europe/Berlin). The
 * generic offsets are gone (the moon observer view needs a city); the
 * Berlin entry maps to its name, everything else keeps the default.
 * Returns NULL = keep the current value. */
static const char *legacy_timezone_idx(long v) {
    if (v == 53)
        return "Europe/Berlin";
    return NULL;
}

esp_err_t settings_store_load(void) {
    FILE *f = fopen(SETTINGS_PATH, "r");
    if (!f) {
        ESP_LOGI(TAG,
                 "no %s (or missing SPIFFS entry); using Kconfig defaults "
                 "(idle=%u s, countdown=%u s, idle_enable=%d, countdown_enable=%d, "
                 "timezone=%s, alarm_sound_id=%d, alarm_auto_dismiss_sec=%d, church_bell=%d, church_bell_min=%d, "
                 "display_rotation_deg=%d, body=%s)",
                 SETTINGS_PATH, (unsigned)s_idle_timeout_sec, (unsigned)s_deep_sleep_countdown_sec,
                 s_idle_timeout_enable, s_deep_sleep_countdown_enable, s_timezone, s_alarm_sound_id,
                 s_alarm_auto_dismiss_sec, s_church_bell, s_church_bell_min, s_display_rotation_deg, s_body);
        return ESP_ERR_NOT_FOUND;
    }
    char line[128];
    long v;
    long legacy_tz_idx = -1; /* legacy numeric timezone_idx, if the file has one */
    bool tz_named = false;   /* the name-based timezone= line was seen */
    int lines = 0;
    while (fgets(line, sizeof(line), f)) {
        lines++;
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (parse_kv(line, "idle_timeout_sec", &v) && v >= SETTINGS_TIMEOUT_MIN_SEC && v <= SETTINGS_TIMEOUT_MAX_SEC)
            s_idle_timeout_sec = (uint32_t)v;
        else if (parse_kv(line, "deep_sleep_countdown_sec", &v) && v >= SETTINGS_TIMEOUT_MIN_SEC &&
                 v <= SETTINGS_TIMEOUT_MAX_SEC)
            s_deep_sleep_countdown_sec = (uint32_t)v;
        else if (parse_kv(line, "idle_timeout_enable", &v))
            s_idle_timeout_enable = (v != 0);
        else if (parse_kv(line, "deep_sleep_countdown_enable", &v))
            s_deep_sleep_countdown_enable = (v != 0);
        else if (parse_kv_str(line, "timezone", s_timezone, sizeof(s_timezone)))
            tz_named = true;
        else if (parse_kv_str(line, "body", s_body, sizeof(s_body))) {
            /* Only the two known bodies persist; an unknown value (a
             * hand-edited file, a future body this build does not know)
             * falls back to the Moon rather than stranding the UI on a
             * body it cannot render. */
            if (strcmp(s_body, "moon") != 0 && strcmp(s_body, "mars") != 0)
                strcpy(s_body, "moon");
        } else if (parse_kv(line, "timezone_idx", &v) && v >= 0 && v <= 53)
            legacy_tz_idx = v; /* applied after the loop (never beats a timezone= line) */
        else if (parse_kv(line, "alarm_sound_id", &v) && v >= 0 && v < SETTINGS_ALARM_SOUND_MAX)
            s_alarm_sound_id = (int)v;
        else if (parse_kv(line, "alarm_auto_dismiss_sec", &v) && v >= SETTINGS_ALARM_AUTO_DISMISS_MIN &&
                 v <= SETTINGS_ALARM_AUTO_DISMISS_MAX)
            s_alarm_auto_dismiss_sec = (int)v;
        else if (parse_kv(line, "church_bell", &v) && (v == 0 || v == 1))
            s_church_bell = (int)v;
        else if (parse_kv(line, "church_bell_min", &v) && settings_church_bell_min_ok((int)v))
            s_church_bell_min = (int)v;
        else if (parse_kv(line, "display_rotation_deg", &v) && v >= 0 && v <= 359)
            s_display_rotation_deg = (int)v;
        else if (lines < 10)
            ESP_LOGD(TAG, "unrecognized settings line: %s", line);
    }
    fclose(f);
    if (!tz_named && legacy_tz_idx >= 0) {
        const char *mig = legacy_timezone_idx(legacy_tz_idx);
        if (mig) {
            strncpy(s_timezone, mig, sizeof(s_timezone) - 1);
            s_timezone[sizeof(s_timezone) - 1] = 0;
            ESP_LOGI(TAG, "migrated legacy timezone_idx=%ld -> %s", legacy_tz_idx, s_timezone);
        }
    }
    ESP_LOGI(TAG,
             "settings loaded (idle=%u s, countdown=%u s, idle_enable=%d, countdown_enable=%d, "
             "timezone=%s, alarm_sound_id=%d, alarm_auto_dismiss_sec=%d, church_bell=%d, church_bell_min=%d, "
             "display_rotation_deg=%d, body=%s)",
             (unsigned)s_idle_timeout_sec, (unsigned)s_deep_sleep_countdown_sec, s_idle_timeout_enable,
             s_deep_sleep_countdown_enable, s_timezone, s_alarm_sound_id, s_alarm_auto_dismiss_sec, s_church_bell,
             s_church_bell_min, s_display_rotation_deg, s_body);
    return ESP_OK;
}

esp_err_t settings_store_save(void) {
    FILE *f = fopen(SETTINGS_PATH, "w");
    if (!f) {
        ESP_LOGE(TAG, "cannot open %s for writing", SETTINGS_PATH);
        return ESP_FAIL;
    }
    int n = fprintf(f,
                    "# Runtime settings (owned by the settings screens; do not\n"
                    "# edit by hand -- a full flash resets this file).\n"
                    "idle_timeout_sec = %u\n"
                    "deep_sleep_countdown_sec = %u\n"
                    "idle_timeout_enable = %d\n"
                    "deep_sleep_countdown_enable = %d\n"
                    "timezone = %s\n"
                    "alarm_sound_id = %d\n"
                    "alarm_auto_dismiss_sec = %d\n"
                    "church_bell = %d\n"
                    "church_bell_min = %d\n"
                    "display_rotation_deg = %d\n"
                    "body = %s\n",
                    (unsigned)s_idle_timeout_sec, (unsigned)s_deep_sleep_countdown_sec, s_idle_timeout_enable,
                    s_deep_sleep_countdown_enable, s_timezone, s_alarm_sound_id, s_alarm_auto_dismiss_sec,
                    s_church_bell, s_church_bell_min, s_display_rotation_deg, s_body);
    fclose(f);
    if (n < 0) {
        ESP_LOGE(TAG, "settings write failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG,
             "settings saved (idle=%u s, countdown=%u s, idle_enable=%d, countdown_enable=%d, "
             "timezone=%s, alarm_sound_id=%d, alarm_auto_dismiss_sec=%d, church_bell=%d, church_bell_min=%d, "
             "display_rotation_deg=%d, body=%s)",
             (unsigned)s_idle_timeout_sec, (unsigned)s_deep_sleep_countdown_sec, s_idle_timeout_enable,
             s_deep_sleep_countdown_enable, s_timezone, s_alarm_sound_id, s_alarm_auto_dismiss_sec, s_church_bell,
             s_church_bell_min, s_display_rotation_deg, s_body);
    return ESP_OK;
}

uint32_t settings_idle_timeout_sec(void) { return s_idle_timeout_sec; }

void settings_set_idle_timeout_sec(uint32_t sec) {
    if (sec < SETTINGS_TIMEOUT_MIN_SEC)
        sec = SETTINGS_TIMEOUT_MIN_SEC;
    if (sec > SETTINGS_TIMEOUT_MAX_SEC)
        sec = SETTINGS_TIMEOUT_MAX_SEC;
    s_idle_timeout_sec = sec;
}

uint32_t settings_deep_sleep_countdown_sec(void) { return s_deep_sleep_countdown_sec; }

void settings_set_deep_sleep_countdown_sec(uint32_t sec) {
    if (sec < SETTINGS_TIMEOUT_MIN_SEC)
        sec = SETTINGS_TIMEOUT_MIN_SEC;
    if (sec > SETTINGS_TIMEOUT_MAX_SEC)
        sec = SETTINGS_TIMEOUT_MAX_SEC;
    s_deep_sleep_countdown_sec = sec;
}

bool settings_idle_timeout_enable(void) { return s_idle_timeout_enable; }

void settings_set_idle_timeout_enable(bool on) { s_idle_timeout_enable = on; }

bool settings_deep_sleep_countdown_enable(void) { return s_deep_sleep_countdown_enable; }

void settings_set_deep_sleep_countdown_enable(bool on) { s_deep_sleep_countdown_enable = on; }

const char *settings_timezone(void) { return s_timezone; }

void settings_set_timezone(const char *name) {
    if (!name || !name[0] || strlen(name) >= sizeof(s_timezone))
        return;
    strcpy(s_timezone, name);
}

int settings_alarm_sound_id(void) { return s_alarm_sound_id; }

void settings_set_alarm_sound_id(int id) {
    if (id < 0 || id >= SETTINGS_ALARM_SOUND_MAX)
        return;
    s_alarm_sound_id = id;
}

int settings_alarm_auto_dismiss_sec(void) { return s_alarm_auto_dismiss_sec; }

int settings_church_bell(void) { return s_church_bell; }

void settings_set_church_bell(int on) { s_church_bell = on ? 1 : 0; }

int settings_church_bell_min(void) { return s_church_bell_min; }

void settings_set_church_bell_min(int min) {
    if (!settings_church_bell_min_ok(min))
        return;
    s_church_bell_min = min;
}

void settings_set_alarm_auto_dismiss_sec(int sec) {
    if (sec < SETTINGS_ALARM_AUTO_DISMISS_MIN || sec > SETTINGS_ALARM_AUTO_DISMISS_MAX)
        return;
    s_alarm_auto_dismiss_sec = sec;
}

int settings_display_rotation_deg(void) { return s_display_rotation_deg; }

void settings_set_display_rotation_deg(int deg) {
    deg %= 360; /* normalise any int into 0..359 (negative wraps) */
    if (deg < 0)
        deg += 360;
    s_display_rotation_deg = deg;
}

const char *settings_body(void) { return s_body; }

void settings_set_body(const char *body) {
    if (!body || (strcmp(body, "moon") != 0 && strcmp(body, "mars") != 0))
        return;
    strcpy(s_body, body);
}
