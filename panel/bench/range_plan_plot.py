#!/usr/bin/env python3
"""Proposed brightness ranges (design targets, not built): gray levels 1 to 15 in each range.

Range r, level g: brightness = (g / 15) / 2**r of nominal (N = level 15, full window table).
Ranges 0 to 4: shorter unit pulses. Ranges 5 and 6: the range 4 pulses with each row lit
every 2nd / 4th scan (500 / 250 Hz per LED at 1000 scans a second).
Measured points are from panel/bench/dim-scan-2026-12-20.md (v0.5 panels).

Usage: range_plan_plot.py OUT.png
"""
import sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

INK, INK2, GRID = "#191919", "#666666", "#e4e4e4"
BLUE = ["#0e3d7e", "#1757ac", "#257de0", "#519ced", "#84b9f3"]   # ranges 0..4, dark = bright
ORANGE = "#f47230"                                                # ranges 5, 6 (row density)

levels = list(range(1, 16))
fig, ax = plt.subplots(figsize=(10, 7.2), dpi=160)
fig.patch.set_facecolor("white")

for r in range(7):
    y = [g / 15 / 2**r for g in levels]
    color = BLUE[r] if r < 5 else ORANGE
    ax.plot(levels, y, color=color, lw=2, ls="-" if r != 6 else (0, (5, 2)),
            marker="o", ms=4.5, mec="white", mew=0.8, zorder=3)
    top = "N" if r == 0 else f"N/{2**r}"
    how = "" if r < 5 else ("  (rows at 500 Hz)" if r == 5 else "  (rows at 250 Hz)")
    ax.annotate(f"range {r}:  {top}{how}", (15, y[-1]), xytext=(8, 0), textcoords="offset points",
                va="center", ha="left", fontsize=9.5, color=INK)
    ax.annotate(f"N/{15 * 2**r}", (1, y[0]), xytext=(-8, 0), textcoords="offset points",
                va="center", ha="right", fontsize=8.5, color=INK2)

# Optional "minimum" setting: measured, 33 ns pulses, One-shot 200 Hz (report 5k).
ymin = [g / 15 / 342 for g in levels]
ax.plot(levels, ymin, color="#9c9c9c", lw=1.5, ls=(0, (2, 2)), zorder=2)
ax.annotate("minimum:  N/342  (33 ns pulses, 200 Hz,\ncolor shifts; measured)", (15, ymin[-1]),
            xytext=(8, 0), textcoords="offset points", va="center", ha="left", fontsize=9, color=INK2)
ax.annotate("N/5129", (1, ymin[0]), xytext=(-8, 0), textcoords="offset points",
            va="center", ha="right", fontsize=8.5, color=INK2)

# Measured points that sit on or near a proposed line (existing tables, not the proposed ranges).
meas = [(15, 0.995), (15, 1 / 15.3), (1, 1 / 230.0)]
for x, y in meas:
    ax.plot([x], [y], marker="D", ms=7, mfc="none", mec=INK, mew=1.4, ls="none", zorder=5)
ax.text(15.0, 1 / 185.0,
        "Measured (diamonds):\n"
        "counted scan, full table, level 15:  0.99 to 1.00 N\n"
        "table 73 67 93 60, level 15:  N/15.3;  level 1:  N/230",
        fontsize=8.5, color=INK, ha="right", va="center", linespacing=1.5)

ax.set_yscale("log")
ax.set_ylim(1 / 9000, 1.6)
ax.set_xlim(-0.6, 15.3)
ax.set_xticks(levels)
ticks = [1, 1 / 10, 1 / 100, 1 / 1000]
ax.set_yticks(ticks)
ax.set_yticklabels(["N", "N/10", "N/100", "N/1000"])
ax.grid(True, which="major", color=GRID, lw=0.8)
ax.grid(True, which="minor", axis="y", color=GRID, lw=0.4)
ax.set_axisbelow(True)
for s in ("top", "right"):
    ax.spines[s].set_visible(False)
for s in ("left", "bottom"):
    ax.spines[s].set_color("#bbbbbb")
ax.tick_params(colors=INK2, labelsize=9.5)
ax.set_xlabel("gray level", color=INK, fontsize=10.5)
ax.set_ylabel("brightness, fraction of nominal (log scale)", color=INK, fontsize=10.5)
fig.suptitle("Proposed ranges: brightness of gray levels 1 to 15 in each range",
             x=0.07, ha="left", fontsize=13, color=INK, fontweight="bold")
ax.set_title("Lines are design targets (not built). Blue: shorter pulses. Orange: the range 4 pulses, "
             "rows lit every 2nd or 4th scan.\nDiamonds: measured on v0.5 panels with existing tables.",
             loc="left", fontsize=9.5, color=INK2, pad=10)
fig.subplots_adjust(left=0.11, right=0.72, top=0.86, bottom=0.09)
fig.savefig(sys.argv[1], facecolor="white")
