#!/usr/bin/env bash
# Linux app build: the REAL device screens.c + styles.c + fonts + the
# vendored LVGL 9.6 (SW, RGB565, 466x466) + the portable moon core +
# generated host assets, compiled for the host.
#
# Output:  app/build/moon-clock
# Objects: app/build/obj/<repo-relative path>.o (incremental)
#
# Usage:  ./build.sh                build only
#         ./build.sh run [screen ..]  build, then snapshot PNGs into out/
#         ./build.sh live           build the X11 live app -> build/moon-clock-live
#                                   (live.c takes main.c's place, the link
#                                   adds -lX11; the kiosk entry point --
#                                   see linux/README.md). The object cache
#                                   is shared with the snapshot builds.
#         --panel N  render for the N x N panel (default 466). The three
#                    family variants: 466 S3 AMOLED, 720 P4 4C, 360 knob
#                    (the knob compiles the screens' CONFIG_BOARD_KNOB
#                    blocks — dial surface + knob geometries — and takes
#                    the fonts_knob tier + the knob moon asset target).
#                    Each non-466 panel builds into its own build-<N>/
#                    dir so the object cache never mixes variants.
set -euo pipefail
cd "$(dirname "$0")"   # app

# Parse --panel out of the arguments (any position; "run" stays in ARGS).
PANEL=466
ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
    --panel)
        PANEL="${2:?--panel needs a size}"
        shift 2
        ;;
    *)
        ARGS+=("$1")
        shift
        ;;
    esac
done
set -- "${ARGS[@]}"

# "live" as the first positional argument: the X11 kiosk app. The output
# is moon-clock-live so the snapshot binary (the docs media pipeline's input)
# is never clobbered; the shared object cache makes switching modes free.
LIVE=0
if [ "${1:-}" = "live" ]; then
    LIVE=1
fi

ROOT="$(cd .. && pwd)"
LV="$ROOT/managed_components/lvgl__lvgl"
MOON="$ROOT/components/moon"
UI="$ROOT/components/ui"
BUILD="$PWD/build"
JOBS="$(nproc)"

# The font set, the moon asset target and the board define follow the
# panel (the device CMakeLists do the same switch on the BOARD choice):
# 466 -> fonts/ + the S3's 864x432 texture; 720 -> fonts_p4/ + the P4's
# 2048x1024 texture; 360 -> fonts_knob/ + the knob's 864x432 texture.
# Each with out/<t>/moon_assets_gen.c + generated/<t>/moon_consts.h. The
# symbol names are identical, screens.c is shared.
case "$PANEL" in
466)
    FONT_DIR="$UI/fonts"
    MOON_ASSET_TARGET=s3
    BOARD_DEFINE=
    MARS_DEFINE=-DCONFIG_UI_MARS_ENABLE=1
    ;;
720)
    FONT_DIR="$UI/fonts_p4"
    MOON_ASSET_TARGET=p4
    BOARD_DEFINE=-DCONFIG_BOARD_P4=1
    MARS_DEFINE=-DCONFIG_UI_MARS_ENABLE=1
    ;;
360)
    FONT_DIR="$UI/fonts_knob"
    MOON_ASSET_TARGET=knob
    BOARD_DEFINE=-DCONFIG_BOARD_KNOB=1
    MARS_DEFINE= # the knob's defaults pin UI_MARS_ENABLE=n (Moon-only)
    ;;
*)
    echo "unknown --panel $PANEL (family variants: 466 S3, 720 P4, 360 knob)" >&2
    exit 1
    ;;
esac
MOON_GEN_C="$ROOT/assets/images/moon/out/$MOON_ASSET_TARGET/moon_assets_gen.c"
if [ ! -f "$MOON_GEN_C" ]; then
    echo "missing $MOON_GEN_C -- regenerate: assets/images/moon/.venv/bin/python -m moon.assets --target $MOON_ASSET_TARGET" >&2
    exit 1
fi
# The Mars host assets (the 466/720 panels' BODY roller bakes them; the
# 360 panel pins UI_MARS_ENABLE=n and never links them).
MARS_GEN_C="$ROOT/assets/images/moon/out/mars/$MOON_ASSET_TARGET/mars_assets_gen.c"
MARS_HOST_DEFINE=
if [ -n "$MARS_DEFINE" ]; then
    if [ ! -f "$MARS_GEN_C" ]; then
        echo "missing $MARS_GEN_C -- regenerate: assets/images/moon/.venv/bin/python assets/images/moon/moon/bake_mars.py" >&2
        exit 1
    fi
    MARS_HOST_DEFINE=-DMARS_HOST_ASSETS=1
fi

CC=${CC:-gcc}
# NOTE: the device screens.c uses an implicit atoi declaration (works in the
# IDF build; flagged here). The sim compiles the device code UNMODIFIED, so
# implicit-decl stays a warning, not an error.
# -DPANEL_SIZE is ALWAYS defined (even at 466): ui_px.h falls back to the
# BSP's BSP_LCD_H_RES only when it is not (device builds).
CFLAGS="-std=gnu11 -O2 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-implicit-function-declaration -fno-strict-aliasing -fcommon -DPANEL_SIZE=$PANEL $MARS_DEFINE $MARS_HOST_DEFINE"
if [ "$PANEL" != 466 ]; then
    BUILD="$PWD/build-$PANEL"
    # The variant's board define compiles its screens.c blocks: the P4's
    # (settings hub clock icon, manual time entry) or the knob's (P2 dial
    # surface + dial cursor, knob roller geometries, wheel press
    # partition). The S3 defines neither.
    CFLAGS="$CFLAGS $BOARD_DEFINE"
fi

INCLUDES=(
    # host stubs first: lv_conf.h + the esp_err/esp_log stand-ins must win
    "-I$PWD"
    "-I$PWD/.."
    "-I$LV/include/lvgl"
    "-I$LV/include"
    "-I$UI"
    "-I$ROOT/components/clock/include"
    "-I$ROOT/components/wifi/include"
    "-I$MOON/include"
    "-I$MOON/generated/$MOON_ASSET_TARGET"
    "-I$MOON/core/erfa"
    "-I$ROOT"
)

SRC_LIST="$BUILD/sources.txt"
OBJ_LIST="$BUILD/objects.txt"

# obj for <abs src> -> <abs obj path> (mirrored tree under build/obj)
obj_for() { printf '%s/obj/%s.o' "$BUILD" "${1#"$ROOT"/}"; }

# The per-file compile command as one env string (arrays don't cross into
# `bash -c` children): FLAGS <src> -o <out>
FLAGS="$CC $CFLAGS ${INCLUDES[*]} -c"
export FLAGS BUILD ROOT
export -f obj_for

echo "== collecting sources =="
mkdir -p "$BUILD/obj"
{
    find "$LV/src" -name '*.c' ! -path '*/drivers/*'
    echo "$UI/screens.c"; echo "$UI/styles.c"; echo "$UI/images.c"
    find "$FONT_DIR" -name '*.c'
    printf '%s\n' \
        "$MOON/core/moon_astro.c" "$MOON/core/moon_bake.c" \
        "$MOON/core/moon_render.c" "$MOON/core/moon_fixp.c" \
        "$MOON/core/moon_event.c" "$MOON/core/moon_viewport.c" \
        "$ROOT/components/clock/clock_tz.c" "$ROOT/components/clock/clock_alarm_display.c" \
        "$ROOT/components/clock/clock_idle.c"
    find "$MOON/core/erfa" -name '*.c'
    echo "$MOON/host/moon_host_assets.c"
    echo "$MOON_GEN_C"
    if [ -n "$MARS_DEFINE" ]; then
        printf '%s\n' \
            "$MOON/core/mars_astro.c" "$MOON/core/mars_viewport.c" \
            "$MOON/host/mars_host_assets.c"
        echo "$MARS_GEN_C"
    fi
    echo "$PWD/stubs.c"; echo "$PWD/stb_impl.c"; echo "$PWD/audio_host.c"; echo "$PWD/idle_host.c"; echo "$ROOT/components/ui/alarm_audio_loops.c"
    if [ "$LIVE" = "1" ]; then echo "$PWD/live.c"; else echo "$PWD/main.c"; fi
} | sort -u > "$SRC_LIST"

echo "== compiling $(wc -l < "$SRC_LIST") TUs ($JOBS jobs) =="
# parallel incremental compile: one bash -c per source
xargs -P "$JOBS" -I{} bash -c '
    src="{}"
    out="$(obj_for "$src")"
    mkdir -p "$(dirname "$out")"
    if [ ! -f "$out" ] || [ "$src" -nt "$out" ]; then
        $FLAGS "$src" -o "$out" || { echo "FAILED: $src" >&2; exit 1; }
    fi' < "$SRC_LIST"

echo "== linking =="
while IFS= read -r src; do echo "$(obj_for "$src")"; done < "$SRC_LIST" > "$OBJ_LIST"
if [ "$LIVE" = "1" ]; then
    $CC $CFLAGS @"$OBJ_LIST" -o "$BUILD/moon-clock-live" -lm -lX11
    echo "== done: $BUILD/moon-clock-live (the X11 live app) =="
else
    $CC $CFLAGS @"$OBJ_LIST" -o "$BUILD/moon-clock" -lm
    echo "== done: $BUILD/moon-clock =="
fi

if [ "${1:-}" = "run" ]; then
    shift
    "$BUILD/moon-clock" "$@"
fi
