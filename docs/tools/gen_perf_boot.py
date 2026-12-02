#!/usr/bin/env python3
"""Generate the boot-path figure for docs/verification/performance.rst —
what boot shows on the glass and what it costs the panel.

Since the 2026-11-28 boot-bake re-source (user decision 2026-11-28; the
flash-resident boot movie and the B/W flat phase disc both retired with
it) the clocks' first frame is taken by ONE core-1 producer
(moon_ui.c, the boot-bake section): with the TF hour cache enabled it
publishes the NEWEST stored hour as the old frame (a q90 DECODE, no
bake — the 2026-11-14 old-frame-then-atomic posture), the live
now-frame bakes in parallel (the rows-completed watermark drives the
home's seconds arc — docs/implementation/compute-progress), and the
finished frame lands as ONE atomic whole-panel flush. The knob (no SD
socket) keeps its saved frame (KNOB_UI_LAST_FRAME) up — or the disk
hidden under the honest pre-frame caption — until the fresh bake lands.
perf_hourly covers the STEADY state (the hourly refresh); this figure
covers BOOT, on the same visual language (log ms axis, hatched =
DATED pre-repurpose leg (the 2026-11-14 strip-reveal windows, retired
by the 2026-11-24 compute repurpose), dashed = a budget/wait constant).

Left panel: what the user sees BEFORE the now-frame lands (the old
frame / the boot black / the saved frame / the honest pre-frame
caption), priced at the cost of the landing path.
Right panel: the boot paths against the boot producer's own bounded
wait — BOOT_CLOCK_WAIT_MS (moon_ui.c, the bound on the wait for a
trustworthy clock before the degraded exit; the day-tick re-bake is
the backstop) — the card probe (the only boot path that touches the SD
bus), the S3 now-bake, the knob's clock-fix window
(KNOB_TIME_BOOT_SYNC_MS) and the knob opening bake.

The pacing constants are PARSED from the live sources (so figure and
source cannot drift apart):

  #define BOOT_CLOCK_WAIT_MS 30000      components/ui/moon_ui.c
                                        (the boot producer's clock wait)
  #define MOON_TICK_MS 50               components/ui/moon_ui.c
                                        (the tick the knob's seam rides)
  KNOB_TIME_BOOT_SYNC_MS (Kconfig 20000) components/knob_time/Kconfig
                                        (the knob's fix window; after it
                                         the glass arms on the NVS
                                         snapshot as "last known")

The rest are the 2026-12-02 bench on the current firmware, timed from
the boot producer's start (moon_boot_bake_task's t0), or documented
constants:

  card mount probe        ~1 s      (SD probe timeout — the card-less
                              boot pays it ONCE; the only boot path
                              that touches the SD bus)
  old frame up            318-323 ms S3 / 258 ms P4 (newest stored
                              hour, a q90 decode, NO bake)
  S3 now-bake compute     1431-1524 ms (400/400 rows; the watermark
                              drives the arc during it)
  P4 now-bake compute     1609-1611 ms (650/650 rows)
  knob opening bake       617-624 ms (knob_moon)
  now-frame lands         5.0-5.1 s S3 with a card (the card-less path
                              was not re-measured); 4.3 s P4 (the
                              new-moon and full-moon searches, ~1 s +
                              ~2 s on the S3, run before the bake)

Colors reuse the perf identities (gen_perf_figs.py): S3 blue, knob
violet, muted gray for the probe, red for the budget.

Run:  docs/.venv/bin/python docs/tools/gen_perf_boot.py
"""
from __future__ import annotations

import os
import re

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
MOON_UI = os.path.join(ROOT, "components", "ui", "moon_ui.c")
KNOB_TIME_KCONFIG = os.path.join(ROOT, "components", "knob_time", "Kconfig")
OUT = os.path.join(HERE, "..", "_static", "figs", "perf_boot.png")

INK = "#1c2128"
MUTED = "#5c6675"
HAIR = "#d9dde3"
BLUE = "#2b5fb0"   # S3 identity
VERM = "#c2410c"   # P4 identity
VIOLET = "#7c3aed"  # knob identity
RED = "#b91c1c"     # the budget line


def c_define(path: str, symbol: str) -> int:
    m = re.search(rf"#define {symbol}\s+(\d+)", open(path).read())
    if not m:
        raise SystemExit(f"{symbol}: no #define in {os.path.basename(path)}")
    return int(m.group(1))


def kconfig_default(path: str, symbol: str, name: str) -> int:
    """The first ``default <int>`` under ``config <symbol>`` in the live
    Kconfig — the figure reads the device's own source."""
    text = open(path).read()
    start = re.search(rf"^[ \t]*config {symbol}[ \t]*$", text, re.M)
    if not start:
        raise SystemExit(f"{symbol}: not found in {name}")
    nxt = re.search(r"^[ \t]*(?:config|menu|endmenu|choice|endchoice)\b",
                    text[start.end():], re.M)
    block = text[start.end():start.end() + (nxt.start() if nxt else len(text))]
    m = re.search(r"^[ \t]+default (\d+)", block, re.M)
    if not m:
        raise SystemExit(f"{symbol}: no literal default in {name}")
    return int(m.group(1))


# Accepted captures / documented constants (quoted, never projected —
# provenance in the module docstring and performance.rst).
PROBE_MS = 1000.0        # card-less boot SD probe timeout (~1 s, Kconfig help)
OLD_S3_MS = 320.0        # S3 old frame up, 318-323 ms (bench 2026-12-02)
OLD_P4_MS = 258.0        # P4 old frame up (bench 2026-12-02)
S3_BAKE_MS = 1480.0      # S3 now-bake compute, 1431-1524 ms, 400/400 rows
P4_BAKE_MS = 1610.0      # P4 now-bake compute, 1609-1611 ms, 650/650 rows
KNOB_BAKE_MS = 620.0     # knob opening bake, 617-624 ms
S3_LAND_LO, S3_LAND_HI = 5000.0, 5100.0  # S3 now-frame lands (card runs)
P4_LAND_MS = 4300.0      # P4 now-frame lands

plt.rcParams.update({
    "font.size": 8, "axes.edgecolor": MUTED, "axes.labelcolor": INK,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.titlesize": 8.5,
    "axes.titlecolor": INK, "figure.facecolor": "white",
})


def main() -> None:
    boot_wait = c_define(MOON_UI, "BOOT_CLOCK_WAIT_MS")
    tick = c_define(MOON_UI, "MOON_TICK_MS")
    knob_fix = kconfig_default(KNOB_TIME_KCONFIG, "KNOB_TIME_BOOT_SYNC_MS",
                               "knob_time/Kconfig")

    fig, axes = plt.subplots(1, 2, figsize=(11.0, 3.4))

    # ---- (a) what the user sees before the now-frame lands -------------
    ax = axes[0]
    rows = [(f"S3 old frame: newest stored hour\n(q90 decode, NO bake)\n{OLD_S3_MS:.0f} ms",
             OLD_S3_MS, BLUE, 0.9),
            (f"P4 old frame: newest stored hour\n{OLD_P4_MS:.0f} ms",
             OLD_P4_MS, VERM, 0.9),
            (f"S3 card-less boot: probe timeout\nthen boot black\n~{PROBE_MS:.0f} ms (once)",
             PROBE_MS, MUTED, 0.5),
            (f"knob saved frame (KNOB_UI_LAST_FRAME)\n~1 tick (MOON_TICK_MS = {tick} ms)",
             tick, VIOLET, 0.9),
            (f"knob: no saved frame — disk hidden\n(honest pre-frame caption)\n~1 tick",
             tick, VIOLET, 0.4)]
    ys = range(len(rows))
    for y, (label, val, color, alpha) in enumerate(rows):
        ax.barh(y, val, color=color, alpha=alpha, height=0.55,
                edgecolor=color)
        ax.text(val * 1.05, y, f"{val:.0f} ms", va="center", fontsize=7,
                color=INK)
    ax.set_yticks(list(ys), [r[0] for r in rows], fontsize=7)
    ax.invert_yaxis()
    ax.set_xscale("log")
    ax.set_xlim(30, 6000)
    ax.set_xlabel("landing-path cost, ms (log)")
    ax.set_title("what the user sees while the now-frame bakes\n"
                 "(the old frame / boot black / saved frame / pre-frame "
                 "caption)")
    ax.grid(axis="x", color=HAIR, linewidth=0.6)
    ax.set_axisbelow(True)

    # ---- (b) the boot paths vs the clock-wait budget --------------------
    ax = axes[1]
    rows = [
        (f"card mount probe ~{PROBE_MS/1000:.0f} s\n(the ONLY boot path that\ntouches the SD bus)",
         PROBE_MS, PROBE_MS, MUTED, "hit"),
        (f"S3 now-bake compute\n{S3_BAKE_MS:.0f} ms (the arc shows it)",
         S3_BAKE_MS, S3_BAKE_MS, BLUE, "bake"),
        (f"P4 now-bake compute\n{P4_BAKE_MS:.0f} ms", P4_BAKE_MS, P4_BAKE_MS, VERM, "bake"),
        (f"knob opening bake\n{KNOB_BAKE_MS:.0f} ms", KNOB_BAKE_MS, KNOB_BAKE_MS, VIOLET, "bake"),
        (f"knob clock-fix window\nKNOB_TIME_BOOT_SYNC_MS\n{knob_fix} ms (Kconfig)",
         knob_fix, knob_fix, VIOLET, "kcfg"),
        ("S3 now-frame lands\n5.0–5.1 s (with a card)",
         S3_LAND_LO, S3_LAND_HI, BLUE, "land"),
        (f"P4 now-frame lands\n{P4_LAND_MS/1000:.1f} s", P4_LAND_MS, P4_LAND_MS, VERM, "land"),
    ]
    ys = range(len(rows))
    for i, (label, lo, hi, color, kind) in enumerate(rows):
        if kind in ("hit", "bake"):
            ax.barh(i, hi, color=color, alpha=0.55, height=0.6, edgecolor=color)
        elif kind == "kcfg":
            ax.barh(i, hi, color="white", height=0.6, edgecolor=color,
                    hatch="..", linewidth=1.2)
        else:  # land: when the now-frame reaches the panel
            ax.barh(i, (lo + hi) / 2, color=color, alpha=0.25, height=0.6,
                    edgecolor=color)
            if hi > lo:
                ax.errorbar((lo + hi) / 2, i, xerr=(hi - lo) / 2, fmt="none",
                            ecolor=color, capsize=3, linewidth=1.0)
    ax.set_yticks(list(ys), [r[0] for r in rows], fontsize=7)
    ax.axvline(boot_wait, color=RED, linestyle="--", linewidth=1.2)
    ax.text(boot_wait * 0.90, -0.45,
            f"boot clock-wait\n{boot_wait/1000:.0f} s\nBOOT_CLOCK_WAIT_MS (moon_ui.c)\n"
            f"— bounds the wait for a\ntrustworthy clock;\nthe day-tick re-bake\nis the backstop",
            color=RED, fontsize=6.4, ha="right", va="top")
    ax.set_xscale("log")
    ax.set_xlim(300, 120000)
    ax.set_xlabel("wall ms (log) from the boot producer's start — bench 2026-12-02")
    ax.set_title("what boot costs the panel — the boot-bake section vs "
                 "the producer's own wait",
                 fontsize=8.5)
    ax.grid(axis="x", color=HAIR, linewidth=0.5)
    ax.set_axisbelow(True)
    ax.set_ylim(len(rows) - 0.4, -0.6)

    fig.tight_layout()
    fig.savefig(OUT, dpi=160, facecolor="white", bbox_inches="tight",
                pad_inches=0.08)
    print(f"wrote {os.path.relpath(OUT, HERE)}  "
          f"(boot_wait={boot_wait} tick={tick} knob_fix={knob_fix})")


if __name__ == "__main__":
    main()
