#!/usr/bin/env python3
"""Recompute the 60-plane bench numbers of report section 5k from the CSVs.

Usage: python3 dim60_analysis.py [dim-scan-data]
Reads dim60-perframe_20261220_run1.csv and dim60-range_20261220_run1.csv
(written by the 10-10 bench session) and prints every ratio the report
quotes, plus a dead-time fit per LED type (light of a unit pulse =
slope x (on time - dead time), least squares on the relative error).
Standard library only.
"""
import csv
import os
import sys

CYCLE_NS = 1e9 / 150e6
TYPES = ("violet", "blue", "slot 3", "slot 4")  # v0.5: yellow, orange-red; v0.4: green, yellow-orange


def load(path):
    return list(csv.DictReader(open(path)))


def pick(rows, prefix, level=None, duty=None, windows=None, nth=0):
    hits = [r for r in rows if r["label"].startswith(prefix)
            and (level is None or int(r["level"]) == level)
            and (duty is None or int(r["duty"]) == duty)
            and (windows is None or r["windows"] == windows)]
    return float(hits[nth]["vis"])


def fit_dead(points):
    """points: [(on_ns, light ratio)]. Returns (dead, slope, [rel err])."""
    best = None
    d = 0.0
    while d < 60.0:
        xs = [(on - d) / y for on, y in points]
        s = sum(xs) / sum(x * x for x in xs)
        err = sum((s * x - 1.0) ** 2 for x in xs)
        if best is None or err < best[0]:
            best = (err, d, s)
        d += 0.1
    _, d, s = best
    return d, s, [s * (on - d) / y - 1.0 for on, y in points]


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    data = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "dim-scan-data")
    p = load(os.path.join(data, "dim60-perframe_20261220_run1.csv"))
    r = load(os.path.join(data, "dim60-range_20261220_run1.csv"))

    n = pick(p, "P1 ", 15)
    print("== per-frame run, N = %.5f" % n)
    for tab, pre in (("53 40 53 33", "P2 "), ("73 67 93 60", "M family 0x34 display mode 1")):
        top = pick(p, pre, 15)
        print("table %s: level 15 = N/%.2f" % (tab, n / top))
        for lvl in (12, 8, 4, 2, 1):
            try:
                v = pick(p, pre, lvl)
            except IndexError:
                continue
            print("   level %2d: N/%.1f, x%.4f of level 15 x level/15" % (lvl, n / v, v / (top * lvl / 15)))
    t33 = pick(p, "P5 ", 15)
    print("table 33 33 33 33: level 15 = N/%.2f; level 1 = N/%.1f (x%.4f)" % (
        n / t33, n / pick(p, "P5 ", 1), pick(p, "P5 ", 1) / (t33 / 15)))
    for duty in (128, 53):
        v = pick(p, "P7 ", 15, duty)
        print("   duty %3d: N/%.1f, x%.4f of duty/255" % (duty, n / v, v / (t33 * duty / 255)))
    o15, o1 = pick(p, "P8 ", 15), pick(p, "P8 ", 1)
    print("   One-shot 200 Hz: level 15 N/%.1f (x%.4f of Persistent x 200/966.6); level 1 N/%.1f (x%.4f of level 15 / 15)" % (
        n / o15, o15 / (t33 * 200 / 966.6), n / o1, o1 / (o15 / 15)))
    m15 = pick(p, "M family 0x34 display mode 1", 15)
    mo15, mo1 = pick(p, "M family 0x34 display mode 0", 15), pick(p, "M family 0x34 display mode 0", 1)
    print("table 73 67 93 60 One-shot 200 Hz: level 15 N/%.1f (x%.4f); level 1 N/%.1f (x%.4f)" % (
        n / mo15, mo15 / (m15 * 200 / 966.6), n / mo1, mo1 / (mo15 / 15)))
    print("split pattern / half of full: %.4f, %.4f" % (
        pick(p, "L ", 15, nth=0) / (m15 / 2), pick(p, "L ", 15, nth=1) / (m15 / 2)))
    k1 = [pick(p, "K1" + c) for c in "vbgy"]
    for name, pre in (("53 40 53 33", "K2"), ("73 67 93 60", "K3")):
        ratio = [pick(p, pre + c) / k for c, k in zip("vbgy", k1)]
        mean = sum(ratio) / 4
        print("one type, %s / normal: %s; against their mean: %s" % (
            name, ", ".join("%.4f" % x for x in ratio), ", ".join("%+.1f %%" % (100 * (x / mean - 1)) for x in ratio)))

    n2 = pick(r, "F1 ", 15)
    print("== range run, N = %.5f" % n2)
    print("normal scan levels 12, 8, 4, 2, 1 against proportional: " + ", ".join(
        "%+.1f %%" % (100 * (pick(r, "F1 ", l) / (n2 * l / 15) - 1)) for l in (12, 8, 4, 2, 1)))
    f2 = pick(r, "F2 ", 15)
    print("counted scan 513 660 1073 753: level 15 = %.4f N; levels: " % (f2 / n2) + ", ".join(
        "%+.1f %%" % (100 * (pick(r, "F2 ", l) / (f2 * l / 15) - 1)) for l in (12, 8, 4, 2, 1)))
    f3 = [pick(r, "F3" + c) for c in "vbgy"]
    widths = {"F4": (513, 660, 1073, 753), "L2r1": (287, 347, 547, 380),
              "L2r2": (160, 180, 280, 193), "L2r3": (100, 107, 153, 100)}
    pts = {t: [] for t in TYPES}
    for pre, tab in widths.items():
        ratio = [pick(r, pre + c) / k for c, k in zip("vbgy", f3)]
        print("one type %s %s / normal: %s" % (pre, tab, ", ".join("%.4f" % x for x in ratio)))
        for t, w, x in zip(TYPES, tab, ratio):
            pts[t].append((round(w / CYCLE_NS) * CYCLE_NS, x))
    for pre, tab in (("K2", (53, 40, 53, 33)), ("K3", (73, 67, 93, 60))):
        for t, w, c, k in zip(TYPES, tab, "vbgy", k1):
            pts[t].append((round(w / CYCLE_NS) * CYCLE_NS, pick(p, pre + c) / k))
    for label, tgt in (("L1r1", 0.5), ("L1r2", 0.25), ("L1r3", 0.125)):
        v15, v1 = pick(r, label, 15), pick(r, label, 1)
        print("%s: level 15 = %.4f N (target %.3f, %+.1f %%); level 1 x%.4f" % (
            label, v15 / n2, tgt, 100 * (v15 / n2 / tgt - 1), v1 / (v15 / 15)))
    r6, r61 = pick(r, "R6 ", 15), pick(r, "R6 ", 1)
    print("R6 (73 67 93 60, duty 64): N/%.1f; level 1 N/%.0f (x%.4f)" % (n2 / r6, n2 / r61, r61 / (r6 / 15)))

    print("== frame changes (Persistent), light against the static mean, and ms lost per change")
    for name, st, ch, rates in (("normal 0x31", "F6an", "F6bn", (198, 400)), ("counted 0x35", "F6ad", "F6cd", (200, 400))):
        static = (pick(r, st, nth=0) + pick(r, st, nth=1)) / 2
        for i, rate in enumerate(rates):
            x = pick(r, ch, nth=i) / static
            print("   %s, %d /s: %.4f, %.3f ms" % (name, rate, x, (1 - x) / rate * 1e3))

    print("== dead-time fit, six widths per type (60-plane data)")
    for t in TYPES:
        pp = sorted(pts[t])
        d, s, err = fit_dead(pp)
        print("   %-13s dead %.1f ns; widths %s; error %s" % (
            t, d, " ".join("%.0f" % on for on, _ in pp), ", ".join("%+.1f" % (100 * e) for e in err)))


if __name__ == "__main__":
    main()
