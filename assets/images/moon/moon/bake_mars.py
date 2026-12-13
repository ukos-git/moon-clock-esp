"""Bake the Mars assets (multi-body Phase 2).

Reads the pinned Mars sources that ``get_assets.py --mars`` fetches into
``mars-kit/`` and produces, per board target, the same equirect asset pair
the Moon bake emits -- ``mars_assets.bin`` (albedo ++ dem), a generated
``mars_consts.h`` and the one-line manifest the root-CMake guard reads --
plus an equirect preview PNG for a visual check.

Sources (see get_assets.py MARS_SOURCES for the pins + provenance):
  * albedo -- the 8 ASU-mirror Viking tiles (mars-kit/asu/mars45*.png),
    4 longitude x 2 hemisphere equirect, north row on top. Stitched to a
    23040x11520 global, converted to single-channel luminance (the bake
    albedo is u8 gray; the reddish display tint is a Phase 3 render
    concern), then downsampled to each board's albedo size.
  * relief -- the MOLA MEGDR 16 px/deg topography grid
    (mars-kit/meg016_topography.img): BIG-ENDIAN int16, values are METERS
    (range about -8.2..+21.2 km). The ENVI header's "byte order = 1" is
    misleading -- little-endian reads as noise. Resized to each board's
    DEM size and quantized to int8 over the map's own min..max, exactly
    the Moon's bake_dem rule: code = round((h-lo)/(hi-lo)*254) - 128.

Board dims / partition sizes mirror constants.py TARGETS (the Mars blobs
are byte-identical to the Moon's per board). Output lands under
``out/mars/<target>/`` (gitignored build output); the tracked per-board
mars_consts.h is NOT overwritten here -- that promotion is verified
against the Phase 3 asset seam first.
"""
import json
import os

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))       # .../assets/images/moon/moon
ROOT = os.path.dirname(HERE)                            # .../assets/images/moon
KIT = os.path.join(ROOT, "mars-kit")
OUT_ROOT = os.path.join(ROOT, "out", "mars")
PREVIEW = "/tmp/mars_preview"

# Board targets: albedo (w,h), DEM (w,h), factory partition KiB. Mirrors
# constants.py TARGETS; the blobs are byte-identical to the Moon's per board.
TARGETS = {
    "s3":   {"alb": (864, 432),   "dem": (2048, 1024), "part_kib": 2560},
    "p4":   {"alb": (2048, 1024), "dem": (2048, 1024), "part_kib": 5120},
    "knob": {"alb": (864, 432),   "dem": (1024, 512),  "part_kib": 2560},
}
DEM_STEPS = 254

# Mars body frame + render constants (constants.py MARS_*). ES = 0 (no
# earthshine -- another body's dark side is pure black); the tone LUT is
# neutral (identity) for v1 -- no Mars phase series to fit, tune in Phase 3.
MARS_POLE_RA = 317.68143
MARS_POLE_DEC = 52.88650
MARS_PRIME_W0 = 176.630
MARS_PRIME_RATE = 350.89198226
MARS_J2000_JD = 2451545.0
MARS_RADIUS_M = 3389500.0
MARS_POSANGLE_SIGN = 1.0
# Texture origin longitude -- CALIBRATED (Phase 2). The MOLA DEM + ASU
# albedo are standard planetographic maps (col 0 = lon 0 = the IAU prime
# meridian): the DEM max sits at planetographic 226 deg E (Olympus Mons),
# and the DE440-gated body-frame longitude fixes the direction, so texture
# lon == body lon and the offset is 0. (The Moon's 180 is an LROC /
# CGI-Moon-Kit georeferencing quirk, not a handedness issue; Mars has
# none.) A rendered-disk check confirms it: the north polar cap sits at
# the north limb and Tharsis / Valles Marineris land at the longitudes
# the geometry predicts.
MARS_TEX_LON_OFFSET = 0.0

# ASU tile order: north row (n045 n135 n225 n315) over the south row.
_TILES = ("n045", "n135", "n225", "n315", "s045", "s135", "s225", "s315")
_TILE = 5760


def load_albedo():
    """Stitch the 8 tiles -> 23040x11520 global equirect, single-channel
    luminance (float32 [0,255], row 0 = north). Grayscales per tile while
    stitching so the 3-channel global is never held in full."""
    glob = np.empty((_TILE * 2, _TILE * 4), np.float32)
    for i, t in enumerate(_TILES):
        rgb = np.asarray(
            Image.open(os.path.join(KIT, "asu", f"mars45{t}.png")).convert("RGB"),
            np.float32)
        lum = 0.299 * rgb[..., 0] + 0.587 * rgb[..., 1] + 0.114 * rgb[..., 2]
        r, c = divmod(i, 4)
        glob[r * _TILE:(r + 1) * _TILE, c * _TILE:(c + 1) * _TILE] = lum
    return glob


def load_dem():
    """MOLA MEGDR topography: big-endian int16 meters, 2880x5760 (float64)."""
    a = np.fromfile(os.path.join(KIT, "meg016_topography.img"), dtype=">i2")
    return a.reshape(2880, 5760).astype(np.float64)


def _resize(arr, w, h):
    """Bilinear-resize a 2D float array to w x h (PIL mode 'F')."""
    im = Image.fromarray(arr.astype(np.float32), mode="F")
    return np.asarray(im.resize((w, h), Image.BILINEAR), np.float32)


def bake_albedo(full, w, h):
    """Downsample the global luminance to the board albedo, clip to u8."""
    return np.clip(_resize(full, w, h) + 0.5, 0, 255).astype(np.uint8)


def bake_dem(h_full, w, h):
    """Resize to the board DEM + quantize to int8 over the map's own
    min..max (the Moon's bake_dem rule). Returns (int8, lo, hi)."""
    hs = _resize(h_full, w, h)
    lo, hi = float(hs.min()), float(hs.max())
    q = np.round((hs - lo) / (hi - lo) * DEM_STEPS).astype(np.int32) - 128
    return np.clip(q, -128, 126).astype(np.int8), lo, hi


def _tone_identity():
    return list(range(256))


def gen_consts(path, alb_w, alb_h, dem_w, dem_h, dem_lo, dem_hi):
    """Emit mars_consts.h (the MARS_* single source of truth for the bake +
    the Phase 3 asset seam). Mirrors the Moon's gen_consts_header shape."""
    lut = _tone_identity()
    lut_body = ",\n    ".join(
        ", ".join(str(int(x)) for x in lut[i:i + 8])
        for i in range(0, 256, 8))
    body = f"""// GENERATED by `python -m moon.bake_mars` -- do not edit.
// Single source of truth for the Mars phase/terminator math (Python + C).
#ifndef MARS_CONSTS_H
#define MARS_CONSTS_H

// --- Calibrated IAU Mars body frame (pole + prime meridian) ---
#define MARS_POLE_RA_ICRF   {MARS_POLE_RA}
#define MARS_POLE_DEC_ICRF  {MARS_POLE_DEC}
#define MARS_PRIME_MER_W0   {MARS_PRIME_W0}
#define MARS_PRIME_MER_RATE {MARS_PRIME_RATE}   // deg / day
#define MARS_J2000_JD       {MARS_J2000_JD}

// --- Geometry / rendering ---
#define MARS_RADIUS_M       {MARS_RADIUS_M}
#define MARS_POSANGLE_SIGN  {MARS_POSANGLE_SIGN}
#define MARS_TEX_LON_OFFSET {MARS_TEX_LON_OFFSET}

// --- Equirect albedo asset (row 0 = north, col 0 = longitude 0) ---
#define MARS_ALB_W          {alb_w}
#define MARS_ALB_H          {alb_h}

// --- Relief DEM asset (int8, same equirect convention) ---
// MOLA MEGDR topography (meters) quantized to int8 over
// [MARS_DEM_MIN, MARS_DEM_MAX]: code = round((h - MIN) / (MAX - MIN) *
// MARS_DEM_STEPS) - 128.
#define MARS_DEM_W          {dem_w}
#define MARS_DEM_H          {dem_h}
#define MARS_DEM_STEPS      {DEM_STEPS}
#define MARS_DEM_MIN_M      {dem_lo}
#define MARS_DEM_MAX_M      {dem_hi}

// --- Earthshine: NONE for Mars (another body's dark side is pure black) ---
#define MARS_ES_A 0.0
#define MARS_ES_B 0.0
#define MARS_ES_C 0.0

// --- 256-entry 8-bit tone LUT (neutral / identity for v1; bin 0 == 0) ---
static const unsigned char MARS_TONE_LUT[256] = {{
    {lut_body}
}};

#endif  // MARS_CONSTS_H
"""
    with open(path, "w") as f:
        f.write(body)


def gen_assets_c(out_path, alb, dem):
    """Emit the albedo + DEM blobs as C arrays (host simulator only;
    the Moon's equivalent is moon/assets.py::gen_assets_c). The host
    backend (components/moon/host/mars_host_assets.c) links these under
    MARS_HOST_ASSETS; the device reads mars_assets.bin from the
    mars_assets partition instead."""
    flat_a = alb.tobytes()
    flat_d = dem.tobytes()
    lines = [
        "// GENERATED by `python -m moon.bake_mars` -- host simulator assets.",
        "// Do not link into the device app (size); the device reads",
        "// mars_assets.bin (albedo ++ dem) from the mars_assets raw",
        "// partition.",
        "#include <stdint.h>",
        "const uint8_t MARS_ALBEDO[%d] = {" % len(flat_a),
    ]
    for i in range(0, len(flat_a), 16):
        lines.append("    " + ", ".join(str(b) for b in flat_a[i:i + 16]) + ",")
    lines.append("};")
    lines.append("// %dx%d equirect albedo, row 0 = north, col 0 = longitude 0."
                 % (alb.shape[1], alb.shape[0]))
    lines.append("const int8_t MARS_DEM[%d] = {" % len(flat_d))
    # int8 codes: print signed so the array stays debuggable.
    codes = np.frombuffer(flat_d, dtype=np.int8)
    for i in range(0, len(codes), 16):
        lines.append("    " + ", ".join(str(int(b)) for b in codes[i:i + 16]) + ",")
    lines.append("};")
    lines.append("// %dx%d equirect relief DEM (int8 meters), same convention."
                 % (dem.shape[1], dem.shape[0]))
    with open(out_path, "w") as f:
        f.write("\n".join(lines) + "\n")


def bake_target(t, spec, full, h_full):
    alb_w, alb_h = spec["alb"]
    dem_w, dem_h = spec["dem"]
    part_b = spec["part_kib"] * 1024
    out = os.path.join(OUT_ROOT, t)
    os.makedirs(out, exist_ok=True)

    alb = bake_albedo(full, alb_w, alb_h)
    dem, dem_lo, dem_hi = bake_dem(h_full, dem_w, dem_h)

    total = alb.size + dem.size
    with open(os.path.join(out, "mars_assets.bin"), "wb") as f:
        f.write(alb.tobytes())
        f.write(dem.tobytes())
    if total > part_b:
        raise SystemExit(f"[{t}] mars_assets.bin {total} B exceeds the "
                         f"{spec['part_kib']}K partition ({part_b} B)")

    gen_consts(os.path.join(out, "mars_consts.h"), alb_w, alb_h, dem_w, dem_h,
               dem_lo, dem_hi)
    gen_assets_c(os.path.join(out, "mars_assets_gen.c"), alb, dem)
    manifest = {
        "target": t, "alb_w": alb_w, "alb_h": alb_h, "dem_w": dem_w,
        "dem_h": dem_h, "alb_bytes": alb.size, "dem_bytes": dem.size,
        "combined_bytes": total, "partition_kib": spec["part_kib"],
    }
    with open(os.path.join(out, "mars_assets_manifest.json"), "w") as f:
        f.write(json.dumps(manifest, sort_keys=True, separators=(",", ":")) + "\n")

    mps = (dem_hi - dem_lo) / DEM_STEPS
    print(f"[{t}] mars_assets.bin {total} B ({alb.size} albedo + {dem.size} dem; "
          f"partition {spec['part_kib']}K = {part_b} B; DEM {dem_lo:.0f}..{dem_hi:.0f} m, "
          f"{mps:.1f} m/level; wrote mars_consts.h + mars_assets_gen.c)")
    return alb, dem


def main():
    if not os.path.isdir(KIT):
        raise SystemExit(f"{KIT} missing -- run `get_assets.py --mars` first")
    print("loading Mars albedo (stitch 8 ASU tiles -> luminance) ...")
    full = load_albedo()
    print(f"  global equirect {full.shape[1]}x{full.shape[0]} luminance")
    print("loading Mars DEM (MOLA MEGDR, big-endian int16 meters) ...")
    h_full = load_dem()
    print(f"  DEM {h_full.shape[1]}x{h_full.shape[0]}, "
          f"{h_full.min():.0f}..{h_full.max():.0f} m")

    # Previews for a visual check: the global albedo + the s3 DEM.
    Image.fromarray(np.clip(full, 0, 255).astype(np.uint8)).save(
        PREVIEW + "_albedo.png")
    print(f"preview: {PREVIEW}_albedo.png")

    dem_preview = None
    for t, spec in TARGETS.items():
        _alb, dem = bake_target(t, spec, full, h_full)
        if t == "s3":
            dem_preview = dem
    if dem_preview is not None:
        # Map the int8 DEM [-128, 126] to 0..255 gray for the preview.
        g = ((dem_preview.astype(np.int32) + 128) * 255 // 254).astype(np.uint8)
        Image.fromarray(g).save(PREVIEW + "_dem.png")
        print(f"preview: {PREVIEW}_dem.png")
    print("done.")


if __name__ == "__main__":
    main()
