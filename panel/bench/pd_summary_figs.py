#!/usr/bin/env python3
"""Three summary figures of a photodetector run (photodetector-plan-2026-12-21.md), made from the
records and from the JSON that pd_analysis.py writes.

    python3 pd_summary_figs.py <folder with the pd_*.npz> <run.json> <output folder>

  summary-pulses.png   one row at level 15, range 0, for each LED type, and its first pulse
  summary-timing.png   Triggered mode: the light of every line laid over the trigger edge
  summary-ratios.png   light against the model for gray level, window table and range
"""
import json
import pathlib
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

import pd_analysis as pa

INK, MUTED, GRID = "#1f2328", "#6b7280", "#e5e7eb"
COLOR = {"violet": "#7b5cd6", "blue": "#2f7fd1", "yellow": "#b8860b", "orange-red": "#d9480f"}
MARK = {"violet": "o", "blue": "s", "yellow": "^", "orange-red": "D"}
plt.rcParams.update({"font.size": 9, "axes.edgecolor": MUTED, "axes.labelcolor": INK, "xtick.color": MUTED,
                     "ytick.color": MUTED, "axes.spines.top": False, "axes.spines.right": False,
                     "axes.titlesize": 10, "axes.titleweight": "bold", "figure.dpi": 150})


def find(folder, start, run=None):
    """The first file of that name; with the analysis JSON, the first one it holds as valid."""
    hits = sorted(folder.glob(start + "*.npz"))
    if run is not None:
        ok = {q["file"] for q in run["conditions"] if not q["result"].get("void")}
        hits = [h for h in hits if h.name in ok]
    return hits[0] if hits else None


def pulses(folder, run, out):
    metas = {q["file"]: q["meta"] for q in run["conditions"]}
    fig, ax = plt.subplots(2, 4, figsize=(12, 5.2), sharey="row")
    for i, t in enumerate(pa.TYPES):
        f = find(folder, f"pd_B2_{t}_L15_r0", run)
        if f is None:
            continue
        c = pa.load(f)
        c["meta"] = metas[f.name]                    # with the gray level as the analysis took it
        r = pa.analyze_shape(c)
        tg, m = r["_tg"] * 1e6, r["_mean"] * 1e3
        exp = r["expected"]
        ax[0, i].plot(tg, m, color=COLOR[t], lw=1)
        ax[0, i].set_title(f"{t}\n{r['pulses']} pulses, {r['spacing_s'] * 1e6:.3f} us apart")
        ax[0, i].set_xlim(-1, 48)
        ax[1, i].plot(tg, m, color=COLOR[t], lw=1.6)
        ax[1, i].set_xlim(-0.3, 1.6)
        k = pa.TYPES.index(t)
        want = exp["unit_ns"][k] - pa.model.DEAD_NS[k]
        half = 0.5 * np.nanmax(m[(tg > -0.3) & (tg < 1.6)])
        ax[1, i].axhline(half, color=GRID, lw=1)
        ax[1, i].set_title(f"width at half height: {r['width_s'] * 1e9:.0f} ns, model {want:.0f} ns\n"
                           f"(median of the row's {r['pulses']} pulses)", fontweight="normal", fontsize=9)
        ax[1, i].set_xlabel("time after the first light (us)")
        for a in (ax[0, i], ax[1, i]):
            a.grid(axis="y", color=GRID, lw=0.6)
    ax[0, 0].set_ylabel("detector (mV above dark)")
    ax[1, 0].set_ylabel("detector (mV above dark)")
    fig.suptitle("One row at gray level 15, range 0, standard table: mean of the lined-up records (panel 3, One-shot build, "
                 "one trigger edge per record)", fontsize=10, color=INK)
    fig.tight_layout()
    fig.savefig(out / "summary-pulses.png")
    plt.close(fig)


def short_pulses(folder, run, out):
    """The row at ranges 4, 5 and 6 for each LED type (step B3): 15 pulses each, at the model's spacing."""
    metas = {q["file"]: q["meta"] for q in run["conditions"]}
    ratio = {q["file"]: q for q in run["ratios"]}
    fig, ax = plt.subplots(3, 4, figsize=(12, 6.6), sharex="row")
    any_set = False
    for j, rng in enumerate((4, 5, 6)):
        for i, t in enumerate(pa.TYPES):
            a = ax[j, i]
            a.grid(axis="y", color=GRID, lw=0.6)
            f = find(folder, f"pd_B3_{t}_L15_r{rng}", run)
            if f is None:
                a.text(0.5, 0.5, "not taken, or void", transform=a.transAxes, ha="center", color=MUTED, fontsize=8)
                continue
            any_set = True
            c = pa.load(f)
            c["meta"] = metas[f.name]
            r = pa.analyze_shape(c)
            tg, m = r["_tg"] * 1e6, r["_mean"] * 1e3
            k = pa.TYPES.index(t)
            want = r["expected"]["unit_ns"][k] - pa.model.DEAD_NS[k]
            a.plot(tg, m, color=COLOR[t], lw=1)
            a.set_xlim(-0.3, 15 * r["expected"]["round_s"] * 1e6 + 0.6)
            q = ratio.get(f.name)
            a.set_title((f"{t}\n" if j == 0 else "") + f"range {rng}: {r['pulses']} pulses, model {want:.0f} ns each"
                        + (f"\nlight of the row {q['ratio'] / q['model']:.2f} x the model" if q else ""), fontsize=8.5,
                        fontweight="normal")
        ax[j, 0].set_ylabel("detector (mV above dark)")
    for a in ax[2]:
        a.set_xlabel("time after the first light (us)")
    fig.suptitle("One row at gray level 15 and ranges 4, 5, 6 (standard table): mean of the lined-up records. A pulse shorter "
                 "than the detector's response shows as lower, not narrower", fontsize=10, color=INK)
    fig.tight_layout()
    if any_set:
        fig.savefig(out / "summary-short-pulses.png")
    plt.close(fig)


def timing(folder, run, out):
    sets = [("pd_C1_derived_fall_8k", "derived table (2567 3300 5367 3767 ns)"),
            ("pd_C3_TB_fall_8k", "TB table (2000 2300 3500 2400 ns)"),
            ("pd_C3_std_fall_8k", "standard table (7700 9900 16100 11300 ns)")]
    # the dark set and the gray level as the analysis that wrote the JSON took them
    metas = {q["file"]: q["meta"] for q in run["conditions"]}
    dark_name = run["analysis"].get("dark_set")
    dark = pa.dark_level(pa.load(folder / dark_name)) if dark_name else None
    fig, ax = plt.subplots(1, 3, figsize=(12, 3.6), sharey=True)
    for a, (name, title) in zip(ax, sets):
        f = find(folder, name, run)
        if f is None:
            continue
        c = pa.load(f)
        c["meta"] = metas[f.name]
        r = pa.analyze_timing(c, dark)
        measured = r.get("trigger_line_recorded", True)
        used = f"{r.get('records_analyzed', r['records'])} of {r['records']} records used"
        t, mx = r["_fold_t"] * 1e6, np.maximum(r["_fold_max"], 1e-5) * 1e3
        a.semilogy(t, mx, color=INK, lw=0.9)
        thr = (r["threshold_v"] - r["dark_v"]) * 1e3
        a.axhline(thr, color=MUTED, lw=0.8, ls=":")
        a.text(124, thr * 1.25, "threshold", ha="right", va="bottom", color=MUTED, fontsize=8)
        row = r["expected"]["row_s"] * 1e6
        end = r["last_light_after_edge_s"]
        a.axvline(0, color=COLOR["orange-red"], lw=0.8)
        a.axvspan(0, row, color=COLOR["blue"], alpha=0.08, lw=0)
        a.set_title(title)
        a.text(0.98, 0.95, f"{r['fold_lines']} lines laid over each other ({used})\nrow by the model {row:.1f} us\n"
               f"last light {end['median'] * 1e6:.1f} us after the edge\n(latest of all rows {end['max'] * 1e6:.1f} us)",
               transform=a.transAxes, ha="right", va="top", fontsize=8, color=INK)
        a.set_xlim(-2, 125)
        a.set_ylim(0.3, 2000)
        a.set_xlabel("time after the trigger edge (us)" if measured else "time after the computed trigger edge (us)")
        a.grid(axis="y", color=GRID, lw=0.6)
    ax[0].set_ylabel("highest sample of any line\n(mV above dark)")
    fig.suptitle("Triggered mode at 8000 lines a second: the largest detector sample at each time after the edge, over all lines "
                 "(shaded: the row by the model)", fontsize=10, color=INK)
    fig.tight_layout()
    fig.savefig(out / "summary-timing.png")
    plt.close(fig)


def ratios(run, out):
    rows = []
    for q in run["ratios"]:
        name = q["file"]
        t = next((x for x in sorted(pa.TYPES, key=len, reverse=True) if f"_{x}_" in name), None)
        if t is None or not q["model"]:
            continue
        step = name.split("_")[1]
        label = name[len("pd_"):].replace(".npz", "").replace(f"_{t}", "")
        if step == "A3":
            label = "A3 (B2 again, earlier)"
        what = "gray level" if ("L15" not in label and step != "A3") else "window table" if step == "D2" else "range"
        rows.append(dict(t=t, label=label, what=what, model=q["model"], got=q["ratio"], err=q["error"],
                         same=q.get("same_detector_setting", True)))
    fig, (a, b) = plt.subplots(1, 2, figsize=(12, 4.6), gridspec_kw={"width_ratios": [1, 1.25]})
    lo = min(r["model"] for r in rows) / 1.6
    a.loglog([lo, 1], [lo, 1], color=MUTED, lw=0.8)
    for t in pa.TYPES:
        sel = [r for r in rows if r["t"] == t]
        a.loglog([r["model"] for r in sel], [r["got"] for r in sel], MARK[t], color=COLOR[t], ms=6, mec="white", mew=0.8, label=t)
        other = [r for r in sel if not r["same"]]    # taken at another detector setting than its B2: hollow
        a.loglog([r["model"] for r in other], [r["got"] for r in other], MARK[t], color=COLOR[t], ms=6, mfc="white", mew=1.2)
    a.set_xlabel("light by the model (level 15, range 0, standard table = 1)")
    a.set_ylabel("light measured (same scale)")
    a.set_title("Measured against the model")
    a.legend(frameon=False, title="LED type")
    a.grid(color=GRID, lw=0.6)
    order = sorted(rows, key=lambda r: (["gray level", "window table", "range"].index(r["what"]), -r["model"], r["t"]))
    labels = []
    for r in order:
        if r["label"] not in labels:
            labels.append(r["label"])
    for r in order:
        y = len(labels) - 1 - labels.index(r["label"])
        b.plot(100 * (r["got"] / r["model"] - 1), y, MARK[r["t"]], color=COLOR[r["t"]], ms=6,
               **(dict(mec="white", mew=0.8) if r["same"] else dict(mfc="white", mew=1.2)))
    b.axvline(0, color=MUTED, lw=0.8)
    b.set_yticks(range(len(labels)))
    b.set_yticklabels(labels[::-1])
    b.set_xlabel("measured against the model (%)")
    b.set_title("Deviation from the model, condition by condition")
    b.grid(axis="x", color=GRID, lw=0.6)
    fig.suptitle("Light of a row against step B2 of the same LED type: gray level (L1, L4, L8), window table (half, derived) "
                 "and range (r1, r4, r5, r6)" + ("; hollow: detector setting differs from B2" if not all(r["same"] for r in rows) else ""),
                 fontsize=10, color=INK)
    fig.tight_layout()
    fig.savefig(out / "summary-ratios.png")
    plt.close(fig)


def main():
    folder, run, out = pathlib.Path(sys.argv[1]), json.loads(pathlib.Path(sys.argv[2]).read_text()), pathlib.Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    if run["analysis"].get("output_schema") != pa.OUTPUT_SCHEMA:
        sys.exit(f"{sys.argv[2]} was written by another version of pd_analysis.py: run the analysis again")
    pulses(folder, run, out)
    short_pulses(folder, run, out)
    timing(folder, run, out)
    ratios(run, out)


if __name__ == "__main__":
    main()
