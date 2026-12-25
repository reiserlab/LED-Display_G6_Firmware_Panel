#!/usr/bin/env python3
"""Proposed brightness ranges in One-shot (design targets, not built).

One-shot: the panel scans each received frame once, so brightness follows the controller's
frame rate F: brightness = (F / 1000) * (g / 15) / 2**r of nominal, where nominal N is level 15
with the full window table in Persistent (1000 scans a second). Ranges 0 to 4 are shorter unit
pulses. Measured points are One-shot at 200 frames a second (panel/bench/dim-scan-2026-12-20.md).

Usage: range_plan_oneshot_plot.py OUT.png
"""
import sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

INK, INK2, GRID = "#191919", "#666666", "#e4e4e4"
BLUE = ["#0e3d7e", "#1757ac", "#257de0", "#519ced", "#84b9f3"]   # ranges 0..4, dark = bright
levels = list(range(1, 16))


def frac(x):
    """N/x label with at most one decimal."""
    return "N/" + (f"{x:.0f}" if abs(x - round(x)) < 0.05 else f"{x:.1f}")


fig, axes = plt.subplots(1, 2, figsize=(13, 7.2), dpi=160, sharey=True)
fig.patch.set_facecolor("white")
for ax, rate in zip(axes, (400, 200)):
    k = 1000.0 / rate
    for r in range(5):
        y = [g / 15 / 2**r / k for g in levels]
        ax.plot(levels, y, color=BLUE[r], lw=2, marker="o", ms=4.5, mec="white", mew=0.8, zorder=3)
        ax.annotate(f"range {r}:  {frac(k * 2**r)}", (15, y[-1]), xytext=(8, 0),
                    textcoords="offset points", va="center", ha="left", fontsize=9.5, color=INK)
        ax.annotate(frac(15 * k * 2**r), (1, y[0]), xytext=(-8, 0), textcoords="offset points",
                    va="center", ha="right", fontsize=8.5, color=INK2)
    # "minimum": 33 ns pulses. Measured at 200 frames a second (N/342 to N/5129); x 2 at 400.
    m15 = 342.0 * 200.0 / rate
    ymin = [g / 15 / m15 for g in levels]
    ax.plot(levels, ymin, color="#9c9c9c", lw=1.5, ls=(0, (2, 2)), zorder=2)
    note = "measured" if rate == 200 else "from the 200 value"
    ax.annotate(f"minimum:  {frac(m15)}\n(33 ns pulses, color\nshifts; {note})", (15, ymin[-1]),
                xytext=(8, 0), textcoords="offset points", va="center", ha="left", fontsize=9,
                color=INK2)
    ax.annotate("N/5129" if rate == 200 else frac(15 * m15), (1, ymin[0]), xytext=(-8, 0), textcoords="offset points",
                va="center", ha="right", fontsize=8.5, color=INK2)
    if rate == 200:
        # Measured, One-shot 200 Hz: table 73 67 93 60 level 1 (N/1111); 33 ns level 15 and level 1.
        for x, yv in [(1, 1 / 1111.0), (15, 1 / 342.0), (1, 1 / 5129.0)]:
            ax.plot([x], [yv], marker="D", ms=7, mfc="none", mec=INK, mew=1.4, ls="none", zorder=5)
        ax.text(0.6, 1 / 2.6,
                "Measured (diamonds), One-shot at 200:\n"
                "table 73 67 93 60, level 1:  N/1111\n"
                "33 ns pulses, level 15:  N/342;  level 1:  N/5129",
                fontsize=8.5, color=INK, ha="left", va="center", linespacing=1.5)
    ax.set_yscale("log")
    ax.set_ylim(1 / 9000, 1.0)
    ax.set_xlim(-0.9, 15.3)
    ax.set_xticks(levels)
    ax.grid(True, which="major", color=GRID, lw=0.8)
    ax.grid(True, which="minor", axis="y", color=GRID, lw=0.4)
    ax.set_axisbelow(True)
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)
    for s in ("left", "bottom"):
        ax.spines[s].set_color("#bbbbbb")
    ax.tick_params(colors=INK2, labelsize=9.5)
    ax.set_xlabel("gray level", color=INK, fontsize=10.5)
    ax.set_title(f"{rate} frames a second from the controller", loc="left", fontsize=11, color=INK)

axes[0].set_yticks([1 / 10, 1 / 100, 1 / 1000])
axes[0].set_yticklabels(["N/10", "N/100", "N/1000"])
axes[0].set_ylabel("brightness, fraction of nominal N (log scale)", color=INK, fontsize=10.5)
fig.suptitle("Proposed ranges in One-shot: brightness of gray levels 1 to 15 in each range",
             x=0.06, ha="left", fontsize=13, color=INK, fontweight="bold")
fig.text(0.06, 0.905,
         "Lines are design targets (not built). One-shot scans each frame once, so brightness follows the frame rate. "
         "N = level 15, full table, Persistent (1000 scans a second).",
         fontsize=9.5, color=INK2, ha="left")
fig.subplots_adjust(left=0.07, right=0.87, top=0.84, bottom=0.09, wspace=0.42)
fig.savefig(sys.argv[1], facecolor="white")
