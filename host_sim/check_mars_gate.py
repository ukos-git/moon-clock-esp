"""Mars geometry gate (multi-body plan, Phase 1): the C mars_geometry
against two independent references -- the geometry-only sibling of
check_gate.py (the Moon image gate stays pristine; this script never
touches it).

Leg A (port fidelity): C vs the Python twin (assets/images/moon/moon/
mars_astro.py, which calls erfa.plan94 -- the SAME model the C core
vendors in core/erfa/plan94.c). The residual is only the float32
body-frame port, so the tolerances are tight (moon/constants.py
MARS_PORT_TOL_*).

Leg B (accuracy): C vs the committed JPL DE440 truth (marsinfo.json,
generated once by assets/images/moon/get_marsinfo.py from the pinned
de440s.bsp kernel -- the Horizons REST API at api.jpl.nasa.gov was
retired by JPL, NXDOMAIN verified 2026-12-06, and the DE kernel IS the
data Horizons serves). eraPlan94 (IERS 1994, Simon et al. 1994) is a
~0.0025 deg theory against the arcsecond-level DE, so the tolerances
(moon/constants.py MARS_DE_TOL_*) carry a wide margin over the expected
residual while still catching any structural error: a wrong np (planet
index) would miss by degrees, a wrong unit (AU vs km) by orders of
magnitude, a sign flip in the heliocentric difference by the whole
orbit.

The geometry is target-independent (the same mars_consts.h frame
constants and the same core TUs on every board), so one run suffices
for Phase 1; the Phase 3 Mars IMAGE gate will run per target like the
Moon's.

Run:
    host_sim/.venv/bin/python host_sim/check_mars_gate.py [--target s3]
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
MOON_PKG = os.path.normpath(os.path.join(HERE, "..", "assets", "images", "moon"))
sys.path.insert(0, MOON_PKG)

from moon import constants as C              # noqa: E402
from moon.mars_astro import geometry         # noqa: E402
from moon.validate import _iso               # noqa: E402

SIM_BUILD_DIRS = {"s3": "build", "p4": "build-p4", "knob": "build-knob"}
JSON_PATH = os.path.join(MOON_PKG, "marsinfo.json")

# Fields compared, and how: ("name", circular?) -- lon/posangle wrap at
# 360, lat/phase/illum/distance do not.
ANGLE_FIELDS = [
    ("subsolar_lon", True),
    ("subsolar_lat", False),
    ("subearth_lon", True),
    ("subearth_lat", False),
    ("posangle", True),
    ("phase_angle_deg", False),
]


def ang_diff(a: float, b: float, circular: bool) -> float:
    d = abs(a - b)
    if circular:
        d = min(d, 360.0 - d)
    return d


def iso_to_epoch(iso: str) -> int:
    return int(datetime.strptime(iso, "%Y-%m-%dT%H:%M").replace(tzinfo=timezone.utc).timestamp())


def run_sim(iso_list: list[str], sim: str) -> list[dict]:
    """Run moon_sim --body mars --geom over the epoch list; parse its
    JSON lines (stdout; the asset-dims banner goes to stderr)."""
    list_path = "/tmp/mars-gate-list.txt"
    with open(list_path, "w") as f:
        f.write("\n".join(iso_list) + "\n")
    r = subprocess.run([sim, "--body", "mars", "--geom", "--list", list_path],
                       capture_output=True, text=True, check=True)
    out = []
    for line in r.stdout.strip().splitlines():
        if line.startswith("{"):  # skip the trailing "N frames -> dir" line
            out.append(json.loads(line))
    if len(out) != len(iso_list):
        raise SystemExit(f"sim returned {len(out)} rows for {len(iso_list)} epochs")
    return out


def de_ref(de: dict) -> dict:
    """The DE440 truth record -> the flat field dict the compares use."""
    return {
        "subsolar_lon": de["subsolar"]["lon"],
        "subsolar_lat": de["subsolar"]["lat"],
        "subearth_lon": de["subearth"]["lon"],
        "subearth_lat": de["subearth"]["lat"],
        "posangle": de["posangle"],
        "phase_angle_deg": de["phase_angle_deg"],
        "illum": de["phase"] / 100.0,
        "distance_km": de["distance"],
    }


def compare(c_rows: list[dict], refs: list[dict], tols: dict[str, float],
            label: str) -> int:
    """One leg: per-field max residual over the epochs. Returns the
    number of failures."""
    worst: dict[str, tuple[float, str]] = {}
    fails = 0
    for c, ref in zip(c_rows, refs):
        epoch = c["utc"]
        for name, circular in ANGLE_FIELDS:
            tol = tols[name]
            d = ang_diff(c[name], ref[name], circular)
            if d > worst.get(name, (0.0, ""))[0]:
                worst[name] = (d, epoch)
            if d > tol:
                fails += 1
                print(f"  FAIL {label} {epoch} {name}: {d:.4f} > {tol}")
        for name in ("illum", "distance_km"):
            tol = tols[name]
            d = abs(c[name] - ref[name])
            if d > worst.get(name, (0.0, ""))[0]:
                worst[name] = (d, epoch)
            if d > tol:
                fails += 1
                print(f"  FAIL {label} {epoch} {name}: {d:.4g} > {tol}")
    print(f"Leg {label} max residuals:")
    for name in [n for n, _ in ANGLE_FIELDS] + ["illum", "distance_km"]:
        d, ep = worst.get(name, (0.0, "-"))
        unit = "km" if name == "distance_km" else ("" if name == "illum" else " deg")
        print(f"  {name:16s} {d:12.4f}{unit}  ({ep})")
    return fails


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", choices=sorted(SIM_BUILD_DIRS), default="s3",
                    help="which sim build to run (geometry is target-"
                         "independent; kept for interface parity)")
    ap.add_argument("--sim", default=None)
    ap.add_argument("--json", default=JSON_PATH)
    args = ap.parse_args()

    if not os.path.exists(args.json):
        raise SystemExit(
            f"missing {args.json} -- run: assets/images/moon/.venv/bin/python "
            "assets/images/moon/get_marsinfo.py")
    recs = json.load(open(args.json))
    isos = [_iso(r["time"]) for r in recs]

    sim = args.sim or os.path.join(HERE, SIM_BUILD_DIRS[args.target], "moon_sim")
    if not os.path.exists(sim):
        raise SystemExit(f"no sim at {sim} -- build host_sim first "
                         "(cmake --build host_sim/build)")

    c_rows = run_sim(isos, sim)
    py_rows = [{
        "subsolar_lon": g.subsolar_lon, "subsolar_lat": g.subsolar_lat,
        "subearth_lon": g.subearth_lon, "subearth_lat": g.subearth_lat,
        "posangle": g.posangle, "phase_angle_deg": g.phase_angle_deg,
        "illum": g.illum, "distance_km": g.distance_km,
    } for g in (geometry(iso) for iso in isos)]
    de_rows = [de_ref(r) for r in recs]

    tols_a = {
        "subsolar_lon": C.MARS_PORT_TOL_DEG, "subsolar_lat": C.MARS_PORT_TOL_DEG,
        "subearth_lon": C.MARS_PORT_TOL_DEG, "subearth_lat": C.MARS_PORT_TOL_DEG,
        "posangle": C.MARS_PORT_TOL_DEG, "phase_angle_deg": C.MARS_PORT_TOL_DEG,
        "illum": C.MARS_PORT_TOL_ILLUM, "distance_km": C.MARS_PORT_TOL_DIST_KM,
    }
    tols_b = {
        "subsolar_lon": C.MARS_DE_TOL_SUBSOLAR_DEG,
        "subsolar_lat": C.MARS_DE_TOL_SUBSOLAR_DEG,
        "subearth_lon": C.MARS_DE_TOL_SUBSOLAR_DEG,
        "subearth_lat": C.MARS_DE_TOL_SUBSOLAR_DEG,
        "posangle": C.MARS_DE_TOL_POSANGLE_DEG,
        "phase_angle_deg": C.MARS_DE_TOL_PHASE_DEG,
        "illum": C.MARS_DE_TOL_ILLUM, "distance_km": C.MARS_DE_TOL_DIST_KM,
    }

    print(f"Mars geometry gate: {len(recs)} epochs, sim {sim}")
    fails_a = compare(c_rows, py_rows, tols_a, "A")
    fails_b = compare(c_rows, de_rows, tols_b, "B")

    total = fails_a + fails_b
    print(f"\n{'PASS' if total == 0 else 'FAIL'}: {total} violation(s) "
          f"(Leg A port: {fails_a}, Leg B DE440: {fails_b})")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
