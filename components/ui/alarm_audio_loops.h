/**
 * @file alarm_audio_loops.h
 * @brief The baked alarm-loop synthesis + the sound-name table (SHARED
 * source: the device codec path and the native app compile this ONE file).
 *
 * The alarm sounds are pure tone synthesis over a 1 s mono s16 grid at
 * 22050 Hz -- no device types anywhere in the maths. The device streams the
 * result through its I2S codec (components/ui/alarm_audio.c); the native
 * Linux app (app/audio_host.c) mirrors the result into a WAV and hands it
 * to a sound player instead. Both compile THIS unit, so a loop edit can
 * never land on one side and drift on the other -- the class of drift the
 * hand-kept mirror had (the app silently missing a newly added loop).
 *
 * The name table lives here too for the same reason: the settings roller's
 * labels are the device's list verbatim.
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "alarm_audio.h"

#define ALARM_LOOP_SAMPLE_RATE 22050 /* the BSP's bsp_audio_init default (mono 16-bit) */
#define ALARM_LOOP_MS 1000           /* one loop of any sound */
#define ALARM_LOOP_SAMPLES (ALARM_LOOP_SAMPLE_RATE * ALARM_LOOP_MS / 1000) /* 22050 */

/** The selectable sounds' display names (ALARM_SOUND_COUNT entries, the
 * settings roller's list; index-validated by alarm_audio_name). */
extern const char *const alarm_audio_names[ALARM_SOUND_COUNT];

/** Fill `loops` (ALARM_SOUND_COUNT x ALARM_LOOP_SAMPLES samples, mono s16)
 * with the baked loops. Pure synthesis -- no I/O, no state. */
void alarm_audio_loops_fill(int16_t *loops);

#ifdef __cplusplus
}
#endif
