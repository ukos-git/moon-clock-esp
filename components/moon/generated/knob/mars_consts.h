// PROVISIONAL (hand-seeded, Phase 1 of the multi-body plan) -- the asset
// pipeline regenerates this file in Phase 2 (same generator as
// moon_consts.h). Values: IAU 2009 Mars body frame (Archival et al. 2011,
// A&A 523:A85; cross-checked against the JPL NAIF PCK
// mars_iau2000_v1.tpc) + the CGI radius convention (3389.5 km, matching
// MOON_RADIUS_M's convention). The pole's secular terms (-0.1061 /
// -0.0609 deg/century) are negligible over the project span (< 0.003 deg
// 2020..2035) and stay folded out, exactly like the Moon's constants.
#ifndef MARS_CONSTS_H
#define MARS_CONSTS_H

// --- IAU_Mars body frame (pole + prime meridian; fixed pole, uniform W) ---
#define MARS_POLE_RA_ICRF 317.68143
#define MARS_POLE_DEC_ICRF 52.88650
#define MARS_PRIME_MER_W0 176.630
#define MARS_PRIME_MER_RATE 350.89198226 // deg / day (sidereal day 24h 37m 22.66s)
#define MARS_J2000_JD 2451545.0

// --- Geometry ---
#define MARS_RADIUS_M 3389500.0
#define MARS_POSANGLE_SIGN 1.0
// Texture origin longitude: PLACEHOLDER -- calibrated in Phase 2 by
// feature placement (Syrtis Major landmark) against the Viking mosaic.
#define MARS_TEX_LON_OFFSET 0.0

#endif // MARS_CONSTS_H
