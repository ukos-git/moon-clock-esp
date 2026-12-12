"""UTC -> Martian geometry in the IAU_Mars body frame (the Mars twin of
``astro.py``).

Ephemeris: pyerfa's ``erfa.epv00`` (Earth) + ``erfa.plan94`` (Mars, the
IERS 1994 planetary elements, Simon et al. 1994) -- the SAME models the
C core vendors (``core/erfa/{epv00,plan94}.c``), so the C-vs-Python diff
(host_sim/check_mars_gate.py Leg A) measures only the float32
body-frame port, not the ephemeris. Leg B of that gate compares the C
against the committed JPL DE440 truth (``marsinfo.json``), which is
where the ephemeris accuracy (~0.0025 deg theory vs arcsecond DE) is
gated.

``eraPlan94`` returns HELIOCENTRIC J2000.0 positions in AU (``np`` is
1-based: 4 = Mars), so the geocentric Mars vector is the DIFFERENCE of
the two heliocentric vectors -- exactly the C construction:

    mg  = Mars_helio - Earth_helio   (geocenter -> Mars)
    sun = -Earth_helio               (geocenter -> Sun)
    S = sun - mg;  E = -mg;  L = mg

The body frame is the PUBLISHED IAU 2009 frame (``constants.MARS_*``,
Archival et al. 2011 / NAIF PCK mars_iau2000_v1.tpc), not an empirical
fit -- unlike the Moon's frame (fitted against NASA SVS ground truth).

Time: the UTC epoch converts to a TDB day exactly like the C core
(TT = UTC + 69.184 s, TT ~ TDB at this precision), so Leg A is a pure
port check.
"""
from __future__ import annotations

import math
from datetime import datetime, timezone

import erfa
import numpy as np

from . import constants as C
from .astro import Geometry, _to_body, _unit, body_basis, body_lonlat

_TT_OFF_S = 69.184  # TT - UTC, 2017..2035 (no leap second in that window)


def _epoch(utc) -> int:
    """Accept an int/float UTC epoch or a 'YYYY-MM-DDTHH:MM' ISO string."""
    if isinstance(utc, str):
        dt = datetime.strptime(utc, "%Y-%m-%dT%H:%M").replace(tzinfo=timezone.utc)
        return int(dt.timestamp())
    return int(utc)


def _jd_tdb(utc) -> float:
    """JD(TDB) of the instant, via the C core's exact convention."""
    d_ut = _epoch(utc) / 86400.0 + 2440587.5  # JD(UT)
    return d_ut + _TT_OFF_S / 86400.0


def pole_vector() -> np.ndarray:
    """ICRF unit pole vector of the IAU_Mars frame (published constant)."""
    ra, dec = math.radians(C.MARS_POLE_RA_ICRF), math.radians(C.MARS_POLE_DEC_ICRF)
    return np.array([math.cos(dec) * math.cos(ra),
                     math.cos(dec) * math.sin(ra),
                     math.sin(dec)])


def prime_meridian(jd: float) -> float:
    """Prime meridian W(deg) at Julian Date ``jd``."""
    return C.MARS_PRIME_MER_W0 + C.MARS_PRIME_MER_RATE_DEG_DAY * (jd - C.MARS_J2000_JD)


def geometry(utc) -> Geometry:
    """Full Martian geometry for a UTC epoch or 'YYYY-MM-DDTHH:MM' string."""
    jd = _jd_tdb(utc)
    d1, d2 = C.MARS_J2000_JD, jd - C.MARS_J2000_JD

    pvh, _pvb = erfa.epv00(d1, d2)
    eh = np.asarray(pvh[0], dtype=np.float64)      # Earth helio p (AU)
    sun = -eh                                       # Sun geocentric

    pv = erfa.plan94(d1, d2, 4)                     # 4 = Mars (1-based)
    mg = np.asarray(pv[0], dtype=np.float64) - eh   # geocentric Mars (AU)

    S = _unit(sun - mg)        # Mars -> Sun (ICRF)
    E = _unit(-mg)             # Mars -> geocenter
    L = _unit(mg)              # geocenter -> Mars (line of sight, = -E)

    P = pole_vector()
    W = prime_meridian(jd)
    basis = body_basis(P, W)

    S_body = _to_body(S, basis)
    E_body = _to_body(E, basis)

    ss_lon, ss_lat = body_lonlat(S, P, W)
    se_lon, se_lat = body_lonlat(E, P, W)

    cos_i = float(np.clip(S @ E, -1.0, 1.0))
    phase_angle_deg = math.degrees(math.acos(cos_i))
    illum = (1.0 + cos_i) / 2.0

    # --- camera basis (celestial-north-up, east-left), ICRF then body ---
    N_sky = np.array([0.0, 0.0, 1.0])
    north = _unit(N_sky - float(N_sky @ L) * L)
    east = _unit(np.cross(north, L))
    right = -east
    right_body = _to_body(right, basis)
    up_body = _to_body(north, basis)

    # --- position angle (the body pole's sky position angle) ---
    pole_icrf = _unit(basis[2])
    Np = _unit(pole_icrf - float(pole_icrf @ L) * L)
    pa = C.MARS_POSANGLE_SIGN * math.degrees(math.atan2(float(Np @ east), float(Np @ north)))
    pa = pa % 360.0

    distance_km = float(np.linalg.norm(mg)) * 149_597_870.7

    iso = utc if isinstance(utc, str) else datetime.fromtimestamp(
        _epoch(utc), tz=timezone.utc).strftime("%Y-%m-%dT%H:%M")
    return Geometry(
        utc=iso,
        subsolar_lon=ss_lon,
        subsolar_lat=ss_lat,
        subearth_lon=se_lon,
        subearth_lat=se_lat,
        posangle=pa,
        phase_angle_deg=phase_angle_deg,
        illum=illum,
        distance_km=distance_km,
        S_body=_unit(S_body),
        E_body=_unit(E_body),
        right_body=right_body,
        up_body=up_body,
    )


def main() -> None:
    """CLI: python -m moon.mars_astro <utc>  (epoch seconds or ISO)."""
    import sys

    if len(sys.argv) < 2:
        print("usage: python -m moon.mars_astro <utc>")
        return
    g = geometry(sys.argv[1])
    print(f"UTC {g.utc}")
    print(f"  subsolar   ({g.subsolar_lon:9.3f}, {g.subsolar_lat:9.3f})")
    print(f"  subearth   ({g.subearth_lon:9.3f}, {g.subearth_lat:9.3f})")
    print(f"  posangle   {g.posangle:9.3f}")
    print(f"  phase ang  {g.phase_angle_deg:9.3f}   illum {g.illum:.4f}")
    print(f"  distance   {g.distance_km:9.0f} km")


if __name__ == "__main__":
    main()
