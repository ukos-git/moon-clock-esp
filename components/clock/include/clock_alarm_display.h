/**
 * @file clock_alarm_display.h
 * @brief The alarm-display maths (SHARED source: device actions.c and the
 * native app's stub both compile this ONE file).
 *
 * The home screen's alarm line shows the scheduler's next fire: the label
 * (H:MM, hour without a leading zero; "--:--" with no rule) and the weekday
 * prefix (the day abbreviation, but only when the fire is more than a day
 * out). The next-fire itself comes from two simple models -- the pomodoro's
 * every-N-minutes grid (every minute that is a multiple of N, restarting
 * at 00:00) and the fixed rule's masked-weekday search -- plus the device
 * scheduler's
 * richer rule model. All of it is pure maths over (now, rules): no esp
 * types, no libc date calls -- so the device's refresh path and the native
 * app's mirror cannot drift in the formatting or the grid maths (the app
 * mirrored both by hand once and shipped a canned "Mo 12:35" while the
 * device computed the real next fire).
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "clock_types.h"

/** Format the alarm line for "now + off_sec" seconds ahead: `label` gets
 * "H:MM" (or "--:--" when `have` is false), `prefix` the weekday
 * abbreviation of the fire's day when the fire is more than 24 h out (else
 * empty). `next_wday` is 0=Sunday..6=Saturday. */
void clock_alarm_display_format(const clock_time_t *now, long long off_sec, int next_wday, bool have, char *label,
                                size_t label_sz, char *prefix, size_t prefix_sz);

/** The pomodoro grid: the next multiple of `interval_n` (minutes) strictly
 * after `now`, as seconds ahead + that minute's weekday. False when N is
 * out of range (0 or > 1440). */
bool clock_alarm_next_pomodoro(const clock_time_t *now, int interval_n, long long *off_sec, int *next_wday);

/** The fixed rule: the next masked-weekday occurrence of H:M strictly
 * after `now` (up to 8 days out), as seconds ahead + that weekday. False
 * when the mask selects nothing. */
bool clock_alarm_next_weekday(const clock_time_t *now, int hour, int minute, uint8_t dow_mask, long long *off_sec,
                              int *next_wday);

#ifdef __cplusplus
}
#endif
