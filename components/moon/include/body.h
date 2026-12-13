/* Multi-body display: the body selector and the body model.
 *
 * The portable core (core/) renders ANY body whose geometry is a
 * moon_geom_t (body-frame sun/earth vectors + camera basis) and whose
 * texture is an equirect albedo + int8 relief DEM. What differs per
 * body is (a) the ephemeris + body frame (moon_geometry / mars_geometry,
 * one TU per body) and (b) the bake/render constants (radius, DEM
 * quantization, earthshine coefficients, texture offset, tone LUT),
 * bundled here as body_model_t.
 *
 * Phase 1 introduces the selector + the model type; Phase 2
 * parameterizes moon_bake.c to take a `const body_model_t *` (NULL =
 * the Moon default, built from the exact MOON_* #defines it uses
 * today, so the Moon's per-pixel math -- and its rendered PNGs -- stay
 * byte-identical). moon_render.c needs no model: its gray->RGB565 tint
 * is body-agnostic (moon_gray565_set_warm/_event), it carries no
 * MOON_* constant.
 */
#ifndef BODY_H
#define BODY_H

#include <stdint.h>

#include "moon.h" /* moon_geom_t -- the shared geometry struct */

/** The displayable bodies. The UI's single `s_body` global selects one;
 * the producers read it to pick the geometry function, the asset seam
 * and the body model. */
typedef enum {
    BODY_MOON = 0,
    BODY_MARS = 1,
} body_id_t;

/** Per-body bake/render constants (the body-dependent half of what
 * moon_consts.h carries for the Moon). The bake caches these in locals
 * OUTSIDE the per-pixel loop, so the hot loop's math is identical for
 * every body.
 *
 * Tagged `struct body_model_t` (not an anonymous typedef): moon.h
 * forward-declares `typedef struct body_model_t body_model_t;` so its
 * bake/reproject/relief prototypes can take a `const body_model_t *`
 * without including this header (which includes moon.h -- a cycle).
 *
 * Field types match the MOON_* literals they default from, so the
 * Moon's per-pixel math is BIT-identical whether a model is passed or
 * not: es_a/es_b/es_c, dem_min_m/dem_max_m and tex_lon_offset are
 * `double` because their MOON_* constants are double literals and the
 * bake evaluates them in double precision (a `float` field would round
 * differently and break the PNG byte-diff); radius_m is `float` (used
 * as `(float)MOON_RADIUS_M`); dem_steps is `int`. */
struct body_model_t {
    float radius_m;   /* mean radius (m) -- the surface-point scale */
    int dem_steps;    /* DEM int8 quantization steps (254)          */
    double dem_min_m; /* DEM low bound (m)                         */
    double dem_max_m; /* DEM high bound (m)                        */
    double es_a;      /* earthshine R = A x + B x^2 + C x^3, x = max(0, -d);
                         0,0,0 = no earthshine (other bodies: pure dark side) */
    double es_b;
    double es_c;
    double tex_lon_offset;         /* texture column-0 longitude offset (deg) */
    const unsigned char *tone_lut; /* 256-entry 8-bit tone LUT */
};

/** UTC epoch seconds -> Martian body-frame geometry (core/mars_astro.c;
 * the planetary ephemeris eraEpv00 + eraPlan94, the same moon_geom_t as
 * the Moon). The shadow fields stay 0 -- Mars has no eclipse events and
 * always bakes with bev = NULL. Gated by host_sim/check_mars_gate.py
 * against the committed JPL DE ground truth (marsinfo.json). */
void mars_geometry(int64_t utc_epoch, moon_geom_t *g);

/** The Mars bake/render model, built from the exact MARS_* defines of
 * the generated mars_consts.h (core/mars_astro.c; the Mars mirror of the
 * Moon's s_moon_model in moon_bake.c -- the Moon keeps its NULL-default
 * path, so this is the one model callers pass explicitly). Field types
 * match the MARS_* literals (double es / DEM bounds / tex offset, float
 * radius), so the per-pixel math is the Mars bake's own. */
const body_model_t *mars_body_model(void);

/** The Mars observer-view rotate angle (deg, east of north) for one UTC
 * instant at one reference city -- the Mars twin of
 * moon_viewport_rot_deg (core/mars_viewport.c): the same parallactic-
 * angle formula with Mars's geocentric RA/Dec (eraEpv00 + eraPlan94),
 * GEOCENTRIC only (Mars's parallax is <= ~6 arcsec, far below the UI's
 * dead band and the gather's quantization -- the topocentric observer
 * vector the Moon twin subtracts is omitted). The UI's observer view
 * dispatches by body. 0 on an ephemeris failure (inside the dead band:
 * the plain LUT pass runs). */
float mars_viewport_rot_deg(int64_t utc_epoch, float lat_deg, float lon_deg);

#endif /* BODY_H */
