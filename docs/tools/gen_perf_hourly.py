#!/usr/bin/env python3
"""Generate the hourly-refresh ladder comparison figure for
docs/verification/performance.rst — the live pipeline's cost ladder.

The once-per-hour refresh has two outcomes the product pays for (a warm
TF hour-cache hit, or a cold cycle: miss + bake + write-through store),
and the 2026-12-01 bench (CONFIG_TEST_HOURLY_FORCE_S + the auto-wake
hook, the current firmware) measured them on the S3 and the P4. This
figure puts them on one log millisecond axis beside the source constant
they are judged against (HOURLY_BUDGET_MS), so the ladder reads as the
producer's actual decision space. The live hourly keeps the old frame
up the whole cycle (no 0x51 traffic, no fade) and the arc sweeps the
watermark (docs/implementation/compute-progress).

  warm TF hit, S3          218–276 ms
  warm TF hit, P4          224–257 ms
  cold cycle, S3           1910–2487 ms (whole cycle, compute 1743–2034)
  cold cycle, P4           2067 ms (whole cycle, compute 1646)
  static bake, S3 / P4     1743–2217 / 1621–1623 ms (strip-loop compute)
  static bake, knob        1276 ms (knob_moon; the knob has no TF card)

  producer budget          5000 ms      (HOURLY_BUDGET_MS,
                           components/ui/moon_ui.c)
  pre-fix hourly cycle     ~8200 ms     (cache-policy leg re-ran the
                           ~8.2 s ephemeris scan every cycle — the
                           bench-#44 catch that blew the budget every
                           hour before the memoization)

Bars carry their measured min–max as an error bar. Colors reuse the
perf identities (gen_perf_figs.py): S3 blue, P4 vermilion, knob violet,
budget red.

Run:  docs/.venv/bin/python docs/tools/gen_perf_hourly.py
"""
from __future__ import annotations

import os

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "_static", "figs", "perf_hourly.png")

INK = "#1c2128"
MUTED = "#5c6675"
BLUE = "#2b5fb0"    # S3 identity
VIOLET = "#7c3aed"  # knob identity
VERM = "#c2410c"    # P4 identity
RED = "#b91c1c"     # the budget line

# (label, lo_ms, hi_ms, board) — the 2026-12-01 bench, current firmware
P4_COLD = (2067, 2067)  # the 20:00 hour crossing, compute 1646 ms
ROWS = [
    ("S3 warm TF hit  218–276 ms", 218, 276, "S3"),
    ("P4 warm TF hit  224–257 ms", 224, 257, "P4"),
    ("S3 cold cycle  1910–2487 ms", 1910, 2487, "S3"),
]
if P4_COLD:
    ROWS.append((f"P4 cold cycle  {P4_COLD[0]}–{P4_COLD[1]} ms", P4_COLD[0], P4_COLD[1], "P4"))
ROWS += [
    ("S3 static bake  1743–2217 ms", 1743, 2217, "S3"),
    ("P4 static bake  1621–1623 ms", 1621, 1623, "P4"),
    ("knob static bake  1276 ms", 1276, 1276, "knob"),
]
PRE_FIX_MS = 8200.0
BUDGET_MS = 5000.0

plt.rcParams.update({
    "font.size": 8, "axes.edgecolor": MUTED, "axes.labelcolor": INK,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.titlesize": 8.5,
    "axes.titlecolor": INK, "figure.facecolor": "white",
})


def main() -> None:
    fig, ax = plt.subplots(figsize=(8.6, 3.3))
    ys = range(len(ROWS))
    colors = {"S3": BLUE, "P4": VERM, "knob": VIOLET}
    for i, (label, lo, hi, board) in enumerate(ROWS):
        color = colors[board]
        ax.barh(i, (lo + hi) / 2, color=color, height=0.62, alpha=0.75,
                edgecolor=color)
        if hi > lo:
            ax.errorbar((lo + hi) / 2, i, xerr=(hi - lo) / 2, fmt="none",
                        ecolor=INK, capsize=3, linewidth=1.0)
    ax.set_yticks(list(ys))
    ax.set_yticklabels([r[0] for r in ROWS], fontsize=7.5)
    ax.axvline(BUDGET_MS, color=RED, linestyle="--", linewidth=1.2)
    ax.text(BUDGET_MS, -1.35, "producer budget 5000 ms\nHOURLY_BUDGET_MS (moon_ui.c)",
            color=RED, fontsize=7, ha="center", va="center")
    ax.scatter([PRE_FIX_MS], [1.0], marker="x", s=70, color=RED, zorder=5)
    ax.text(PRE_FIX_MS * 1.07, 1.0, "pre-fix hourly cycle ~8200 ms:\nthe cache-policy leg\nblew the budget (bench #44)",
            color=RED, fontsize=6.6, ha="left", va="center")
    ax.set_xscale("log")
    ax.set_xlim(80, 20000)
    ax.set_xlabel("wall ms (log) — hourly refresh ladder and the static bakes (bench 2026-12-01)")
    ax.set_title("what the most frequent refresh actually costs — every outcome vs the budget",
                 fontsize=8.5)
    ax.grid(axis="x", color="#d9dde3", linewidth=0.5)
    ax.set_axisbelow(True)
    ax.set_ylim(len(ROWS) - 0.4, -2.1)
    fig.tight_layout()
    fig.savefig(OUT, dpi=160, facecolor="white", bbox_inches="tight",
                pad_inches=0.08)
    print(f"wrote {os.path.relpath(OUT, HERE)}")


if __name__ == "__main__":
    main()
