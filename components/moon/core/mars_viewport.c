/* Observer-view disk tilt: the parallactic angle of MARS for one UTC
 * instant at one reference city -- the Mars twin of moon_viewport.c
 * (the UI's observer view dispatches by body).
 *
 * The same formula as the Moon's (see moon_viewport.c's header for the
 * derivation): the disk rotates so celestial north sits at the
 * parallactic angle q of the body's position,
 *
 *     tan q = sin H / (tan φ cos δ − sin δ cos H)
 *
 * with H the body's local hour angle, φ the observer latitude, δ the
 * declination. The sidereal reference is the same IAU-2000 Earth
 * Rotation Angle (eraMoon98/eraPlan94 return ICRF right ascensions).
 *
 * The one structural difference: GEOCENTRIC only. The Moon twin
 * subtracts the observer's geocentric vector to carry the lunar
 * parallax (~1 deg at the Moon's distance) into q -- the physical "as
 * seen standing in that city" term. Mars's parallax is at most ~6
 * arcsec (0.0017 deg at 0.37 AU), far below the UI's dead band
 * (UI_MOON_OBSERVER_DEADBAND_DEG, deg) and the gather's quantization
 * (~0.01 deg), so the topocentric correction is omitted: the hour
 * angle + declination come straight from the geocentric Mars vector
 * (the eraEpv00 + eraPlan94 difference, mars_astro.c's construction).
 *
 * On an ephemeris failure the angle is 0 -- inside the dead band, the
 * plain LUT pass runs (a graceful no-tilt, like a dead-banded epoch).
 */
#include "body.h"
#include "mars_consts.h" /* MARS_J2000_JD (same TT/JD anchor as mars_astro.c) */
#include "moon.h"

#include <math.h>

#include "erfa.h" /* eraEpv00, eraPlan94 (vendored, public domain) */

#define DEG2RAD 0.017453292519943295
#define RAD2DEG 57.29577951308232
/* TT - UTC in the 2017..2035 range (no leap second in that window);
 * same constant as mars_astro.c. */
#define TT_OFF_S 69.184
/* au -> km */
#define AU_KM 149597870.7

float mars_viewport_rot_deg(int64_t utc_epoch, float lat_deg, float lon_deg) {
    double jd_ut = utc_epoch / 86400.0 + 2440587.5; /* JD(UT), UT1 ~= UTC */
    double t_ut = jd_ut - 2451545.0;

    /* Earth Rotation Angle (IAU 2000, deg) -- the sidereal reference
     * conjugate to ICRF right ascension (moon_viewport.c's rationale). */
    double theta = 360.0 * (0.7790572732640 + 1.00273781191135448 * t_ut);
    double gmst = fmod(theta, 360.0);
    if (gmst < 0.0)
        gmst += 360.0;

    /* Geocentric Mars (ICRF, km): the eraEpv00 + eraPlan94 difference
     * (eraPlan94 is heliocentric J2000.0; the geocentric vector is the
     * DIFFERENCE -- mars_astro.c's construction, same TT argument). */
    double d = (jd_ut + TT_OFF_S / 86400.0) - MARS_J2000_JD;
    double d1 = MARS_J2000_JD, d2 = d;
    double pvh[2][3], pvb[2][3];
    if (eraEpv00(d1, d2, pvh, pvb) != 0)
        return 0.0f;
    double mpv[2][3];
    if (eraPlan94(d1, d2, /*np=*/4, mpv) != 0) /* 4 = Mars (1-based) */
        return 0.0f;
    double mg[3] = {(mpv[0][0] - pvh[0][0]) * AU_KM, (mpv[0][1] - pvh[0][1]) * AU_KM, (mpv[0][2] - pvh[0][2]) * AU_KM};

    /* Geocentric equatorial coordinates (no topocentric correction --
     * Mars's parallax is ~0.0017 deg, far below every UI threshold). */
    double n = sqrt(mg[0] * mg[0] + mg[1] * mg[1] + mg[2] * mg[2]);
    if (n <= 0.0)
        return 0.0f;
    double ra = atan2(mg[1], mg[0]);
    double dec = asin(mg[2] / n);

    /* Local hour angle and the parallactic angle (the Moon twin's
     * formula, verbatim). */
    double phi = (double)lat_deg * DEG2RAD;
    double h = (gmst + (double)lon_deg) * DEG2RAD - ra;
    double q = atan2(sin(h), tan(phi) * cos(dec) - sin(dec) * cos(h));
    return (float)(q * RAD2DEG);
}
