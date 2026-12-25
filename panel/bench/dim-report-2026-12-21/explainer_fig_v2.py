#!/opt/homebrew/bin/python3.14
"""First figure of the panel dimming page, second version (2026-12-21 evening).

Changes against explainer() in the 10-10 session's report_figs.py:
  A  notes say what the burst is (one row, 15 slots, four colors in turn).
  B  is a zoom of the SAME record as A, with the place of each LED color marked.
     The first version laid four separate records (one color each) on top of
     each other; each record has its own trigger latency (0.64 to about 1.0 us),
     so the colors shifted against each other and seemed to overlap.
  D  pulse widths are read at half height, as in the page's table.

Reads the 10-10 session's photodetector records (read only) through its
report_figs.py. Run:  python3.14 explainer_fig_v2.py <bench-10-10-v2 folder> <out.png>
"""
import os
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

bench, out = sys.argv[1], sys.argv[2]
sys.path.insert(0, bench)
import report_figs as rf  # noqa: E402  (helpers only: shape() gives the records, best() the one with the most light;
#                                         on import it makes its own output folder if that is missing)

INK, MUT = "#1d1d1f", "#5f6368"
plt.rcParams.update({"font.size": 9.5, "axes.grid": True, "grid.alpha": 0.25, "figure.dpi": 130,
                     "savefig.bbox": "tight", "figure.constrained_layout.use": True,
                     "axes.spines.top": False, "axes.spines.right": False})

# Place of each color's light inside a slot, us after the slot's first light.
# Start: median edge-to-first-light of the one-color sets, 0 dB run (0.873, 1.385, 2.063, 3.146 us);
# length: median pulse width at half height (474, 634, 1045, 738 ns).
PLACE = {"violet": (0.000, 0.474), "blue": (0.512, 0.634), "yellow": (1.190, 1.045), "orange-red": (2.273, 0.738)}
SLOT = 3.080


def one(folder, name):
    y, ar, fs, pre = rf.shape(folder, name)
    tr = rf.best(y, ar)[0]
    return tr, fs, pre, (np.arange(len(tr)) - pre) / fs * 1e6


def width_ns(tr, fs, frac=0.5):
    up, dn = rf.pulses(tr, fs, frac)
    return float(np.median(dn - up) / fs * 1e9), up, dn


fig = plt.figure(figsize=(12, 13.2))
gs = fig.add_gridspec(5, 2, height_ratios=[1.15, 1.25, 1.15, 1.15, 0.62])

# ---------------------------------------------------------------- A: the whole burst of one row
tr, fs, pre, t = one(rf.PD0, "pd_B2_all_L15_r0")
mv = tr * 1e3
top = mv.max()
up, dn = rf.pulses(tr, fs, 0.25)
t0 = (up[0] - pre) / fs * 1e6                 # first light of the row
end = (dn[-1] - pre) / fs * 1e6               # last light of the row
a = fig.add_subplot(gs[0, :])
a.axvspan(t0 + SLOT, t0 + 3 * SLOT, color="#000", alpha=0.08, lw=0)
a.plot(t, mv, color="#333", lw=0.7)
a.axvline(0, color="#c0392b", lw=1.4)
a.text(-0.4, top * 0.62, "trigger\nedge", color=INK, fontsize=9, ha="right", va="center")
a.annotate("", xy=(t0, top * 1.16), xytext=(end, top * 1.16), arrowprops=dict(arrowstyle="<->", lw=0.9, color=INK))
a.text((t0 + end) / 2, top * 1.22, "ONE row of the panel, lit as 15 equal slots; a pixel at gray level n is lit in the first n slots.\n"
       "A row is a group of 20 LEDs, 5 of each color, that are driven together (this test pattern lit up to 10 of them).", ha="center", va="bottom", fontsize=9.5, color=INK)
a.text(t0 + 2 * SLOT, -27, "two slots (3.08 µs each),\nzoomed in B", ha="center", va="center", fontsize=8.5, color=INK)
a.axvline(end, color=INK, ls="--", lw=0.8)
a.text(end + 0.5, top * 0.95, f"last light at {end:.0f} µs, then dark.\nThe next trigger edge lights\nthe next row; 20 edges show\nthe whole panel once.",
       fontsize=9, va="top", color=INK)
a.set_xlim(-7, 62); a.set_ylim(-38, top * 1.62)
a.set_ylabel("detector (mV)"); a.set_xlabel("time after the trigger edge (µs)")
a.set_title("A. One trigger edge lights ONE row (all four colors on, gray level 15, range 0, standard table)", fontsize=10.5, loc="left", fontweight="bold")

# ---------------------------------------------------------------- B: two slots of the same record
b = fig.add_subplot(gs[1, :])
lo, hi = t0 + SLOT - 0.35, t0 + 3 * SLOT + 0.25
sel = (t >= lo) & (t <= hi)
for k in (1, 2):
    for c, (st, ln) in PLACE.items():
        x0 = t0 + k * SLOT + st
        b.axvspan(x0, x0 + ln, color=rf.CC[c], alpha=0.16, lw=0)
        b.plot([x0, x0 + ln], [top * 1.12] * 2, color=rf.CC[c], lw=5, solid_capstyle="butt")
        if k == 1:
            b.text(x0 + ln / 2, top * 1.19, f"{c}\n{ln * 1e3:.0f} ns", ha="center", va="bottom", fontsize=9, color=INK)
        else:
            b.text(x0 + ln / 2, top * 1.19, c, ha="center", va="bottom", fontsize=9, color=INK)
b.plot(t[sel], mv[sel], color="#222", lw=1.0)
b.annotate("", xy=(t0 + SLOT, -9), xytext=(t0 + 2 * SLOT, -9), arrowprops=dict(arrowstyle="<->", lw=0.9, color=INK))
b.text(t0 + 1.5 * SLOT, -17, "one slot, 3.08 µs", ha="center", fontsize=9, color=INK)
b.text(hi + 0.08, top * 0.62, "The four heights are the four\nLED colors, one at a time:\n"
       "each color is lit alone, for its\nown time (the \"table\"), then\nthe next. The heights differ\n"
       "because the colors are not\nequally bright for this detector.\n\n"
       "Colored bars: where each color's\nlight is in separate records with\nonly that color on (medians of\nabout 900 records each).",
       fontsize=8.8, va="center", color=INK)
b.set_xlim(lo, hi + 2.55); b.set_ylim(-24, top * 1.55)
b.set_ylabel("detector (mV)"); b.set_xlabel("time after the trigger edge (µs)")
b.set_title("B. Zoom on two slots of the same record: the four LED colors take turns, and they do not overlap", fontsize=10.5, loc="left", fontweight="bold")

# ---------------------------------------------------------------- C: gray level
c_ax = fig.add_subplot(gs[2, 0])
for i, (lv, nm) in enumerate(((1, "pd_D1_yellow_L1_r0"), (4, "pd_D1_yellow_L4_r0"), (8, "pd_D1_yellow_L8_r0"), (15, "pd_B2_yellow_L15_r0"))):
    tr, fs, pre, tt = one(rf.PD20, nm)
    k = tt < 48.5; c_ax.plot(tt[k], tr[k] / tr.max() + i * 1.25, color=rf.CC["yellow"], lw=0.8)
    c_ax.text(51, i * 1.25 + 0.3, f"gray level {lv}", fontsize=9, color=INK)
c_ax.set_xlim(-2, 68); c_ax.set_yticks([]); c_ax.set_xlabel("time after the trigger edge (µs)")
c_ax.set_title("C. GRAY LEVEL: level n lights the first n of the\n15 slots; the pulses themselves do not change", fontsize=10, loc="left", fontweight="bold")

# ---------------------------------------------------------------- D: range
d_ax = fig.add_subplot(gs[2, 1])
widths = {}
for i, (rg, nm) in enumerate(((0, "pd_B2_yellow_L15_r0"), (1, "pd_D3_yellow_L15_r1"), (4, "pd_B3_yellow_L15_r4"), (6, "pd_B3_yellow_L15_r6"))):
    tr, fs, pre, tt = one(rf.PD0, nm)
    w, up, dn = width_ns(tr, fs)
    e = (dn[-1] - pre) / fs * 1e6
    widths[rg] = (w, e)
    k = tt < 48.5; d_ax.plot(tt[k], tr[k] / tr.max() + i * 1.25, color=rf.CC["yellow"], lw=0.7)
    note = f"{w:.0f} ns pulses" if rg < 6 else "pulses too short for\nthis detector to resolve"
    head = "range 0 (full light)" if rg == 0 else f"range {rg} (1/{2 ** rg} of the light)"
    d_ax.text(51, i * 1.25 + 0.18, f"{head}\n{note}", fontsize=8.5, color=INK)
d_ax.set_xlim(-2, 86); d_ax.set_yticks([]); d_ax.set_xlabel("time after the trigger edge (µs)")
d_ax.set_title("D. RANGE, the new brightness control: each step makes\nevery pulse about half as wide; still 15 slots", fontsize=10, loc="left", fontweight="bold")

# ---------------------------------------------------------------- E: table
e_ax = fig.add_subplot(gs[3, 0])
for i, (nm, lab) in enumerate((("pd_B2_yellow_L15_r0", "standard table"), ("pd_D2_yellow_L15_r0_half", "table at 1/2"), ("pd_D2_yellow_L15_r0_derived", "table at 1/3"))):
    tr, fs, pre, tt = one(rf.PD20, nm)
    w, up, dn = width_ns(tr, fs)
    e = (dn[-1] - pre) / fs * 1e6
    k = tt < 48.5; e_ax.plot(tt[k], tr[k] / tr.max() + i * 1.25, color=rf.CC["yellow"], lw=0.8)
    e_ax.text(51, i * 1.25 + 0.25, f"{lab}\nrow ends {e:.0f} µs after the edge", fontsize=8.5, color=INK)
e_ax.set_xlim(-2, 86); e_ax.set_yticks([]); e_ax.set_xlabel("time after the trigger edge (µs)")
e_ax.set_title("E. TABLE: a shorter table shortens every pulse and\nthe whole row, so a faster trigger fits", fontsize=10, loc="left", fontweight="bold")

# ---------------------------------------------------------------- F: how they combine
f_ax = fig.add_subplot(gs[3, 1]); f_ax.axis("off")
f_ax.text(0.0, 0.98, "How the three settings combine", fontsize=10, fontweight="bold", va="top", color=INK)
f_ax.text(0.0, 0.84,
          "light of a pixel  ≈  gray level  ×  pulse width  ÷  2^range   (ideal values)\n\n"
          "•  Gray level (0 to 15): how many of the 15 slots are lit.\n"
          "•  Pulse width: from the table, one value per LED color.\n"
          "•  Range (0 to 6): halves the pulse width per step (exactly: the\n"
          "    part above the dead time, rounded to whole clock steps).\n\n"
          "Gray level and range multiply: 15 levels × 7 ranges cover\n"
          "about 1 : 960 in brightness, and the number of gray levels\n"
          "is the same in every range.\n\n"
          "The row must end before the next trigger edge: typically about\n"
          "47 µs with the standard table at range 0, about 17 µs with the\n"
          "table at 1/3. A few rows in a thousand start 2 to 5 µs late.",
          fontsize=9.5, va="top", color=INK, linespacing=1.35)

g_ax = fig.add_subplot(gs[4, :]); g_ax.axis("off")
g_ax.text(0.0, 0.95,
          "All traces are single measured records from one panel (photodetector, 2026-12-21), not drawings; of each set of records, the one with the\n"
          "most light is drawn. Time zero is the trigger edge as computed from the start of the signal generator; the trigger line itself was not\n"
          "recorded. C, D and E show the yellow LEDs alone, at gray level 15 and range 0 unless marked.\n"
          "A, B and D: detector at its fast setting (about 45 ns); C and E: slower setting (about 260 ns),\n"
          "which rounds the pulse edges. The dips below zero and the overshoots at the pulse edges are most likely the detector's response (light cannot\n"
          "be negative). A halving is not exact at the dimmest ranges: a pulse is a whole number of 6.67 ns clock steps, and each LED color gives almost no light\n"
          "in the first 13 to 39 ns of a pulse (the \"dead time\", fitted from the light measurements; the firmware allows for it).",
          fontsize=8.8, va="top", color=MUT, linespacing=1.4)

fig.suptitle("How one row of the panel is lit, and what gray level, range and table change (Triggered mode, measured)", fontsize=12.5, fontweight="bold")
os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
fig.savefig(out); plt.close(fig)
print("wrote", out)
print("row first light %.3f us, last light %.3f us" % (t0, end))
print("yellow widths at half height (ns), row end (us):", {k: (round(v[0]), round(v[1], 1)) for k, v in widths.items()})
