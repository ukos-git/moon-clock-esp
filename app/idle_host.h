/* idle_host.h -- the host-shaped legs of the device's idle ladder.
 *
 * The device's watcher (components/clock/clock_idle.c) compiles verbatim
 * into the app; what lives in idle_host.c is the host shape of the three
 * legs the device runs in actions.c (the light-sleep entry, the
 * deep-sleep countdown, the deep-sleep entry + the DPMS blank) plus the
 * trigger seam clock_idle.c calls. Declared here so live.c (the X loop)
 * and the off-board test harness link the SAME legs. */
#ifndef MOON_CLOCK_IDLE_HOST_H
#define MOON_CLOCK_IDLE_HOST_H

#include <stdbool.h>
#include <stdint.h>

/* Boot: seed the idle timeout from the store and register clock_idle.c's
   indev activity callbacks. Call after the indev exists. */
void live_idle_boot(void);

/* The once-a-second countdown check (live.c runs it from its per-second
   block): a spent deep-sleep deadline enters deep sleep. */
void live_idle_tick(void);

/* True while a deep-sleep countdown is armed (the settings screens'
   read-back; -1 deadline == never). */
bool live_idle_countdown_armed(void);

#endif /* MOON_CLOCK_IDLE_HOST_H */
