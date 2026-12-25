# Host simulator: builds the DEVICE core (components/moon) + the generated
# host assets and links a PNG-writing CLI. This is the C-vs-NASA gate:
# the exact runtime path (cheap ephemeris, fixed-point rotation,
# gray->RGB565) rendered on the host, image-diffed against NASA with the
# same metrics as the Python prototype.
#
# The asset blobs (moon_assets_gen.c) are GENERATED and stay gitignored
# under assets/images/moon/out/<target>/ (see the moon.assets pipeline).
# One simulator per board target: -DMOON_ASSETS_TARGET=s3 (default; build
# dir build/), p4 (build dir build-p4/) or knob (build dir build-knob/ --
# the K7 standalone-display sibling project knob/) -- the sim links the
# target's texture and reads its per-board moon_consts.h, so the gate can
# diff the C core at each board's asset size:
#   assets/images/moon/.venv/bin/python -m moon.assets --target s3 p4 knob
#   cmake -DMOON_ASSETS_TARGET=p4 -B build-p4 && cmake --build build-p4
cmake_minimum_required(VERSION 3.16)
project(moon_sim C)

set(MOON_ASSETS_TARGET "s3" CACHE STRING "Board target for the host assets: s3 | p4 | knob")
if(NOT MOON_ASSETS_TARGET MATCHES "^(s3|p4|knob)$")
    message(FATAL_ERROR "MOON_ASSETS_TARGET must be s3, p4 or knob (got '${MOON_ASSETS_TARGET}')")
endif()
set(MOON_ASSETS_GEN ${CMAKE_CURRENT_SOURCE_DIR}/../assets/images/moon/out/${MOON_ASSETS_TARGET}/moon_assets_gen.c)
set(MARS_ASSETS_GEN ${CMAKE_CURRENT_SOURCE_DIR}/../assets/images/moon/out/mars/${MOON_ASSETS_TARGET}/mars_assets_gen.c)
set(MOON_CONSTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../components/moon/generated/${MOON_ASSETS_TARGET})
if(NOT EXISTS ${MOON_ASSETS_GEN} OR NOT IS_DIRECTORY ${MOON_CONSTS_DIR})
    message(FATAL_ERROR
        "Missing generated assets for target '${MOON_ASSETS_TARGET}'\n"
        "(need ${MOON_ASSETS_GEN} and ${MOON_CONSTS_DIR}/).\n"
        "Regenerate with: assets/images/moon/.venv/bin/python -m moon.assets --target ${MOON_ASSETS_TARGET}\n"
        "(fresh clone: python3 assets/images/moon/get_assets.py --target ${MOON_ASSETS_TARGET})")
endif()
# The Mars host assets are OPTIONAL (the mars-kit sources are fetched on
# demand -- get_assets.py --mars; a fresh clone has no mars_assets_gen.c):
# mars_host_assets.c always compiles (NULL stubs without the define), and
# the real arrays + MARS_HOST_ASSETS join the source list when the bake
# has run. The Mars geometry gate never needs them (it skips the bake).
if(EXISTS ${MARS_ASSETS_GEN})
    add_compile_definitions(MARS_HOST_ASSETS=1)
endif()

set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-O2)

set(MOON_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../components/moon)
set(MOON_HOST ${CMAKE_CURRENT_SOURCE_DIR})

# The portable core's source set (moon_sim and moon_bench both link it):
# the exact device runtime path (cheap ephemeris, fixed-point rotation,
# gray->RGB565) plus the vendored public-domain ERFA and the generated
# host asset table.
set(MOON_CORE_SRCS
    ${MOON_CORE}/core/moon_astro.c
    ${MOON_CORE}/core/mars_viewport.c
    ${MOON_CORE}/core/moon_viewport.c
    ${MOON_CORE}/core/moon_bake.c
    ${MOON_CORE}/core/moon_render.c
    ${MOON_CORE}/core/moon_fixp.c
    ${MOON_CORE}/core/moon_event.c
    ${MOON_CORE}/core/mars_event.c
    ${MOON_CORE}/core/erfa/moon98.c
    ${MOON_CORE}/core/erfa/epv00.c
    ${MOON_CORE}/core/erfa/s2pv.c
    ${MOON_CORE}/core/erfa/pfw06.c
    ${MOON_CORE}/core/erfa/obl06.c
    ${MOON_CORE}/core/erfa/rx.c
    ${MOON_CORE}/core/erfa/rz.c
    ${MOON_CORE}/core/erfa/cp.c
    ${MOON_CORE}/core/erfa/ir.c
    ${MOON_CORE}/core/erfa/rxp.c
    ${MOON_CORE}/core/erfa/rxpv.c
    ${MOON_CORE}/core/erfa/plan94.c
    ${MOON_CORE}/core/erfa/anpm.c
    ${MOON_CORE}/core/mars_astro.c
    ${MOON_HOST}/../components/moon/host/moon_host_assets.c
    ${MOON_ASSETS_GEN}
    ${MOON_CORE}/host/mars_host_assets.c
)
if(EXISTS ${MARS_ASSETS_GEN})
    list(APPEND MOON_CORE_SRCS ${MARS_ASSETS_GEN})
endif()

set(MOON_CORE_INCS
    ${MOON_CORE}/include
    ${MOON_CONSTS_DIR}
    ${MOON_CORE}/core/erfa
    ${MOON_HOST}
    ${MOON_CORE}/../..
    # The app stb capture writer: the gate main.c writes PNGs with it,
    # and app/ is the native side that owns that writer.
    ${CMAKE_CURRENT_SOURCE_DIR}/../app
)

add_executable(moon_sim main.c ${MOON_CORE_SRCS})
target_include_directories(moon_sim PRIVATE ${MOON_CORE_INCS})
target_link_libraries(moon_sim PRIVATE m)

# The performance bench (book chapter 19): times the device path's
# steps (geometry, relief build, bake, rotate, shade map, re-project)
# across disk sizes on the host.
add_executable(moon_bench bench.c ${MOON_CORE_SRCS})
target_include_directories(moon_bench PRIVATE ${MOON_CORE_INCS})
target_link_libraries(moon_bench PRIVATE m)

# The settings.txt round-trip test: saves every key with a non-default
# value, loads it back and compares (components/clock/settings_store.c).
enable_testing()
add_executable(settings_test settings_test.c)
target_include_directories(settings_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../app
    ${CMAKE_CURRENT_SOURCE_DIR}/../components/clock/include)
add_test(NAME settings_round_trip COMMAND settings_test)

# The lunation searches (moon_event.c's full_moments + moon_new_moon_before)
# against verbatim copies of the exhaustive grid scans they replaced: the
# test compiles moon_event.c into itself (its statics are the subject), so
# it links the core without that one TU.
set(MOON_CORE_SRCS_NO_EVENT ${MOON_CORE_SRCS})
list(REMOVE_ITEM MOON_CORE_SRCS_NO_EVENT ${MOON_CORE}/core/moon_event.c)
add_executable(scan_test scan_test.c ${MOON_CORE_SRCS_NO_EVENT})
target_include_directories(scan_test PRIVATE ${MOON_CORE_INCS})
target_link_libraries(scan_test PRIVATE m)
add_test(NAME lunation_searches COMMAND scan_test)

# The Mars opposition searches (mars_event.c) against the 2000..2060
# census: every census opposition comes back within the 1-hour lattice,
# and the super/micro bounds fire on exactly their derived oppositions.
add_executable(mars_event_test mars_event_test.c ${MOON_CORE_SRCS})
target_include_directories(mars_event_test PRIVATE ${MOON_CORE_INCS})
target_link_libraries(mars_event_test PRIVATE m)
add_test(NAME mars_opposition_census COMMAND mars_event_test)

# The strip-wise relief build against the whole-array build: same packed
# cache cell for cell (the ESP backends build strip-wise -- no whole-DEM
# transient), plus the reader-failure abort path.
add_executable(relief_strip_test relief_strip_test.c ${MOON_CORE_SRCS})
target_include_directories(relief_strip_test PRIVATE ${MOON_CORE_INCS})
target_link_libraries(relief_strip_test PRIVATE m)
add_test(NAME relief_strip_cache COMMAND relief_strip_test)
