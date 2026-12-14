/* Device asset backend: equirect albedo + relief gradient cache.
 *
 * The combined image (assets/images/moon/out/<target>/moon_assets.bin,
 * per-board -- the root CMakeLists picks out/s3 or out/p4 by IDF_TARGET)
 * is
 *   [0 .. ALB)                     albedo, MOON_ALB_W x MOON_ALB_H u8
 *   [ALB .. ALB + DEM)             relief DEM, MOON_DEM_W x MOON_DEM_H i8
 * and lives on the moon_assets data partition (subtype "undefined").
 *
 * The albedo is copied to octal PSRAM once (NOT mmapped: the S3 DROM
 * requires 4-byte-aligned access, while the bake does per-pixel byte
 * samples). The relief DEM is the one-time INPUT to the relief gradient
 * cache: moon_relief() builds the ONE 4 MB packed PSRAM array (glon low
 * byte / glat high byte per cell) with moon_relief_build_strips, reading
 * the DEM in row strips -- the same moon_relief_row cells the host
 * gate's whole-array builder loops over, but the DEM is never whole in
 * memory, so the build fits the S3's fragmented runtime heap too.
 * Steady-state relief memory is that one 4 MB array only.
 * The build runs eagerly on the main task (moon_ui_init), before any
 * orbit/sweep bake task exists, so there is no concurrent-build race.
 */
#include "moon.h"
#include "moon_assets.h"
#include "moon_consts.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"

/* The asset blob and the bake assume an equirect 2:1 albedo (the generator
 * enforces this; a hand-edited header must not break it silently). */
#if MOON_ALB_W % 2 || MOON_ALB_H * 2 != MOON_ALB_W
#error                                                                                                                 \
    "moon_consts.h: albedo must be equirect 2:1 (even MOON_ALB_W, MOON_ALB_H == MOON_ALB_W / 2) -- regenerate the assets (python -m moon.assets)"
#endif

static const char *TAG = "moon";

static const esp_partition_t *part;
static uint8_t *psram_alb;
static uint16_t *psram_gpack; /* relief cache: packed glon (low) / glat (high) */
static moon_grel_t s_grel;
static bool loaded;
static bool relief_built;

/* Copy the albedo to PSRAM once. */
static bool load_albedo(void) {
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_UNDEFINED, "moon_assets");
    if (!part) {
        ESP_LOGE(TAG, "moon_assets partition not found");
        return false;
    }
    size_t need_a = (size_t)MOON_ALB_W * MOON_ALB_H;
    size_t need_d = (size_t)MOON_DEM_W * MOON_DEM_H;
    if (part->size < need_a + need_d) {
        ESP_LOGE(TAG, "moon_assets partition too small: %u < %u (albedo + DEM)", (unsigned)part->size,
                 (unsigned)(need_a + need_d));
        return false;
    }
    psram_alb = heap_caps_malloc(need_a, MALLOC_CAP_SPIRAM);
    if (!psram_alb) {
        ESP_LOGE(TAG, "PSRAM allocation failed (albedo %u bytes)", (unsigned)need_a);
        psram_alb = NULL;
        return false;
    }
    if (esp_partition_read(part, 0, psram_alb, need_a) != ESP_OK) {
        ESP_LOGE(TAG, "esp_partition_read failed (albedo)");
        free(psram_alb);
        psram_alb = NULL;
        return false;
    }
    loaded = true;
    ESP_LOGI(TAG, "albedo %dx%d loaded to PSRAM from moon_assets (%u bytes)", MOON_ALB_W, MOON_ALB_H, (unsigned)need_a);
    return true;
}

const uint8_t *moon_albedo(void) {
    if (!loaded && !load_albedo())
        return NULL;
    return psram_alb;
}

/* Strip-wise DEM reader for moon_relief_build_strips: one
 * esp_partition_read per strip window (fast: sequential flash reads,
 * vs ~4 s for 1024 single-row reads). */
static int read_dem_rows(void *ctx, int first, int last, int8_t *buf) {
    (void)ctx;
    const size_t dem_off = (size_t)MOON_ALB_W * MOON_ALB_H; /* DEM starts after the albedo */
    const size_t n = (size_t)(last - first + 1) * MOON_DEM_W;
    return esp_partition_read(part, dem_off + (size_t)first * MOON_DEM_W, buf, n) == ESP_OK ? 0 : -1;
}

const moon_grel_t *moon_relief(void) {
    if (!loaded && !load_albedo())
        return NULL;
    if (!relief_built) {
        size_t cells = (size_t)MOON_DEM_W * MOON_DEM_H;
        size_t pack_sz = cells * sizeof(uint16_t); /* 4 MB packed array */
        const int64_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        ESP_LOGI(TAG, "building relief cache: PSRAM free %d KB (need %d KB packed array + %d KB strip window)",
                 (int)(psram_free / 1024), (int)(pack_sz / 1024),
                 (int)(((size_t)(MOON_RELIEF_STRIP + 2) * MOON_DEM_W) / 1024));
        /* The packed array and one strip window only -- the DEM is never
         * whole in memory. A whole-DEM transient cannot be placed beside
         * the array on the S3's fragmented runtime heap (a runtime body
         * switch fails it); a 132 KB window fits anywhere. */
        psram_gpack = (uint16_t *)heap_caps_malloc(pack_sz, MALLOC_CAP_SPIRAM);
        int8_t *win = heap_caps_malloc((size_t)(MOON_RELIEF_STRIP + 2) * MOON_DEM_W, MALLOC_CAP_SPIRAM);
        if (!psram_gpack || !win) {
            ESP_LOGE(TAG, "PSRAM allocation failed (relief %u KB packed array + %u KB window); free %d KB",
                     (unsigned)(pack_sz / 1024), (unsigned)(((size_t)(MOON_RELIEF_STRIP + 2) * MOON_DEM_W) / 1024),
                     (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
            free(psram_gpack);
            free(win);
            psram_gpack = NULL;
            return NULL;
        }
        int64_t t0 = esp_timer_get_time();
        const int ok = moon_relief_build_strips(MOON_DEM_W, MOON_DEM_H, psram_gpack, NULL, win, read_dem_rows, NULL);
        free(win); /* window: the DEM is never kept */
        if (ok != 0) {
            ESP_LOGE(TAG, "DEM row read failed; relief cache not built");
            free(psram_gpack);
            psram_gpack = NULL;
            return NULL;
        }
        ESP_LOGI(TAG, "relief gradient cache built (%d KB packed) in %lld ms",
                 (int)((cells * (int)sizeof(uint16_t)) / 1024), (long long)((esp_timer_get_time() - t0) / 1000));
        relief_built = true;
        s_grel.pack = psram_gpack;
        s_grel.dem_w = MOON_DEM_W;
        s_grel.dem_h = MOON_DEM_H;
    }
    return &s_grel;
}

void moon_deinit(void) {
    if (psram_alb || psram_gpack) {
        free(psram_alb);
        free(psram_gpack);
        psram_alb = NULL;
        psram_gpack = NULL;
        loaded = false;
        relief_built = false;
    }
}
