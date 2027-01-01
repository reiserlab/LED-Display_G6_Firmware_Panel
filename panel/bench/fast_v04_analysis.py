#!/usr/bin/env python3
"""Recompute the fast-image and v0.4 bench numbers of report sections 5m and 5n.

Usage: python3 fast_v04_analysis.py [dim-scan-data]
Reads fast-range, fast-transition, fast-perframe, fast-v04 (_20261220_run1.csv)
and the dim60 runs for comparison. Standard library only.
"""
import csv
import os
import sys

CYCLE = 1e9 / 150e6
TYPES = ("violet", "blue", "slot 3", "slot 4")  # v0.5: yellow, orange-red; v0.4: green, yellow-orange


def load(d, name):
    return list(csv.DictReader(open(os.path.join(d, name))))


def pick(rows, prefix, level=None, nth=0, windows=None, col="vis"):
    hits = [r for r in rows if r["label"].startswith(prefix)
            and (level is None or r["level"] == str(level))
            and (windows is None or r["windows"] == windows)]
    return float(hits[nth][col])


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "dim-scan-data")
    fr = load(d, "fast-range_20261220_run1.csv")
    fp = load(d, "fast-perframe_20261220_run1.csv")
    v4 = load(d, "fast-v04_20261220_run1.csv")
    dr = load(d, "dim60-range_20261220_run1.csv")
    dp = load(d, "dim60-perframe_20261220_run1.csv")

    n, n0 = pick(fr, "F1 ", 15), pick(dr, "F1 ", 15)
    print("== fast image, range run: N = %.5f (dim60: %.5f, x%.4f)" % (n, n0, n / n0))
    print("normal levels 12..1 vs proportional: " + ", ".join(
        "%+.1f %%" % (100 * (pick(fr, "F1 ", l) / (n * l / 15) - 1)) for l in (12, 8, 4, 2, 1)))
    f3 = [pick(fr, "F3" + c) for c in "vbgy"]
    for lab, tgt in (("r1", 0.5), ("r2", 0.25), ("r3", 0.125)):
        v15, v1 = pick(fr, "L1" + lab, 15), pick(fr, "L1" + lab, 1)
        per = [pick(fr, "L2" + lab + c) / k / tgt for c, k in zip("vbgy", f3)]
        print("range %s: %.5f N (%+.1f %% of target); level 1 x%.4f; per type x target: %s" % (
            lab, v15 / n, 100 * (v15 / n / tgt - 1), v1 / (v15 / 15), ", ".join("%.3f" % x for x in per)))
    print("-- frame changes, light against the static mean")
    for name, st, ch in (("normal 0x31", "F6an", "F6bn"), ("counted 0x35 full", "F6ad", "F6cd")):
        s = (pick(fr, st, nth=0) + pick(fr, st, nth=1)) / 2
        s0 = (pick(dr, st, nth=0) + pick(dr, st, nth=1)) / 2
        print("   %-18s static %.5f (dim60 %.5f, x%.4f); 200 /s %.4f, 400 /s %.4f (dim60: %.4f, %.4f)" % (
            name, s, s0, s / s0, pick(fr, ch, nth=0) / s, pick(fr, ch, nth=1) / s,
            pick(dr, ch, nth=0) / s0, pick(dr, ch, nth=1) / s0))
    e = [float(r["vis"]) for r in fr if r["label"].startswith("F6e")]
    se = (e[0] + e[1]) / 2
    print("   counted 73 67 93 60: static %.6f; 200 /s %.4f, 400 /s %.4f" % (se, e[2] / se, e[3] / se))
    print("-- One-shot against Persistent static: implied Persistent scans per second")
    for name, st, ch in (("normal", "F6an", "F6dn"), ("counted full", "F6ad", "F6dd")):
        for img, rows in (("fast", fr), ("dim60", dr)):
            s = (pick(rows, st, nth=0) + pick(rows, st, nth=1)) / 2
            print("   %-12s %-5s 200 Hz: %.1f /s; 400 Hz: %.1f /s; One-shot light 200 Hz %.6f, 400 Hz %.6f" % (
                name, img, 200 * s / pick(rows, ch, nth=0), 400 * s / pick(rows, ch, nth=1),
                pick(rows, ch, nth=0), pick(rows, ch, nth=1)))
    print("-- supply current (mA): dark, and lit minus dark")
    for img, rows in (("dim60", dr), ("fast", fr)):
        print("   %-5s dark %.1f; normal level 15 %+.1f, level 1 %+.1f" % (
            img, pick(rows, "F1 ", 15, col="dark_ma"), pick(rows, "F1 ", 15, col="ma"), pick(rows, "F1 ", 1, col="ma")))
    for img, rows in (("dim60", dp), ("fast", fp)):
        print("   %-5s 33 33 33 33 Persistent level 15 %+.1f, level 1 %+.1f (dark %.1f)" % (
            img, pick(rows, "P5 ", 15, col="ma"), pick(rows, "P5 ", 1, col="ma"), pick(rows, "P5 ", 1, col="dark_ma")))
    print("   v0.4 run dark %.1f" % pick(v4, "V3n", 1, col="dark_ma"))

    print("== fast image, per-frame run (rows from M on may be affected by the sensor nudge)")
    pn = pick(fp, "P1 ", 15)
    for tab, pre in (("53 40 53 33", "P2 "), ("73 67 93 60", "M family 0x34 display mode 1")):
        top = pick(fp, pre, 15)
        print("   %s: N/%.2f; levels: %s" % (tab, pn / top, ", ".join(
            "%d: %+.1f %%" % (l, 100 * (pick(fp, pre, l) / (top * l / 15) - 1))
            for l in (12, 8, 4, 2, 1) if any(r["label"].startswith(pre) and r["level"] == str(l) for r in fp))))
    t33, t331 = pick(fp, "P5 ", 15), pick(fp, "P5 ", 1)
    o15, o1 = pick(fp, "P8 ", 15), pick(fp, "P8 ", 1)
    print("   33 33 33 33: N/%.1f; level 1 x%.4f (%s counts); One-shot 200 Hz level 15 x%.4f of Persistent x 200/1000, level 1 x%.4f (%s counts)" % (
        pn / t33, t331 / (t33 / 15), pick(fp, "P5 ", 1, col="vis_raw"), o15 / (t33 * 0.2), o1 / (o15 / 15),
        pick(fp, "P8 ", 1, col="vis_raw")))
    k1 = [pick(fp, "K1" + c) for c in "vbgy"]
    print("   73 67 93 60 one type / normal: " + ", ".join("%.4f" % (pick(fp, "K3" + c) / k) for c, k in zip("vbgy", k1)))

    print("== v0.4 calibration (panels 11 to 20)")
    v1 = [pick(v4, "V1%d" % i) for i in (1, 2, 3, 4)]
    tabs = {"a": (47, 33, 47, 67), "b": (67, 53, 73, 147), "c": (107, 93, 133, 280)}
    pts = {t: [] for t in TYPES}
    for k, tab in tabs.items():
        ratio = [pick(v4, "V2%s%d" % (k, i)) / v for i, v in zip((1, 2, 3, 4), v1)]
        print("   V2%s %s dim / normal: %s" % (k, tab, ", ".join("%.5f" % x for x in ratio)))
        for t, w, x in zip(TYPES, tab, ratio):
            pts[t].append((round(w / CYCLE), x))
    target = 1.0 / 15
    print("   light per type at each whole clock cycle (straight lines through the measured points):")
    for t in TYPES:
        p = sorted(pts[t])
        (c0, y0), (c1, y1), (c2, y2) = p
        d_lo = (c0 - y0 / ((y1 - y0) / (c1 - c0))) * CYCLE
        d_hi = (c1 - y1 / ((y2 - y1) / (c2 - c1))) * CYCLE

        def val(c):
            if c <= c1:
                return y0 + (y1 - y0) * (c - c0) / (c1 - c0)
            return y1 + (y2 - y1) * (c - c1) / (c2 - c1)
        near = sorted(range(c0 - 1, c2 + 1), key=lambda c: abs(val(c) - target))[:3]
        print("      %-13s zero crossing %.1f ns (short pair), %.1f ns (long pair); nearest to 1/15: %s" % (
            t, d_lo, d_hi, "; ".join("%.0f ns -> %.4f" % (c * CYCLE, val(c)) for c in sorted(near))))
    n1a, n1b = pick(v4, "V3n", 1, nth=0), pick(v4, "V3n", 1, nth=1)
    d15, d1 = pick(v4, "V3d", 15), pick(v4, "V3d", 1)
    sumb = sum(pick(v4, "V2b%d" % i) for i in (1, 2, 3, 4))
    print("   V3: normal level 1 %.6f / %.6f; dim 67 53 73 147 level 15 = %.4f of normal level 1 x 15; level 1 x 15 / level 15 = %.4f; all types / sum of one-type = %.4f; sum V1 / (V3n x 15) = %.4f" % (
        n1a, n1b, d15 / (n1a * 15), d1 * 15 / d15, d15 / sumb, sum(v1) / (n1a * 15)))


if __name__ == "__main__":
    main()
