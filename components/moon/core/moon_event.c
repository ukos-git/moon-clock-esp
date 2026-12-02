/* Sky-event classification (moon_event.h): harvest / blue / super /
 * micro / blood, from the cheap ephemeris + the civil calendar.
 *
 * Pure C + the same eraEpv00 + eraMoon98 pair moon_geometry uses --
 * no network, no libm beyond math.h, so the device and the host
 * simulator run the exact same code. The civil date comes from an
 * integer-only epoch->YMD conversion (Hinnant's days_from_civil)
 * because the newlib device libc does not guarantee timegm.
 */
#include "moon_event.h"
#include "erfa.h" /* eraEpv00, eraMoon98 (vendored, public domain) */
#include "moon.h"
#include "moon_consts.h"

#include <math.h>
#include <string.h>

#if defined(ESP_PLATFORM) || defined(CONFIG_BOARD_KNOB) /* the uisim knob build stubs these */
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
#ifdef CONFIG_BOARD_KNOB
/* The knob classifies on its producer tasks directly (sweep start + the
 * swap task's day probe); the clocks offload the scan to a worker
 * (215176b). The scan needs those tasks to yield or IDLE starves past
 * the task WDT (bench: TG1WDT reset 5 s into the boot sweep). The
 * evaluations yield on a 20 ms wall-clock budget, so the cadence is
 * right whatever the true evaluation cost (bench 2026-11-11: a fixed
 * every-32 count still starved IDLE1). */
#define SCAN_YIELD_BUDGET_US 20000
static int64_t s_scan_next_yield;
#endif
static int s_scan_evals; /* ephemeris evaluations of the running search */

/* TT - UTC in the 2017..2035 range (no leap second in that window) --
 * the same pair moon_astro.c uses. */
#define TT_OFF_S 69.184

/* Full-moon day: |t - F| <= FULL_WIN_S, where F = the exact opposition
 * (the argmax of S . E, the minimum phase angle). A literal "S . E >
 * 0.999" (phase angle < 2.56 deg) NEVER fires when the full moon's
 * ecliptic latitude exceeds 2.56 deg -- at opposition the phase angle
 * IS the Moon's ecliptic latitude (up to 5.15 deg, S . E down to
 * 0.996) -- so a dot-product threshold would silently lose roughly half
 * of all full moons (and their harvest / blue / super colors). Across
 * the 18 h window the disk is at least ~98.5% illuminated (phase angle
 * up to 5.15 deg + 0.52 deg/h * 18 h), i.e. it reads full to the eye. */
#define FULL_WIN_S (18 * 3600)
/* Super-/micromoon distance bounds (km, geocentric center-to-center,
 * measured at F -- the full-moon instant itself). The 60-year census
 * (2000..2060, all 742 full moons) envelopes the full-moon distance
 * at 356,431 .. 406,528 km (closest at the 2052-12-06 full moon,
 * farthest at 2014-01-16), so the naive perigee/apogee bounds
 * (356,500 / 406,700) would fire at most ONCE in 60 years -- dead
 * code. These bounds sit ~1,000 km inside the observed extremes,
 * capturing the most extreme ~1-in-12 full moons (60 super / 61 micro
 * in 60 yr, roughly one per year): the super color for the closest
 * full moons, the micro for the farthest. */
#define SUPER_KM 357500.0
#define MICRO_KM 405500.0
/* Harvest window: the civil dates Sep 22 .. Oct 23 (the full moon
 * closest to the autumn equinox, the deterministic civil rule). */
/* The searches seed on the MEAN lunation (Meeus, Astronomical Algorithms
 * ch. 49): the mean new moon of 2000-01-06 18:14 UTC and the mean
 * synodic month. A true new or full moon leads or lags its mean instant
 * by at most ~0.6 d (the Moon's and the Sun's equations of centre), so a
 * +-1.5 d bracket around the mean always holds the true extremum, and
 * inside it S . E (full) and the illuminated fraction (new) are
 * unimodal. scan_test (host_sim) checks the bracket and the picks
 * against the old exhaustive grid scans. */
#define MEAN_NEW_MOON_EPOCH 947182440LL /* 2000-01-06T18:14:00Z */
#define SYNODIC_S (29.530588853 * 86400.0)
#define BRACKET_S (36 * 3600)
/* Pick resolution: the full-moon instant F on a 10 min lattice, the new
 * moon on 20 min (the resolutions of the old fine passes; both lattices
 * are anchored on the query instant, like those passes were). */
#define FULL_STEP_S 600
#define NEW_STEP_S 1200
/* The new moon's tie rule (the old pass's `illum < best - 1e-6f`). */
#define NEW_TIE_SLACK 1e-6

/* UTC epoch seconds -> civil (year, month, day), UTC. Howard Hinnant's
 * days_from_civil, integer-only (no TZ, no timegm). */
static void civil_from_epoch(int64_t epoch, int *y, int *m, int *d) {
    int64_t z = epoch / 86400 + 719468; /* days since 1970-01-01 -> days since 0000-03-01 */
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;                                      /* [0, 146097) */
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; /* [0, 400) */
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);               /* [0, 365] */
    int64_t mp = (5 * doy + 2) / 153;                                    /* [0, 12) */
    int64_t dd = doy - (153 * mp + 2) / 5 + 1;                           /* [1, 31] */
    int64_t mm = mp + (mp < 10 ? 3 : -9);                                /* [1, 12] */
    /* Jan and Feb (mp 0/1) are the 11th/12th months of the YEAR that
     * started on March 1, so the civil year is one less than the era
     * year for those two months (Hinnant's `+ (m <= 2)`). */
    *y = (int)(yoe + era * 400 + (mm <= 2));
    *m = (int)mm;
    *d = (int)dd;
}

/* One ephemeris evaluation of a search (the knob yields on its budget). */
static void scan_geometry(int64_t utc_epoch, moon_geom_t *g) {
    s_scan_evals++;
#ifdef CONFIG_BOARD_KNOB
    if (esp_timer_get_time() >= s_scan_next_yield) {
        vTaskDelay(1);
        s_scan_next_yield = esp_timer_get_time() + SCAN_YIELD_BUDGET_US;
    }
#endif
    moon_geometry(utc_epoch, g);
}

/* S . E at the epoch (the full-moon search's objective: 1 at opposition). */
static double se_dot(int64_t utc_epoch) {
    moon_geom_t g;
    scan_geometry(utc_epoch, &g);
    return (double)g.S[0] * g.E[0] + (double)g.S[1] * g.E[1] + (double)g.S[2] * g.E[2];
}

/* The darkness at the epoch (the new-moon search's objective: the
 * negated illuminated fraction, so both searches maximise). illum is
 * preset so a failed evaluation (never seen) can never win. */
static double darkness(int64_t utc_epoch) {
    moon_geom_t g;
    g.illum = 1.0f;
    scan_geometry(utc_epoch, &g);
    return -(double)g.illum;
}

/* The argmax of fn over the lattice anchor + step * i, i in [lo, hi],
 * where fn is unimodal. A golden-section search narrows the bracket to
 * a few steps (~10 evaluations for the 3-day bracket instead of the
 * 433 / 217 of a full grid); the closing pass then evaluates every
 * lattice point of the bracket plus one on each side and applies the
 * old fine pass's own tie rule, so the pick is the grid scan's:
 *   slack == 0: ascending, the FIRST strict maximum (the full moon);
 *   slack  > 0: descending, a later point is replaced only by one more
 *               than `slack` better (the new moon's 1e-6 rule).
 * The extra point on each side covers the ~1e-7 float noise of the
 * objective, which can swap the two samples at the very top. */
static int64_t lattice_argmax(double (*fn)(int64_t), int64_t anchor, int64_t step, int64_t lo, int64_t hi,
                              double slack) {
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
    int64_t best_i = (slack > 0.0) ? i1 : i0;
    double best = -2.0;
    if (slack > 0.0) {
        for (int64_t i = i1; i >= i0; i--) {
            const double v = fn(anchor + step * i);
            if (v > best + slack) {
                best = v;
                best_i = i;
            }
        }
    } else {
        for (int64_t i = i0; i <= i1; i++) {
            const double v = fn(anchor + step * i);
            if (v > best) {
                best = v;
                best_i = i;
            }
        }
    }
    return anchor + step * best_i;
}

/* Floor division for the lattice bounds (the offsets go negative). */
static int64_t floor_div(int64_t a, int64_t b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

/* The true extremum near the mean instant `mean` (UTC epoch s): fn's
 * argmax over the +-BRACKET_S bracket on the step lattice anchored at t. */
static int64_t refine_near(double (*fn)(int64_t), int64_t t, int64_t step, double mean, double slack) {
    const int64_t m = (int64_t)llround(mean);
    const int64_t lo = floor_div(m - BRACKET_S - t, step) + 1;
    const int64_t hi = floor_div(m + BRACKET_S - t, step);
    return lattice_argmax(fn, t, step, lo, hi, slack);
}

/* The mean full moon of lunation k (k = 0: the one after the reference
 * new moon). */
static double mean_full(int64_t k) { return (double)MEAN_NEW_MOON_EPOCH + ((double)k + 0.5) * SYNODIC_S; }

/* The exact opposition (F) closest to t and the full moon before it
 * (F_prev) -- the blue-moon test's "previous full moon". (F_prev, not
 * "the full moon before the instant t": t is within 18 h of F, and a
 * month holds at most two full moons, so the 2nd-of-the-month test is
 * exact on F_prev.)
 *
 * The nearest MEAN full moon k picks the candidate; the true one is
 * within ~0.6 d of it, so when t sits near the midpoint between two
 * full moons the neighbour on t's side can be the nearer TRUE one and
 * is refined too. F_prev is the previous lunation's peak. Each peak is
 * one bracketed search (~15 evaluations), so the whole call costs
 * ~30-45 evaluations instead of the ~460 of the old 60-day 6 h grid +
 * 73-sample fine passes. */
static void full_moments(int64_t t, int64_t *f, int64_t *f_prev) {
#ifdef ESP_PLATFORM
    const int64_t t_scan = esp_timer_get_time();
#endif
#ifdef CONFIG_BOARD_KNOB
    s_scan_next_yield = esp_timer_get_time() + SCAN_YIELD_BUDGET_US;
#endif
    s_scan_evals = 0;
    int64_t k = (int64_t)floor(((double)t - mean_full(0)) / SYNODIC_S + 0.5);
    int64_t F = refine_near(se_dot, t, FULL_STEP_S, mean_full(k), 0.0);
    /* The neighbour on t's side: its true peak is at least
     * |mean - t| - BRACKET_S away, so it can only be nearer when that
     * bound beats the refined distance. */
    const int64_t side = (t >= F) ? 1 : -1;
    const double dist = (double)((t >= F) ? t - F : F - t);
    const double nb_mean = mean_full(k + side);
    const double nb_bound = ((nb_mean > (double)t) ? nb_mean - (double)t : (double)t - nb_mean) - BRACKET_S;
    if (nb_bound < dist) {
        const int64_t Fn = refine_near(se_dot, t, FULL_STEP_S, nb_mean, 0.0);
        const int64_t dn = (t >= Fn) ? t - Fn : Fn - t;
        if ((double)dn < dist || ((double)dn == dist && Fn < F)) {
            F = Fn;
            k += side;
        }
    }
    *f = F;
    *f_prev = refine_near(se_dot, t, FULL_STEP_S, mean_full(k - 1), 0.0);
#ifdef ESP_PLATFORM
    /* One INFO line per calendar day (the cached wrapper re-runs the
     * search once a day) -- the bench's proof of the search's cost. */
    ESP_LOGI("moon_event", "full_moments: %d evals in %u ms", s_scan_evals,
             (unsigned)((esp_timer_get_time() - t_scan) / 1000));
#endif
}

int64_t moon_new_moon_before(int64_t utc_epoch) {
#ifdef ESP_PLATFORM
    const int64_t t_scan = esp_timer_get_time();
#endif
#ifdef CONFIG_BOARD_KNOB
    s_scan_next_yield = esp_timer_get_time() + SCAN_YIELD_BUDGET_US;
#endif
    s_scan_evals = 0;
    const int64_t t = utc_epoch;
    /* The latest mean new moon at or before t; the true one of the NEXT
     * lunation can still precede t (it leads its mean by up to ~0.6 d),
     * and the true one of lunation k can follow t. */
    const int64_t k = (int64_t)floor(((double)t - (double)MEAN_NEW_MOON_EPOCH) / SYNODIC_S);
    int64_t best = -1;
    for (int64_t j = k + 1; j >= k - 1 && best < 0; j--) {
        const double mean = (double)MEAN_NEW_MOON_EPOCH + (double)j * SYNODIC_S;
        if (mean - BRACKET_S >= (double)t)
            continue; /* the whole bracket lies after t */
        const int64_t n = refine_near(darkness, t, NEW_STEP_S, mean, NEW_TIE_SLACK);
        if (n < t)
            best = n;
    }
#ifdef ESP_PLATFORM
    ESP_LOGI("moon_event", "new moon before: %d evals in %u ms", s_scan_evals,
             (unsigned)((esp_timer_get_time() - t_scan) / 1000));
#endif
    return best;
}

/* The full_moments search (~30-45 ephemeris evaluations) is the only
 * expensive step of the classify; its RESULT is stable within a
 * calendar day (the 18 h boundary crossing -- the only signature change
 * a day can see -- uses the same cached F). The device probes the
 * classify once per minute (moon_ui_day_tick, LVGL task) and the sweep /
 * orbit / dusk tasks classify their own epochs from a second core, so
 * the scan runs once per day and the rest of the day reuses it. (A torn
 * 64-bit read of s_f_* between the two cores can only make one probe see
 * a wrong full-moon instant for one minute -- the next probe re-reads;
 * the worst case is one extra re-bake, which self-corrects.) */
static int64_t s_f_day;  /* the utc_epoch / 86400 of the last scan */
static int64_t s_f_curr; /* that scan's F */
static int64_t s_f_prev; /* that scan's F_prev (-1 if unknown) */

static void full_moments_cached(int64_t t, int64_t *f, int64_t *f_prev) {
    const int64_t day = t / 86400;
    if (day != s_f_day) {
        full_moments(t, &s_f_curr, &s_f_prev);
        s_f_day = day;
    }
    *f = s_f_curr;
    *f_prev = s_f_prev;
}

void moon_event_classify(int64_t utc_epoch, moon_event_t *ev) {
    memset(ev, 0, sizeof *ev);
    moon_geom_t g;
    moon_geometry(utc_epoch, &g);
    int64_t f, f_prev;
    full_moments_cached(utc_epoch, &f, &f_prev);
    const bool is_full = (utc_epoch > f - FULL_WIN_S) && (utc_epoch < f + FULL_WIN_S);
    if (!is_full) {
        /* Only the blood test is meaningful off a full moon (an eclipse
         * can start hours before the full-moon window opens); keep it. */
        ev->harvest = ev->blue = ev->super_moon = ev->micro_moon = false;
    } else {
        int y, mo, d;
        civil_from_epoch(f, &y, &mo, &d); /* the full moon's own civil date (stable
                                             across the whole 18 h window) */
        ev->harvest = (mo == 9 && d >= 22) || (mo == 10 && d <= 23);
        ev->blue = false;
        if (f_prev >= 0) {
            int py, pm, pd;
            civil_from_epoch(f_prev, &py, &pm, &pd);
            ev->blue = (py == y) && (pm == mo); /* the 2nd full moon of the month */
        }
        /* Super/micro at the full-moon instant F itself (the 18 h
         * window's distance can drift a few hundred km; the thresholds
         * are meant at opposition). One extra ephemeris evaluation. */
        moon_geom_t gf;
        moon_geometry(f, &gf);
        ev->super_moon = (gf.distance_km < SUPER_KM);
        ev->micro_moon = (gf.distance_km > MICRO_KM);
    }

    /* Blood: is the Moon's center inside the Earth's shadow cone at the
     * epoch? The axis geometry (moon_astro fills these from the exact
     * geocentric Sun/Moon positions, not the Moon-centric -S): the
     * umbra cone's axis passes through g.shadow_off (the closest point
     * of the axis, body frame, meters from the Moon's center) in the
     * unit direction g.shadow_dir; the cone radii at the axis
     * coordinate a (m from the Earth) are linear (see moon_event.h). */
    /* The Moon center's axial coordinate a (m from the Earth) = mg . s,
     * filled by moon_astro from the exact geocentric positions. (The
     * tempting shadow_off . shadow_dir is ~0 BY CONSTRUCTION -- shadow_off
     * is the axis's closest point to the Moon center, hence perpendicular
     * to the axis -- so it is not the axis coordinate.) */
    const double a = (double)g.off_ax;
    const double off2 = (double)g.shadow_off[0] * g.shadow_off[0] + (double)g.shadow_off[1] * g.shadow_off[1] +
                        (double)g.shadow_off[2] * g.shadow_off[2];
    const double off = sqrt(off2);
    const double tip = (double)MOON_EV_UMBRA_TIP_M;
    double ru = MOON_EV_EARTH_R_M * (1.0 - a / tip);
    if (ru < 0.0)
        ru = 0.0;
    const double rp = MOON_EV_EARTH_R_M + a * MOON_EV_PENUMBRA_SLOPE;
    ev->blood = off < rp; /* the center in the penumbra = any eclipse phase */
    if (ev->blood) {
        ev->shadow_dir[0] = g.shadow_dir[0];
        ev->shadow_dir[1] = g.shadow_dir[1];
        ev->shadow_dir[2] = g.shadow_dir[2];
        ev->shadow_off[0] = g.shadow_off[0];
        ev->shadow_off[1] = g.shadow_off[1];
        ev->shadow_off[2] = g.shadow_off[2];
        ev->off_ax = (float)a;
    }
}
