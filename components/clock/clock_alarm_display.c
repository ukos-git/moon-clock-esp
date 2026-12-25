/**
 * @file clock_alarm_display.c
 * @brief The alarm-display maths (SHARED source; see clock_alarm_display.h).
 *
 * Pure civil-date arithmetic (Howard Hinnant's days_from_civil weekday
 * form) so the unit compiles on the device AND on the host without libc
 * date calls; the device's refresh path feeds it the scheduler's next fire,
 * the native app feeds it the two simple rule models. Civil seconds, not
 * wall-clock seconds across a DST shift -- the same approximation the
 * device's scheduler grid already makes.
 */

#include <stdio.h>

#include "clock_alarm_display.h"

/* 1970-01-01 was a Thursday (wday 4). */
static long long days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;                                  // [0, 399]
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; // [0, 365]
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;          // [0, 146096]
    return era * 146097 + doe - 719468;
}

static int weekday_of_days(long long days) {
    int w = (int)((days + 4) % 7);
    if (w < 0)
        w += 7;
    return w;
}

static const char *const s_day_abbr[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};

void clock_alarm_display_format(const clock_time_t *now, long long off_sec, int next_wday, bool have, char *label,
                                size_t label_sz, char *prefix, size_t prefix_sz) {
    if (prefix && prefix_sz)
        prefix[0] = 0;
    if (!label || !label_sz)
        return;
    if (!have) {
        snprintf(label, label_sz, "--:--");
        return;
    }
    const long long now_s = (long long)now->hour * 3600 + now->minute * 60 + now->second;
    const long long total = now_s + off_sec;
    const int nh = (int)((total % 86400) / 3600);
    const int nm = (int)((total % 3600) / 60);
    snprintf(label, label_sz, "%d:%02d", nh, nm); /* the hour drops its leading zero */
    if (off_sec > 86400 && next_wday >= 0 && next_wday < 7 && prefix && prefix_sz)
        snprintf(prefix, prefix_sz, "%s", s_day_abbr[next_wday]);
}

bool clock_alarm_next_pomodoro(const clock_time_t *now, int interval_n, long long *off_sec, int *next_wday) {
    if (!now || !off_sec || interval_n <= 0 || interval_n > 1440)
        return false;
    const long long key = (long long)now->hour * 60 + now->minute;
    const long long k = (key / interval_n + 1) * interval_n; /* strictly after this minute */
    *off_sec = (k >= 1440) ? (k - 1440 - key) * 60 + 86400 : (k - key) * 60;
    if (next_wday) {
        int w = weekday_of_days(days_from_civil(now->year, now->month, now->day));
        if (*off_sec >= 86400)
            w = (w + 1) % 7;
        *next_wday = w;
    }
    return true;
}

bool clock_alarm_next_weekday(const clock_time_t *now, int hour, int minute, uint8_t dow_mask, long long *off_sec,
                              int *next_wday) {
    if (!now || !off_sec || dow_mask == 0)
        return false;
    const long long base_days = days_from_civil(now->year, now->month, now->day);
    const long long now_s = (long long)now->hour * 3600 + now->minute * 60 + now->second;
    const long long rule_s = (long long)hour * 3600 + minute * 60;
    for (int d = 0; d < 8; d++) {
        const long long off = (long long)d * 86400 + rule_s - now_s;
        if (off <= 0)
            continue; /* today's fire already past (or happening now): the NEXT one */
        const int w = weekday_of_days(base_days + d);
        if (!(dow_mask & (1 << w)))
            continue;
        *off_sec = off;
        if (next_wday)
            *next_wday = w;
        return true;
    }
    return false;
}
