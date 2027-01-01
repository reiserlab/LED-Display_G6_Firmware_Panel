#!/usr/bin/env python3
"""Light per LED type against range, floor2 on the 10-10 arena (2026-12-21, report 5y).

Reads the 10-10 session's single-panel scans (panel 16 = v0.4, panel 6 = v0.5) and compares, per
LED type, the light at each range with the dead-time rule:

    light of a unit pulse ~ pulse - dead time,   pulse = Scan::unit_on_cycles (scan_logic.h)

The sensor's channels are not LED types, and v0.4 slots 3 and 4 are green and yellow-orange
(report 5n). Each type is read on ONE color channel, picked per revision (PICK below) as the
channel that is mostly that type's light and has enough signal. How much of a channel is its
own type comes from the rows with one type lit alone in the normal scan at its standard window
(v0.4: fast-v04_20261220_run1.csv rows V11 to V14; v0.5: dim-range_20261220_run1.csv rows F3v,
F3b, F3g, F3y): the type's signal in the channel over the sum of the four. That is the share
with all four types at range 0; it was taken at another sensor place, and it falls when another
type is too bright. So the per-type columns are channel readings, not calibrated type light.
No unmixing: a least-squares fit of the single-type spectra left 12 to 25 % of today's spectra
unexplained, so it is not used.

    python3 trig_floor_model.py [<folder with floor2-panel16.csv and floor2-panel6.csv>]
    python3 trig_floor_model.py --check     # the output equals the saved trig_floor_model.txt

Standard library only. The CSV rows are checked for what they claim (opcode, trigger source,
range byte, level, no saturation); which panel a CSV is from is known from its file name only.
"""
import csv
import io
import math
import os
import re
import sys

from pd_plan_expected import CYCLES_PER_US, unit_on_cycles, row_cycles

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "dim-scan-data")
CH = ["F1_405", "F2_425", "FZ_450", "F3_475", "F4_515", "F5_550", "FY_555", "FXL_600",
      "F6_640", "F7_690", "F8_745"]
NS = 1000.0 / CYCLES_PER_US

REV = {
    "v0.4": dict(panel=16, std=(3200, 4500, 10200, 29900), dead=(37, 23, 26, 20),
                 derived=(1067, 1500, 3400, 9967),            # page 1 of panel 16
                 names=("violet", "blue", "green", "yel-or"),
                 iso=("fast-v04_20261220_run1.csv", ("V11 ", "V12 ", "V13 ", "V14 ")),
                 pick=("F1_405", "F3_475", "F4_515", "FXL_600"),
                 scan="floor2-panel16.csv"),
    "v0.5": dict(panel=6, std=(7700, 9900, 16100, 11300), dead=(39, 25, 26, 13),
                 derived=(2567, 3300, 5367, 3767),            # page 1 of panel 6
                 names=("violet", "blue", "yellow", "or-red"),
                 iso=("dim-range_20261220_run1.csv", ("F3v ", "F3b ", "F3g ", "F3y ")),
                 pick=("F1_405", "F3_475", "F5_550", "F6_640"),
                 scan="floor2-panel6.csv"),
}


def rows(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def iso_matrix(rev):
    """M[type][channel] = the channel readings with that LED type lit alone (not rescaled)."""
    name, labels = rev["iso"]
    rr = rows(os.path.join(DATA, name))
    cols = []
    for k, lab in enumerate(labels):
        hit = [r for r in rr if r["label"].startswith(lab)]
        assert len(hit) == 1, (name, lab, len(hit))
        w = [int(x) for x in hit[0]["windows"].split()]
        assert [i for i in range(4) if w[i]] == [k], (lab, w)      # only this bank lit
        cols.append({c: float(hit[0][c]) for c in CH})
    return cols


def ladder(rr, prefix, opcode, ad3, tag, pick):
    """Level 15 rows of a step, by range byte; each row checked for what the step claims."""
    out = {}
    for r in rr:
        m = re.fullmatch(rf"{prefix} opcode (0x..) last byte (\d+) AD3 (\S+?)(;.*)?", r["label"])
        if not m or r["level"] != "15" or tag not in (m.group(4) or ""):
            continue
        rng = int(m.group(2))
        if rng >= 7:
            continue
        assert m.group(1) == opcode and m.group(3) == ad3, r["label"]
        assert int(r["duty"]) == rng, (r["label"], r["duty"])
        assert r["sat"] == "0", r["label"]
        for c in pick + ("vis",):
            assert math.isfinite(float(r[c])) and float(r[c]) > 0, (r["label"], c)
        assert rng not in out, r["label"]
        out[rng] = r
    assert sorted(out) == list(range(7)), (prefix, sorted(out))
    return out


def model(table, dead):
    """Per range: cycles and (pulse - dead) ns of each bank."""
    out = []
    for r in range(7):
        c = [unit_on_cycles(table[k], dead[k], r) for k in range(4)]
        out.append((c, [c[k] * NS - dead[k] for k in range(4)]))
    return out


def report(revname, rev, folder):
    rr = rows(os.path.join(folder, rev["scan"]))
    derived = tuple(int(s / 3.0 + 0.5) for s in rev["std"])      # BankStore::derive_trig
    assert derived == rev["derived"], derived
    M = iso_matrix(rev)
    print(f"\n===== {revname}, panel {rev['panel']}: types {rev['names']}")
    print("channel read for each type, and the share of that channel's summed single-type signal"
          " that is this type:")
    for k, c in enumerate(rev["pick"]):
        share = M[k][c] / sum(M[j][c] for j in range(4))
        assert share > 0.70, (c, share)
        print(f"  {rev['names'][k]:7s} {c:8s} {share:5.2f}")
    for title, prefix, opcode, ad3, tag, table in (
            ("Triggered 8 kHz, derived table", "RG8", "0x32", "8000", "Triggered, derived table",
             derived),
            ("Persistent, standard table", "RG2", "0x31", "off", "", rev["std"])):
        lad = ladder(rr, prefix, opcode, ad3, tag, rev["pick"])
        steps = sorted({(lad[r]["gain"], lad[r]["tint_ms"]) for r in lad})
        mod = model(table, rev["dead"])
        units0 = mod[0][0]
        print(f"\n{title} {table}: row at range 0 = {row_cycles(units0) * NS / 1000:.2f} us;"
              f" sensor (gain, ms) in this ladder: {', '.join(f'{g} x {float(t):.0f}' for g, t in steps)}")
        print(" r | cycles          | ns above dead time      | rule x 2^r              |"
              " channel x 2^r           | VIS x 2^r | ma column")
        a0 = None
        v0 = float(lad[0]["vis"])
        for r in range(7):
            a = [float(lad[r][c]) for c in rev["pick"]]
            if r == 0:
                a0 = a
            c, lit = mod[r]
            rule = [lit[k] * (1 << r) / mod[0][1][k] for k in range(4)]
            meas = [a[k] * (1 << r) / a0[k] for k in range(4)]
            ma = float(lad[r]["ma"])
            print(f" {r} | " + " ".join(f"{x:3d}" for x in c) + " | "
                  + " ".join(f"{x:5.1f}" for x in lit) + " | "
                  + " ".join(f"{x:5.2f}" for x in rule) + " | "
                  + " ".join(f"{x:5.2f}" for x in meas) + " | "
                  + f"{float(lad[r]['vis']) * (1 << r) / v0:9.3f} | "
                  + f"{ma:6.1f}")


def main():
    default = os.path.join(DATA, "floor2-arena_20261221")
    check = "--check" in sys.argv[1:]
    args = [a for a in sys.argv[1:] if a != "--check"]
    folder = args[0] if args else default
    if check:
        real, sys.stdout = sys.stdout, io.StringIO()
    for name, rev in REV.items():
        report(name, rev, folder)
    if check:
        text, sys.stdout = sys.stdout.getvalue(), real
        with open(os.path.join(default, "trig_floor_model.txt")) as f:
            same = f.read() == text
        print("output equals the saved trig_floor_model.txt" if same else "OUTPUT DIFFERS")
        sys.exit(0 if same else 1)


if __name__ == "__main__":
    main()
