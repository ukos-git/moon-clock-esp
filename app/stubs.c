/* UI simulator: stand-ins for the device externs screens.c uses
 * (clock/settings/wifi/vars/ui). Deterministic canned state so every
 * screen renders in its populated "at rest" state:
 *
 *   clock 12:35, seconds 37
 *   fixed alarm rule 12:35 Mon-Fri (0x3E)   -- the range-arc default
 *   alarm prefix "Mo"                        -- the next fire is > 24 h away
 *   pomodoro interval 45 min (0:45)
 *   idle timeout 60 s, deep-sleep countdown 60 s
 *   wifi scan complete, 5 canned APs
 *
 * moon_ui_create_image bakes the REAL current-phase moon (the portable
 * core + generated assets, dark_zero = 1 like the device static/wake
 * frame -- the computed backlit night side) into one shared 400x400
 * RGB565 buffer, exactly where the device's moon image sits (33,33 on
 * the 466x466 panel).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "alarm_audio.h"
#include "alarm_audio_loops.h"
#include "clock_alarm_display.h"
#include "clock_alarm_scheduler.h"
#include "clock_idle.h"
#include "clock_types.h"
#include "clock_tz.h"
#include "esp_err.h"
#include "lvgl.h"
#include "mars_assets.h"
#include "mars_consts.h"
#include "moon.h"
#include "moon_assets.h"
#include "moon_consts.h"
#include "moon_ui.h"
#include "screens.h"
#include "settings_store.h"
#include "ui.h"
#include "vars.h"
#include "wifi.h"

/* The settings persistence seam (defined after the stored statics):
   every setter below calls it; it is a no-op unless
   MOON_CLOCK_SETTINGS_FILE is set (the kiosk session sets it). */
static void sim_settings_save(void);

/* ---- esp_err (device idf header replaced) ---- */

const char *esp_err_to_name(esp_err_t code) {
    switch (code) {
    case ESP_OK:
        return "ESP_OK";
    case ESP_FAIL:
        return "ESP_FAIL";
    case ESP_ERR_TIMEOUT:
        return "ESP_ERR_TIMEOUT";
    case ESP_ERR_NOT_FOUND:
        return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_INVALID_ARG:
        return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE:
        return "ESP_ERR_INVALID_STATE";
    default:
        return "ESP_ERR_UNKNOWN";
    }
}

/* ---- global clock vars (vars.c) ----

   The REAL vars.c COPIES each value into a static buffer (snprintf /
   strncpy); the setter is handed a caller stack buffer that is valid only
   for the call. The stub mirrors that contract (copy, not pointer-store) --
   a pointer-storing stub dangles the moment the caller returns, and the
   shared clock widget's attach refresh (ui_clock_attach_to) sets the alarm
   label from a stack buffer then ticks the widget, so a dangling pointer
   would read as garbage (the tofu boxes). */

static int32_t s_clock_seconds = 37;
static char s_clock_label[6] = "12:35";
static char s_alarm_label[6] = "12:35"; /* the fixed rule's time */

int32_t get_var_clock_seconds() { return s_clock_seconds; }
void set_var_clock_seconds(int32_t value) { s_clock_seconds = value; }
const char *get_var_clock_label() { return s_clock_label; }
void set_var_clock_label(const char *value) {
    snprintf(s_clock_label, sizeof s_clock_label, "%s", value);
    s_clock_label[sizeof s_clock_label - 1] = 0;
}
const char *get_var_alarm_label() { return s_alarm_label; }
void set_var_alarm_label(const char *value) {
    snprintf(s_alarm_label, sizeof s_alarm_label, "%s", value);
    s_alarm_label[sizeof s_alarm_label - 1] = 0;
}

/* The weekday prefix ("" within 24 h of the fire, else the 2-letter
 * day of the fire). Canned: "Mo" (the fixed rule's next fire is
 * Monday, > 24 h out on the sim's Saturday 12:35). */
static char s_alarm_prefix[4] = "Mo";
const char *get_var_alarm_prefix() { return s_alarm_prefix; }
void set_var_alarm_prefix(const char *value) {
    strncpy(s_alarm_prefix, value, sizeof s_alarm_prefix - 1);
    s_alarm_prefix[sizeof s_alarm_prefix - 1] = 0;
}

/* ---- clock (clock.c / clock_idle.c / clock_sntp.c) ---- */

/* clock_idle.c (the device's idle watcher) compiles VERBATIM into the app
 * -- it is portable (esp_timer_get_time from app/esp_timer.h, the LVGL
 * indev, the settings store) -- so clock_is_idle / clock_idle_reset_timer /
 * clock_idle_set_timeout_ms are NOT stubbed here; live.c supplies the
 * host-shaped legs (the trigger callbacks, the countdown, the DPMS blank). */

/* The snapshots are the synced state (post-NTP): the clock label renders at
   full opacity. The M5.1 unsynced dim (screens.c) is reachable only on the
   P4 before its first sync / manual time entry. */
bool clock_sntp_time_trusted(void) { return true; }

/* The manual time-entry screen (screens.c) reads + writes the wall clock.
   The host sim has no clock: a fixed plausible value to seed the rollers,
   a no-op set, and the trust flag toggle (no-op; the snapshot above
   reports trusted already). */
static clock_time_t s_sim_time = {2026, 11, 1, 12, 35, 7};

/* MOON_CLOCK_TIME="HH:MM" (host-only test hook, the MOON_CLOCK_BLACK_MOON pattern):
   override the seed wall clock so a snapshot can reproduce an on-device
   capture (e.g. the 16:16 cheese photo). */
__attribute__((constructor)) static void sim_time_env(void) {
    const char *e = getenv("MOON_CLOCK_TIME");
    int h = -1, m = -1;
    if (e && sscanf(e, "%d:%d", &h, &m) == 2) {
        if (h >= 0 && h <= 23)
            s_sim_time.hour = h;
        if (m >= 0 && m <= 59)
            s_sim_time.minute = m;
        printf("[stub] MOON_CLOCK_TIME %s -> %02d:%02d\n", e, s_sim_time.hour, s_sim_time.minute);
    }
}

esp_err_t clock_sntp_get_system_time(clock_time_t *t) {
    *t = s_sim_time;
    return ESP_OK;
}
esp_err_t clock_set_time(const clock_time_t *t) {
    if (t)
        s_sim_time = *t;
    /* MOON_CLOCK_QUIET (the live app sets it): its per-second tick would
       otherwise log a line every second into the kiosk journal. The
       snapshots keep the line (it documents the manual-entry commits). */
    if (!getenv("MOON_CLOCK_QUIET"))
        printf("[stub] set_time %04d-%02d-%02d %02d:%02d:%02d\n", t ? t->year : 0, t ? t->month : 0, t ? t->day : 0,
               t ? t->hour : 0, t ? t->minute : 0, t ? t->second : 0);
    return ESP_OK;
}
void clock_sntp_set_time_trusted(bool trusted) { (void)trusted; }

/* The shared clock widget's attach refresh (screens.c ui_clock_attach_to)
   reads the wall clock directly. */
esp_err_t clock_get_time(clock_time_t *out) {
    if (!out)
        return ESP_FAIL;
    *out = s_sim_time;
    return ESP_OK;
}

/* ---- alarm scheduler (canned rule state) ----
   The three rule kinds the device's alarm.txt can hold (interval /
   fixed / hourly church bell). The device's writers REPLACE the whole
   file, so exactly one kind ever exists; the setters below mirror that
   (setting one clears the others) so the live app behaves like the
   boards. The canned INITIAL state (pomo 45 + fixed 12:35) predates the
   exclusivity and stays as the snapshots' frozen state. */

static int s_pomo_minutes = 45; /* -1 = none */
static int s_alarm_h = 12, s_alarm_m = 35;
static uint8_t s_alarm_mask = 0x3E; /* Mon-Fri */
static int s_church_bell = 0;       /* the church-bell arm flag */
static int s_church_bell_min = 60;  /* the bell's period (divisor of 60) */

uint8_t clock_alarm_rule_types(void) {
    uint8_t t = 0;
    if (s_pomo_minutes > 0)
        t |= ALARM_RULE_KIND_INTERVAL;
    if (s_alarm_mask != 0x00)
        t |= ALARM_RULE_KIND_FIXED;
    return t;
}

int clock_alarm_get_interval_rule(void) { return s_pomo_minutes; }

esp_err_t clock_alarm_get_fixed_rule(int *hour, int *minute, uint8_t *dow_mask) {
    *hour = s_alarm_h;
    *minute = s_alarm_m;
    *dow_mask = s_alarm_mask;
    return s_alarm_mask ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t clock_alarm_set_pomodoro_interval(int minutes_total) {
    s_pomo_minutes = minutes_total;
    s_alarm_mask = 0; /* the device's file replace: one kind at a time */
    s_church_bell = 0;
    printf("[stub] set_pomodoro_interval %d\n", minutes_total);
    sim_settings_save();
    return ESP_OK;
}

esp_err_t clock_alarm_set_clock_alarm(int hour, int minute, uint8_t dow_mask) {
    s_alarm_h = hour;
    s_alarm_m = minute;
    s_alarm_mask = dow_mask;
    s_pomo_minutes = -1;
    s_church_bell = 0;
    printf("[stub] set_clock_alarm %02d:%02d mask 0x%02X\n", hour, minute, dow_mask);
    sim_settings_save();
    return ESP_OK;
}

esp_err_t clock_alarm_set_church_bell(int minutes) {
    /* The bell rides the interval grid (the pomodoro's shape) + the flag:
     * the fire path and the strike count read the flag, the grid maths
     * is the interval rule's. */
    settings_set_church_bell_min(minutes);
    s_church_bell = 1;
    s_pomo_minutes = minutes;
    s_alarm_mask = 0;
    printf("[stub] set_church_bell (every %d min)\n", minutes);
    sim_settings_save();
    return ESP_OK;
}

esp_err_t clock_alarm_deactivate_all(void) {
    s_pomo_minutes = -1;
    s_alarm_mask = 0;
    s_church_bell = 0;
    printf("[stub] deactivate_all\n");
    sim_settings_save();
    return ESP_OK;
}

/* The shared clock widget's attach refresh (screens.c) calls the real
   actions.c alarm-display update (scheduler cache -> the label + the
   weekday-prefix vars). The stub mirrors the device's refresh_alarm_display
   from the stub's rules: the interval grid (the next multiple of N,
   restarting at 00:00 -- the pomodoro, or the church bell's grid while
   the flag is set) and the fixed masked-weekday rule compete for the
   line, the earlier fire shows; the weekday prefix only when the fire
   is more than 24 h out, the hour drops its leading zero, no rule reads
   "--:--" + an empty prefix. The live app re-runs this when the minute turns or a
   rule changes (the device's minute-tick path). */
void action_update_alarm_display(void *e) {
    (void)e;
    char label[8];
    char prefix[4];
    clock_time_t now;
    if (clock_get_time(&now) != ESP_OK) {
        set_var_alarm_label("--:--");
        set_var_alarm_prefix("");
        return;
    }
    /* The SHARED display unit (components/clock/clock_alarm_display.c)
     * formats the line and owns both next-fire models -- the pomodoro grid
     * and the masked-weekday search -- so this mirror cannot drift from
     * the device's refresh path in the maths (the hand-kept version here
     * once shipped a canned "Mo 12:35" while the device computed). The
     * earlier of the two fires shows, like the device scheduler. */
    long long off_p = -1, off_f = -1;
    int w_p = -1, w_f = -1;
    const bool hp = clock_alarm_next_pomodoro(&now, clock_alarm_get_interval_rule(), &off_p, &w_p);
    const bool hf = clock_alarm_next_weekday(&now, s_alarm_h, s_alarm_m, s_alarm_mask, &off_f, &w_f);
    long long off = -1;
    int wday = -1;
    if (hp && hf) {
        if (off_p <= off_f) {
            off = off_p;
            wday = w_p;
        } else {
            off = off_f;
            wday = w_f;
        }
    } else if (hp) {
        off = off_p;
        wday = w_p;
    } else if (hf) {
        off = off_f;
        wday = w_f;
    }
    clock_alarm_display_format(&now, off, wday, off >= 0, label, sizeof label, prefix, sizeof prefix);
    set_var_alarm_label(label);
    set_var_alarm_prefix(prefix);
}

/* The clock widget's label format rule (the real actions.c picks HH:MM,
   or MM:SS while the demo mode runs -- never on in the sim). The stub
   carries HH:MM and keeps action_demo_active false. */
bool action_demo_active(void) { return false; }
void action_clock_widget_label(int hour, int minute, int second) {
    (void)second;
    char s[8];
    snprintf(s, sizeof(s), "%02d:%02d", hour, minute);
    set_var_clock_label(s);
}

/* ---- runtime settings store (canned values) ---- */

static uint32_t s_idle_sec = 60, s_countdown_sec = 60;
static bool s_idle_on = true, s_countdown_on = true; /* device default: both timers armed */

uint32_t settings_idle_timeout_sec(void) { return s_idle_sec; }
void settings_set_idle_timeout_sec(uint32_t sec) {
    s_idle_sec = sec;
    printf("[stub] idle timeout %u s\n", sec);
    sim_settings_save();
}

uint32_t settings_deep_sleep_countdown_sec(void) { return s_countdown_sec; }
void settings_set_deep_sleep_countdown_sec(uint32_t sec) {
    s_countdown_sec = sec;
    printf("[stub] deep-sleep countdown %u s\n", sec);
    sim_settings_save();
}

/* Per-timer kill switches (the sleep screens' power-off toggles):
   default armed (white glyph, roller live) so the canonical screenshots
   render the enabled state. */
bool settings_idle_timeout_enable(void) { return s_idle_on; }
void settings_set_idle_timeout_enable(bool on) {
    s_idle_on = on;
    printf("[stub] idle timeout %s\n", on ? "ENABLED" : "DISABLED");
    sim_settings_save();
}

bool settings_deep_sleep_countdown_enable(void) { return s_countdown_on; }
void settings_set_deep_sleep_countdown_enable(bool on) {
    s_countdown_on = on;
    printf("[stub] deep-sleep countdown %s\n", on ? "ENABLED" : "DISABLED");
    sim_settings_save();
}

esp_err_t settings_store_save(void) {
    sim_settings_save(); /* the device's "persist now" call */
    return ESP_OK;
}

/* ---- rendered body (device: settings_store's body key) ---------------
   The sim holds only the NAME (the device's settings.txt job): the
   sky page's BODY roller seeds from it and the commit writes it. */
static char s_body[8] = "moon"; /* the Kconfig default */
const char *settings_body(void) { return s_body; }
void settings_set_body(const char *b) {
    snprintf(s_body, sizeof(s_body), "%s", (b && strcmp(b, "mars") == 0) ? "mars" : "moon");
    printf("[stub] body %s\n", s_body);
    sim_settings_save();
}

/* ---- timezone selection (device: components/clock/clock_tz.c) -------
   The REAL clock_tz.c links into the sim (build.sh) -- the curated zone
   table, roller labels, apply and the observer-city lookup are device
   code, so the roller screenshot shows the device's list verbatim. The
   sim holds only the persisted NAME (the device's settings.txt job):
   apply_stored seeds it at boot, the roller commit writes it.
   clock_tz_apply's setenv+tzset is the P4 shape on the host too (the
   PCF digit-rewrite leg is CONFIG_CLOCK_USE_PCF85063A-gated, undefined
   in the sim). */

static char s_timezone[40] = "Europe/Berlin"; /* the Kconfig default */

const char *settings_timezone(void) { return s_timezone; }
void settings_set_timezone(const char *name) {
    if (!name)
        return;
    snprintf(s_timezone, sizeof s_timezone, "%s", name);
    sim_settings_save();
}

esp_err_t clock_alarm_scheduler_reload(void) { /* re-arm seam is a device
                                                * RTC/software-oneshot thing */
    return ESP_OK;
}

/* ---- alarm sound selection (device: components/ui/alarm_audio.c +
   settings_store) ----
   The option names mirror the device's ALARM_NAMES; the sim holds the
   stored id so the screen seeds + persists it like the device. The
   preview "plays" a stub line (no audio in the sim). */

static int s_alarm_sound = 0; /* the device default (two-tone) */

int settings_alarm_sound_id(void) { return s_alarm_sound; }

/* The alarm auto-dismiss duration (the device's store key of the same
 * name): the fired alarm screen hands over to the home screen after this
 * many seconds without a press; the live tick reads it. */
static int s_alarm_auto_sec = 1800;

int settings_alarm_auto_dismiss_sec(void) { return s_alarm_auto_sec; }

int settings_church_bell(void) { return s_church_bell; }

void settings_set_church_bell(int on) { s_church_bell = on ? 1 : 0; }

int settings_church_bell_min(void) { return s_church_bell_min; }

void settings_set_church_bell_min(int min) {
    static const int ok[] = {1, 2, 3, 4, 5, 6, 10, 12, 15, 20, 30, 60};
    for (unsigned i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        if (ok[i] == min) {
            s_church_bell_min = min;
            return;
        }
    }
}
void settings_set_alarm_sound_id(int id) {
    if (id < 0 || id >= ALARM_SOUND_COUNT)
        return;
    s_alarm_sound = id;
    sim_settings_save();
}

int alarm_audio_count(void) { return ALARM_SOUND_COUNT; }

const char *alarm_audio_name(int id) {
    if (id < 0 || id >= ALARM_SOUND_COUNT)
        return NULL;
    return alarm_audio_names[id];
}

void settings_set_alarm_auto_dismiss_sec(int sec) {
    if (sec < 10 || sec > 1800)
        return;
    s_alarm_auto_sec = sec;
    printf("[stub] set_alarm_auto_dismiss_sec %d\n", sec);
    sim_settings_save();
}

void alarm_audio_select(int id) { settings_set_alarm_sound_id(id); }

int alarm_audio_selected(void) { return s_alarm_sound; }

/* ---- display base-orientation trim (device: settings_store + the
   actions.c orientation pipeline) ----
   The sim holds the stored trim so the rotate screen seeds + saves it
   like the device; applying it is a printf line (the sim has no tilt
   pipeline to re-push). */

static int s_display_rot_deg = 0; /* the device default */

int settings_display_rotation_deg(void) { return s_display_rot_deg; }
void settings_set_display_rotation_deg(int deg) {
    deg %= 360;
    if (deg < 0)
        deg += 360;
    s_display_rot_deg = deg;
    sim_settings_save();
}

/* ---- settings persistence (host seam; env-gated) ----------------------
   The device keeps its settings in settings.txt (spiffs); the stubs hold
   them in RAM. When MOON_CLOCK_SETTINGS_FILE is set (the kiosk session
   sets it), startup loads the file over the canned state and every
   setter writes the whole set back, so a restarted kiosk keeps the
   user's choices. Snapshots never set the env -> the canned state is
   byte-identical. */
static void sim_settings_save(void) {
    const char *p = getenv("MOON_CLOCK_SETTINGS_FILE");
    if (!p)
        return;
    FILE *f = fopen(p, "w");
    if (!f)
        return;
    fprintf(f, "idle_timeout_sec=%u\n", s_idle_sec);
    fprintf(f, "deep_sleep_countdown_sec=%u\n", s_countdown_sec);
    fprintf(f, "idle_timeout_enable=%d\n", s_idle_on ? 1 : 0);
    fprintf(f, "deep_sleep_countdown_enable=%d\n", s_countdown_on ? 1 : 0);
    fprintf(f, "body=%s\n", s_body);
    fprintf(f, "timezone=%s\n", s_timezone);
    fprintf(f, "alarm_h=%d\n", s_alarm_h);
    fprintf(f, "alarm_m=%d\n", s_alarm_m);
    fprintf(f, "alarm_mask=0x%02x\n", s_alarm_mask);
    fprintf(f, "pomo_minutes=%d\n", s_pomo_minutes);
    fprintf(f, "church_bell=%d\n", s_church_bell);
    fprintf(f, "church_bell_min=%d\n", s_church_bell_min);
    fprintf(f, "alarm_auto_dismiss_sec=%d\n", s_alarm_auto_sec);
    fprintf(f, "alarm_sound=%d\n", s_alarm_sound);
    fprintf(f, "display_rot_deg=%d\n", s_display_rot_deg);
    fclose(f);
}

__attribute__((constructor)) static void sim_settings_load(void) {
    /* Line-buffer stdout BEFORE the first printf of the process: the
       kiosk session redirects stdout to a log file and every boot line
       must land as it happens. A setvbuf after the stream already holds
       buffered data is ignored by glibc (the kiosk log only ever landed
       in 4 KB bursts until this line existed). */
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *p = getenv("MOON_CLOCK_SETTINGS_FILE");
    if (!p)
        return;
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *val = eq + 1;
        val[strcspn(val, "\r\n")] = 0;
        if (!strcmp(line, "idle_timeout_sec"))
            s_idle_sec = (uint32_t)strtoul(val, NULL, 10);
        else if (!strcmp(line, "deep_sleep_countdown_sec"))
            s_countdown_sec = (uint32_t)strtoul(val, NULL, 10);
        else if (!strcmp(line, "idle_timeout_enable"))
            s_idle_on = atoi(val) != 0;
        else if (!strcmp(line, "deep_sleep_countdown_enable"))
            s_countdown_on = atoi(val) != 0;
        else if (!strcmp(line, "body"))
            snprintf(s_body, sizeof s_body, "%s", val);
        else if (!strcmp(line, "timezone"))
            snprintf(s_timezone, sizeof s_timezone, "%s", val);
        else if (!strcmp(line, "alarm_h"))
            s_alarm_h = atoi(val);
        else if (!strcmp(line, "alarm_m"))
            s_alarm_m = atoi(val);
        else if (!strcmp(line, "alarm_mask"))
            s_alarm_mask = (uint8_t)strtoul(val, NULL, 0);
        else if (!strcmp(line, "pomo_minutes"))
            s_pomo_minutes = atoi(val);
        else if (!strcmp(line, "church_bell"))
            s_church_bell = atoi(val) != 0;
        else if (!strcmp(line, "church_bell_min"))
            s_church_bell_min = atoi(val);
        else if (!strcmp(line, "alarm_auto_dismiss_sec"))
            s_alarm_auto_sec = atoi(val);
        else if (!strcmp(line, "alarm_sound"))
            s_alarm_sound = atoi(val);
        else if (!strcmp(line, "display_rot_deg"))
            s_display_rot_deg = atoi(val);
    }
    fclose(f);
    printf("[stub] settings loaded from %s\n", p);
}

void action_orientation_set_user_base_deg(int deg) { printf("[stub] orientation base trim -> %d deg\n", deg); }

extern void sim_audio_preview(int id);

void alarm_audio_preview(int id) {
    if (id < 0 || id >= ALARM_SOUND_COUNT)
        return;
    printf("[stub] preview sound %d (%s)\n", id, alarm_audio_name(id));
    sim_audio_preview(id); /* the Linux port's audio path (audio_host.c;
                            * a no-op unless the live app set it live) */
}

/* ---- wifi scan (canned AP list) ---- */

typedef struct {
    char ssid[33];
    int8_t rssi;
    uint8_t auth;
} ap_stub_t;

static const ap_stub_t s_aps[] = {
    {"MOONHOME-5G", -38, 3},  {"MOONHOME-2G", -44, 3},  {"FIBERLINK-88", -52, 3},
    {"CAFE_HOTSPOT", -61, 0}, {"OFFICE-GUEST", -73, 3},
};

/* ---- wifi connection state (host seam; the live app drives it) -------
   The snapshots keep the always-connected canned state (the default:
   nothing calls sim_wifi_set_state). live.c feeds the box's REAL wifi
   state through it: wifi_manager_is_connected() drives the wifi screen's
   connection indicator, and the real SSID leads the scan feed so the
   settings list shows the network the box is actually on. */
static bool s_wifi_connected = true;
static char s_wifi_ssid[33];

/* The live-port gate: the canned five are SNAPSHOT state (every docs
   render shows them); the live app shows only the real scan feed live.c
   supplies through sim_wifi_feed_scan, so the glass never lists dummy
   networks. Snapshots never set the live flag. */
static bool s_wifi_live = false;
void sim_wifi_set_live(bool on) { s_wifi_live = on; }

/* The real scan feed (live.c runs wpa_cli scan_results and hands the
   list over); the scan trigger callback live.c installs on wifi_scan_begin. */
#define STUB_SCAN_MAX 8
static char s_scan_list[STUB_SCAN_MAX][33];
static int8_t s_scan_rssi[STUB_SCAN_MAX];
static int s_scan_n = 0;
static bool s_scan_active = false;
void (*sim_wifi_scan_cb)(void);

void sim_wifi_feed_scan(const char *const *ssids, const int8_t *rssis, int n) {
    s_scan_n = 0;
    for (int i = 0; i < n && s_scan_n < STUB_SCAN_MAX; i++) {
        snprintf(s_scan_list[s_scan_n], 33, "%s", ssids[i]);
        s_scan_rssi[s_scan_n] = rssis ? rssis[i] : -50;
        s_scan_n++;
    }
    s_scan_active = false;
    /* The kiosk log is the tracking feed: the list itself lands in it, so
       a bench run can be checked without racing the temp files. */
    printf("[stub] wifi scan feed: %d AP(s)", s_scan_n);
    for (int i = 0; i < s_scan_n; i++)
        printf(" %s(%d)", s_scan_list[i], s_scan_rssi[i]);
    printf("\n");
}

void sim_wifi_set_state(bool connected, const char *ssid) {
    s_wifi_connected = connected;
    snprintf(s_wifi_ssid, sizeof s_wifi_ssid, "%s", (ssid && connected) ? ssid : "");
}

bool wifi_manager_is_connected(void) { return s_wifi_connected; }

void wifi_scan_begin(void) {
    printf("[stub] wifi_scan_begin\n");
    if (s_wifi_live) {
        s_scan_active = true;
        if (sim_wifi_scan_cb)
            sim_wifi_scan_cb();
    }
}
/* Snapshot hooks (like --clockprobe): MOON_CLOCK_WIFI_SCANNING pins the scan
 * "in progress" so the tick renders the centred SCANNING placeholder;
 * MOON_CLOCK_WIFI_NOAPS reports a COMPLETED scan with zero APs for the "NO
 * APS FOUND" placeholder. Unset (every docs render) = the usual
 * immediately-complete 5-AP scan. */
bool wifi_scan_in_progress(void) {
    if (getenv("MOON_CLOCK_WIFI_SCANNING") != NULL)
        return true;
    return s_scan_active;
}
int wifi_scan_get_results(wifi_ap_info_t *out, int max) {
    if (getenv("MOON_CLOCK_WIFI_NOAPS") != NULL) {
        return 0;
    }
    if (s_wifi_live) {
        /* The live port: the real scan feed only -- never the canned
           five (the glass must not list dummy networks). */
        int n = 0;
        for (int i = 0; i < s_scan_n && n < max; i++) {
            snprintf(out[n].ssid, sizeof out[n].ssid, "%s", s_scan_list[i]);
            out[n].rssi = s_scan_rssi[i];
            out[n].auth = 3;
            n++;
        }
        return n;
    }
    int n = 0;
    /* The live app's real SSID leads the list (the network the box is
       actually on); the snapshots never set it, so they keep the plain
       canned five. */
    if (s_wifi_ssid[0] && n < max) {
        snprintf(out[n].ssid, sizeof out[n].ssid, "%s", s_wifi_ssid);
        out[n].rssi = -45;
        out[n].auth = 3;
        n = 1;
    }
    for (int i = 0; i < (int)(sizeof s_aps / sizeof s_aps[0]) && n < max; i++) {
        if (n > 0 && strcmp(out[0].ssid, s_aps[i].ssid) == 0)
            continue; /* the canned list repeats the real network */
        snprintf(out[n].ssid, sizeof out[n].ssid, "%s", s_aps[i].ssid);
        out[n].rssi = s_aps[i].rssi;
        out[n].auth = s_aps[i].auth;
        n++;
    }
    return n;
}

/* The wheel keyboard's save path: the stub keeps the password out of
 * the log (lengths only) and plays the device's screen switch. */
void loadScreen(enum ScreensEnum screenId);
void ui_tick(void);

esp_err_t wifi_credentials_write(const char *ssid, const char *password) {
    printf("[stub] credentials write (ssid %zu chars, pw %zu chars)\n", strlen(ssid), strlen(password));
    return ESP_OK;
}

void action_start_wifi_sync(void) {
    printf("[stub] wifi sync started (transient WiFi screen)\n");
    loadScreen(SCREEN_ID_WIFI);
    ui_tick();
}

/* ---- screen switching / tick (ui.c) ---- */

static int s_cur_screen = -1;

void loadScreen(enum ScreensEnum screenId) {
    s_cur_screen = screenId - 1;
    lv_obj_t *screen = ((lv_obj_t **)&objects)[s_cur_screen];
    lv_scr_load(screen);
    /* The device's loadScreen (ui.c) reparents the ONE shared clock widget
       onto the new moon screen and refreshes the clock vars from the RTC
       before the atomic flush (ui_clock_attach_to); the stub mirrors it so
       the snapshots exercise the shared-widget path. */
    ui_clock_attach_to(screenId);
}

enum ScreensEnum ui_current_screen(void) { return (enum ScreensEnum)(s_cur_screen + 1); }

/* Drive one screen tick (the device's ui_tick dispatches the same
 * tick_screen_funcs table; here only the loaded screen is ticked). */
void ui_tick(void) {
    if (s_cur_screen >= 0)
        tick_screen_by_id((enum ScreensEnum)(s_cur_screen + 1));
}

/* ---- moon image (moon_ui.c): bake the real current phase once ---- */

/* The moon geometry, mirroring the device's board-conditional block in
 * moon_ui.c: 400/33/200 on the S3 (PANEL_SIZE 466), 650/35/325 on the P4
 * (PANEL_SIZE 720). The disk radius is MOON_PX/2 -- the asset's native
 * MOON_DISK_RADIUS_PX (200) on the S3 and 325 = 650/2 on the P4. The
 * knob (PANEL_SIZE 360) mirrors its render seam instead: the full-panel
 * 360 bake frame with the disk parked INSIDE the seconds arc -- r 150 at
 * cy 180 (knob_moon_render's knob_ui_set_disk_geom, task #48), the 30 px
 * surround stays black (the battery gauge / progress row overlap it). */
#ifndef PANEL_SIZE
#define PANEL_SIZE 466
#endif
#if PANEL_SIZE == 720
#define MOON_PX 650
#define MOON_R 325.0f
#elif PANEL_SIZE == 360
#define MOON_PX 360
#define MOON_R 150.0f
#else
#define MOON_PX 400
#define MOON_R 200.0f
#endif
#define MOON_IMG_POS ((PANEL_SIZE - MOON_PX) / 2)

static uint8_t s_gray[MOON_PX * MOON_PX];
static uint16_t s_rgb[MOON_PX * MOON_PX];
static lv_image_dsc_t s_dsc;
static lv_obj_t *s_moon_img; /* the image object a re-bake repaints */
static int64_t s_bake_epoch; /* the epoch the current frame was baked at */

/* The bake leg, factored out so the live app can re-bake on an hour
   boundary (the host shape of the device's TF hour cache): same geometry,
   same observer tilt, same buffers -- only the epoch differs. */
static void sim_bake_moon(int64_t utc_epoch) {
    s_bake_epoch = utc_epoch; /* the body switch re-bakes the same instant */
    /* The live app's raw-zone seam: MOON_CLOCK_TZ_RAW (set by live.c for
       a zone OUTSIDE the curated table -- a system zone like Etc/UTC, or
       a raw POSIX --tz) applies it through clock_tz_apply_name's
       out-of-table path (the zone as-is, no observer city, north-up
       viewport). Snapshots never set it and keep the device posture:
       boot applies the persisted zone (clock_sntp init). */
    const char *raw_tz = getenv("MOON_CLOCK_TZ_RAW");
    if (raw_tz && raw_tz[0])
        clock_tz_apply_name(raw_tz);
    else
        clock_tz_apply_stored();
    moon_geom_t g;
#if CONFIG_UI_MARS_ENABLE
    const int mars = strcmp(settings_body(), "mars") == 0;
    if (mars)
        mars_geometry(utc_epoch, &g);
    else
#endif
        moon_geometry(utc_epoch, &g);
#if CONFIG_UI_MARS_ENABLE
    const uint8_t *alb = mars ? mars_albedo() : moon_albedo();
    const moon_grel_t *grel = mars ? mars_relief() : moon_relief();
    const body_model_t *model = mars ? mars_body_model() : NULL;
    int alb_w = MOON_ALB_W, alb_h = MOON_ALB_H;
    if (mars) {
        alb_w = MARS_ALB_W;
        alb_h = MARS_ALB_H;
    }
#else
    const uint8_t *alb = moon_albedo();
    const moon_grel_t *grel = moon_relief();
    const body_model_t *model = NULL;
    const int alb_w = MOON_ALB_W;
    const int alb_h = MOON_ALB_H;
#endif
    moon_bake(&g, alb, grel, s_gray, MOON_PX, MOON_R, MOON_PX / 2.0f, MOON_PX / 2.0f, alb_w, alb_h, 1, 0.0f, NULL,
              model);
    /* Observer view (mirrors moon_ui.c's fill leg): the north-up
     * bake is gathered through the parallactic angle of the stored
     * zone's reference city at the frame's epoch -- what the clock
     * shows at that instant. Below the device's 2 deg dead band the
     * plain LUT pass runs (same rule). */
    float lat, lon;
#if CONFIG_UI_MARS_ENABLE
    float q = clock_tz_observer(&lat, &lon)
                  ? (mars ? mars_viewport_rot_deg(utc_epoch, lat, lon) : moon_viewport_rot_deg(utc_epoch, lat, lon))
                  : 0.0f;
#else
    float q = clock_tz_observer(&lat, &lon) ? moon_viewport_rot_deg(utc_epoch, lat, lon) : 0.0f;
#endif
    float aq = (q < 0.0f) ? -q : q;
    if (aq > 2.0f) {
        const float rad = q * (float)M_PI / 180.0f;
        moon_rotate(s_gray, MOON_PX, s_rgb, MOON_PX, MOON_PX / 2, MOON_PX / 2, MOON_PX / 2, MOON_PX / 2,
                    (int32_t)lroundf(cosf(rad) * 32768.0f), (int32_t)lroundf(sinf(rad) * 32768.0f));
        printf("[stub] observer view: q=%+.1f deg\n", q);
    } else {
        for (int i = 0; i < MOON_PX * MOON_PX; i++)
            s_rgb[i] = moon_gray565(s_gray[i]);
    }
    s_dsc = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC,
                   .cf = LV_COLOR_FORMAT_RGB565,
                   .w = MOON_PX,
                   .h = MOON_PX,
                   .stride = MOON_PX * sizeof(uint16_t)},
        .data_size = sizeof s_rgb,
        .data = (uint8_t *)s_rgb,
    };
    printf("[stub] moon baked: illum %.2f phase %.1f deg\n", g.illum, g.phase_angle_deg);
}

lv_obj_t *moon_ui_create_image(lv_obj_t *parent) {
    if (getenv("MOON_CLOCK_BLACK_MOON")) {
        /* black background -- the wobble A/B needs the digit ink isolated
         * from the lunar surface (temp toggle, driven by env) */
        s_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC,
                                            .cf = LV_COLOR_FORMAT_RGB565,
                                            .w = MOON_PX,
                                            .h = MOON_PX,
                                            .stride = MOON_PX * sizeof(uint16_t)},
                                 .data_size = sizeof s_rgb,
                                 .data = (uint8_t *)s_rgb}; /* zeroed = black */
        printf("[stub] black moon (wobble A/B)\n");
    } else if (!s_dsc.data) {
        /* The bake epoch. The snapshots PIN it (2026-10-28 12:00:00 UTC
           -- the deterministic docs media); the live app (live.c) sets
           MOON_CLOCK_EPOCH to its boot time so the glass shows TODAY's
           phase, and re-bakes on every hour boundary through
           moon_ui_bake_now (the host shape of the device's TF hour
           cache). */
        const char *epoch_env = getenv("MOON_CLOCK_EPOCH");
        sim_bake_moon(epoch_env ? (int64_t)strtoll(epoch_env, NULL, 10) : 1798500000);
    }
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_pos(img, MOON_IMG_POS, MOON_IMG_POS);
    lv_obj_set_size(img, MOON_PX, MOON_PX);
    lv_image_set_src(img, &s_dsc);
    s_moon_img = img;
    return img;
}

void moon_ui_refresh(void) {}
void moon_ui_init(void) {}
/* The live app's hour-boundary re-bake (the device's TF hour cache):
   re-run the bake leg at the new epoch and repaint the one image object.
   The black-moon A/B and the pre-create case keep their state, and the
   snapshots never call it -- the baked frame they render is the one
   moon_ui_create_image made. */
void moon_ui_bake_now(int64_t utc_epoch) {
    if (getenv("MOON_CLOCK_BLACK_MOON") || !s_moon_img)
        return;
    sim_bake_moon(utc_epoch);
    lv_image_set_src(s_moon_img, &s_dsc);
    lv_obj_invalidate(s_moon_img);
}
/* Body switch (device: moon_ui.c's core-1 switch pipeline -- old frame
 * up, exclusive asset load, commit-on-show). The host has neither the
 * exclusive asset load (both bodies' caches live for the process) nor a
 * second producer, so the switch IS the re-bake leg: the same instant,
 * the incoming body's geometry / albedo / relief model / observer angle,
 * repainted into the one image object -- the frame on the glass never
 * goes black, the host shape of the device's commit-on-show. The store
 * is the seam (the sky page persists the roller's choice before it arms
 * the switch, and the bake leg reads the body from it), so re-baking at
 * the last epoch is the whole switch. The black-moon A/B and the
 * pre-create case keep moon_ui_bake_now's guards. */
void moon_ui_set_body(body_id_t body) {
    const char *want = (body == BODY_MARS) ? "mars" : "moon";
    printf("[stub] body switch -> %s\n", want);
    if (getenv("MOON_CLOCK_BLACK_MOON") || !s_moon_img)
        return;
    if (strcmp(settings_body(), want) != 0)
        printf("[stub] body switch: the store says %s (the bake reads the store)\n", settings_body());
    sim_bake_moon(s_bake_epoch);
    lv_image_set_src(s_moon_img, &s_dsc);
    lv_obj_invalidate(s_moon_img);
}
/* Compute-progress seam (the home/wifi seconds arc doubles as the bake's
 * progress bar on the device). The sim bakes the real current-phase moon
 * ONCE at screen-create -- no in-flight strip loop, no rows-completed
 * watermark -- so a compute is never "active": the arc shows real seconds.
 * progress() returns 100 (complete) and is unread while inactive. */
bool moon_ui_compute_active(void) { return false; }
int32_t moon_ui_compute_progress(void) { return 100; }
/* Observer-view re-gather on a zone commit (device: the moon_ui.c
 * fill-leg helper + atomic flush). The sim bakes once at screen-create
 * with the stored zone's tilt, so a mid-session roller commit only
 * shows its tilt on the next sim run -- accept + log. */
void moon_ui_tz_changed(void) { printf("[stub] tz changed: moon re-gather (next bake)\n"); }
void moon_ui_day_tick(void) {} /* the manual time-entry commit re-bakes (device) */
void moon_ui_start(void) {}
bool moon_ui_replaying(void) {
    return false;
} /* no boot replay in the sim:
   * the real screens bake the
   * current phase directly */
void moon_ui_fade_out(void) {}
bool moon_ui_screen_is_moon(enum ScreensEnum id) {
    return id == SCREEN_ID_MODEM_SLEEP || id == SCREEN_ID_WIFI || id == SCREEN_ID_LIGHT_SLEEP ||
           id == SCREEN_ID_DEEP_SLEEP;
}
/* Panel traffic hold (the QSPI completion-thief guard, task #29/#30):
 * no shared bus lock on the host -- screens.c arms/releases around the
 * WiFi scan session; accept and forget. */
void moon_ui_panel_traffic_hold(bool hold) { (void)hold; }
void moon_ui_panel_traffic_hold_ext(bool hold, int cap_ms, int tail_ms) {
    (void)hold;
    (void)cap_ms;
    (void)tail_ms;
}
bool moon_ui_panel_repaint_pending(void) { return false; }
