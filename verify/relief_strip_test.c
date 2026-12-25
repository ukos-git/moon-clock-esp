/* relief_strip_test.c -- the strip-wise relief build must produce the
 * SAME packed cache as the whole-array build, cell for cell. The ESP
 * backends build with moon_relief_build_strips (the DEM never whole in
 * memory: the S3's fragmented runtime heap cannot place a whole-DEM
 * transient beside the 4 MB packed array at a runtime body switch); the
 * host gate image-diffs the whole builder's output against NASA. This
 * test pins the two together -- the strip loop's row addressing and its
 * first/last-row clamping against a memcpy reader over a synthetic DEM
 * -- and pins the read-failure abort path (a reader that fails mid-way
 * must return non-zero, leaving the pack partial for the caller to
 * free). Run per target (the knob's DEM is half the size): the test
 * compiles against each sim build's generated consts. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "moon.h"
#include "moon_consts.h"

static int8_t g_dem[MOON_DEM_W * MOON_DEM_H];

static int mem_reader(void *ctx, int first, int last, int8_t *buf) {
    const int8_t *dem = (const int8_t *)ctx;
    memcpy(buf, dem + (size_t)first * MOON_DEM_W, (size_t)(last - first + 1) * MOON_DEM_W);
    return 0;
}

static int fail_reader(void *ctx, int first, int last, int8_t *buf) {
    (void)ctx;
    (void)last;
    (void)buf;
    return first > MOON_DEM_H / 2 ? -1 : 0;
}

int main(void) {
    /* A synthetic DEM with structure in both axes: ramps + a checker
     * board + noise, so no gradient cell is trivially zero. */
    for (int r = 0; r < MOON_DEM_H; r++) {
        for (int c = 0; c < MOON_DEM_W; c++) {
            const int v = ((c * 7 + r * 13) ^ ((c * r) & 0x7f)) - 64;
            g_dem[(size_t)r * MOON_DEM_W + c] = (int8_t)v;
        }
    }

    const size_t cells = (size_t)MOON_DEM_W * MOON_DEM_H;
    uint16_t *whole = (uint16_t *)malloc(cells * sizeof(uint16_t));
    uint16_t *strip = (uint16_t *)malloc(cells * sizeof(uint16_t));
    int8_t *win = (int8_t *)malloc((size_t)(MOON_RELIEF_STRIP + 2) * MOON_DEM_W);
    if (!whole || !strip || !win) {
        fprintf(stderr, "alloc failed\n");
        return 2;
    }

    moon_relief_build(g_dem, MOON_DEM_W, MOON_DEM_H, whole, NULL);
    const int ok = moon_relief_build_strips(MOON_DEM_W, MOON_DEM_H, strip, NULL, win, mem_reader, (void *)g_dem);
    if (ok != 0) {
        fprintf(stderr, "FAIL: strip build returned %d\n", ok);
        return 1;
    }
    size_t diffs = 0, first = 0;
    for (size_t i = 0; i < cells; i++) {
        if (whole[i] != strip[i]) {
            if (diffs == 0)
                first = i;
            diffs++;
        }
    }
    if (diffs) {
        fprintf(stderr, "FAIL: %zu/%zu cells differ (first at row %zu col %zu: whole=%u strip=%u)\n", diffs, cells,
                first / (size_t)MOON_DEM_W, first % (size_t)MOON_DEM_W, (unsigned)whole[first], (unsigned)strip[first]);
        return 1;
    }

    /* The abort path: a reader failing past the halfway row must stop
     * the build with non-zero (the partial pack is the caller's to free). */
    uint16_t *scratch = (uint16_t *)malloc(cells * sizeof(uint16_t));
    if (!scratch) {
        fprintf(stderr, "alloc failed\n");
        return 2;
    }
    if (moon_relief_build_strips(MOON_DEM_W, MOON_DEM_H, scratch, NULL, win, fail_reader, NULL) == 0) {
        fprintf(stderr, "FAIL: strip build ignored the reader failure\n");
        return 1;
    }

    printf("relief strip cache identical to whole build (%zu cells, %dx%d)\n", cells, MOON_DEM_W, MOON_DEM_H);
    free(whole);
    free(strip);
    free(scratch);
    free(win);
    return 0;
}
