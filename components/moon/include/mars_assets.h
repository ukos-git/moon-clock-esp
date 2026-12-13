/* Mars asset backend seam: device (raw partition) vs host (linked array).
 *
 * The Mars mirror of moon_assets.h (same shape, same lazy-load contract,
 * same relief-gradient-cache builder -- moon_relief_build / moon_relief_row
 * are body-agnostic): mars_albedo() returns the MARS_ALB_W x MARS_ALB_H
 * equirect 8-bit albedo (row 0 = north, col 0 = longitude 0 -- the
 * calibrated MARS_TEX_LON_OFFSET is 0), and mars_relief() the relief
 * gradient cache packed into ONE MARS_DEM_W x MARS_DEM_H uint16 array
 * (glon = longitude/east low byte, glat = latitude/north high byte),
 * valid until mars_deinit().
 *
 * The two bodies' assets are NEVER resident at once (the UI's body switch
 * deinits the old body before the new one loads -- the S3's 8 MB PSRAM
 * pool cannot hold both: Moon steady-state ~5.6 MiB, Mars the same shape).
 * Built once from the int8 relief DEM the mars_assets partition carries
 * (the MOLA MEGDR grid, same equirect convention); the device reads the
 * whole DEM in one esp_partition_read into a transient PSRAM buffer,
 * builds the cache and frees it (the DEM is never kept resident).
 * Host: the generated C arrays (mars_assets_gen.c, emitted by
 * moon.bake_mars alongside mars_assets.bin).
 */
#ifndef MARS_ASSETS_H
#define MARS_ASSETS_H

#include "moon.h"
#include <stdint.h>

/** The equirect 8-bit albedo (MARS_ALB_W x MARS_ALB_H, row 0 = north,
 * col 0 = longitude 0). Device: the partition's bytes; host: the
 * generated C array (mars_assets_gen.c). Lifetime: static / process. */
const uint8_t *mars_albedo(void);

/** The relief gradient cache (mountain shadows at the terminator): ONE
 * MARS_DEM_W x MARS_DEM_H uint16 array (glon low byte / glat high
 * byte). NULL if the partition is missing / too small, or the PSRAM
 * allocation fails. */
const moon_grel_t *mars_relief(void);

/** Device only: release the buffers (the body switch calls this on the
 * OUTGOING body before loading the incoming one). Host: no-op. */
void mars_deinit(void);

#endif /* MARS_ASSETS_H */
