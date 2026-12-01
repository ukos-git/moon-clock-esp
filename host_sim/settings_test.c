/* Host round-trip test for components/clock/settings_store.c: every key
 * of settings.txt is set to a non-default value, saved, scrambled in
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
    s_boot_anim_enable = !s_boot_anim_enable;
    s_dusk_anim_enable = !s_dusk_anim_enable;
    strcpy(s_timezone, "scrambled");
    s_alarm_sound_id = 0;
    s_display_rotation_deg = 0;
}

/* One save/load round trip with the given values. */
static void round_trip(uint32_t idle, uint32_t countdown, bool idle_en, bool countdown_en, bool boot, bool dusk,
                       const char *tz, int sound, int rot) {
    s_idle_timeout_sec = idle;
    s_deep_sleep_countdown_sec = countdown;
    s_idle_timeout_enable = idle_en;
    s_deep_sleep_countdown_enable = countdown_en;
    s_boot_anim_enable = boot;
    s_dusk_anim_enable = dusk;
    snprintf(s_timezone, sizeof(s_timezone), "%s", tz);
    s_alarm_sound_id = sound;
    s_display_rotation_deg = rot;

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
    CHECK_EQ("boot_anim_enable", settings_boot_anim_enable(), boot);
    CHECK_EQ("dusk_anim_enable", settings_dusk_anim_enable(), dusk);
    if (strcmp(settings_timezone(), tz) != 0) {
        fprintf(stderr, "FAIL timezone: got %s, want %s\n", settings_timezone(), tz);
        failures++;
    }
    CHECK_EQ("alarm_sound_id", settings_alarm_sound_id(), sound);
    CHECK_EQ("display_rotation_deg", settings_display_rotation_deg(), rot);
}

int main(void) {
    snprintf(g_path, sizeof(g_path), "/tmp/settings_test_%d.txt", (int)getpid());
    /* Two value sets with every flag flipped between them, and the two
     * timeouts different from each other and from the 60 s defaults. */
    round_trip(300, 1200, false, true, false, true, "America/New_York", 3, 270);
    round_trip(1800, 120, true, false, true, false, "Asia/Tokyo", 1, 45);
    unlink(g_path);
    if (failures) {
        fprintf(stderr, "settings_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("settings_test: all keys round-trip\n");
    return 0;
}
