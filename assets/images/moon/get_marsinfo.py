#!/usr/bin/env python3
"""Generate assets/images/moon/marsinfo.json -- the Martian geometry
ground truth for host_sim/check_mars_gate.py (Leg B).

The Moon's ground truth is NASA's rendered frames (SVS 5415) + the
dialamoon API; no rendered Mars phase series exists, so the Mars truth
is the JPL DE440 ephemeris itself -- the data Horizons serves --
computed here with jplephem and committed as static JSON: the same
"proven static, sha256-pinned, committed, offline gate" pattern as
mooninfo_2025.json. (The Horizons REST API at api.jpl.nasa.gov was
retired by JPL -- NXDOMAIN, verified 2026-12-06 against two independent
DoH resolvers -- so the kernel IS the provenance; DE440 was released
2023-06 and is frozen.)

The kernel is fetched once (pin below) into .de440/ (gitignored);
marsinfo.json is the committed artifact. Run with the pipeline venv:

    assets/images/moon/.venv/bin/python assets/images/moon/get_marsinfo.py

Epochs: 24 monthly epochs, 2025-01 .. 2026-12 at 00:00 UT -- 0.94 of
one Mars synodic period (779.94 d), spanning the 2025-01-16 opposition
(full, nearest) through the quadrature minimum-illumination epochs
(~89.5%: Mars is an OUTER planet -- it never passes between the Earth
and the Sun, so its phase angle stays under ~46 deg and it shows no
crescent) through the superior conjunction (full again, farthest,
late 2025 / early 2026) to the approach to the 2027 opposition.

Schema mirrors mooninfo_2025.json: time / phase (% illuminated) /
diameter (arcsec) / distance (km) / j2000 {ra (hours), dec} / subsolar
{lon, lat} / subearth {lon, lat} / posangle.

The body-frame fields (subsolar/subearth/posangle) use the SAME
IAU_Mars constants (moon/constants.py) as the C core -- Leg B
validates the EPHEMERIS + the C port, not the frame constants (those
are published IAU 2009 values, cross-checked against the NAIF PCK
mars_iau2000_v1.tpc; the prime meridian is validated empirically in
Phase 2 by texture placement). The ephemeris construction matches the
C core's: Earth GEOCENTER heliocentric (EMB + Earth-EMB offset, as
eraEpv00 returns) and Mars barycenter (as eraPlan94 returns; for Mars
the barycenter/center offset is metres -- Phobos/Deimos are tiny).
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import sys
import urllib.request
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from moon import constants as C  # noqa: E402

# --- Pinned source (get_assets.py pattern: refuse on mismatch) -------------
SOURCES = {
    "de440s.bsp": {
        "url": "https://naif.jpl.nasa.gov/pub/naif/generic_kernels/spk/planets/de440s.bsp",
        "sha256": "c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2",
        "size": 32726016,
    },
}
CACHE_DIR = os.path.join(HERE, ".de440")
OUT_PATH = os.path.join(HERE, "marsinfo.json")

_AU_KM = 149_597_870.7
_ARCSEC = 206264.80624709636  # rad -> arcsec


def fetch_kernel() -> str:
    """Fetch + pin-verify the DE440s kernel; return its path."""
    os.makedirs(CACHE_DIR, exist_ok=True)
    for name, src in SOURCES.items():
        path = os.path.join(CACHE_DIR, name)
        if os.path.exists(path):
            with open(path, "rb") as f:
                blob = f.read()
            got = hashlib.sha256(blob).hexdigest()
            if got == src["sha256"] and len(blob) == src["size"]:
                print(f"cached: {path} (pin ok)")
                return path
            print(f"REFUSING cached {name}: sha256 {got} != pinned "
                  f"{src['sha256']} -- re-verify upstream, update SOURCES")
            sys.exit(1)
        print(f"fetching {src['url']} ...")
        req = urllib.request.Request(src["url"], headers={"User-Agent": "moon-phase-assets/1.0"})
        with urllib.request.urlopen(req, timeout=120) as r:
            blob = r.read()
        got = hashlib.sha256(blob).hexdigest()
        if got != src["sha256"] or len(blob) != src["size"]:
            print(f"REFUSING {name}: sha256 {got} / size {len(blob)} != pinned "
                  f"{src['sha256']} / {src['size']} -- re-verify upstream")
            sys.exit(1)
        with open(path, "wb") as f:
            f.write(blob)
        print(f"  ok: {len(blob)} bytes, sha256 pinned")
    return os.path.join(CACHE_DIR, "de440s.bsp")


def _unit(v):
    import numpy as np
    v = np.asarray(v, dtype=np.float64)
    return v / np.linalg.norm(v)


def main() -> None:
    import numpy as np
    from astropy.time import Time
    from jplephem.spk import SPK

    kpath = fetch_kernel()
    spk = SPK.open(kpath)

    # IAU_Mars body frame (moon/constants.py -- the same constants the C
    # core's mars_consts.h carries).
    ra = math.radians(C.MARS_POLE_RA_ICRF)
    dec = math.radians(C.MARS_POLE_DEC_ICRF)
    P = np.array([math.cos(dec) * math.cos(ra),
                  math.cos(dec) * math.sin(ra),
                  math.sin(dec)])
    x0 = _unit(np.array([P[2], 0.0, -P[0]]))
    y0 = _unit(np.cross(P, x0))

    def rot_axis(v, axis, theta):
        c, s = math.cos(theta), math.sin(theta)
        return v * c + np.cross(axis, v) * s + axis * float(axis @ v) * (1.0 - c)

    def body_lonlat(v, W_deg):
        th = math.radians(W_deg)
        xb, yb = rot_axis(x0, P, th), rot_axis(y0, P, th)
        lon = math.degrees(math.atan2(float(v @ yb), float(v @ xb)))
        lat = math.degrees(math.asin(float(np.clip(v @ P, -1.0, 1.0))))
        return lon, lat

    recs = []
    for year in (2025, 2026):
        for month in range(1, 13):
            iso = f"{year}-{month:02d}-01T00:00:00"
            t = Time(iso, scale="utc")
            tdb = t.tdb.jd          # SPK argument (TDB)
            tt = t.tt.jd            # prime-meridian epoch (TT; == UTC+69.184 here)

            # Heliocentric positions, composed exactly like the C core's
            # eraEpv00 (Earth GEOCENTER) + eraPlan94 (Mars barycenter):
            #   earth_geo_helio = EMB + (Earth-EMB) - Sun
            #   mars_helio      = Mars_bary - Sun
            # (jplephem indexes spk[center, target] and returns the SPK's
            # native unit -- km for DE440 -- hence the /_AU_KM.)
            p_emb = spk[0, 3].compute(tdb) / _AU_KM      # EMB rel SSB
            p_e_emb = spk[3, 399].compute(tdb) / _AU_KM  # Earth rel EMB
            p_sun = spk[0, 10].compute(tdb) / _AU_KM     # Sun rel SSB
            earth_geo_helio = p_emb + p_e_emb - p_sun
            mars_helio = spk[0, 4].compute(tdb) / _AU_KM - p_sun  # Mars bary

            mg = mars_helio - earth_geo_helio       # geocenter -> Mars (AU)
            sun = -earth_geo_helio                  # geocenter -> Sun (AU)
            S = _unit(sun - mg)                     # Mars -> Sun
            E = _unit(-mg)                          # Mars -> geocenter
            L = _unit(mg)                           # geocenter -> Mars

            W = C.MARS_PRIME_MER_W0 + C.MARS_PRIME_MER_RATE_DEG_DAY * (tt - C.MARS_J2000_JD)
            th = math.radians(W)
            xb, yb = rot_axis(x0, P, th), rot_axis(y0, P, th)

            ss_lon, ss_lat = body_lonlat(S, W)
            se_lon, se_lat = body_lonlat(E, W)

            # Camera basis: celestial-north-up, east-left (same as astro.py).
            N_sky = np.array([0.0, 0.0, 1.0])
            north = _unit(N_sky - float(N_sky @ L) * L)
            east = _unit(np.cross(north, L))
            pole = _unit(P - float(P @ L) * L)
            pa = C.MARS_POSANGLE_SIGN * math.degrees(
                math.atan2(float(pole @ east), float(pole @ north))) % 360.0

            cos_i = float(np.clip(S @ E, -1.0, 1.0))
            phase_angle = math.degrees(math.acos(cos_i))
            illum = (1.0 + cos_i) / 2.0
            distance_km = float(np.linalg.norm(mg)) * _AU_KM
            diameter_arcsec = 2.0 * math.atan(C.MARS_RADIUS_M / (distance_km * 1000.0)) * _ARCSEC

            # ICRS (= J2000) ra/dec of the geocentric Mars, hours/deg.
            r_au = float(np.linalg.norm(mg))
            ra_h = math.degrees(math.atan2(float(mg[1]), float(mg[0]))) / 15.0 % 24.0
            dec_d = math.degrees(math.asin(float(mg[2]) / r_au))

            recs.append({
                "time": datetime.strptime(iso, "%Y-%m-%dT%H:%M:%S").strftime("%d %b %Y %H:%M") + " UT",
                "phase": round(illum * 100.0, 2),
                "diameter": round(diameter_arcsec, 1),
                "distance": round(distance_km, 1),
                "j2000": {"ra": round(ra_h, 4), "dec": round(dec_d, 4)},
                "subsolar": {"lon": round(ss_lon, 4), "lat": round(ss_lat, 4)},
                "subearth": {"lon": round(se_lon, 4), "lat": round(se_lat, 4)},
                "posangle": round(pa, 4),
                "phase_angle_deg": round(phase_angle, 4),
            })
            print(f"  {recs[-1]['time']}  illum {illum*100:6.2f}%  "
                  f"d {distance_km/1e6:7.1f} Gm  ss=({ss_lon:8.3f},{ss_lat:7.3f})")

    with open(OUT_PATH, "w") as f:
        json.dump(recs, f, indent=1)
        f.write("\n")
    print(f"wrote {OUT_PATH} ({len(recs)} epochs)")


if __name__ == "__main__":
    main()
