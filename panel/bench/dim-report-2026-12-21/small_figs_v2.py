#!/opt/homebrew/bin/python3.14
"""Two figures of the panel dimming page, redrawn for its second edition (2026-12-21 evening).

  02_soak_temps_counters_v2.png   panel temperatures and error counters of the overnight test
                                  (the first edition's two titles ran into each other)
  13_pd_persistent_oneshot_v2.png two rows that follow each other, in Persistent and One-shot mode, with the
                                  change from one row to the next marked. The records are 79 us long: the
                                  first row whole (15 pulses), the next row in part (11 pulses). The
                                  Persistent record is CHOSEN to start on a row of the same height as the
                                  One-shot record (an illustration, not a proof that it is the same row).

Reads the 10-10 session's bench logs (read only):
  <bench>/logs/range2-soak_20261221_run3_readbacks.jsonl
  <bench>/logs/pd_20261221/pd_B5_{persistent,oneshot200}_yellow_L15_r0.npz

Run:  python3.14 small_figs_v2.py <bench-10-10-v2 folder> <output folder>
"""
import json
import os
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
from matplotlib.ticker import FuncFormatter

BENCH, OUT = sys.argv[1], sys.argv[2]
LOGS = os.path.join(BENCH, "logs")
plt.rcParams.update({"font.size": 9, "axes.grid": True, "grid.alpha": 0.3, "figure.dpi": 130,
                     "savefig.bbox": "tight", "figure.constrained_layout.use": True})
BLUE, RED, YELLOW, INK = "#1f6fd0", "#d1401f", "#c9a000", "#333333"


def hms(t):
    h, m, s = (int(x) for x in t.split(":"))
    return h + m / 60 + s / 3600


def soak_readbacks():
    rb = [json.loads(l) for l in open(os.path.join(LOGS, "range2-soak_20261221_run3_readbacks.jsonl"))]
    fig, ax = plt.subplots(1, 2, figsize=(9.6, 3.4), width_ratios=[1.25, 1])
    t = [hms(x["time"]) for x in rb]
    for p in sorted(rb[0]["panels"], key=int):
        ax[0].plot(t, [x["panels"][p].get("temp", np.nan) for x in rb], lw=0.8, color=RED if int(p) > 10 else BLUE)
    ax[0].xaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{int(v)}:{int(round((v % 1) * 60)):02d}"))
    ax[0].set_xlabel("time of day"); ax[0].set_ylabel("panel temperature (°C)")
    ax[0].set_title("Panel temperatures, one line per panel", fontsize=9.5)
    ax[0].legend(handles=[Line2D([], [], color=BLUE, lw=1.5, label="panels 1 to 10 (LED set v0.5)"),
                          Line2D([], [], color=RED, lw=1.5, label="panels 11 to 20 (LED set v0.4)")],
                 fontsize=8, loc="upper center", ncol=2, frameon=False)
    lo, hi = ax[0].get_ylim(); ax[0].set_ylim(lo, hi + 1.2)          # room for the legend above the lines

    names = {"queue_drops": "frames dropped\nfrom the queue", "scan_faults": "scan\nfaults",
             "frames_skipped": "frames\nskipped", "errors_shown": "errors\nshown"}
    # every read-back must hold all 20 panels and all four counters: a missing value is not a zero
    for x in rb:
        if sorted(x["panels"], key=int) != [str(i) for i in range(1, 21)]:
            raise SystemExit(f"read-back at {x['time']}: panels {sorted(x['panels'], key=int)}")
        for p, v in x["panels"].items():
            if any(c not in v for c in names) or "temp" not in v:
                raise SystemExit(f"read-back at {x['time']}, panel {p}: a counter or the temperature is missing")
    # a counter that goes down is a reset (a restart of the panel): then "last minus first" would hide errors
    for p in rb[0]["panels"]:
        for c in names:
            seq = [x["panels"][p][c] for x in rb]
            if any(b < a for a, b in zip(seq, seq[1:])):
                raise SystemExit(f"panel {p}: counter {c} went down during the run: {seq}")
    tot = {c: sum(rb[-1]["panels"][p][c] - rb[0]["panels"][p][c] for p in rb[0]["panels"]) for c in names}
    ax[1].bar(range(len(tot)), list(tot.values()), color="#444")
    ax[1].set_xticks(range(len(tot)), [names[c] for c in tot])
    ax[1].set_ylim(0, 5); ax[1].set_ylabel("increase over the run")
    ax[1].set_title(f"Panel error counters, all 20 panels ({len(rb)} read-backs)", fontsize=9.5)
    for i, v in enumerate(tot.values()):
        ax[1].text(i, v + 0.12, str(v), ha="center")
    fig.savefig(os.path.join(OUT, "02_soak_temps_counters_v2.png")); plt.close(fig)
    temps = [x["panels"][p]["temp"] for x in rb for p in x["panels"]]
    print("read-backs", len(rb), "temperature", min(temps), "to", max(temps), "counter increase", tot)


def load(name):
    d = np.load(os.path.join(LOGS, "pd_20261221", name + ".npz")); m = json.loads(str(d["meta"]))
    x = d["det"].astype(np.float32) * float(d["det_scale"]) + float(d["det_offset"])
    return x, float(d["fs_hz"]), int(m["pre"]), m


def rows_of(tr, fs, pre):
    """height above the dark level of the first and the second row in a record that starts at a row's first pulse"""
    n = int(46.2e-6 * fs); dark = float(np.median(tr[:pre - 50]))
    return float(tr[pre:pre + n].max()) - dark, float(tr[pre + n + 60:pre + 2 * n].max()) - dark, float(tr[:pre - 5].max()) - dark


def persistent_oneshot():
    xo, fs, pre, mo = load("pd_B5_oneshot200_yellow_L15_r0")
    xp, fsp, prep, mp = load("pd_B5_persistent_yellow_L15_r0")
    if not (fs == fsp and pre == prep): raise SystemExit("the two records differ in sample rate or pre-trigger length")
    o1, o2, _ = rows_of(xo[0], fs, pre)
    # Persistent: the scope triggers on whichever row comes next. Take the first record that starts on the same row
    # as the One-shot record (same height, dark before it), so the two panels show the same two rows.
    pick = None
    for i in range(xp.shape[0]):
        a, b, before = rows_of(xp[i], fs, pre)
        if abs(a - o1) < 0.01 and abs(b - o2) < 0.01 and before < 0.3 * a:
            pick = i; break
    if pick is None: raise SystemExit("no Persistent record starts on the same row as the One-shot record")
    p1, p2, _ = rows_of(xp[pick], fs, pre)
    heights = sorted({round(rows_of(xp[i], fs, pre)[0], 2) for i in range(xp.shape[0])})
    print(f"One-shot rows {o1:.3f} {o2:.3f} V (second/first {o2 / o1:.3f}); Persistent record {pick}: {p1:.3f} {p2:.3f} V "
          f"(second/first {p2 / p1:.3f}); first-row heights seen in Persistent records: {heights}")

    fig, ax = plt.subplots(1, 2, figsize=(10.4, 3.5), sharey=True)
    t = (np.arange(xo.shape[1]) - pre) / fs * 1e6
    for a, tr, lab, r1, r2 in ((ax[0], xp[pick], "Persistent (frame shown 1000 times a second)", p1, p2),
                               (ax[1], xo[0], "One-shot, 200 frames a second", o1, o2)):
        a.plot(t, tr, lw=0.6, color=YELLOW)
        a.axvline(45.5, color=INK, ls="--", lw=0.8)
        a.set_ylim(-0.01, 0.56); a.set_xlim(-3, 82)
        a.text(21.5, 0.455, "one row of LEDs:\n15 pulses, 46 µs", ha="center", va="bottom", fontsize=8, color=INK)
        a.text(63.5, 0.455, f"the next row of the\nsame panel: {100 * (1 - r2 / r1):.0f} % lower", ha="center", va="bottom", fontsize=8, color=INK)
        a.set_title(lab, fontsize=9.5); a.set_xlabel("time after the row's first light (µs)")
    ax[0].set_ylabel("detector (V)")
    fig.suptitle("Yellow LEDs of panel 3 only, gray level 15, range 0. The step is the change from one row to the next: "
                 "the detector sees each row at a different strength.", fontsize=8.5, color=INK)
    fig.savefig(os.path.join(OUT, "13_pd_persistent_oneshot_v2.png")); plt.close(fig)


if __name__ == "__main__":
    soak_readbacks()
    persistent_oneshot()
