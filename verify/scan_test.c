/* The lunation searches against the exhaustive grid scans they replaced.
 *
 * moon_event.c finds the full-moon instants (full_moments) and the last
 * new moon (moon_new_moon_before) with a bracketed golden-section search
 * seeded on the mean lunation. This test keeps verbatim copies of the
 * old scans -- the 60-day 6 h grid + 10 min fine pass for F / F_prev and
 * the 29.5-day 6 h grid + 20 min pass for the new moon -- and compares
 * the two over a long run of query instants:
 *
 *   - F must match exactly (the same 10 min lattice point); F_prev too
 *     wherever the old scan found one (it missed a peak in the window's
 *     first 6 h and returned -1; the search always finds it).
 *   - The new moon must land within one 20 min step of the old pick and
 *     strictly before the query instant -- except where the old scan
 *     returned the PREVIOUS lunation: its grid began 6 h before the
 *     query (a new moon in those hours was missed), and it took the
 *     darkest sample of a 29.53-day window (two new moons in it: the
 *     darker, older one won). There the search's pick must be one
 *     lunation later, within 12 h of the query, and a local minimum.
 *   - Every true extremum must sit well inside the +-1.5 d bracket
 *     around its mean instant.
 *
 * moon_event.c is compiled INTO this file (its statics are the subject),
 * so the build links the rest of the core without it.
 *
 * Usage: scan_test [samples]   (default 400, spread over 2000..2060)
 */
#include "../components/moon/core/moon_event.c"

#include <stdio.h>
#include <stdlib.h>

/* ---- the old scans, verbatim (minus the knob-only yields) ---------- */

#define OLD_COARSE_S (6 * 3600)
#define OLD_FINE_S 600
#define OLD_FINE_WIN_S (6 * 3600)

static double old_se_dot(int64_t utc_epoch) {
    moon_geom_t g;
    moon_geometry(utc_epoch, &g);
    return (double)g.S[0] * g.E[0] + (double)g.S[1] * g.E[1] + (double)g.S[2] * g.E[2];
}

static int64_t old_se_argmax(int64_t t0) {
    int64_t best_t = t0;
    double best = -2.0;
    for (int64_t dt = -OLD_FINE_WIN_S; dt <= OLD_FINE_WIN_S; dt += OLD_FINE_S) {
        const double v = old_se_dot(t0 + dt);
        if (v > best) {
            best = v;
            best_t = t0 + dt;
        }
    }
    return best_t;
}

static void old_full_moments(int64_t t, int64_t *f, int64_t *f_prev) {
    int64_t peaks[4];
    int n = 0;
    const int64_t lo = t - 45LL * 86400;
    const int64_t hi = t + 15LL * 86400;
    double v0 = -2.0;
    double v1 = -2.0;
    int64_t t1 = lo - OLD_COARSE_S;
    for (int64_t tt = lo; tt <= hi && n < 4; tt += OLD_COARSE_S) {
        const double v = old_se_dot(tt);
        if (v1 > v0 && v1 >= v) {
            const int64_t F = old_se_argmax(t1);
            if (old_se_dot(F) > 0.9)
                peaks[n++] = F;
        }
        v0 = v1;
        v1 = v;
        t1 = tt;
    }
    int bi = 0;
    double bd = 1e18;
    for (int i = 0; i < n; i++) {
        const double d = peaks[i] > t ? (double)(peaks[i] - t) : (double)(t - peaks[i]);
        if (d < bd) {
            bd = d;
            bi = i;
        }
    }
    *f = peaks[bi];
    *f_prev = (bi > 0) ? peaks[bi - 1] : -1;
}

static int64_t old_new_moon_epoch(int64_t utc_epoch) {
    moon_geom_t g;
    int64_t best = utc_epoch - (int64_t)(29.53 * 86400);
    float best_illum = 1.0f;
    for (int64_t e = utc_epoch - (int64_t)(6 * 3600); e >= utc_epoch - (int64_t)(29.53 * 86400); e -= 6 * 3600) {
        g.illum = 1.0f;
        moon_geometry(e, &g);
        if (g.illum < best_illum - 1e-6f) {
            best_illum = g.illum;
            best = e;
        }
    }
    int64_t fine_best = best;
    float fine_illum = best_illum;
    for (int64_t e = best + 6 * 3600; e >= best - 6 * 3600; e -= 20 * 60) {
        g.illum = 1.0f;
        moon_geometry(e, &g);
        if (g.illum < fine_illum - 1e-6f) {
            fine_illum = g.illum;
            fine_best = e;
        }
    }
    return fine_best;
}

/* ---- the comparison ------------------------------------------------- */

static int64_t abs64(int64_t v) { return v < 0 ? -v : v; }

/* Distance of an instant from the nearest mean instant of a series
 * (offset 0 = new moons, 0.5 = full moons), in seconds. */
static double off_mean(int64_t e, double phase) {
    const double x = ((double)e - (double)MEAN_NEW_MOON_EPOCH) / SYNODIC_S - phase;
    return fabs(x - floor(x + 0.5)) * SYNODIC_S;
}

int main(int argc, char **argv) {
    const int samples = argc > 1 ? atoi(argv[1]) : 400;
    const int64_t t_lo = 946684800LL;  /* 2000-01-01 */
    const int64_t t_hi = 2840140800LL; /* 2060-01-01 */
    /* An odd stride (not a multiple of any lattice step or of a day) so
     * the instants walk through every phase and time of day. */
    const int64_t stride = (t_hi - t_lo) / samples + 4111;

    int n = 0, f_bad = 0, fp_bad = 0, fp_old_missing = 0, nm_bad = 0, nm_after = 0, nm_off = 0, nm_blind = 0;
    long evals_full = 0, evals_new = 0;
    double worst_full = 0.0, worst_new = 0.0;
    int64_t worst_nm_diff = 0;
    for (int64_t t = t_lo + 7919; t < t_hi && n < samples; t += stride, n++) {
        int64_t of, ofp, nf, nfp;
        old_full_moments(t, &of, &ofp);
        full_moments(t, &nf, &nfp);
        evals_full += s_scan_evals;
        if (nf != of) {
            f_bad++;
            printf("F mismatch at t=%lld: old %lld new %lld (%+lld s)\n", (long long)t, (long long)of, (long long)nf,
                   (long long)(nf - of));
        }
        if (ofp < 0) {
            fp_old_missing++;
        } else if (nfp != ofp) {
            fp_bad++;
            printf("F_prev mismatch at t=%lld: old %lld new %lld (%+lld s)\n", (long long)t, (long long)ofp,
                   (long long)nfp, (long long)(nfp - ofp));
        }
        const double wf = fmax(off_mean(nf, 0.5), off_mean(nfp, 0.5));
        if (wf > worst_full)
            worst_full = wf;

        const int64_t onm = old_new_moon_epoch(t);
        const int64_t nnm = moon_new_moon_before(t);
        evals_new += s_scan_evals;
        if (nnm >= t || nnm < 0) {
            nm_after++;
            printf("new moon not before t=%lld: %lld\n", (long long)t, (long long)nnm);
        }
        const int64_t d = abs64(nnm - onm);
        if (d > NEW_STEP_S) {
            /* The old scan's two wrong-lunation cases, both within
             * hours of the query: its coarse grid starts 6 h before t,
             * so a new moon in those hours was missed; and it took the
             * DARKEST sample of a 29.53-day window, so when that window
             * held two new moons (the latest just hours back) the older
             * one won whenever it was darker. Either way it returned the
             * PREVIOUS lunation. Accept the search's pick only in that
             * case: one lunation later than the old one, a local
             * minimum (within the tie slack), and within 12 h of t. */
            moon_geom_t gm, gl, gr;
            gm.illum = gl.illum = gr.illum = 1.0f;
            moon_geometry(nnm, &gm);
            moon_geometry(nnm - NEW_STEP_S, &gl);
            moon_geometry(nnm + NEW_STEP_S, &gr);
            const bool blind = nnm - onm > 25 * 86400 && t - nnm <= 12 * 3600 && gm.illum <= gl.illum + NEW_TIE_SLACK &&
                               gm.illum <= gr.illum + NEW_TIE_SLACK;
            if (blind) {
                nm_blind++;
            } else {
                nm_bad++;
                printf("new moon mismatch at t=%lld: old %lld new %lld (%+lld s)\n", (long long)t, (long long)onm,
                       (long long)nnm, (long long)(nnm - onm));
            }
        } else {
            if (d > worst_nm_diff)
                worst_nm_diff = d;
            if (d != 0)
                nm_off++;
        }
        const double wn = off_mean(nnm, 0.0);
        if (wn > worst_new)
            worst_new = wn;
    }
    printf("%d instants 2000..2060\n", n);
    printf("full: F mismatches %d, F_prev mismatches %d (old scan had no F_prev at %d), %.1f evals/call (old ~460)\n",
           f_bad, fp_bad, fp_old_missing, (double)evals_full / n);
    printf("new:  mismatches %d, one-step tie picks %d, old-scan wrong-lunation picks fixed %d, not before t %d, "
           "worst |new-old| %lld s, %.1f evals/call (old ~155)\n",
           nm_bad, nm_off, nm_blind, nm_after, (long long)worst_nm_diff, (double)evals_new / n);
    printf("bracket: worst |true - mean| full %.2f h, new %.2f h (bracket %.0f h)\n", worst_full / 3600.0,
           worst_new / 3600.0, BRACKET_S / 3600.0);
    const bool ok = f_bad == 0 && fp_bad == 0 && nm_bad == 0 && nm_after == 0 && worst_full < 0.75 * BRACKET_S &&
                    worst_new < 0.75 * BRACKET_S;
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
