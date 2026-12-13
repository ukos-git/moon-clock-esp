/* Mars sky-event classification (mars_event.h): opposition = the cycle's
 * "full", perihelic -> super, apohelic -> micro.
 *
 * The Mars twin of moon_event.c: the same ephemeris-only classifier
 * shape (mars_geometry's eraEpv00 + eraPlan94 pair, no network), the
 * same moment test (|epoch - O| <= 18 h, O = the argmax of S . E), the
 * same moon_event_t + 5-bit signature (blood / harvest / blue are always
 * false -- Mars has no Earth-shadow eclipses and no civil-calendar
 * rules), and the same bracketed golden-section search machinery the
 * Moon's full-moon search uses (the lattice argmax is duplicated here
 * rather than exported, so moon_event.c stays literally untouched).
 *
 * THE CENSUS (the super/micro thresholds, the Moon's 60-year method):
 * a sweep of the 28 Mars oppositions 2000..2060 (the illumination
 * maxima on the OPPOSITION side -- Mars has TWO illumination maxima per
 * synodic period: the opposition AND the superior conjunction, where
 * Earth sees the fully sunlit face 2.4..2.7 AU away; the conjunctions
 * are excluded by distance, < 1.2 AU) envelopes the opposition distance
 * at
 *     55,779,991 km (2003-08-28, the perihelic close approach)
 *   .. 101,416,917 km (2027-02-19, the most apohelic)
 * The bounds sit ~1% inside the envelope (the plan's rule, the Moon's
 * "~1,000 km inside the extremes" scaled to Mars):
 *     MARS_SUPER_KM  = 56,300,000  (< lo * 1.01 = 56,337,791)
 *     MARS_MICRO_KM  = 100,400,000 (> hi * 0.99 = 100,402,748)
 * and fire, over the 60 years:
 *     super: 2003-08-28, 2050-08-14        (the two closest approaches;
 *            the next-closest, 2035-09-16 at 57,114,811 km, sits 0.81 M
 *            km above the bound -- a genuine perihelic-class tint, not
 *            a yearly one: Mars's perihelic oppositions ARE rare)
 *     micro: 2012-03-03, 2027-02-19, 2042-02-06, 2059-02-27
 *            (the four most apohelic; the next, 2044-03-11 at
 *            99,914,160 km, sits 0.49 M km below the bound)
 * The census ran against the Python twin (assets/images/moon/moon/
 * mars_astro.py, the same eraPlan94 model the C core vendors), so the
 * bounds are consistent with what the device computes; the eraPlan94
 * vs DE440 distance residual (~8,700 km worst case for the two
 * heliocentric vectors' errors) stays 13x inside the tightest margin
 * (the 2042 boundary case, 111,480 km).
 *
 * THE SEARCH SEED: the mean opposition is a LINEAR ephemeris
 * (MEAN_OPP_EPOCH + k * MARS_SYNODIC_S), but the true oppositions
 * deviate from it by up to ~41 days over 2000..2060 (the quasi-periodic
 * perihelic cycle + the orbital eccentricities -- the census intervals
 * run 764..801 days around the 779.94-day mean). The bracket is +-55
 * days (>= 14 days of margin over the worst observed deviation, and the
 * next illumination extremum -- a conjunction -- is ~390 days away, so
 * the bracket holds exactly one maximum and the objective is unimodal
 * in it). The golden section narrows it to a few lattice steps (~30
 * evaluations total, the Moon's full_moments cost class), and the
 * closing pass takes the first strict maximum on the 1-hour lattice.
 */
#include "mars_event.h"
#include "body.h" /* mars_geometry */
#include "moon.h"

#include <math.h>
#include <string.h>

#if defined(ESP_PLATFORM) || defined(CONFIG_BOARD_KNOB) /* the uisim knob build stubs these */
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#ifdef CONFIG_BOARD_KNOB
/* The knob's WDT lesson (215176b, moon_event.c): the scan yields on a
 * 20 ms wall-clock budget so IDLE never starves past the task WDT,
 * whatever the true evaluation cost. */
#define SCAN_YIELD_BUDGET_US 20000
static int64_t s_scan_next_yield;
#endif
static int s_scan_evals; /* ephemeris evaluations of the running search */

/* The mean opposition: 2025-01-16T00:00Z (a true opposition near the
 * census window's middle) + k * the mean synodic period. */
#define MEAN_OPP_EPOCH 1736985600LL
#define MARS_SYNODIC_S 67386816.0 /* 779.94 days */
/* The bracket around the mean (see the header comment: the true
 * opposition deviates by up to ~41 days; the conjunctions are ~390 days
 * away, so +-55 days holds exactly one maximum). */
#define OPP_BRACKET_S (55 * 86400)
/* The pick resolution: the opposition instant on a 1-hour lattice
 * (anchored on the query instant, like the Moon's passes were). */
#define OPP_STEP_S 3600
/* The full-moon window: |epoch - O| <= 18 h (the Moon's test, verbatim:
 * across the window the disk is at least ~98.5% illuminated... for Mars
 * the phase angle at opposition stays under ~2.6 deg even at the window
 * edge, so the disk reads full throughout). */
#define FULL_WIN_S (18 * 3600)
/* The census bounds (km, geocentric center-to-center, measured at O --
 * the opposition instant itself; see the census comment above). */
#define MARS_SUPER_KM 56300000.0
#define MARS_MICRO_KM 100400000.0

/* One ephemeris evaluation of a search (the knob yields on its budget).
 * S/E preset to zero so a failed evaluation (eraEpv00/eraPlan94 error --
 * never seen) scores 0 and can never win the argmax. */
static void scan_geometry(int64_t utc_epoch, moon_geom_t *g) {
    s_scan_evals++;
#ifdef CONFIG_BOARD_KNOB
    if (esp_timer_get_time() >= s_scan_next_yield) {
        vTaskDelay(1);
        s_scan_next_yield = esp_timer_get_time() + SCAN_YIELD_BUDGET_US;
    }
#endif
    memset(g->S, 0, sizeof(g->S));
    memset(g->E, 0, sizeof(g->E));
    mars_geometry(utc_epoch, g);
}

/* S . E at the epoch (the opposition search's objective: 1 at
 * opposition, falling off both sides -- unimodal inside the bracket). */
static double se_dot(int64_t utc_epoch) {
    moon_geom_t g;
    scan_geometry(utc_epoch, &g);
    return (double)g.S[0] * g.E[0] + (double)g.S[1] * g.E[1] + (double)g.S[2] * g.E[2];
}

/* The argmax of fn over the lattice anchor + step * i, i in [lo, hi],
 * where fn is unimodal: a golden-section search narrows the bracket to a
 * few steps (~20 evaluations for the +-55-day bracket instead of the
 * 2640 of a full grid), then the closing pass evaluates every lattice
 * point of the narrowed bracket plus one on each side (covering the
 * ~1e-7 float noise of the objective at the flat top) and takes the
 * FIRST strict maximum (ascending). The Moon's lattice_argmax minus its
 * tie-slack variant (the new-moon rule has no Mars counterpart). */
static int64_t lattice_argmax(double (*fn)(int64_t), int64_t anchor, int64_t step, int64_t lo, int64_t hi) {
    const double inv_phi = 0.6180339887498949;
    double a = (double)lo, b = (double)hi;
    double c = b - inv_phi * (b - a), d = a + inv_phi * (b - a);
    double fc = fn(anchor + step * (int64_t)llround(c));
    double fd = fn(anchor + step * (int64_t)llround(d));
    while (b - a > 4.0) {
        if (fc >= fd) { /* the maximum lies in [a, d] */
            b = d;
            d = c;
            fd = fc;
            c = b - inv_phi * (b - a);
            fc = fn(anchor + step * (int64_t)llround(c));
        } else { /* in [c, b] */
            a = c;
            c = d;
            fc = fd;
            d = a + inv_phi * (b - a);
            fd = fn(anchor + step * (int64_t)llround(d));
        }
    }
    int64_t i0 = (int64_t)floor(a) - 1, i1 = (int64_t)ceil(b) + 1;
    if (i0 < lo)
        i0 = lo;
    if (i1 > hi)
        i1 = hi;
    int64_t best_i = i0;
    double best = -2.0;
    for (int64_t i = i0; i <= i1; i++) {
        const double v = fn(anchor + step * i);
        if (v > best) {
            best = v;
            best_i = i;
        }
    }
    return anchor + step * best_i;
}

/* Floor division for the lattice bounds (the offsets go negative). */
static int64_t floor_div(int64_t a, int64_t b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

/* The true opposition nearest the mean instant `mean`: the argmax of
 * se_dot over the +-OPP_BRACKET_S bracket on the 1-hour lattice anchored
 * at t (one search, ~30 evaluations). */
static int64_t opposition_near(double mean, int64_t t) {
    const int64_t m = (int64_t)llround(mean);
    const int64_t lo = floor_div(m - OPP_BRACKET_S - t, OPP_STEP_S) + 1;
    const int64_t hi = floor_div(m + OPP_BRACKET_S - t, OPP_STEP_S);
#ifdef ESP_PLATFORM
    const int64_t t_scan = esp_timer_get_time();
#endif
#ifdef CONFIG_BOARD_KNOB
    s_scan_next_yield = esp_timer_get_time() + SCAN_YIELD_BUDGET_US;
#endif
    s_scan_evals = 0;
    const int64_t o = lattice_argmax(se_dot, t, OPP_STEP_S, lo, hi);
#ifdef ESP_PLATFORM
    /* One INFO line per search (the cached wrapper re-runs it once a
     * day) -- the bench's proof of the search's cost. */
    ESP_LOGI("mars_event", "opposition search: %d evals in %u ms", s_scan_evals,
             (unsigned)((esp_timer_get_time() - t_scan) / 1000));
#endif
    return o;
}

/* The mean opposition of cycle k (k = 0: the 2025-01-16 one). */
static double mean_opp(int64_t k) { return (double)MEAN_OPP_EPOCH + (double)k * MARS_SYNODIC_S; }

/* The opposition of the cycle whose mean is nearest t. t is within
 * 18 h of an opposition only near one of these cycles' true oppositions
 * (the nearest mean picks the right cycle: the true opposition is within
 * ~41 days of its mean, and the cycles are ~780 days apart), and the
 * is_full test only fires inside that 18 h -- so the refined O is the
 * one the moment test needs whenever it can matter. */
static int64_t nearest_opposition(int64_t t) {
    const int64_t k = (int64_t)floor(((double)t - (double)MEAN_OPP_EPOCH) / MARS_SYNODIC_S + 0.5);
    return opposition_near(mean_opp(k), t);
}

/* The day cache (the twin of moon_event.c's full_moments_cached): the
 * search result is stable within a calendar day (the 18 h boundary
 * crossing -- the only signature change a day can see -- uses the same
 * cached O), and the UI probes the classify once per minute. */
static int64_t s_o_day;  /* the utc_epoch / 86400 of the last search */
static int64_t s_o_curr; /* that search's opposition */

static int64_t opposition_cached(int64_t t) {
    const int64_t day = t / 86400;
    if (day != s_o_day) {
        s_o_curr = nearest_opposition(t);
        s_o_day = day;
    }
    return s_o_curr;
}

void mars_event_classify(int64_t utc_epoch, moon_event_t *ev) {
    memset(ev, 0, sizeof *ev);
    const int64_t o = opposition_cached(utc_epoch);
    const bool is_full = (utc_epoch > o - FULL_WIN_S) && (utc_epoch < o + FULL_WIN_S);
    if (!is_full)
        return; /* an ordinary day: every flag false (byte-identical to
                 * the pre-event bake when the UI bakes an all-false
                 * event as NULL) */
    /* Super/micro at the opposition instant O itself (the 18 h window's
     * distance can drift; the thresholds are meant at opposition). One
     * extra ephemeris evaluation. */
    moon_geom_t go;
    scan_geometry(o, &go);
    ev->super_moon = (go.distance_km < MARS_SUPER_KM);
    ev->micro_moon = (go.distance_km > MARS_MICRO_KM);
}

int64_t mars_opposition_before(int64_t utc_epoch) {
    const int64_t t = utc_epoch;
    /* The NEAREST mean cycle (not the Moon's floor-at-or-before: the
     * true opposition deviates from its mean by up to ~41 days, so t can
     * sit between the previous cycle's true opposition and this cycle's
     * mean -- floor would seed the wrong cycle and miss the one that
     * already happened). The last opposition before t is then exactly
     * one of two: this cycle's (if it already precedes t) or the previous
     * cycle's (guaranteed to precede t: its mean is ~780 days back, its
     * deviation ~41 days, and t is within ~390 days of this cycle's
     * mean). */
    const int64_t k = (int64_t)floor(((double)t - (double)MEAN_OPP_EPOCH) / MARS_SYNODIC_S + 0.5);
    int64_t o = opposition_near(mean_opp(k), t);
    if (o < t)
        return o;
    return opposition_near(mean_opp(k - 1), t);
}
