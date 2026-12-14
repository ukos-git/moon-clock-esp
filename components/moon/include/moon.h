/* Moon phase display: geometry, bake, and in-plane rotation.
 *
 * The portable core (core/) is pure C + vendored public-domain ERFA
 * ephemeris code -- no ESP- or LVGL-dependency, so the exact same
 * translation units build into the host simulator (host_sim/) and the
 * device. The math ports the validated Python prototype 1:1
 * (assets/images/moon/moon/):
 *
 *   - body frame: calibrated IAU_Moon rotation (pole + prime meridian,
 *     moon_consts.h), ephemeris eraEpv00 + eraMoon98 (the same models
 *     the validated astropy pipeline uses internally).
 *   - bake: per-pixel base-sphere direction r = u*right + v*up + w*E,
 *     full-disk displaced-normal Lambert L = clip(lns, 0, 1) from the int8
 *     relief DEM (4-neighbor gradient; mountain shadows at the
 *     terminator), equirect albedo sampled with the live camera basis
 *     (libration + posangle exact), then the phase-independent
 *     earthshine, then the 256-entry tone LUT.
 *   - rotate: fixed-point in-plane gather ("ball in hand").
 *   - viewport: parallactic angle for the observer view (one reference
 *     city + UTC instant -> the rotate angle; see moon_viewport_rot_deg).
 */
#ifndef MOON_H
#define MOON_H

#include <stdbool.h>
#include <stdint.h>

#include "moon_event.h"

/* The per-body bake constants (body.h). Forward-declared here so the
 * bake/reproject/relief prototypes below can take a `const
 * body_model_t *` without including body.h (which includes this header
 * -- a cycle). A NULL model = the Moon default (built from the MOON_*
 * defines in moon_bake.c); body.h completes the type. */
typedef struct body_model_t body_model_t;

/** Body-frame geometry for one UTC instant (moon_consts.h for the math). */
typedef struct {
    float S[3];         /* Moon->Sun, unit, body frame (pole = +z) */
    float E[3];         /* Moon->geocenter, unit (the visible pole) */
    float right[3];     /* image +x (east left), body frame         */
    float up[3];        /* image +y (celestial north up), body frame */
    float subsolar_lon; /* deg (gate/debug only) */
    float subsolar_lat;
    float subearth_lon;
    float subearth_lat;
    float posangle; /* deg, east of celestial north */
    float phase_angle_deg;
    float illum; /* (1 + cos i) / 2 */
    float distance_km;
    /* Eclipse shadow axis (body frame, meters): shadow_dir = the
     * geocentric ANTI-solar unit direction (the umbra cone's axis
     * points away from the Sun); shadow_off = the closest point of
     * that axis to the Moon's center (it is perp to shadow_dir);
     * off_ax = the point's coordinate along the axis measured FROM
     * THE EARTH (a = (p + mg) . shadow_dir for a Moon-frame point p --
     * see moon_event.h). The moon_event.c classifier turns these into
     * the per-pixel umbra/penumbra occlusion (the blood moon). */
    float shadow_dir[3];
    float shadow_off[3];
    float off_ax;
} moon_geom_t;

/** UTC epoch seconds -> body-frame geometry. Cheap ephemeris (eraEpv00 +
 * eraMoon98), validated against NASA's published geometry: max 0.41 deg subsolar /
 * 0.51 deg subearth / 0.44 deg posangle over the 32-frame gate set
 * (per component -- the eraMoon98 theory residual). */
void moon_geometry(int64_t utc_epoch, moon_geom_t *g);

/** Observer-view disk tilt: the parallactic angle of the Moon (deg,
 * -180..180, EAST of celestial north) for an observer at (lat_deg N +,
 * lon_deg E +) at one UTC instant — the angle at the Moon between the
 * observer's zenith and celestial north. The north-up baked frame is
 * turned into "the moon as seen from that city" by the moon_rotate
 * gather at the gray->RGB565 leg (the UI owns the rotation sign —
 * Kconfig UI_MOON_OBSERVER_SIGN); the bake itself stays north-up and
 * gate-identical. Cheap: one eraMoon98 call + trig. The clock feeds it
 * the ACTIVE timezone's reference city (clock_tz_observer).
 * Validated against astropy 8 (PA of the zenith from the Moon) in
 * host_sim/viewport_test.c. */
float moon_viewport_rot_deg(int64_t utc_epoch, float lat_deg, float lon_deg);

/** The per-cell relief gradient cache (see moon_relief_build): ONE
 * uint16 array of MOON_DEM_W x MOON_DEM_H packed cells, the DEM's
 * central-difference slopes quantized to int8 (see moon_bake.c for the
 * scale), glon (longitude/east) in the low byte and glat
 * (latitude/north) in the high byte. Built once from the relief DEM;
 * the bake reads ONE 16-bit cache load per pixel instead of a
 * 4-neighbor DEM gather. NULL grel (or NULL pack) = relief-free
 * Lambert. */
typedef struct {
    const uint16_t *pack; /* packed glon (low) / glat (high) slope cells */
    int dem_w, dem_h;     /* the cache's own dimensions: pack is dem_w x dem_h
                             cells. The bake indexes the relief cache through
                             these (not a compile-time constant), so the relief
                             path is body/board-agnostic -- the cache carries
                             its shape (multi-body plan, Phase 2). */
} moon_grel_t;

/** Bake one lit 8-bit grayscale frame (size x size, row-major) from an
 * equirect albedo (alb_w x alb_h u8, row 0 = north) and the relief
 * gradient cache (moon_grel_t, moon_relief_build output; NULL =
 * relief-free Lambert). alb_w/alb_h are the albedo's dimensions (the
 * device passes MOON_ALB_W/MOON_ALB_H for the full texture, or a
 * smaller SRAM albedo for the fast boot animation). 0 outside the
 * disk. Lighting/earthshine/tone order = the validated model. The
 * cached per-cell slope (quantized, see moon_bake.c) replaces the old
 * per-pixel 4-neighbor DEM gather: same displaced-normal model, 2
 * PSRAM loads/px (1 albedo + 1 packed gradient) instead of 6.
 * dark_zero = 0: the dark side is the phase-independent earthshine
 * gradient (the validated model -- the host gate).
 * dark_zero = 1: the dark side is the COMPUTED (backlit) surface -- the
 * lunar albedo + relief lit from the anti-solar direction (-S) at a
 * faint level (peak gray ~51 per the core's MOON_NIGHT_BACKLIT_K, an
 * ARTISTIC level calibrated to NASA's rendered dark side), not
 * a flat overlay: the user's "the unilluminated side is fully
 * calculated, no earth ray". It is body-frame (S fixed for the epoch),
 * so the dusk's pole spin re-projects the one static map and only the
 * projection rotates. The ~17-step earthshine ramp is what dark_zero
 * replaces -- it banded/dithered into "moving earthshine" in the fast
 * animation. dk_sup (dusk only; 0.0f = the plain d < 0 terminator):
 * the dark side is written for d < dk_sup instead of d < 0 -- the
 * dusk's endpoint view still carries a geometrically LIT rim sliver
 * (the pole spin never changes the view latitude, d up to sqrt(1 -
 * E.S(phi*)^2)), which would otherwise linger on the dark sleep screen
 * as a bright arc around the disk edge (the "white ray"); the sliver is
 * sun-lit (lns > 0), so the backlit color clips to pure black there
 * (exactly the old flat-floor kill). The dusk passes that bound; every
 * other caller passes 0.0f. dark_zero = 0 is byte-identical to the old
 * earthshine bake for every d. bev (moon_event.h, NULL = no event):
 * a pre-calculated sky event (blood / harvest / blue / super /
 * micro) -- when bev->blood the lit Lambert is multiplied per pixel
 * by (1 - 0.85 * the pixel's umbra occlusion) BEFORE the tone LUT (the
 * eclipse "bite" lands in the right place on the disk); NULL is
 * byte-identical to the pre-event bake. model (body.h, NULL = the Moon
 * default): the per-body bake constants -- radius, DEM quantization,
 * earthshine coefficients, texture-lon offset, tone LUT. NULL builds the
 * Moon model from the exact MOON_* defines moon_bake.c defaults to, so
 * the Moon's math (and its rendered PNGs) stay byte-identical; another
 * body passes its own model. */
void moon_bake(const moon_geom_t *g, const uint8_t *albedo, const moon_grel_t *grel, uint8_t *frame, int size,
               float radius, float cx, float cy, int alb_w, int alb_h, int dark_zero, float dk_sup,
               const moon_bake_ev_t *bev, const body_model_t *model);

/** Row-range bake: identical per-pixel math as moon_bake() for rows
 * [y0, y1). The device boot animation bakes row by row and converts each
 * row to RGB565 immediately, so the display can show finished rows (as
 * progressive strips) while the rest of the frame is still being
 * computed -- the frame "sweeps" in instead of popping in.
 * dark_zero / dk_sup / bev / model: see moon_bake. */
void moon_bake_rows(const moon_geom_t *g, const uint8_t *albedo, const moon_grel_t *grel, uint8_t *frame, int size,
                    float radius, float cx, float cy, int alb_w, int alb_h, int y0, int y1, int dark_zero, float dk_sup,
                    const moon_bake_ev_t *bev, const body_model_t *model);

/** Constant-projection pass (the light-sleep dusk): the renderer's color
 * depends only on the body direction and the epoch's fixed body-frame
 * sun -- the camera basis selects which direction is visible but never
 * enters the color -- so a pole spin at a fixed phase re-projects ONE
 * pre-shaded body-frame equirect map instead of re-baking (no per-frame
 * shadow/lighting recompute; a fixed surface point keeps its color, no
 * terminator flicker). moon_shade_map_* builds the map, moon_reproject_*
 * renders it through a (folded) camera basis. See moon_bake.c. */

/** Build one row range [y0, y1) of the pre-shaded body-frame equirect map
 * (map_w x map_h bytes == the albedo's dimensions, row 0 = north, column
 * 0 = the texture column): map cell (c, r) = the full bake color (albedo
 * x displaced-normal Lambert x tone LUT + earthshine) of that cell's
 * body direction, at S = g->S; dark_zero = 0 keeps the earthshine dark
 * side, 1 writes every geometrically dark cell (d < 0 or L <= 0) the
 * backlit computed surface (see moon_bake). dk_sup (dusk only; 0.0f =
 * the plain d < 0 terminator): with dark_zero, the dark side is written
 * for d < dk_sup + a margin instead of d < 0 -- the same sliver kill the
 * dusk's FINAL bake applies (see moon_bake), applied to the MAP so the
 * intermediate re-projected frames carry no lit rim sliver either (the
 * "white ray": the relief-boosted 0 < d < dk_sup band sweeping the disk
 * as a latitudinal arc while the pole spins). The margin erodes the bound
 * outward by the map cell's angular size (~2x): a dark pixel samples
 * NEAREST-NEIGHBOR, so without it a dark pixel within one cell of the
 * d = dk_sup boundary could round to a lit cell and re-light the sliver.
 * The lit region the frames show is the body-fixed d > dk_sup (+ margin)
 * region -- constant across frames (it only rotates), and it AGREES with
 * the final dk_sup bake at the endpoint (the visible disk there is fully
 * d < dk_sup, so the band between the two bounds is never on screen; no
 * pop between the last re-projected frame and the dark-side bake). The
 * dusk builds the map with its endpoint dk_sup; every other caller
 * passes 0.0f (the margin is inert there). bev: see moon_bake (the map
 * carries the blood occlusion too, so the re-projected dusk frames and
 * the final bake agree). Row-range build so the caller can honor an
 * abort between rows; grel NULL = relief-free Lambert.
 *
 * map_dark (NULL or a second buffer, same dimensions): the dusk's
 * lit-fade companion -- the same map with every LIT cell zeroed (the
 * all-dark map; the backlit cells are copied unchanged, so the two maps
 * differ only where the lit crescent is). The dusk fades the lit side to
 * black over the spin: the crescent slides along the disk's limb while
 * the pole spins and lingers as a bright rim arc through the late frames
 * (the "earth ray" -- its cells are real sun-lit cells well above
 * dk_kill, so no static kill bound can remove them without also killing
 * the start-pose crescent). The re-project lerps the two maps per pixel
 * (moon_reproject_rows map_dark + lit_w). NULL = the lit map only
 * (every non-dusk caller). model: see moon_bake. */
void moon_shade_map_rows(const moon_geom_t *g, const uint8_t *albedo, const moon_grel_t *grel, uint8_t *map,
                         uint8_t *map_dark, int map_w, int map_h, int y0, int y1, int dark_zero, float dk_sup,
                         const moon_bake_ev_t *bev, const body_model_t *model);

/** Build the whole shade map (see moon_bake.c): one-time per epoch.
 * dark_zero / dk_sup / bev / map_dark / model: see moon_shade_map_rows. */
void moon_shade_map_build(const moon_geom_t *g, const uint8_t *albedo, const moon_grel_t *grel, uint8_t *map,
                          uint8_t *map_dark, int map_w, int map_h, int dark_zero, float dk_sup,
                          const moon_bake_ev_t *bev, const body_model_t *model);

/** Re-project the pre-shaded map (moon_shade_map_build) through the camera
 * basis g into an 8-bit frame (size x size, row-major, 0 outside the
 * disk): per pixel the bake's base direction r = u*right + v*up + w*E,
 * the bake's (theta, row_frac) table pass, then the nearest-neighbor map
 * sample -- the bake WITHOUT the lighting (the map carries the color).
 * g = the epoch's geometry folded by the orbit / in-plane / pole basis
 * rotations. The map carries the WHOLE color (lit side and backlit night
 * side, see moon_shade_map_rows), so the re-project is a pure gather --
 * no dark-side bound and no kill (the old dk_sup early return is gone:
 * the map's margin erosion does the sliver/aliasing work up front, so a
 * dark pixel samples backlit cells and can never light a dark pixel from
 * a lit one). Row-range variant so the dusk task can honor an abort
 * between rows.
 *
 * map_dark / lit_w: the dusk's lit-fade variant (see moon_shade_map_rows'
 * map_dark). Each pixel is lit * lit_w + dark * (1 - lit_w) of the two
 * nearest-neighbor samples -- since the companion is identical to the lit
 * map in the backlit cells, the lerp moves exactly the lit cells (the
 * "earth ray" rim arc eases to black over the spin). The plain gather is
 * map_dark = NULL (exact, no rounding). model (NULL = the Moon default;
 * only tex_lon_offset is read here -- the map already carries the color):
 * see moon_bake. */
void moon_reproject_rows(const uint8_t *map, const uint8_t *map_dark, int map_w, int map_h, const moon_geom_t *g,
                         uint8_t *frame, int size, float radius, float cx, float cy, int y0, int y1, float lit_w,
                         const body_model_t *model);
void moon_reproject(const uint8_t *map, int map_w, int map_h, const moon_geom_t *g, uint8_t *frame, int size,
                    float radius, float cx, float cy, const body_model_t *model);

/** Build one output ROW r of the relief gradient cache from the three
 * DEM window rows the caller holds (row_n = DEM[r-1 clamped], row_m =
 * DEM[r], row_s = DEM[r+1 clamped]), each dem_w int8. Writes dem_w
 * packed uint16 cells to gpack (glon low byte / glat high byte). The
 * whole-array moon_relief_build is a loop over this. Pure C, identical
 * math on host and device (the host gate image-diffs the built cache
 * against NASA). model (NULL = the Moon default): the DEM quantization
 * bounds + radius; see moon_bake. */
void moon_relief_row(const int8_t *row_n, const int8_t *row_m, const int8_t *row_s, int dem_w, int dem_h, int r,
                     uint16_t *gpack, const body_model_t *model);

/** Build the relief gradient cache (see moon_bake.c): the DEM's
 * 4-neighbor central-difference slopes, quantized to int8, packed into
 * ONE MOON_DEM_W x MOON_DEM_H uint16 array (glon = longitude/east in
 * the low byte, glat = latitude/north in the high byte). Phase-
 * independent: build once at boot, bake forever (this is what makes
 * the wake-sweep frames cheap). model (NULL = the Moon default): see
 * moon_bake. */
void moon_relief_build(const int8_t *dem, int dem_w, int dem_h, uint16_t *pack, const body_model_t *model);

/** Output rows per strip of moon_relief_build_strips (the window buffer
 *  the caller owns is MOON_RELIEF_STRIP + 2 rows: the strip plus the
 *  one-row overlap on each side its first/last rows need). */
#define MOON_RELIEF_STRIP 64

/** Strip-wise relief build: the same packed cache as moon_relief_build,
 *  cell for cell, but the DEM is never whole in memory. read_rows fills
 *  the caller's window buffer (MOON_RELIEF_STRIP + 2 rows x dem_w int8)
 *  with DEM rows [first..last] inclusive and returns 0 on success; the
 *  loop walks the output rows in strips, clamping the first/last row's
 *  neighbours exactly like moon_relief_build, and returns -1 when
 *  read_rows fails (the pack then holds partial rows; the caller frees
 *  it). Peak extra memory is one strip window, not the DEM: the S3's
 *  fragmented PSRAM heap places the 4 MB packed array plus a window at
 *  a runtime body switch, but not the whole 2 MB DEM beside it. */
int moon_relief_build_strips(int dem_w, int dem_h, uint16_t *pack, const body_model_t *model, int8_t *win,
                             int (*read_rows)(void *ctx, int first, int last, int8_t *buf), void *ctx);

/** In-plane rotation of the baked 8-bit frame into an RGB565 output
 * (size x size). cos15/sin15 are Q15.15 in int32 (cos(0) = 32768);
 * nearest-neighbor gather (1 PSRAM read/px); out of frame = 0 (black). */
void moon_rotate(const uint8_t *frame, int frame_size, uint16_t *out, int size, int cx, int cy, int f_cx, int f_cy,
                 int32_t cos15, int32_t sin15);

/** Row-range rotation: identical per-pixel math as moon_rotate() for rows
 * [y0, y1). The device orbit (peek) re-bake sweeps a freshly baked frame
 * into the display buffer 25 rows at a time, so the new viewport appears
 * as a top-to-bottom sweep instead of a pop. */
void moon_rotate_rows(const uint8_t *frame, int frame_size, uint16_t *out, int size, int cx, int cy, int f_cx, int f_cy,
                      int32_t cos15, int32_t sin15, int y0, int y1);

/** Gray 0..255 -> RGB565 (round-to-nearest 256-entry LUT; 1 lookup/px).
 * The LUT is warm by default (R x1.038 / B x0.933, calibrated to the NASA
 * lit-region balance -- the artistic display choice); see moon_render.c. */
uint16_t moon_gray565(uint8_t g);

/** Rebuild the gray->565 LUT: on = the default warm display tint,
 * off = neutral gray (the image gate runs the simulator with --neutral so
 * its metrics validate the physics, not the display tint). */
void moon_gray565_set_warm(int on);

/** Select the pre-calculated sky-event tint LUT (moon_event.h; the
 * 2026-11-04 bugreport's "pre-calculate sky-event colors"). Each event
 * is ONE 256-entry RGB565 LUT built once (the bake stays 8-bit gray, so
 * the event costs a rebuild, not per-pixel color math):
 *   - blood       copper-red (an eclipse moon reads red through the
 *                 atmosphere), composed over the warm tint
 *   - harvest     warm golden
 *   - blue        cool blue-grey
 *   - super_moon  brighter (+8%), micro_moon dimmer (-8%)
 *   - none        the plain warm (or neutral) LUT
 * The LUT is the COMPOSITE of every flag set (harvest + super, ...),
 * so a single call per day covers all of the instant's events. The
 * neutral gate LUT is never tinted (set_warm(0) wins over set_event). */
void moon_gray565_set_event(const moon_event_t *ev);

/** Q15.15 sin/cos, int32 (1025-entry quarter-symmetric table, moon_fixp.c). */
int32_t moon_sin15(float rad);
int32_t moon_cos15(float rad);

#endif /* MOON_H */
