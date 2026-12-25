#!/usr/bin/env python3
"""Recompute the range2 overnight soak (2026-12-21) from the raw logs.

Reads dim-scan-data/range2-soak_20261221{,_run2,_run3}.csv and the matching
_readbacks.jsonl (written by the 10-10 bench session's soak script) and prints
what the report section 5t quotes: trial counts, ratio spread by kind / range /
level, dark readings, late frames, drift by cycle, the long runs, the
transition lists and the panel read-backs.

What it checks itself: ratio = vis / expect for every row that has both (against
the stored ratio), each ratio against the limit stored in its row, every dark
row against DARK_NET, and every panel's read-backs against that panel's first
record, record by record, across the rehearsal and the three runs. What it takes
from the bench script as written: the expected value and the limit of each row
(they are not rebuilt from the references here).

Exit status 1 if a check fails or a row cannot be read as expected.

Usage: range2_soak_analysis.py [DATA_DIR]
"""
import collections
import csv
import json
import os
import re
import statistics as st
import sys

DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "dim-scan-data")
REHEARSAL = "range2-soak-rehearsal_20261221"
DARK_NET = 40          # the bench script's limit: net raw counts at the top sensor step (5)
PROBLEMS = []


def problem(text):
    PROBLEMS.append(text)
    print("   PROBLEM:", text)

RUNS = [("run 1", "range2-soak_20261221"), ("run 2", "range2-soak_20261221_run2"), ("run 3", "range2-soak_20261221_run3")]
CH = ["F1_405", "FZ_450", "FXL_600", "F6_640"]


def f(x):
    return float(x) if x not in ("", None) else None


def lim(s):
    m = re.match(r"(\d+) %", s)
    return float(m.group(1)) / 100 if m else None


def spread(vals):
    if not vals:
        return "n 0"
    sd = st.pstdev(vals) if len(vals) > 1 else 0.0
    return f"n {len(vals):3d}  mean {st.mean(vals):.4f}  min {min(vals):.4f}  max {max(vals):.4f}  sd {sd:.4f}"


def trial_key(r):
    m = re.match(r"trial (\d+): (.*?); \d+ s$", r["detail"])
    if not m:
        problem(f"trial row not understood: {r['time']} {r['detail']}")
        return None
    return (r["cycle"], int(m.group(1)))


def analyze(name, tag):
    rows = list(csv.DictReader(open(os.path.join(DATA, tag + ".csv"))))
    print(f"\n===== {name}: {tag}.csv, {len(rows)} rows, {rows[0]['time']} to {rows[-1]['time']}")
    res = collections.Counter(r["result"] for r in rows)
    print("result column:", dict(res))
    if any(k not in ("", "ok") for k in res):
        problem(f"{tag}: result column has {dict(res)}")
    # every stored ratio against vis / expect; every limit understood
    n_chk = 0
    for r in rows:
        v, e, ra = f(r["vis"]), f(r["expect"]), f(r["ratio"])
        if ra is not None and e and r["step"] != "REF":
            n_chk += 1
            if abs(v / e - ra) > 2e-4 * max(1.0, abs(ra)):
                problem(f"{tag} {r['time']}: stored ratio {ra} is not vis / expect = {v / e:.5f}")
        if r["limit"] not in ("", "dark") and lim(r["limit"]) is None:
            problem(f"{tag} {r['time']}: limit not understood: {r['limit']}")
        if r["step"] == "C3" and r["limit"] != "dark" and ra is None:
            problem(f"{tag} {r['time']}: trial row without a ratio: {r['detail']}")
    print(f"stored ratios recomputed as vis / expect: {n_chk}")

    # --- trials (C3): one trial can have several rows
    c3 = [r for r in rows if r["step"] == "C3"]
    trials = collections.defaultdict(set)
    for r in c3:
        trials[r["kind"]].add(trial_key(r))
    n_tr = {k: len(v) for k, v in trials.items()}
    print("trials by kind:", dict(sorted(n_tr.items())), "total", sum(n_tr.values()))

    # --- ratio rows against their own limit
    worst = []
    by_kind = collections.defaultdict(list)
    by_kind_range = collections.defaultdict(list)
    by_kind_level = collections.defaultdict(list)
    by_sub = collections.defaultdict(list)
    for r in c3:
        ra, li = f(r["ratio"]), lim(r["limit"])
        if ra is None:
            continue
        by_kind[r["kind"]].append(ra)
        m = re.search(r"range (\d)", r["detail"])
        lv = re.search(r"level (\d+)", r["detail"])
        if m:
            by_kind_range[(r["kind"], int(m.group(1)))].append(ra)
        if lv:
            by_kind_level[(r["kind"], int(lv.group(1)))].append(ra)
        sub = re.sub(r"^trial \d+: ", "", r["detail"])
        sub = re.sub(r" range \d.*$", "", sub)
        by_sub[(r["kind"], sub)].append(ra)
        if li:
            worst.append((abs(ra - 1) / li, abs(ra - 1), r["kind"], r["cycle"], r["time"], r["detail"], r["limit"], ra))
    out = [w for w in worst if w[0] > 1 + 1e-9]
    print(f"ratio rows in trials: {len(worst)}; outside their own limit: {len(out)}")
    for w in out:
        problem(f"{tag} {w[4]}: {w[7]:.4f} outside {w[6]}: {w[5]}")
    for w in sorted(worst, reverse=True)[:3]:
        print(f"   largest share of its limit: {w[7]:.4f} ({w[1]*100:.2f} % against {w[6]}) cycle {w[3]} {w[4]} {w[5]}")
    for w in sorted(worst, key=lambda x: -x[1])[:3]:
        print(f"   largest step from 1: {w[7]:.4f} ({w[1]*100:.2f} %, limit {w[6]}) cycle {w[3]} {w[4]} {w[5]}")
    print("by kind:")
    for k in sorted(by_kind):
        print(f"   {k:10s} {spread(by_kind[k])}")
    print("by kind and form:")
    for k in sorted(by_sub):
        print(f"   {k[0]:10s} {k[1][:44]:44s} {spread(by_sub[k])}")
    print("by kind and range:")
    for k in sorted(by_kind_range):
        print(f"   {k[0]:10s} range {k[1]}  {spread(by_kind_range[k])}")
    print("by kind and level:")
    for k in sorted(by_kind_level):
        print(f"   {k[0]:10s} level {k[1]:2d}  {spread(by_kind_level[k])}")

    # --- breakdowns the report quotes
    # Persistent with two patterns: the script's expected value carries a guessed factor 0.98
    p2 = collections.defaultdict(list)
    for r in c3:
        if r["kind"] == "persist2":
            p2[int(re.search(r"range (\d)", r["detail"]).group(1))].append(f(r["ratio"]) * 0.98)
    print("Persistent two patterns 200 /s, of the mean of the two still patterns (ratio x 0.98):")
    for k, v in sorted(p2.items()):
        print(f"   range {k}  {spread(v)}")
    # Gated by gate and level, and by sensor channel at level 15
    refs = {}
    for r in rows:
        m = re.match(r"whole arena range (\d) level 15 pattern 0", r["detail"])
        if r["step"] == "REF" and m:
            refs[int(m.group(1))] = r
    gl, gch = collections.defaultdict(list), collections.defaultdict(lambda: collections.defaultdict(list))
    for r in c3:
        m = re.search(r"Gated gate (\w+) range (\d) level (\d+)", r["detail"])
        if m and r["ratio"]:
            gl[(m.group(1), int(m.group(3)))].append(f(r["ratio"]))
            if m.group(3) == "15":
                for ch in CH:
                    gch[m.group(1)][ch].append(f(r[ch]) * (2 if m.group(1) == "500" else 1) / f(refs[int(m.group(2))][ch]))
    print("Gated by gate and level:")
    for k, v in sorted(gl.items()):
        print(f"   gate {k[0]:4s} level {k[1]:2d}  {spread(v)}")
    for g, d in sorted(gch.items()):
        print(f"   gate {g} level 15 by channel, of the reference: " + "  ".join(f"{ch} {st.mean(v):.3f}" for ch, v in d.items()))
    # Triggered by table and range
    tt = collections.defaultdict(list)
    for r in c3:
        m = re.search(r"Triggered (\w+) (\d+) Hz range (\d) level (\d+)", r["detail"])
        if r["kind"] == "triggered" and m:
            tt[(m.group(1), int(m.group(3)))].append(f(r["ratio"]))
    print("Triggered by table and range:")
    for k, v in sorted(tt.items()):
        print(f"   {k[0]:8s} range {k[1]}  {spread(v)}")
    # the dimmest step
    dim = collections.defaultdict(list)
    for r in c3:
        if "range 4 level 1;" in r["detail"] and r["ratio"]:
            dim[re.sub(r"^trial \d+: ", "", r["detail"]).split(" range")[0]].append((f(r["ratio"]), f(r["net_raw"])))
    for k, v in sorted(dim.items()):
        print(f"   range 4 level 1, {k}: n {len(v)}, ratio {min(x for x, _ in v):.4f} to {max(x for x, _ in v):.4f}, "
              f"net counts {min(n for _, n in v):.0f} to {max(n for _, n in v):.0f}")
    # the One-shot checkpoint and the sensor step it was read at
    o2 = [(r["cycle"], r["sensor_step"], r["frac_fs"], r["ratio"]) for r in rows if r["step"] == "C2" and r["kind"] == "O200 r0 L15"][:3]
    print("O200 r0 L15 checkpoint, first cycles (cycle, sensor step, share of full scale, ratio):", o2)
    # rows with many late sends
    lr = [(f(r["late"]) / f(r["frames"]), r) for r in rows if r["frames"] and f(r["frames"]) > 1 and r["late"] != ""]
    many = sorted([x for x in lr if x[0] > 0.01], key=lambda x: -x[0])
    print(f"rows with more than 1 % of the sends late: {len(many)} of {len(lr)}"
          + (f"; {min(x[1]['time'] for x in many)} to {max(x[1]['time'] for x in many)}; worst {many[0][0]*100:.1f} %; "
             f"their ratios {min(f(x[1]['ratio']) for x in many if x[1]['ratio']):.4f} to {max(f(x[1]['ratio']) for x in many if x[1]['ratio']):.4f}" if many else ""))

    # --- dark rows
    dark = [r for r in rows if r["limit"] == "dark" or (r["step"] == "C2" and r["kind"] == "all-off")]
    for r in dark:
        if f(r["net_raw"]) is None:
            problem(f"{tag} {r['time']}: dark row without a reading")
        elif r["sensor_step"] != "5" or abs(f(r["net_raw"])) >= DARK_NET:
            problem(f"{tag} {r['time']}: dark row at step {r['sensor_step']} with {r['net_raw']} net counts")
    nets = [abs(f(r["net_raw"]) or 0) for r in dark]
    forms = collections.Counter(re.sub(r"^trial \d+: ", "", re.sub(r"; \d+ s$", "", r["detail"])) for r in dark)
    print(f"dark rows: {len(dark)}; largest |net counts| {max(nets) if nets else None}; steps {sorted(set(r['sensor_step'] for r in dark))}")
    for k, v in sorted(forms.items()):
        print(f"   {v:3d} {k}")

    # --- late frames
    late = collections.defaultdict(lambda: [0, 0, 0])
    for r in rows:
        fr, la = f(r["frames"]), f(r["late"])
        if fr and fr > 1 and not (r["step"] == "C4" and r["detail"].startswith("read") and r["detail"] != "read 0"):
            k = r["kind"] if r["step"] != "C2" else "C2 " + r["kind"]
            late[k][0] += fr
            late[k][1] += la or 0
            late[k][2] = max(late[k][2], (la or 0) / fr)
    print("late frames (sent, late, worst share in one row):")
    for k, v in sorted(late.items()):
        print(f"   {k:44s} {int(v[0]):8d} {int(v[1]):6d}  {v[2]*100:.2f} %")

    # --- checkpoints (C2) and drift
    c2 = collections.defaultdict(list)
    for r in rows:
        if r["step"] == "C2" and f(r["ratio"]) is not None:
            c2[r["kind"]].append((int(r["cycle"]), f(r["ratio"]), r))
    print("checkpoints (sensor panel alone, against the first cycle):")
    for k, v in c2.items():
        ra = [x[1] for x in v]
        half = len(ra) // 2
        print(f"   {k:12s} n {len(ra):2d} min {min(ra):.4f} max {max(ra):.4f}  first half mean {st.mean(ra[:half] or ra):.4f}  second half {st.mean(ra[half:]):.4f}  last {ra[-1]:.4f}")
    # the checkpoints move together: spread after dividing by P r0 L15 of the same cycle
    if "P r0 L15" in c2:
        base = {c: x for c, x, _ in c2["P r0 L15"]}
        for k, v in c2.items():
            if k == "P r0 L15":
                continue
            rel = [x / base[c] for c, x, _ in v if c in base]
            print(f"   {k:12s} / P r0 L15 of the same cycle: min {min(rel):.4f} max {max(rel):.4f}")
        # sensor step of each checkpoint: first cycle (automatic) and later cycles
        print("   sensor steps (first cycle, later cycles):",
              {k: (v[0][2]["sensor_step"], sorted({x[2]["sensor_step"] for x in v[1:]})) for k, v in c2.items()})
        # channel shares at range 4 against range 0, by cycle
        r0 = {c: r for c, _, r in c2["P r0 L15"]}
        sh = collections.defaultdict(list)
        for c, _, r in c2.get("P r4 L15", []):
            for ch in CH:
                sh[ch].append(f(r[ch]) * 16 / f(r0[c][ch]))
        for ch in CH:
            if sh[ch]:
                print(f"   range 4 x 16 / range 0, {ch}: min {min(sh[ch]):.4f} max {max(sh[ch]):.4f} mean {st.mean(sh[ch]):.4f}")

    # --- temperature of the sensor panel against the checkpoint
    temps = {}
    for r in rows:
        if r["step"] == "C1" and "start of the cycle" in r["detail"]:
            m = re.search(r" 3:([\d.]+)", r["detail"])
            if m:
                temps[int(r["cycle"])] = float(m.group(1))
    if "P r0 L15" in c2 and len(temps) > 3:
        xs, ys = [], []
        for c, x, _ in c2["P r0 L15"]:
            if c in temps:
                xs.append(temps[c]); ys.append(x)
        if len(xs) > 3 and st.pstdev(xs) > 0:
            mx, my = st.mean(xs), st.mean(ys)
            slope = sum((a - mx) * (b - my) for a, b in zip(xs, ys)) / sum((a - mx) ** 2 for a in xs)
            corr = sum((a - mx) * (b - my) for a, b in zip(xs, ys)) / (len(xs) * st.pstdev(xs) * st.pstdev(ys))
            print(f"   P r0 L15 against panel 3 temperature ({min(xs)} to {max(xs)} C): slope {slope*100:.2f} % per C, r = {corr:.2f}")

    # --- trial ratios by cycle (drift of the whole-arena trials)
    cyc = collections.defaultdict(list)
    for r in c3:
        ra = f(r["ratio"])
        if ra is not None:
            cyc[int(r["cycle"])].append(ra)
    if cyc:
        ms = {c: st.mean(v) for c, v in sorted(cyc.items())}
        print("trial ratio mean by cycle:", " ".join(f"{c}:{m:.3f}" for c, m in ms.items()))

    # --- long runs and transition lists
    c4 = collections.defaultdict(list)
    for r in rows:
        if r["step"] == "C4" and r["kind"] != "transition" and r["detail"].startswith("read"):
            c4[(r["cycle"], r["kind"])].append(f(r["ratio"]))
    for k, v in c4.items():
        first = st.mean(v[:6])      # the plan's criterion: within 3 % of the first minute
        dev = max(abs(x / first - 1) for x in v)
        if dev > 0.03:
            problem(f"{tag}: long run cycle {k[0]} {k[1]}: {dev*100:.2f} % from its first minute")
        print(f"long run cycle {k[0]} {k[1]}: {len(v)} reads, largest step from the first minute {dev*100:.2f} %; "
              f"ratio min {min(v):.4f} max {max(v):.4f} (peak to peak {(max(v)-min(v))/st.mean(v)*100:.2f} %), first {v[0]:.4f} last {v[-1]:.4f}")
    tr = [r for r in rows if r["kind"] == "transition"]
    if tr:
        ra = [f(r["ratio"]) for r in tr if f(r["ratio"]) is not None]
        dk = [r for r in tr if f(r["ratio"]) is None]
        pairs = collections.Counter((r["cycle"], re.sub(r":.*$", "", r["detail"])) for r in tr)
        lists = collections.Counter(c for c, _ in pairs)
        print(f"transition rows: {len(tr)} ({len(ra)} with a ratio: min {min(ra):.4f} max {max(ra):.4f}; {len(dk)} without); "
              f"lists {len(lists)}, ordered pairs per list {sorted(set(lists.values()))}")
        if dk or any(abs(x - 1) > 0.05 + 1e-9 for x in ra) or set(lists.values()) != {12}:
            problem(f"{tag}: transition lists incomplete or outside 5 %")

    # --- references in absolute units (a change between runs would hide in per-run ratios)
    ref = [f(r["vis"]) for r in rows if r["step"] == "REF" and re.match(r"whole arena range \d level 15 pattern 0", r["detail"])]
    print("references, whole arena, ranges 0 to 4 (VIS):", " ".join(f"{x:.5g}" for x in ref),
          "; x 2^range / range 0:", " ".join(f"{x * 2 ** i / ref[0]:.4f}" for i, x in enumerate(ref)))
    return n_tr


def readbacks():
    """Every panel against its own first record, record by record, rehearsal and the three runs in order."""
    print("\n===== read-backs, rehearsal and the three runs in order")
    recs = []
    for tag in [REHEARSAL] + [t for _, t in RUNS]:
        part = [json.loads(l) for l in open(os.path.join(DATA, tag + "_readbacks.jsonl"))]
        print(f"   {tag}: {len(part)} records, {part[0]['time']} ({part[0]['where']}) to {part[-1]['time']} ({part[-1]['where']})")
        recs += [(tag, r) for r in part]
    first, last, ceiling = {}, {}, collections.Counter()
    temps = collections.defaultdict(list)
    for tag, rec in recs:
        if sorted(rec["panels"], key=int) != [str(i) for i in range(1, 21)]:
            problem(f"{tag} {rec['time']}: panels {sorted(rec['panels'], key=int)}")
        for p, d in rec["panels"].items():
            b = first.setdefault(p, d)
            for k in ("p0", "p1", "p2", "ck", "queue_drops", "scan_faults", "errors_shown", "frames_skipped"):
                if d[k] != b[k]:
                    problem(f"{tag} {rec['time']} panel {p}: {k} {d[k]} was {b[k]}")
            if p in last:
                for k in ("msg_count", "samples"):
                    if d[k] < last[p][k]:
                        problem(f"{tag} {rec['time']} panel {p}: {k} went down, {last[p][k]} to {d[k]}")
            if d["samples"] >= 0xFFFF:
                ceiling[tag] += 1
            if d.get("temp") is not None:
                temps[(tag, p)].append(d["temp"])
            last[p] = d
    ck = collections.Counter(hex(d["ck"]) for d in first.values())
    cnt = {k: collections.Counter(d[k] for d in first.values()) for k in ("queue_drops", "scan_faults", "errors_shown", "frames_skipped")}
    print(f"   {len(recs)} records x 20 panels: every panel as its own first record in pages 0, 1, 2, checksum and the four counters")
    print("   checksums:", dict(ck), "; v0.5 panels 1-10:", {hex(first[str(i)]["ck"]) for i in range(1, 11)},
          "; v0.4 panels 11-20:", {hex(first[str(i)]["ck"]) for i in range(11, 21)})
    print("   counters at the first record:", {k: dict(v) for k, v in cnt.items()},
          "; errors_shown 1 on panels", [p for p, d in first.items() if d["errors_shown"]])
    print("   msg_count and samples never went down between records (no restart)")
    print("   panel readings with samples at its ceiling 0xFFFF, by file:", dict(ceiling))
    for _, tag in RUNS:
        part = [r for t, r in recs if t == tag]
        d = {p: part[-1]["panels"][p]["msg_count"] - part[0]["panels"][p]["msg_count"] for p in part[0]["panels"]}
        t = [x for (tg, p), v in temps.items() if tg == tag for x in v]
        hot = max((p for (tg, p) in temps if tg == tag), key=lambda p: max(temps[(tag, p)]))
        cold = min((p for (tg, p) in temps if tg == tag), key=lambda p: min(temps[(tag, p)]))
        print(f"   {tag}: messages counted first to last record {min(d.values())} to {max(d.values())} per panel; "
              f"temperature {min(t)} to {max(t)} C, warmest panel {hot}, coolest panel {cold}")


def main():
    global DATA
    if len(sys.argv) > 1:
        DATA = sys.argv[1]
    total = collections.Counter()
    for name, tag in RUNS:
        total.update(analyze(name, tag))
    print("\n===== all three runs: trials by kind", dict(sorted(total.items())), "total", sum(total.values()))
    readbacks()
    print(f"\n===== problems: {len(PROBLEMS)}")
    for x in PROBLEMS:
        print("  ", x)
    return 1 if PROBLEMS else 0


if __name__ == "__main__":
    sys.exit(main())
