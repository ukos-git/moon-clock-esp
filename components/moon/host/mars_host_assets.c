/* Host asset backend: the generated Mars C arrays (mars_assets_gen.c).
 * Identical bytes to the device's mars_assets.bin (albedo ++ dem); the
 * host tools that render Mars (the uisim captures, a future Mars image
 * gate) must agree with the device, so the two backends share the bake's
 * arrays. The relief cache is built lazily on the first mars_relief()
 * call into the packed array -- same bytes as the device's PSRAM cache,
 * since both go through the same portable moon_relief_build.
 *
 * The generated arrays only exist once `moon.bake_mars` has run for the
 * target (the mars-kit sources are fetched on demand -- get_assets.py
 * --mars). Without them (a fresh clone, a Moon-only checkout) the seam
 * compiles to NULL stubs: Mars rendering is unavailable in that build,
 * the Moon path is untouched. The build systems define MARS_HOST_ASSETS
 * exactly when mars_assets_gen.c is on the source list.
 */
#include <stdlib.h>

#include "mars_assets.h"
#include "mars_consts.h"
#include "moon.h"

/* The asset blob and the bake assume an equirect 2:1 albedo (the generator
 * enforces this; a hand-edited header must not break it silently). The
 * MARS_ALBEDO/MARS_DEM sizes below must also match the generated
 * mars_assets_gen.c. */
#if MARS_ALB_W % 2 || MARS_ALB_H * 2 != MARS_ALB_W
#error                                                                                                                 \
    "mars_consts.h: albedo must be equirect 2:1 (even MARS_ALB_W, MARS_ALB_H == MARS_ALB_W / 2) -- regenerate the assets (python -m moon.bake_mars)"
#endif

#ifdef MARS_HOST_ASSETS

extern const uint8_t MARS_ALBEDO[MARS_ALB_W * MARS_ALB_H];
extern const int8_t MARS_DEM[MARS_DEM_W * MARS_DEM_H];

static uint16_t *gpack;
static moon_grel_t s_grel;

const uint8_t *mars_albedo(void) { return MARS_ALBEDO; }

const moon_grel_t *mars_relief(void) {
    if (!gpack) {
        size_t cells = (size_t)MARS_DEM_W * MARS_DEM_H;
        gpack = (uint16_t *)malloc(cells * sizeof(uint16_t));
        if (!gpack)
            return NULL;
        moon_relief_build(MARS_DEM, MARS_DEM_W, MARS_DEM_H, gpack, NULL);
        s_grel.pack = gpack;
        s_grel.dem_w = MARS_DEM_W;
        s_grel.dem_h = MARS_DEM_H;
    }
    return &s_grel;
}

void mars_deinit(void) { /* no-op: the cache lives for the simulator's process */ }

#else /* !MARS_HOST_ASSETS: no generated arrays in this build */

const uint8_t *mars_albedo(void) { return NULL; }
const moon_grel_t *mars_relief(void) { return NULL; }
void mars_deinit(void) {}

#endif /* MARS_HOST_ASSETS */
