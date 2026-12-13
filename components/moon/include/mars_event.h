/* Mars sky-event classification (multi-body plan, Phase 3).
 *
 * The Mars mirror of moon_event.h's classifier, reusing the SAME
 * moon_event_t + the 5-bit moon_event_signature + the existing
 * super/micro tint LUTs (no new tints): an opposition is the cycle's
 * "full" (the same moment test, |epoch - O| <= 18 h, O = the argmax of
 * S . E); a perihelic opposition sets the super_moon bit, an apohelic
 * one the micro_moon bit. blood / harvest / blue are ALWAYS false for
 * Mars (no eclipses as seen from Earth, no civil-calendar rules -- the
 * Mars cycle is 780 days, not a month).
 *
 * The thresholds come from the Moon's 60-year census method (a sweep of
 * the oppositions 2000..2060, bounds ~1% inside the distance envelope);
 * see core/mars_event.c for the envelope, the bounds and exactly which
 * oppositions fire. The searches are bracketed golden-section scans
 * around the MEAN opposition (the Mars twin of moon_event.c's mean-
 * lunation seeding), with the same day-cache + core-1-scan discipline
 * (the UI's moon_event_classify_here dispatches by body).
 */
#ifndef MARS_EVENT_H
#define MARS_EVENT_H

#include "moon_event.h" /* moon_event_t + moon_event_signature */
#include <stdint.h>

/** Classify the UTC instant (see the header comment + core/mars_event.c).
 * Cheap per call once the day cache is warm: one opposition search per
 * calendar day (the twin of moon_event_classify's full_moments cache) +
 * the geometry evals. Never on the LVGL task with a cold day cache --
 * the UI's classify_here guards it exactly like the Moon's. */
void mars_event_classify(int64_t utc_epoch, moon_event_t *ev);

/** The last opposition strictly before utc_epoch: the cycle's
 * illumination maximum, the TF cache-floor anchor (the twin of
 * moon_new_moon_before, which the Moon's cache policy calls). A
 * bracketed golden-section search around the mean opposition, ~30-60
 * ephemeris evaluations; memoized by the caller (the floor only moves
 * at an opposition crossing, ~780 days apart). Returns -1 only if no
 * evaluation succeeded. */
int64_t mars_opposition_before(int64_t utc_epoch);

#endif /* MARS_EVENT_H */
