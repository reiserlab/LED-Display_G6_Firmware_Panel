#!/usr/bin/env python3
"""Single trigger edges that lit no row: are they tied to the time since the edge before?

The panel waits for a trigger edge in 1 ms pieces (display.cpp, Triggered case). Between two pieces it
leaves the wait for a short time; an edge in that time is lost. After an edge that was taken, the pieces
start at fixed times after it, so whether the next edge is lost depends on the time between the two
edges, folded by the length of one piece plus the time between pieces.

Reads the record sets of a photodetector run and the JSON of pd_analysis.py for the same run:
  pd_trig_miss.py <records folder> <run json> [<out png>]
The only clock is the host's time stamp of each record (after the read), so the fold is blurred by the
host's jitter (USB polls). The trigger line itself was not recorded.
"""
import json
import os
import sys

import numpy as np


def load(folder, run_json):
    run = json.load(open(run_json))
    out = []
    for c in run["conditions"]:
        r, m = c["result"], c["meta"]
        if "edges_not_taken_list" not in r or r.get("void"):
            continue
        z = np.load(os.path.join(folder, os.path.basename(c["file"])), allow_pickle=False)
        t = np.asarray(z["t_host"], dtype=float)
        miss = np.zeros(t.size, dtype=bool)
        miss[np.asarray(r["edges_not_taken_list"], dtype=int)] = True
        out.append(dict(label=f"{m.get('step')} {m.get('label')}", t=t, miss=miss))
    return out


def since_last_taken(t, miss):
    """For record i > 0: time since the record before (d1) and since the last record whose edge was taken (dT)."""
    d1 = np.full(t.size, np.nan)
    dT = np.full(t.size, np.nan)
    last = 0 if not miss[0] else None
    for i in range(1, t.size):
        d1[i] = t[i] - t[i - 1]
        if last is not None:
            dT[i] = t[i] - t[last]
        if not miss[i]:
            last = i
    return d1, dT


def main():
    folder, run_json = sys.argv[1], sys.argv[2]
    png = sys.argv[3] if len(sys.argv) > 3 else None
    sets = load(folder, run_json)
    if not sets:
        print("no set with single edges in this run: nothing to show")
        return
    D1, DT, M = [], [], []
    print(f"{'set':38s} {'records':>7s} {'missed':>6s} {'interval ms: median':>20s} {'p5':>7s} {'p95':>7s}")
    for s in sets:
        d1, dT = since_last_taken(s["t"], s["miss"])
        ok = np.isfinite(d1)
        print(f"{s['label']:38s} {s['t'].size:7d} {int(s['miss'].sum()):6d} {np.median(d1[ok]) * 1e3:20.3f} "
              f"{np.percentile(d1[ok], 5) * 1e3:7.3f} {np.percentile(d1[ok], 95) * 1e3:7.3f}")
        D1.append(d1), DT.append(dT), M.append(s["miss"])
    d1, dT, miss = np.concatenate(D1), np.concatenate(DT), np.concatenate(M)
    ok = np.isfinite(d1) & np.isfinite(dT) & (d1 < 0.030)
    d1, dT, miss = d1[ok] * 1e6, dT[ok] * 1e6, miss[ok]
    if miss.size == 0:
        print("no record with an interval: nothing to show")
        return
    print(f"\nall sets: {miss.size} records with an interval, {int(miss.sum())} missed ({100 * miss.mean():.2f} %)")

    # 1. miss rate against the plain interval to the record before, 100 us bins
    print("\nmiss rate against the time since the record before (host clock), 100 us bins with 200 or more records:")
    lo = np.floor(np.percentile(d1, 0.5) / 100) * 100
    hi = np.ceil(np.percentile(d1, 99.5) / 100) * 100
    edges = np.arange(lo, hi + 100, 100)
    rows = []
    for a, b in zip(edges[:-1], edges[1:]):
        k = (d1 >= a) & (d1 < b)
        if k.sum() >= 200:
            rows.append((a, b, int(k.sum()), int(miss[k].sum())))
            print(f"  {a / 1e3:6.2f} to {b / 1e3:6.2f} ms: {int(k.sum()):6d} records, {int(miss[k].sum()):5d} missed = {100 * miss[k].mean():5.1f} %")

    if png and rows:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, ax0 = plt.subplots(figsize=(8, 3.6), constrained_layout=True)
        x = [(a + b) / 2e3 for a, b, n, k in rows]
        ax0.bar(x, [n for a, b, n, k in rows], width=0.09, color="#c9ced6")
        ax0.set_ylabel("records per 0.1 ms (gray bars)")
        ax2 = ax0.twinx()
        ax2.plot(x, [100 * k / n for a, b, n, k in rows], "o-", color="#b3261e", lw=2, ms=5)
        ax2.set_ylabel("edges that lit no row (%)", color="#b3261e")
        ax2.set_ylim(bottom=0)
        ax0.set_xlabel("time since the record before, host clock (ms)")
        ax0.set_title(f"{os.path.basename(os.path.normpath(folder))}: {int(miss.sum())} of {miss.size} single edges lit no row")
        fig.savefig(png, dpi=130)
        print("figure:", png)


if __name__ == "__main__":
    main()
