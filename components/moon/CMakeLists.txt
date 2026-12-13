# Moon phase display component.
#
# Portable core (pure C + vendored public-domain ERFA ephemeris): the exact
# same translation units are also built into the host simulator
# (host_sim/CMakeLists.txt), which is the C-vs-NASA gate. Device glue:
# esp/moon_esp_assets.c (albedo from the moon_assets raw partition).
#
# The generated per-board header (generated/{s3,p4}/moon_consts.h, produced
# by the asset pipeline -- see components/moon/Kconfig MOON_ALBEDO_W) is
# selected by INCLUDE_DIRS, so every consumer's `#include "moon_consts.h"`
# resolves to the board's own texture dims without touching the core.
# First-match order (Kconfig defaults are first-match-wins too): the knob
# build (this same project, esp32s3 target with -D KNOB_BOARD=ON;
# CONFIG_BOARD_KNOB from the shared board component's choice) takes the
# generated/knob branch; the clock targets never define the symbol, so
# their TUs compile exactly as before.
if(CONFIG_BOARD_KNOB)
    set(MOON_GEN_DIR generated/knob)
elseif(CONFIG_BOARD_P4)
    set(MOON_GEN_DIR generated/p4)
else()
    set(MOON_GEN_DIR generated/s3)
endif()
idf_component_register(
    SRCS
        core/moon_astro.c
        core/mars_astro.c
        core/mars_viewport.c
        core/moon_viewport.c
        core/moon_bake.c
        core/moon_render.c
        core/moon_fixp.c
        core/moon_event.c
        core/mars_event.c
        core/erfa/moon98.c
        core/erfa/epv00.c
        core/erfa/s2pv.c
        core/erfa/pfw06.c
        core/erfa/obl06.c
        core/erfa/rx.c
        core/erfa/rz.c
        core/erfa/cp.c
        core/erfa/ir.c
        core/erfa/rxp.c
        core/erfa/rxpv.c
        core/erfa/plan94.c
        core/erfa/anpm.c
        esp/moon_esp_assets.c
        esp/mars_esp_assets.c
    INCLUDE_DIRS
        include
        ${MOON_GEN_DIR}
        core/erfa
    # heap_caps: the device backend (moon_esp_assets.c) reads its
    # partition data into PSRAM via heap_caps_malloc.
    REQUIRES esp_partition esp_timer log heap
)

# The bake, the ephemeris and the rotate gather are the clock's hot loops:
# build them at -O2 on every board. The S3 and the knob keep the IDF debug
# default (-Og) for the rest of the app: a global -O2 grows the IRAM-resident
# code by ~30 KB and starves the S3's internal DMA heap (bench 2026-12-02:
# the boot producer's stack allocation failed and the flush strips no-mem'd).
# This component places nothing in IRAM, so -O2 here costs flash only. The
# P4 already builds everything at -O2 (CONFIG_COMPILER_OPTIMIZATION_PERF).
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
