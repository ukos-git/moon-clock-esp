/* Host round-trip test for components/clock/settings_store.c: every key
 * of settings.txt (eight) is set to a non-default value, saved, scrambled in
 * memory, loaded back and compared. A save format whose lines disagree
 * with its argument order (the 2026-12-01 bug) fails here.
 *
 * The store is compiled into this TU (with SETTINGS_PATH pointed at a temp
 * file) so the test can scramble the static fields between save and load.
 *
 * Build + run: host_sim/CMakeLists.txt target settings_test (ctest). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_path[64];
#define SETTINGS_PATH g_path
#define CONFIG_CLOCK_DEFAULT_TIMEZONE "Europe/Berlin"

#include "../components/clock/settings_store.c"

static int failures;

#define CHECK_EQ(what, got, want)                                                                                      \
    do {                                                                                                               \
        long g_ = (long)(got), w_ = (long)(want);                                                                      \
        if (g_ != w_) {                                                                                                \
            fprintf(stderr, "FAIL %s: got %ld, want %ld\n", what, g_, w_);                                             \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void scramble(void) {
    s_idle_timeout_sec = 999;
    s_deep_sleep_countdown_sec = 998;
    s_idle_timeout_enable = !s_idle_timeout_enable;
    s_deep_sleep_countdown_enable = !s_deep_sleep_countdown_enable;
    strcpy(s_timezone, "scrambled");
    s_alarm_sound_id = 0;
    s_display_rotation_deg = 0;
    strcpy(s_body, "junk"); /* s_body[8]: an invalid value that fits */
}

/* One save/load round trip with the given values. */
static void round_trip(uint32_t idle, uint32_t countdown, bool idle_en, bool countdown_en, const char *tz, int sound,
                       int rot, const char *body) {
    s_idle_timeout_sec = idle;
    s_deep_sleep_countdown_sec = countdown;
    s_idle_timeout_enable = idle_en;
    s_deep_sleep_countdown_enable = countdown_en;
    snprintf(s_timezone, sizeof(s_timezone), "%s", tz);
    s_alarm_sound_id = sound;
    s_display_rotation_deg = rot;
    snprintf(s_body, sizeof(s_body), "%s", body);

    if (settings_store_save() != ESP_OK) {
        fprintf(stderr, "FAIL save\n");
        failures++;
        return;
    }
    scramble();
    if (settings_store_load() != ESP_OK) {
        fprintf(stderr, "FAIL load\n");
        failures++;
        return;
    }
    CHECK_EQ("idle_timeout_sec", settings_idle_timeout_sec(), idle);
    CHECK_EQ("deep_sleep_countdown_sec", settings_deep_sleep_countdown_sec(), countdown);
    CHECK_EQ("idle_timeout_enable", settings_idle_timeout_enable(), idle_en);
    CHECK_EQ("deep_sleep_countdown_enable", settings_deep_sleep_countdown_enable(), countdown_en);
    if (strcmp(settings_timezone(), tz) != 0) {
        fprintf(stderr, "FAIL timezone: got %s, want %s\n", settings_timezone(), tz);
        failures++;
    }
    CHECK_EQ("alarm_sound_id", settings_alarm_sound_id(), sound);
    CHECK_EQ("display_rotation_deg", settings_display_rotation_deg(), rot);
    if (strcmp(settings_body(), body) != 0) {
        fprintf(stderr, "FAIL body: got %s, want %s\n", settings_body(), body);
        failures++;
    }
}

/* The body key's validation: an unknown value falls back to the Moon. */
static void body_validation(void) {
    settings_set_body("mars");
    if (strcmp(settings_body(), "mars") != 0) {
        fprintf(stderr, "FAIL set_body(mars)\n");
        failures++;
    }
    settings_set_body("venus"); /* unknown: ignored */
    if (strcmp(settings_body(), "mars") != 0) {
        fprintf(stderr, "FAIL set_body(venus) not ignored\n");
        failures++;
    }
    settings_set_body(NULL); /* ignored */
    if (strcmp(settings_body(), "mars") != 0) {
        fprintf(stderr, "FAIL set_body(NULL) not ignored\n");
        failures++;
    }
    strcpy(s_body, "venus"); /* a hand-edited file: load-time fallback */
    snprintf(g_path, sizeof(g_path), "/tmp/settings_test_body_%d.txt", (int)getpid());
    FILE *f = fopen(g_path, "w");
    fprintf(f, "body = venus\n");
    fclose(f);
    /* The load reads SETTINGS_PATH (g_path) -- point it at the bad file. */
    settings_store_load();
    if (strcmp(settings_body(), "moon") != 0) {
        fprintf(stderr, "FAIL body=venus did not fall back to moon: %s\n", settings_body());
        failures++;
    }
    unlink(g_path);
}

int main(void) {
    snprintf(g_path, sizeof(g_path), "/tmp/settings_test_%d.txt", (int)getpid());
    /* Two value sets with every flag flipped between them, the two
     * timeouts different from each other and from the 60 s defaults,
     * and the body on the non-default side in one set (mars) and the
     * default in the other. */
    round_trip(300, 1200, false, true, "America/New_York", 3, 270, "mars");
    round_trip(1800, 120, true, false, "Asia/Tokyo", 1, 45, "moon");
    body_validation();
    unlink(g_path);
    if (failures) {
        fprintf(stderr, "settings_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("settings_test: all keys round-trip\n");
    return 0;
}
