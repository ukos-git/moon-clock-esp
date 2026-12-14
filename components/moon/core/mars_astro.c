/* UTC epoch -> Martian geometry in the IAU_Mars body frame.
 *
 * Ports moon_astro.c 1:1 (same body-frame machinery: pole + prime
 * meridian, celestial-north-up camera, the same moon_geom_t) with the
 * planetary ephemeris swapped in: eraEpv00 (Earth) + eraPlan94 (Mars,
 * IERS 1994 planetary elements, Simon et al. 1994, ~0.0025 deg). The
 * Python twin is assets/images/moon/moon/mars_astro.py (erfa.plan94 --
 * the same model), and the accuracy gate is host_sim/check_mars_gate.py
 * against the committed JPL DE ground truth (marsinfo.json).
 *
 * eraPlan94 returns HELIOCENTRIC J2000.0 positions in AU (np is 1-based:
 * 4 = Mars), so the geocentric Mars vector is the DIFFERENCE of the two
 * heliocentric vectors -- NOT the barycentric pvb of the epv00 call:
 *
 *   mg  = Mars_helio - Earth_helio   (geocenter -> Mars)
 *   sun = -Earth_helio               (geocenter -> Sun)
 *   S = sun - mg;  E = -mg;  L = mg  (same relations as moon_astro.c)
 *
 * The Earth-umbra shadow block of moon_astro.c is DROPPED (Mars has no
 * eclipse events; the shadow_* fields are zeroed and Mars always bakes
 * with bev = NULL).
 */
#include "body.h"
#include "erfa.h" /* eraEpv00, eraPlan94 (vendored, public domain) */
#include "mars_consts.h"
#include "moon.h"

#include <math.h>
#include <string.h>

/* TT - UTC in the 2017..2035 range (no leap second in that window);
 * TT ~ TDB at the precision this gate needs (the residual is <= ~2 ms,
 * utterly negligible against the ~0.0025 deg ephemeris accuracy). */
#define TT_OFF_S 69.184
/* au -> km */
#define AU_KM 149597870.7

#define DEG2RAD 0.017453292519943295
#define RAD2DEG 57.29577951308232

static void rot_axis(const float v[3], const float axis[3], double th, float out[3]) {
    double c = cos(th), s = sin(th);
    float k[3] = {axis[0], axis[1], axis[2]};
    float w[3];
    /* w = axis x v */
    w[0] = axis[1] * v[2] - axis[2] * v[1];
    w[1] = axis[2] * v[0] - axis[0] * v[2];
    w[2] = axis[0] * v[1] - axis[1] * v[0];
    double dot = axis[0] * v[0] + axis[1] * v[1] + axis[2] * v[2];
    out[0] = (float)(v[0] * c + w[0] * s + k[0] * dot * (1.0 - c));
    out[1] = (float)(v[1] * c + w[1] * s + k[1] * dot * (1.0 - c));
    out[2] = (float)(v[2] * c + w[2] * s + k[2] * dot * (1.0 - c));
}

static void unit3(const double v[3], float out[3]) {
    double n = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    out[0] = (float)(v[0] / n);
    out[1] = (float)(v[1] / n);
    out[2] = (float)(v[2] / n);
}

/* IAU_Mars body-frame basis (P, x0, y0) at W=0 (pole + 0-deg meridian). */
static void body_ref_basis(float P[3], float x0[3], float y0[3]) {
    double ra = MARS_POLE_RA_ICRF * DEG2RAD;
    double dec = MARS_POLE_DEC_ICRF * DEG2RAD;
    P[0] = (float)(cos(dec) * cos(ra));
    P[1] = (float)(cos(dec) * sin(ra));
    P[2] = (float)(sin(dec));
    double a[3] = {P[2], 0.0, -P[0]}; /* in ICRF x-z plane, perp to P */
    unit3(a, x0);
    /* y0 = unit(P x x0) */
    double cr[3] = {P[1] * x0[2] - P[2] * x0[1], P[2] * x0[0] - P[0] * x0[2], P[0] * x0[1] - P[1] * x0[0]};
    unit3(cr, y0);
}

/* Body-frame (lon, lat) in deg of an ICRF vector, given W. The vector
 * is normalized FIRST: the latitude is asin(u . P), valid only for a
 * unit u. Mars needs it -- the geocentric distance swings 0.6..2.4 AU,
 * so asin of a >1 dot clips to 90 deg -- and so does the Moon (its
 * raw-dot subearth latitude read ~0.02 deg where the truth runs to
 * +-6.8 deg; |S| ~ 1 AU only bent the subsolar one by ~0.12 deg).
 * Both copies normalize the same way. */
static void body_lonlat(const double v[3], const float P[3], const float x0b[3], const float y0b[3], double W,
                        double *lon, double *lat) {
    const double n = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    const double u[3] = {v[0] / n, v[1] / n, v[2] / n};
    float xb[3], yb[3];
    double th = W * DEG2RAD;
    rot_axis(x0b, P, th, xb);
    rot_axis(y0b, P, th, yb);
    *lon = atan2(u[1] * yb[1] + u[0] * yb[0] + u[2] * yb[2], u[1] * xb[1] + u[0] * xb[0] + u[2] * xb[2]) * RAD2DEG;
    double zdot = u[0] * P[0] + u[1] * P[1] + u[2] * P[2];
    if (zdot > 1.0)
        zdot = 1.0;
    else if (zdot < -1.0)
        zdot = -1.0;
    *lat = asin(zdot) * RAD2DEG;
}

void mars_geometry(int64_t utc_epoch, moon_geom_t *g) {
    /* Days from J2000 in TT. */
    double d_ut = utc_epoch / 86400.0 + 2440587.5; /* JD(UT) */
    double d = (d_ut + TT_OFF_S / 86400.0) - MARS_J2000_JD;
    double d1 = MARS_J2000_JD, d2 = d;

    double pvh[2][3], pvb[2][3];
    if (eraEpv00(d1, d2, pvh, pvb) != 0)
        return;
    double eh[3] = {pvh[0][0], pvh[0][1], pvh[0][2]}; /* Earth helio p */
    double sun[3] = {-eh[0], -eh[1], -eh[2]};         /* Sun geocentric = -Earth helio */

    double mpv[2][3];
    if (eraPlan94(d1, d2, /*np=*/4, mpv) != 0) /* 4 = Mars (1-based) */
        return;
    /* Geocentric Mars = the DIFFERENCE of the two heliocentric vectors
     * (eraPlan94 is heliocentric J2000.0; eraEpv00's pvb is the
     * barycentric Earth and is NOT what the difference wants). */
    double mg[3] = {mpv[0][0] - eh[0], mpv[0][1] - eh[1], mpv[0][2] - eh[2]};

    double S[3] = {sun[0] - mg[0], sun[1] - mg[1], sun[2] - mg[2]};
    double E[3] = {-mg[0], -mg[1], -mg[2]}; /* Mars->geocenter */
    double L[3] = {mg[0], mg[1], mg[2]};    /* geocenter->Mars */
    float Su[3], Eu[3], Lu[3];
    unit3(S, Su);
    unit3(E, Eu);
    unit3(L, Lu);

    double W = MARS_PRIME_MER_W0 + MARS_PRIME_MER_RATE * d;

    float P[3], x0b[3], y0b[3];
    body_ref_basis(P, x0b, y0b);
    double th = W * DEG2RAD;
    float xb[3], yb[3], zb[3];
    rot_axis(x0b, P, th, xb);
    rot_axis(y0b, P, th, yb);
    zb[0] = P[0];
    zb[1] = P[1];
    zb[2] = P[2];

    /* ICRF -> body: dot with the basis columns. */
    g->S[0] = Su[0] * xb[0] + Su[1] * xb[1] + Su[2] * xb[2];
    g->S[1] = Su[0] * yb[0] + Su[1] * yb[1] + Su[2] * yb[2];
    g->S[2] = Su[0] * P[0] + Su[1] * P[1] + Su[2] * P[2];
    g->E[0] = Eu[0] * xb[0] + Eu[1] * xb[1] + Eu[2] * xb[2];
    g->E[1] = Eu[0] * yb[0] + Eu[1] * yb[1] + Eu[2] * yb[2];
    g->E[2] = Eu[0] * P[0] + Eu[1] * P[1] + Eu[2] * P[2];

    /* Body-frame lon/lat of S and E (gate/debug fields). */
    double ss_lon, ss_lat, se_lon, se_lat;
    body_lonlat(S, P, x0b, y0b, W, &ss_lon, &ss_lat);
    body_lonlat(E, P, x0b, y0b, W, &se_lon, &se_lat);
    g->subsolar_lon = (float)ss_lon;
    g->subsolar_lat = (float)ss_lat;
    g->subearth_lon = (float)se_lon;
    g->subearth_lat = (float)se_lat;

    /* Camera basis: celestial-north-up, east-left (ICRF then body frame)
     * -- identical construction to moon_astro.c (see its comment). */
    double Ns[3] = {0.0, 0.0, 1.0};
    double ndot = Ns[0] * Lu[0] + Ns[1] * Lu[1] + Ns[2] * Lu[2];
    double north[3] = {Ns[0] - ndot * Lu[0], Ns[1] - ndot * Lu[1], Ns[2] - ndot * Lu[2]};
    float nu[3];
    unit3(north, nu);
    /* east = unit(north x L) */
    double east[3] = {nu[1] * Lu[2] - nu[2] * Lu[1], nu[2] * Lu[0] - nu[0] * Lu[2], nu[0] * Lu[1] - nu[1] * Lu[0]};
    float eu[3];
    unit3(east, eu);
    /* right = -east */
    double right[3] = {-eu[0], -eu[1], -eu[2]};
    g->right[0] = right[0] * xb[0] + right[1] * xb[1] + right[2] * xb[2];
    g->right[1] = right[0] * yb[0] + right[1] * yb[1] + right[2] * yb[2];
    g->right[2] = right[0] * P[0] + right[1] * P[1] + right[2] * P[2];
    g->up[0] = nu[0] * xb[0] + nu[1] * xb[1] + nu[2] * xb[2];
    g->up[1] = nu[0] * yb[0] + nu[1] * yb[1] + nu[2] * yb[2];
    g->up[2] = nu[0] * P[0] + nu[1] * P[1] + nu[2] * P[2];

    /* No eclipse events for Mars: the shadow fields stay zero (the bake
     * reads them only when bev->blood, and Mars always passes NULL). */
    memset(g->shadow_dir, 0, sizeof(g->shadow_dir));
    memset(g->shadow_off, 0, sizeof(g->shadow_off));
    g->off_ax = 0.0f;

    /* Position angle (independent cross-check; gate field). */
    double pdot = P[0] * Lu[0] + P[1] * Lu[1] + P[2] * Lu[2];
    double Np[3] = {P[0] - pdot * Lu[0], P[1] - pdot * Lu[1], P[2] - pdot * Lu[2]};
    float Npu[3];
    unit3(Np, Npu);
    double na = Npu[0] * nu[0] + Npu[1] * nu[1] + Npu[2] * nu[2];
    double ea = Npu[0] * eu[0] + Npu[1] * eu[1] + Npu[2] * eu[2];
    double pa = MARS_POSANGLE_SIGN * atan2(ea, na) * RAD2DEG;
    pa = fmod(pa, 360.0);
    if (pa < 0)
        pa += 360.0;
    g->posangle = (float)pa;

    /* Phase angle + illumination + distance. */
    double cos_i = Su[0] * Eu[0] + Su[1] * Eu[1] + Su[2] * Eu[2];
    if (cos_i > 1.0)
        cos_i = 1.0;
    else if (cos_i < -1.0)
        cos_i = -1.0;
    g->phase_angle_deg = (float)(acos(cos_i) * RAD2DEG);
    g->illum = (float)((1.0 + cos_i) / 2.0);
    g->distance_km = (float)(sqrt(mg[0] * mg[0] + mg[1] * mg[1] + mg[2] * mg[2]) * AU_KM);
}

/* The Mars bake/render model (body.h): built from the exact MARS_*
 * defines of the generated mars_consts.h -- the Mars mirror of the
 * Moon's s_moon_model in moon_bake.c. The field types match the literals
 * (double es / DEM bounds / tex offset, float radius), so the bake
 * evaluates them exactly as the Mars bake's own constants. ES = 0 (no
 * earthshine: another body's dark side is pure black); the tone LUT is
 * the neutral identity (mars_consts.h). */
const body_model_t *mars_body_model(void) {
    static const body_model_t m = {
        .radius_m = (float)MARS_RADIUS_M,
        .dem_steps = MARS_DEM_STEPS,
        .dem_min_m = MARS_DEM_MIN_M,
        .dem_max_m = MARS_DEM_MAX_M,
        .es_a = MARS_ES_A,
        .es_b = MARS_ES_B,
        .es_c = MARS_ES_C,
        .tex_lon_offset = MARS_TEX_LON_OFFSET,
        .tone_lut = MARS_TONE_LUT,
    };
    return &m;
}
