/* Device asset backend: Mars equirect albedo + relief gradient cache.
 *
 * The Mars mirror of esp/moon_esp_assets.c (same lazy-load + PSRAM
 * contract, same whole-DEM relief build), over the mars_assets partition
 * (subtype "undefined") and the MARS_* consts. The combined image
 * (assets/images/moon/out/<target>/mars_assets.bin, per-board -- the
 * root CMakeLists picks out/mars/<target> by IDF_TARGET) is
 *   [0 .. ALB)                     albedo, MARS_ALB_W x MARS_ALB_H u8
 *   [ALB .. ALB + DEM)             relief DEM, MARS_DEM_W x MARS_DEM_H i8
 *
 * The albedo is copied to octal PSRAM once (NOT mmapped: the S3 DROM
 * requires 4-byte-aligned access, while the bake does per-pixel byte
 * samples). The relief DEM is the one-time INPUT to the relief gradient
 * cache: mars_relief() reads the whole DEM in a single esp_partition_read
 * into a transient PSRAM buffer, builds the ONE packed PSRAM array
 * (glon low byte / glat high byte per cell) with moon_relief_build (the
 * same builder the Moon path and the host gate use), and frees it.
 * Steady-state relief memory is that one packed array only.
 *
 * The build runs eagerly on the main task (moon_ui_init) for the SELECTED
 * body, before any orbit/sweep bake task exists, so there is no
 * concurrent-build race. The UI's body switch calls mars_deinit() on the
 * outgoing body BEFORE the incoming one loads (exclusive PSRAM loading:
 * the S3's 8 MB pool cannot hold both bodies' assets at once).
 */
#include "mars_assets.h"
#include "mars_consts.h"
#include "moon.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"

/* The asset blob and the bake assume an equirect 2:1 albedo (the generator
 * enforces this; a hand-edited header must not break it silently). */
#if MARS_ALB_W % 2 || MARS_ALB_H * 2 != MARS_ALB_W
#error                                                                                                                 \
    "mars_consts.h: albedo must be equirect 2:1 (even MARS_ALB_W, MARS_ALB_H == MARS_ALB_W / 2) -- regenerate the assets (python -m moon.bake_mars)"
#endif

static const char *TAG = "mars_assets";

static const esp_partition_t *part;
static uint8_t *psram_alb;
static uint16_t *psram_gpack; /* relief cache: packed glon (low) / glat (high) */
static moon_grel_t s_grel;
static bool loaded;
static bool relief_built;

/* Copy the albedo to PSRAM once. */
static bool load_albedo(void) {
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_UNDEFINED, "mars_assets");
    if (!part) {
        ESP_LOGE(TAG, "mars_assets partition not found");
        return false;
    }
    size_t need_a = (size_t)MARS_ALB_W * MARS_ALB_H;
    size_t need_d = (size_t)MARS_DEM_W * MARS_DEM_H;
    if (part->size < need_a + need_d) {
        ESP_LOGE(TAG, "mars_assets partition too small: %u < %u (albedo + DEM)", (unsigned)part->size,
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
    ESP_LOGI(TAG, "albedo %dx%d loaded to PSRAM from mars_assets (%u bytes)", MARS_ALB_W, MARS_ALB_H, (unsigned)need_a);
    return true;
}

const uint8_t *mars_albedo(void) {
    if (!loaded && !load_albedo())
        return NULL;
    return psram_alb;
}

/* Build the packed relief cache from a whole-DEM read. The DEM is read in
 * ONE esp_partition_read into a transient PSRAM buffer (fast: one flash
 * transaction), passed to moon_relief_build (the same whole-array builder
 * the Moon path uses), then freed. The DEM is never kept: steady-state
 * relief memory is the one packed array alone. The transient DEM coexists
 * with the array only during the build; the caller allocates the array
 * FIRST so the tightest point (both live) still leaves the largest block
 * the allocator needs to place it. */
static void build_relief_whole(int8_t *dem_tmp) {
    const int W = MARS_DEM_W, H = MARS_DEM_H;
    const size_t dem_sz = (size_t)W * H;
    const size_t dem_off = (size_t)MARS_ALB_W * MARS_ALB_H; /* DEM starts after the albedo */
    int64_t t0 = esp_timer_get_time();
    if (esp_partition_read(part, dem_off, dem_tmp, dem_sz) != ESP_OK) {
        ESP_LOGE(TAG, "esp_partition_read failed (DEM, %u bytes)", (unsigned)dem_sz);
        return;
    }
    moon_relief_build(dem_tmp, W, H, psram_gpack, NULL);
    ESP_LOGI(TAG, "relief gradient cache built (%d KB packed) in %lld ms", (W * H * (int)sizeof(uint16_t)) / 1024,
             (long long)(esp_timer_get_time() - t0) / 1000);
}

const moon_grel_t *mars_relief(void) {
    if (!loaded && !load_albedo())
        return NULL;
    if (!relief_built) {
        size_t cells = (size_t)MARS_DEM_W * MARS_DEM_H;
        size_t pack_sz = cells * sizeof(uint16_t); /* packed array */
        const int64_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        ESP_LOGI(TAG, "building relief cache: PSRAM free %d KB (need %d KB packed array + %d KB transient DEM)",
                 (int)(psram_free / 1024), (int)(pack_sz / 1024), (int)(cells / 1024));
        /* Packed array first (persistent, max free space), then the
         * transient DEM buffer: the largest-block requirement is met even
         * before the DEM is freed. */
        psram_gpack = (uint16_t *)heap_caps_malloc(pack_sz, MALLOC_CAP_SPIRAM);
        int8_t *dem_tmp = (int8_t *)heap_caps_malloc(cells, MALLOC_CAP_SPIRAM);
        if (!psram_gpack || !dem_tmp) {
            ESP_LOGE(TAG, "PSRAM allocation failed (relief %u KB packed array + %u KB DEM); free %d KB",
                     (unsigned)(pack_sz / 1024), (unsigned)(cells / 1024),
                     (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
            free(psram_gpack);
            free(dem_tmp);
            psram_gpack = NULL;
            return NULL;
        }
        build_relief_whole(dem_tmp);
        free(dem_tmp); /* transient: the DEM is never kept */
        relief_built = true;
        s_grel.pack = psram_gpack;
        s_grel.dem_w = MARS_DEM_W;
        s_grel.dem_h = MARS_DEM_H;
    }
    return &s_grel;
}

void mars_deinit(void) {
    if (psram_alb || psram_gpack) {
        free(psram_alb);
        free(psram_gpack);
        psram_alb = NULL;
        psram_gpack = NULL;
        loaded = false;
        relief_built = false;
    }
}
