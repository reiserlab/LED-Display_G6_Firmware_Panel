#!/usr/bin/env python3
"""Recompute the floor2 One-shot run on panel 3 of the 10-10 arena (2026-12-21) from its raw log.

    python3 floor2_oneshot_analysis.py

Reads dim-scan-data/floor2-oneshot_20261221.jsonl (written by the 10-10 session's floor2_oneshot.py, copied
byte for byte). Each record is one sensor reading: lit reads, a dark before and after, the gain and the
integration time. O1 = on the range2 image before the flash, O2 to O5 = on floor2.

Every number printed here is made from lit_raw, dark0, dark1, gain and tint_ms:
    value = (mean of the lit reads - mean of the two darks) / (gain x tint_ms)
The stored net_raw and net of every channel are checked against that; they are not used otherwise.

Three kinds of finding, kept apart:
  INTEGRITY   the log does not hold together (a stored value that does not follow from the raw reads, a
              reading that is missing or there twice, O1 and O2 at different sensor steps, a panel
              read-back missing)                                                        -> exit 1
  NOT VALID   a reading whose dark changed during it, and what was not run
  LIMITS      a row outside a limit of the bench request
Exit 2 if the log is whole but a limit row is outside, a reading is not valid, or a step was not run.
"""
import csv
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LOG = os.path.join(HERE, "dim-scan-data", "floor2-oneshot_20261221.jsonl")
CH = ("vis", "F1_405", "FZ_450", "FXL_600", "F6_640")
NAME = {"vis": "VIS", "F1_405": "405", "FZ_450": "450", "FXL_600": "600", "F6_640": "640"}
DARK_LIMIT = 40          # net counts: the soak's dark limit, the O4 limit of the request
DARK_STEP = 20           # a dark before and after that differ by more than this: the reading is not valid
O12 = [(200, rg, lv) for rg in range(5) for lv in (15, 1)] + [(400, 0, 15), (400, 4, 15)]
O3 = [(200, rg, lv) for rg in (5, 6) for lv in (15, 8, 4, 2, 1)] + [(400, rg, lv) for rg in (5, 6) for lv in (15, 1)]
O4_LABELS = ("One-shot 200 /s level 15 last byte 7, expect dark", "One-shot 200 /s level 15 last byte 255, expect dark")
O5_LABELS = [f"{what} range {rg}" for rg in (0, 5, 6) for what in ("still pattern 0", "still pattern 1", "two patterns in turn")]


def main():
    recs = [json.loads(line) for line in open(LOG)]
    reads = [r for r in recs if "step" in r]
    integrity, invalid, limits, notrun = [], [], [], []

    # ---- every value from the raw reads; stored values only checked ----
    for r in reads:
        unit = r["gain"] * r["tint_ms"]
        r["v"], r["counts"] = {}, {}
        for c in r["net_raw"]:
            lit = sum(x[c] for x in r["lit_raw"]) / len(r["lit_raw"])
            dark = (r["dark0"][c] + r["dark1"][c]) / 2
            r["counts"][c] = lit - dark
            r["v"][c] = (lit - dark) / unit
            if abs(r["counts"][c] - r["net_raw"][c]) > 0.51:
                integrity.append(f"{r['time']} {r['label']}: stored net_raw {c} {r['net_raw'][c]} is not lit {lit} - dark {dark}")
            if abs(r["v"][c] - r["net"][c]) > 1e-9 + 1e-6 * abs(r["v"][c]):
                integrity.append(f"{r['time']} {r['label']}: stored net {c} {r['net'][c]} is not {r['v'][c]}")
        d0, d1 = r["dark0"]["vis"], r["dark1"]["vis"]
        r["changed"] = abs(d0 - d1) > DARK_STEP
        r["background"] = (not r["changed"]) and max(d0, d1) > DARK_LIMIT

    # ---- inventory: each expected reading once ----
    by = {}
    for r in reads:
        k = (r["step"], r["fps"], r.get("range"), r.get("level")) if r["step"] in ("O1", "O2", "O3") else (r["step"], r["label"])
        if k in by:
            integrity.append(f"reading {k} is in the log twice ({by[k]['time']} and {r['time']}): not chosen between")
        by[k] = r
    for step, pts in (("O1", O12), ("O2", O12), ("O3", O3)):
        for fps, rg, lv in pts:
            if (step, fps, rg, lv) not in by:
                integrity.append(f"reading {step} {fps} /s range {rg} level {lv} is not in the log")
    for lab in O4_LABELS:
        if ("O4", lab) not in by:
            notrun.append("O4 " + lab)
    for lab in O5_LABELS:
        if ("O5", lab) not in by:
            notrun.append("O5 " + lab)
    panels = [r for r in recs if "panels" in r]
    if len(panels) < 3:
        integrity.append(f"{len(panels)} panel read-backs in the log, 3 expected (before the flash, after it, at the end)")
    if integrity:
        print("INTEGRITY problems, nothing below can be trusted:")
        for x in integrity:
            print("  " + x)
        return 1

    def g(step, fps, rg, lv):
        return by[(step, fps, rg, lv)]

    def note(*rs):
        return "dark changed during a reading" if any(r["changed"] for r in rs) else ""

    print("counts per unit by sensor step:", sorted({(r["sensor_step"], round(r["gain"] * r["tint_ms"])) for r in reads}))
    print("\nDARK READINGS (VIS, raw counts before / after) that are not clean:")
    for r in reads:
        if r["changed"]:
            invalid.append(f"{r['time']} {r['step']} {r['label']} (dark {r['dark0']['vis']:.0f} / {r['dark1']['vis']:.0f})")
            print(f"  {r['time']} {r['step']} {r['label']}: {r['dark0']['vis']:.0f} / {r['dark1']['vis']:.0f}   CHANGED: reading not valid")
        elif r["background"]:
            print(f"  {r['time']} {r['step']} {r['label']}: {r['dark0']['vis']:.0f} / {r['dark1']['vis']:.0f}   steady background, subtracted")

    print("\nO2 / O1: the same reading on floor2 against range2. Limit 2 %, VIS and each of the four channels.")
    print("  fps range level   " + "  ".join(f"{NAME[c]:>7s}" for c in CH) + "   net VIS counts O1 / O2   note")
    for fps, rg, lv in sorted(O12, key=lambda k: (k[0], k[1], -k[2])):
        r1, r2 = g("O1", fps, rg, lv), g("O2", fps, rg, lv)
        if r1["sensor_step"] != r2["sensor_step"]:
            integrity.append(f"O1 and O2 at {fps} /s range {rg} level {lv} read at different sensor steps")
        ratio = {c: r2["v"][c] / r1["v"][c] for c in CH}
        bad = [NAME[c] for c in CH if abs(ratio[c] - 1) > 0.02]
        n = note(r1, r2)
        if bad and not n:
            limits.append(f"O2 {fps} /s range {rg} level {lv}: " + ", ".join(f"{b} {ratio[c]:.4f}" for b, c in ((NAME[c], c) for c in CH) if b in bad))
        print(f"  {fps:3d} {rg:5d} {lv:5d}   " + "  ".join(f"{ratio[c]:7.4f}" for c in CH)
              + f"   {r1['counts']['vis']:7.0f} / {r2['counts']['vis']:7.0f}   {n}{'; ' if n and bad else ''}{'outside 2 %: ' + ' '.join(bad) if bad else ''}")

    print("\nLEVEL 1 AGAINST LEVEL 15 within one image and range (level 1 x 15 / level 15), 200 /s:")
    print("  image  range   " + "  ".join(f"{NAME[c]:>7s}" for c in CH) + "   level 1 net VIS counts")
    for step, image, rgs in (("O1", "range2", range(5)), ("O2", "floor2", range(5)), ("O3", "floor2", (5, 6))):
        for rg in rgs:
            a, b = g(step, 200, rg, 1), g(step, 200, rg, 15)
            print(f"  {image}  {rg:5d}   " + "  ".join(f"{15 * a['v'][c] / b['v'][c]:7.4f}" for c in CH) + f"   {a['counts']['vis']:6.0f}   {note(a, b)}")

    print("\nO3: GRAY LEVELS at ranges 5 and 6 (level L x 15 / L against level 15). Limit 3 % where the net counts of")
    print("that channel are above 200:")
    for rg in (5, 6):
        for fps in (200, 400):
            top = g("O3", fps, rg, 15)
            for lv in (8, 4, 2, 1):
                if ("O3", fps, rg, lv) not in by:
                    continue
                r = g("O3", fps, rg, lv)
                ratio = {c: r["v"][c] * 15 / lv / top["v"][c] for c in CH}
                bad = [NAME[c] for c in CH if r["counts"][c] > 200 and abs(ratio[c] - 1) > 0.03]
                if bad:
                    limits.append(f"O3 range {rg} {fps} /s level {lv}: " + ", ".join(f"{NAME[c]} {ratio[c]:.4f} ({r['counts'][c]:.0f} counts)"
                                                                                  for c in CH if NAME[c] in bad))
                print(f"  range {rg} {fps} /s level {lv:2d}: " + "  ".join(f"{NAME[c]} {ratio[c]:.4f}" for c in CH)
                      + "   net counts " + " ".join(f"{r['counts'][c]:.0f}" for c in CH) + (f"   outside 3 %: {' '.join(bad)}" if bad else ""))
        for lv in (15, 1):
            q = g("O3", 400, rg, lv)["v"]["vis"] / g("O3", 200, rg, lv)["v"]["vis"]
            if abs(q / 2 - 1) > 0.03 and g("O3", 200, rg, lv)["counts"]["vis"] > 200:
                limits.append(f"O3 range {rg} level {lv}: 400 / 200 = {q:.4f}")
            print(f"  range {rg} level {lv}: 400 / 200 = {q:.4f}")

    def top(rg):
        return g("O2", 200, rg, 15) if rg < 5 else g("O3", 200, rg, 15)

    print("\nRANGE LADDER on floor2, level 15, 200 /s. Range 0 is read at another sensor gain than ranges 1 to 6.")
    print("  light x 2^r against range 0 (across the gain step)       | against range 4 x 16 (one gain, low signal) | step from the range above x 2")
    for rg in range(7):
        r = top(rg)
        print(f"  range {rg}: " + "  ".join(f"{NAME[c]} {r['v'][c] * 2 ** rg / top(0)['v'][c]:.3f}" for c in CH)
              + "   | " + "  ".join(f"{r['v'][c] * 2 ** rg / (top(4)['v'][c] * 16):.3f}" for c in CH)
              + "   | " + ("  ".join(f"{2 * r['v'][c] / top(rg - 1)['v'][c]:.3f}" for c in CH) if rg else "")
              + f"   {note(r)}")
    print("  against the range2 reference of O1 at range 0 (what the bench script printed):")
    for rg in (5, 6):
        print(f"  range {rg}: " + "  ".join(f"{NAME[c]} {top(rg)['v'][c] * 2 ** rg / g('O1', 200, 0, 15)['v'][c]:.3f}" for c in CH))
    print("  the same ladder on range2 (O1), ranges 1 to 4 against range 0: "
          + "  ".join(f"{g('O1', 200, rg, 15)['v']['vis'] * 2 ** rg / g('O1', 200, 0, 15)['v']['vis']:.3f}{'*' if g('O1', 200, rg, 15)['changed'] else ''}"
                      for rg in range(1, 5)) + "   (* dark changed)")

    nominal = top(0)["v"]["vis"] * 5        # Persistent range 0 level 15 = One-shot 200 /s x 5
    print("\nDIMMEST STEPS against nominal (level 15, range 0, 1000 scans a second = 5 x the One-shot 200 /s reading):")
    for rg in (4, 5, 6):
        r = g("O2" if rg < 5 else "O3", 200, rg, 1)
        print(f"  range {rg} level 1, One-shot 200 /s: nominal / {nominal / r['v']['vis']:.0f}   (model nominal / {75 * 2 ** rg}; "
              f"{r['counts']['vis']:.0f} net counts, dark {r['dark0']['vis']:.0f} / {r['dark1']['vis']:.0f})")

    print("\nO4 (dark range bytes; limit: below 40 net counts) and O5 (two patterns in turn; limit 1 %):")
    for lab in O4_LABELS:
        r = by.get(("O4", lab))
        if r:
            if not r["changed"] and abs(r["counts"]["vis"]) >= DARK_LIMIT:
                limits.append(f"O4 {lab}: {r['counts']['vis']:.0f} net counts")
            print(f"  {r['time']} {lab}: net VIS {r['counts']['vis']:.0f} counts, dark {r['dark0']['vis']:.0f} / {r['dark1']['vis']:.0f}"
                  + ("   NOT VALID: the dark changed" if r["changed"] else ""))
    for rg in (0, 5, 6):
        three = [by.get(("O5", f"{what} range {rg}")) for what in ("still pattern 0", "still pattern 1", "two patterns in turn")]
        if all(three):
            s0, s1, two = (r["v"]["vis"] for r in three)
            mean = (s0 + s1) / 2
            q = two / mean
            if abs(q - 1) > 0.01 and not any(r["changed"] for r in three):
                limits.append(f"O5 range {rg}: two in turn / mean of the stills = {q:.4f}")
            print(f"  range {rg}: two in turn / mean of the stills = {q:.4f}; the stills are {s0 / mean:.4f} and {s1 / mean:.4f} of their mean, "
                  f"so a panel that showed only ONE of the two would read {s0 / mean:.4f} or {s1 / mean:.4f}: "
                  + ("this does not show that the frames alternate" if abs(s0 / mean - 1) < 0.01 else "an alternation test")
                  + f"; darks {', '.join(str(round(r['dark0']['vis'])) + ' / ' + str(round(r['dark1']['vis'])) for r in three)}")

    soak_level1()
    late = [r["late"] for r in reads]
    print(f"\nlate sends above 4 in one reading: {sum(1 for x in late if x > 4)} of {len(reads)} readings; the most: {max(late)}")
    print(f"panel read-backs in the log: {len(panels)} (at {', '.join(r['time'] for r in panels)})")
    for a, b in zip(panels, panels[1:]):
        diff = [(p, kk, a["panels"][p].get(kk), b["panels"][p].get(kk)) for p in a["panels"] for kk in a["panels"][p]
                if a["panels"][p].get(kk) != b["panels"][p].get(kk) and kk not in ("msg_count", "samples", "temp")]
        print(f"  {a['time']} -> {b['time']}: changed fields (not message counts or temperature): {diff}")
        for p in a["panels"]:
            if b["panels"][p]["msg_count"] < a["panels"][p]["msg_count"]:
                print(f"    panel {p}: message count {a['panels'][p]['msg_count']} -> {b['panels'][p]['msg_count']} (a reboot)")
    last = panels[-1]["panels"]
    for p, v in last.items():
        if v["scan_faults"] or v["queue_drops"] or v["frames_skipped"] or v["errors_shown"]:
            limits.append(f"O6 panel {p}: scan_faults {v['scan_faults']} queue_drops {v['queue_drops']} frames_skipped {v['frames_skipped']} "
                          f"errors_shown {v['errors_shown']}")

    print("\nSUMMARY")
    print(f"  integrity problems: {len(integrity)}")
    for x in integrity:
        print("    " + x)
    print(f"  readings NOT VALID (dark changed during the reading): {len(invalid)}")
    for x in invalid:
        print("    " + x)
    print(f"  NOT RUN: {len(notrun)}")
    for x in notrun:
        print("    " + x)
    print(f"  LIMIT rows outside (valid readings only): {len(limits)}")
    for x in limits:
        print("    " + x)
    return 1 if integrity else (2 if (invalid or notrun or limits) else 0)


def soak_level1():
    """Level 1 against level 15 on the range2 image, from the checkpoints of the overnight soak (Persistent)."""
    agg = {}
    for name in ("range2-soak_20261221.csv", "range2-soak_20261221_run2.csv", "range2-soak_20261221_run3.csv"):
        path = os.path.join(HERE, "dim-scan-data", name)
        if not os.path.exists(path):
            print(f"\n(soak log {name} not found: no cross-check)")
            return
        for r in csv.DictReader(open(path)):
            if r["step"] == "C2" and r["kind"] in ("P r0 L1", "P r0 L15", "P r4 L1", "P r4 L15"):
                agg.setdefault(r["kind"], []).append([float(r[c]) for c in CH])
    print("\nCROSS-CHECK, range2 image, overnight soak checkpoints (Persistent, panel 3 alone; stored values of that log):")
    for rg in (0, 4):
        a, b = agg[f"P r{rg} L1"], agg[f"P r{rg} L15"]
        ma = [sum(x[i] for x in a) / len(a) for i in range(len(CH))]
        mb = [sum(x[i] for x in b) / len(b) for i in range(len(CH))]
        print(f"  range {rg}, level 1 x 15 / level 15 ({len(a)} and {len(b)} readings): "
              + "  ".join(f"{NAME[c]} {15 * ma[i] / mb[i]:.4f}" for i, c in enumerate(CH)))


if __name__ == "__main__":
    sys.exit(main())
