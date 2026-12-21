#!/usr/bin/env python3
"""Test of pd_analysis.py on synthetic detector records with known answers and planted faults.

Writes pd_*.npz files in the format of photodetector-plan-2026-12-21.md into a folder, from the
pulse model of pd_plan_expected.py (light = electrical pulse minus the dead time, a single-pole
detector, noise, rows at different distances, a moving edge-to-light time), runs the analysis and
checks what it reports. The synthetic data says nothing about the panel; it shows that the
analysis finds a late row, a skipped line, a cut last pulse and light during a held trigger.

    python3 pd_synth_test.py <empty folder>

Exit code 0: every check passed.
"""
import json
import pathlib
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import pd_analysis as pa  # noqa: E402
import pd_plan_expected as model  # noqa: E402

TAU = 8e-9            # detector time constant
NOISE = 0.4e-3        # volts rms
AMP = 40e-3           # volts, brightest row
DET_SCALE = 5e-6      # volts per count
TRIG_SCALE = 2e-4
RNG = np.random.default_rng(20261221)
ROW_AMP = AMP * np.exp(-0.5 * ((np.arange(20) - 9.3) / 2.5) ** 2)


def row_pulses(table, rng_byte, level, types, cut_last=False):
    """Light pulses of one row as (start, end) in seconds from the row start."""
    units = [model.unit_on_cycles(w, d, rng_byte) for w, d in zip(table, model.DEAD_NS)]
    out, t = [], 0.0
    for rnd in range(model.ROUNDS):
        for k in range(4):
            on = units[k] / model.CYCLES_PER_US * 1e-6
            if rnd < level and k in types and units[k]:
                out.append((t + model.DEAD_NS[k] * 1e-9, t + on))
            t += (units[k] + 3 if units[k] else 5) / model.CYCLES_PER_US * 1e-6
    if cut_last and out:
        a, b = out[-1]
        out[-1] = (a, a + 0.4 * (b - a))
    return out


def add_light(y, fs, t0, pulses, amp):
    """Add the detector's answer to rectangular light pulses starting at t0 (seconds)."""
    for a, b in pulses:
        a, b = t0 + a, t0 + b
        i0, i1 = max(0, int(a * fs)), min(y.size, int((b + 10 * TAU) * fs) + 2)
        if i1 <= i0:
            continue
        t = np.arange(i0, i1) / fs
        up = np.clip(1 - np.exp(-(t - a) / TAU), 0, None) * (t >= a) * (t < b)
        dn = (1 - np.exp(-(b - a) / TAU)) * np.exp(-(t - b) / TAU) * (t >= b)
        y[i0:i1] += amp * (up + dn)


def trig_wave(n, fs, edges, high_s, falling=True):
    """Trigger line: HIGH for high_s before each falling edge (or after each rising one)."""
    v = np.zeros(n)
    for e in edges:
        a, b = (e - high_s, e) if falling else (e, e + high_s)
        v[max(0, int(round(a * fs))):max(0, int(round(b * fs)))] = 3.3
    return v


def save(folder, name, trig, det, fs, pre, meta, wrong_scale=False):
    det = det + RNG.normal(0, NOISE, det.shape)
    extra = {}
    if det.ndim == 2:                                # the last record as volts, as the acquisition adds it
        extra["det_last_volts"] = np.round(det[-1] / DET_SCALE) * DET_SCALE * (2.0 if wrong_scale is True else 1.0)
        if wrong_scale == "nan":                     # a value that is not a number must not pass the check
            extra["det_last_volts"][5] = np.nan
    np.savez(folder / name, **extra,
             trig=np.round(trig / TRIG_SCALE).astype(np.int16), det=np.round(det / DET_SCALE).astype(np.int16),
             trig_scale=TRIG_SCALE, trig_offset=0.0, det_scale=DET_SCALE, det_offset=0.0,
             fs_hz=fs, pre_s=pre, t_host=np.arange(det.shape[0] if det.ndim == 2 else 1) * 0.01,
             meta=json.dumps(meta))


def shape_set(folder, name, step, table, rng_byte, level, types, frame, records=400, cut_last_row=None,
              gain=1.0, lose=0, wrong_scale=False, miss=()):
    """miss: records whose edge the panel did not take: no light, and the row does not move on."""
    fs, pre, n = 125e6, 2e-6, 8192                   # as the 10-10 session records: 65.5 us, edge 2 us in
    trig = np.zeros((records, n))
    det = np.zeros((records, n))
    shown = 0
    for k in range(records):
        e = pre + RNG.uniform(-0.5, 0.5) / fs
        trig[k] = trig_wave(n, fs, [e], 1e-3)
        if k in miss:
            continue
        row = shown % 20
        shown += 1
        lat = RNG.uniform(1.0e-6, 2.0e-6)
        add_light(det[k], fs, e + lat, row_pulses(table, rng_byte, level, types, cut_last=(row == cut_last_row)),
                  gain * ROW_AMP[row])
    if lose:                                             # the scope lost records: fewer than edges sent
        trig, det = trig[:-lose], det[:-lose]
    save(folder, name, trig, det, fs, pre,
         {"schema": 1, "step": step, "label": name[3:-4], "table": list(table), "flags": 0, "range": rng_byte,
          "level": level, "frame": frame, "edges_sent": records, "records_got": records - lose},
         wrong_scale=wrong_scale)


def light_triggered_set(folder, name, records=60, pre=2e-6):
    """B5: Persistent, scope triggered on the light: pulses of the rows that follow each other."""
    fs, n = 125e6, 8192
    std = model.TABLES["standard"]
    ps = row_pulses(std, 0, 15, [2])
    row_s = model.row_cycles([model.unit_on_cycles(w, d, 0) for w, d in zip(std, model.DEAD_NS)]) / model.CYCLES_PER_US * 1e-6
    det = np.zeros((records, n))
    for k in range(records):
        row = 7 + k % 5
        j = k % 15                                   # the pulse of the row the trigger lands on
        t0 = pre - ps[j][0]
        for q in range(-1, 3):                       # the rows before and after it
            add_light(det[k], fs, t0 + q * row_s, ps, ROW_AMP[(row + q) % 20])
    save(folder, name, np.zeros((records, n)), det, fs, pre,
         {"schema": 1, "step": "B5", "label": name[3:-4], "table": list(std), "flags": 0, "range": 0, "level": 15,
          "frame": "yellow", "light_triggered": True})


def timing_set(folder, name, step, table, types, rate, records=30, lit=True, late=None, skip=None, flags=0,
               floor=0.0, no_last=None, sustain=None, frame="all four types", levels=(15,), declared=None,
               cut_to=None, wrong_scale=False, longer=None, gap=0):
    """levels: the gray levels the frames show in turn; declared: what the meta says (default: the same;
    a list, or any other value to test the check of the meta). no_last: (record, edge) of a row without
    its last pulse, or "all" for every row of level 15. cut_to: (record, edge, L): that row stops after
    L rounds, as a row that was cut would. longer: (record, edge): light for 180 ns more after that
    row's last pulse. gap: up to this many lines pass unseen between two records (the scope re-arms)."""
    fs, n, pre = 25e6, 32768, 10e-6                  # as the 10-10 session records: the first edge 10 us in
    per = 1.0 / rate
    row = 0
    trig = np.zeros((records, n))
    det = np.zeros((records, n))
    busy_until = -1.0
    for k in range(records):
        edges = np.arange(pre + RNG.uniform(0, 1) / fs, n / fs, per)
        trig[k] = trig_wave(n, fs, edges, 0.25 * per, falling=not flags & 1)
        busy_until = -1.0
        if gap:
            row += int(RNG.integers(0, gap + 1))
        for j, e in enumerate(edges):
            if e < busy_until:                       # an edge inside a running row is not seen
                continue
            if skip == (k, j):
                continue
            lat = RNG.uniform(1.0e-6, 2.0e-6) + (30e-6 if late == (k, j) else 0.0)
            level = levels[(row // 42) % len(levels)]                 # the frame changes every 42 lines
            if cut_to and cut_to[:2] == (k, j):
                level = cut_to[2]
            ps = row_pulses(table, 0, level, types)
            if no_last == (k, j) or (no_last == "all" and level == 15):   # the last pulse is missing
                ps = ps[:-1]
            if longer == (k, j):
                ps = ps + [(ps[-1][1] + 20e-9, ps[-1][1] + 180e-9)]
            if lit:
                add_light(det[k], fs, e + lat, ps, ROW_AMP[row % 20] + floor * AMP)
            busy_until = e + lat + ps[-1][1]
            row += 1
        if sustain == k:                             # light that stays on from the first row to the record end
            det[k, int((edges[0] + 6e-6) * fs):] += AMP
    if declared is None:
        declared = list(levels) if len(levels) > 1 else None
    save(folder, name, trig, det, fs, pre,
         {"schema": 1, "step": step, "label": name[3:-4], "table": list(table), "flags": flags, "range": 0,
          "level": 15, "frame": frame, "trigger_hz": rate, **({"levels": declared} if declared is not None else {})},
         wrong_scale=wrong_scale)


def stream_set(folder, name, light_in_hold):
    # The HIGH hold ends one sample before the HIGH time of the first edge after it begins, on
    # purpose: a one-sample LOW glitch on the trigger line, which must not be read as an edge.
    fs, dur = 2e6, 3.0
    n = int(fs * dur)
    per = 1 / 8000
    edges = np.r_[np.arange(0.01, 0.8, per), np.arange(2.2, 2.9, per)]     # held LOW, then HIGH, from 0.8 to 2.2 s
    trig = trig_wave(n, fs, edges, 0.25 * per)
    trig[int(1.5 * fs):int((2.2 - 0.25 * per) * fs)] = 3.3
    trig[int(1.0 * fs)] = 3.3                        # and a one-sample HIGH glitch while the line is held LOW
    det = np.zeros(n)
    ps = row_pulses(model.TABLES["derived"], 0, 15, range(4))
    for i, e in enumerate(edges):
        add_light(det, fs, e + 1.5e-6, ps, ROW_AMP[i % 20] + 0.2 * AMP)
    if light_in_hold:
        add_light(det, fs, 1.2, ps, AMP)
    save(folder, name, trig, det, fs, 0.0, {"schema": 1, "step": "C6", "label": name[3:-4], "flags": 0})


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    folder = pathlib.Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    if any(folder.iterdir()):
        print(f"{folder} is not empty: give an empty folder (nothing in it is overwritten)")
        return 2
    std, half, derived, tb = (model.TABLES[k] for k in ("standard", "half", "derived", "TB"))
    # A3 is the same light as B2 at twice the detector gain and sorts before it: it must not become
    # the reference of the ratios.
    shape_set(folder, "pd_A3_yellow_L15_r0.npz", "A3", std, 0, 15, [2], "yellow", records=40, gain=2.0)
    shape_set(folder, "pd_B2_yellow_L15_r0.npz", "B2", std, 0, 15, [2], "yellow")
    shape_set(folder, "pd_B2_all_L15_r0.npz", "B2", std, 0, 15, range(4), "all four types", records=40)
    shape_set(folder, "pd_B1_yellow_L1_r0.npz", "B1", std, 0, 1, [2], "yellow")
    shape_set(folder, "pd_B3_yellow_L15_r6.npz", "B3", std, 6, 15, [2], "yellow")
    shape_set(folder, "pd_D1_yellow_L4_r0.npz", "D1", std, 0, 4, [2], "yellow")
    # the panel does not take every 50th edge, or one edge in the middle: the rows are not equally weighted
    shape_set(folder, "pd_D1x_yellow_L4_missed.npz", "D1", std, 0, 4, [2], "yellow", miss=set(range(25, 400, 50)))
    shape_set(folder, "pd_D1y_yellow_L4_one_miss.npz", "D1", std, 0, 4, [2], "yellow", miss={200})
    shape_set(folder, "pd_D2_yellow_half.npz", "D2", half, 0, 15, [2], "yellow")
    shape_set(folder, "pd_D3_yellow_L15_r1.npz", "D3", std, 1, 15, [2], "yellow")
    shape_set(folder, "pd_D3x_yellow_lost.npz", "D3", std, 1, 15, [2], "yellow", lose=1)
    shape_set(folder, "pd_D3y_yellow_wrong_scale.npz", "D3", std, 1, 15, [2], "yellow", records=40, wrong_scale=True)
    shape_set(folder, "pd_D3z_yellow_nan.npz", "D3", std, 1, 15, [2], "yellow", records=40, wrong_scale="nan")
    light_triggered_set(folder, "pd_B5_persistent_yellow.npz")
    light_triggered_set(folder, "pd_B5x_short_pretrigger.npz", pre=0.1e-6)
    shape_set(folder, "pd_B2_orange-red_L15_r0.npz", "B2", std, 0, 15, [3], "orange-red")
    shape_set(folder, "pd_X1_orange-red_cut.npz", "X1", std, 0, 15, [3], "orange-red", cut_last_row=9)
    # the first dark set cannot be read: the second one must give the threshold
    timing_set(folder, "pd_A4_dark0_bad.npz", "A4", derived, range(4), 8000, lit=False, records=4, wrong_scale=True)
    timing_set(folder, "pd_A4_dark1.npz", "A4", derived, range(4), 8000, lit=False)
    timing_set(folder, "pd_A4_dark2.npz", "A4", derived, range(4), 8000, lit=False)
    timing_set(folder, "pd_C1_derived.npz", "C1", derived, range(4), 8000)
    # each record starts 11 rows on (11 edges, one row each), so record 7 edge 9 is row 6 and
    # record 11 edge 8 is row 9: both bright. Rows 0 to 3 and 16 to 19 are below the threshold.
    timing_set(folder, "pd_C1x_late_skip.npz", "C1x", derived, range(4), 8000, late=(7, 9), skip=(11, 8))
    timing_set(folder, "pd_C1y_sustained.npz", "C1y", derived, range(4), 8000, sustain=5)
    timing_set(folder, "pd_C2_orange-red.npz", "C2", derived, [3], 8000, frame="orange-red")
    timing_set(folder, "pd_C2x_orange-red_no_last.npz", "C2x", derived, [3], 8000, frame="orange-red",
               no_last=(11, 8))
    # C2 as the 10-10 session runs it: the frame alternates between level 15 and level 8
    timing_set(folder, "pd_C2_two_levels.npz", "C2", derived, range(4), 8000, levels=(15, 8))
    timing_set(folder, "pd_C2z_two_levels_no_last.npz", "C2z", derived, range(4), 8000, levels=(15, 8),
               no_last=(11, 8))
    # faults that a rule learned from the rows themselves would hide
    timing_set(folder, "pd_C2a_all_no_last.npz", "C2a", derived, range(4), 8000, no_last="all")
    timing_set(folder, "pd_C2b_orange-red_all_no_last.npz", "C2b", derived, [3], 8000, frame="orange-red",
               no_last="all")
    # record 8 edge 1 is line 89: row 9 (bright) of a level 15 frame (lines 84 to 125)
    timing_set(folder, "pd_C2c_two_levels_cut11.npz", "C2c", derived, range(4), 8000, levels=(15, 8),
               cut_to=(8, 1, 11))
    timing_set(folder, "pd_C2d_two_levels_cut8.npz", "C2d", derived, range(4), 8000, levels=(15, 8),
               cut_to=(8, 1, 8))
    timing_set(folder, "pd_C2e_level8_absent.npz", "C2e", derived, range(4), 8000, declared=[15, 8])
    timing_set(folder, "pd_C2f_level8_undeclared.npz", "C2f", derived, range(4), 8000, levels=(15, 8),
               declared=[15])
    timing_set(folder, "pd_C2g_orange-red_two_levels.npz", "C2g", derived, [3], 8000, frame="orange-red",
               levels=(15, 8))
    timing_set(folder, "pd_C2h_levels_text.npz", "C2h", derived, range(4), 8000, records=4, declared="15")
    # record 8 edge 0 (line 88, row 8, bright) has no line before it in its record: no neighbor check
    timing_set(folder, "pd_C2i_only15_cut8_at_edge.npz", "C2i", derived, range(4), 8000, declared=[15, 8],
               cut_to=(8, 0, 8))
    timing_set(folder, "pd_C2j_two_levels_gaps.npz", "C2j", derived, range(4), 8000, levels=(15, 8), gap=400)
    timing_set(folder, "pd_C2k_dark.npz", "C2k", derived, range(4), 8000, lit=False, declared=[15, 8])
    timing_set(folder, "pd_C1z_one_row_longer.npz", "C1z", derived, range(4), 8000, longer=(8, 1))
    timing_set(folder, "pd_C4_TB_rising.npz", "C4", tb, range(4), 8000, flags=1)
    timing_set(folder, "pd_C5_standard_32k.npz", "C5", std, range(4), 32000, floor=0.2)
    stream_set(folder, "pd_C6_hold.npz", False)
    stream_set(folder, "pd_C6x_hold_light.npz", True)

    # the model the generator and the analysis share, against the cycle counts of the firmware build
    # (dim-scan-2026-12-20.md, from scan_logic.h): if the shared arithmetic were wrong, both would agree
    cyc = lambda t, r: [model.unit_on_cycles(w, d, r) for w, d in zip(model.TABLES[t], model.DEAD_NS)]
    golden = (cyc("standard", 0) == [77, 99, 161, 113] and cyc("standard", 1) == [41, 51, 82, 57]
              and cyc("standard", 4) == [10, 10, 14, 9] and cyc("standard", 6) == [7, 5, 6, 4]
              and cyc("derived", 0) == [26, 33, 54, 38] and model.row_cycles(cyc("standard", 0)) == 6940
              and model.row_cycles(cyc("derived", 0)) == 2455)

    # the scale check, file by file (not part of the folder the command line reads)
    unit = folder / "unit"
    unit.mkdir()

    def scale_file(name, counts_off, offset=0.0, stream=False, nan=False):
        det = (RNG.integers(-2000, 8000, (3, 64))).astype(np.int16)
        last = det[-1].astype(np.float64) * DET_SCALE + offset + counts_off * DET_SCALE
        if nan:
            last[:] = np.nan
        if stream:
            det = det.reshape(-1)
        np.savez(unit / name, trig=det, det=det, trig_scale=TRIG_SCALE, trig_offset=0.0, det_scale=DET_SCALE,
                 det_offset=offset, fs_hz=1e6, pre_s=0.0, t_host=np.zeros(1), meta="{}", det_last_volts=last)
        try:
            pa.load(unit / name)
            return True
        except pa.Bad:
            return False

    scale_ok = (scale_file("two.npz", 2) and not scale_file("three.npz", 3) and scale_file("offset.npz", -2, offset=0.0123)
                and scale_file("stream.npz", 0, stream=True) and not scale_file("stream_nan.npz", 0, stream=True, nan=True)
                and not scale_file("stream_three.npz", 3, stream=True))

    # the whole command line, as it will run on the bench data
    out = folder / "out.json"
    rc = pa.main([str(folder), "--json", str(out)])
    js = json.loads(out.read_text())
    res = {q["file"]: (q["meta"], q["result"]) for q in js["conditions"]}
    ratio = {q["file"]: q["ratio"] for q in js["ratios"]}
    want = {q["file"]: q["model"] for q in js["ratios"]}
    refs = {q["file"]: q["reference"] for q in js["ratios"]}

    fails = []

    def check(what, ok):
        print(("ok    " if ok else "FAIL  ") + what)
        if not ok:
            fails.append(what)

    def near(x, y, tol):
        return x is not None and abs(x - y) <= tol

    def listed(name, text):
        return sum(q.startswith(name + ":") and text in q.split(":", 1)[1] for q in js["integrity"]) == 1

    check("the shared model gives the cycle counts of the firmware build (ranges 0, 1, 4, 6; derived table; rows)", golden)
    check("scale check: two counts apart pass, three do not; an offset passes; a stream is checked too", scale_ok)
    check("command line: exit code 1 and exactly the nine planted integrity faults: a lost record, a wrong scale "
          "(shape and dark set), a reference that is not a number, too little pretrigger, levels given as text, "
          "a lit condition without light, edges the panel did not take (every 50th, and one)",
          rc == 1 and len(js["integrity"]) == 9
          and listed("pd_C2k_dark.npz", "no light found")
          and listed("pd_D1x_yellow_L4_missed.npz", "20-row profile moved")
          and listed("pd_D1y_yellow_L4_one_miss.npz", "20-row profile moved")
          and listed("pd_D3x_yellow_lost.npz", "edges sent")
          and listed("pd_D3y_yellow_wrong_scale.npz", "the scale is wrong")
          and listed("pd_A4_dark0_bad.npz", "the scale is wrong")
          and listed("pd_D3z_yellow_nan.npz", "not a number")
          and listed("pd_B5x_short_pretrigger.npz", "before the trigger point")
          and listed("pd_C2h_levels_text.npz", "gray levels 1 to 15"))
    check("the output names the analysis version and the dark set used: the second, as the first is bad",
          js["analysis"]["version"] == pa.VERSION and js["analysis"]["dark_set"] == "pd_A4_dark1.npz"
          and res["pd_C1_derived.npz"][1]["threshold_from"] == "pd_A4_dark1.npz")
    check("missed edges: no ratio for either set; a good set moved by less than 0.2 rows",
          "pd_D1x_yellow_L4_missed.npz" not in ratio and "pd_D1y_yellow_L4_one_miss.npz" not in ratio
          and res["pd_D1_yellow_L4_r0.npz"][1]["row_phase_moved_rows"] < 0.2
          and res["pd_B3_yellow_L15_r6.npz"][1]["row_phase_moved_rows"] is not None)
    r = res["pd_B5_persistent_yellow.npz"][1]
    check("B5, triggered on the light: width 1047 ns within 8 ns, spacing 3.08 us within 30 ns, no ratio made",
          near(r["width_s"], 1047.3e-9, 8e-9) and near(r["spacing_s"], 3.08e-6, 30e-9)
          and "pd_B5_persistent_yellow.npz" not in ratio)
    check("B5: no pulse count, area, last-pulse figure or row profile is given out",
          all(r.get(k) is None for k in ("pulses", "area_vs", "row_light_s", "last_over_median_area",
                                         "last_pulse_low_records", "row_profile_corr")))
    check("a wrong scale or a void condition gets no result and no ratio",
          not any(n in res or n in ratio for n in ("pd_D3y_yellow_wrong_scale.npz", "pd_D3z_yellow_nan.npz"))
          and "pd_B5x_short_pretrigger.npz" not in ratio)
    check("void condition (a lost record) gets no ratio", "pd_D3x_yellow_lost.npz" not in ratio)
    check("ratios use B2, not A3 (which sorts first and has twice the gain)",
          refs.get("pd_D1_yellow_L4_r0.npz") == "pd_B2_yellow_L15_r0.npz")
    check("B2 all four types: 60 pulses expected and found",
          res["pd_B2_all_L15_r0.npz"][1]["expected"]["pulses"] == 60 and res["pd_B2_all_L15_r0.npz"][1]["pulses"] == 60)
    r = res["pd_B2_yellow_L15_r0.npz"][1]
    check("B2 yellow: 15 pulses", r["pulses"] == 15)
    check("B2 yellow: width = 1073 ns minus the 26 ns dead time, within 6 ns", near(r["width_s"], 1047.3e-9, 6e-9))
    check("B2 yellow: spacing 3.080 us within 5 ns", near(r["spacing_s"], 3.080e-6, 5e-9))
    check("B2 yellow: last pulse whole (0.97 to 1.03)", near(r["last_over_median_area"], 1.0, 0.03))
    check("B2 yellow: edge to row start 1.0 to 2.0 us (first light minus yellow's place in the row)",
          0.98e-6 < r["row_start_s"]["min"] < 1.1e-6 and 1.9e-6 < r["row_start_s"]["max"] < 2.05e-6)
    check("B2 yellow: row profile repeats (r > 0.99)", r["row_profile_corr"] > 0.99)
    check("B1 yellow: 1 pulse", res["pd_B1_yellow_L1_r0.npz"][1]["pulses"] == 1)
    check("D1 yellow level 4: 4 pulses", res["pd_D1_yellow_L4_r0.npz"][1]["pulses"] == 4)
    check("D2 half table: width 540 - 26 ns within 6 ns", near(res["pd_D2_yellow_half.npz"][1]["width_s"], 514e-9, 6e-9))
    for name in ("pd_B1_yellow_L1_r0.npz", "pd_D1_yellow_L4_r0.npz", "pd_D2_yellow_half.npz",
                 "pd_D3_yellow_L15_r1.npz", "pd_B3_yellow_L15_r6.npz"):
        tol = 0.10 if "r6" in name else 0.02
        check(f"area ratio {name}: {ratio.get(name, float('nan')):.4f} against model {want.get(name, float('nan')):.4f} "
              f"within {100 * tol:.0f} %", name in ratio and abs(ratio[name] / want[name] - 1) <= tol)
    r = res["pd_B2_orange-red_L15_r0.npz"][1]
    check("B2 orange-red: last pulse whole, in the mean and in every record",
          near(r["last_over_median_area"], 1.0, 0.03) and r["last_pulse_low_records"] == 0)
    r = res["pd_X1_orange-red_cut.npz"][1]
    check("planted cut last pulse (row 9 only): last pulse below 0.9 of the median", r["last_over_median_area"] < 0.9)
    check("planted cut last pulse: the 20 records of row 9 counted", r["last_pulse_low_records"] == 20)

    r = res["pd_C1_derived.npz"][1]
    check("C1: dim rows give dark lines, but no dark line between two bright ones",
          r["dark_lines"] > 50 and r["holes"] == 0 and r["lines"] >= 250)
    check("C1: no light outside the allowed time, none before the first edge",
          r["light_outside"] == 0 and r["light_before_first_edge"] == 0)
    check("C1: edge to first light inside 1.0 to 2.1 us", 0.95e-6 < r["latency_s"]["min"] and r["latency_s"]["max"] < 2.15e-6)
    check("C1: first to last light 16.3 us within 0.2 us", near(r["row_light_s"]["median"], 16.3e-6, 0.2e-6))
    check("C1: latest light after the edge 17.3 to 18.5 us", 17.3e-6 < r["last_light_after_edge_s"]["max"] < 18.5e-6)
    check("C1: no odd row", r["odd_row_count"] == 0)
    r = res["pd_C1x_late_skip.npz"][1]
    check("planted late row: latest light more than 45 us after the edge", r["last_light_after_edge_s"]["max"] > 45e-6)
    check("planted late row: counted as light outside the allowed time", r["light_outside"] == 1)
    check("planted late row: listed as odd, record 7 edge 9",
          any(o["record"] == 7 and o["edge"] == 9 for o in r["odd_rows"]))
    check("planted skipped line: exactly one hole, record 11 line 8",
          r["holes"] == 1 and r["hole_list"][0] == {"record": 11, "line": 8})
    r = res["pd_C5_standard_32k.npz"][1]
    frac = r["lit_lines"] / r["lines"]
    check(f"C5: a row on every second edge (lit fraction {frac:.3f})", 0.47 < frac < 0.53)
    check("C5: rows whole: first to last light 46.2 us within 0.3 us", near(r["row_light_s"]["median"], 46.2e-6, 0.3e-6))
    check("C5: no odd row", r["odd_row_count"] == 0)
    r = res["pd_C1y_sustained.npz"][1]
    check("planted light that stays on to the record end: latest light is a lower bound over 1000 us, row listed as cut",
          r["last_light_after_edge_s"]["max"] > 1000e-6 and any(o["cut_by_record_end"] for o in r["odd_rows"]))
    check("planted light that stays on: late light counted on every edge of that record", r["light_outside"] >= 10)
    r = res["pd_C2_orange-red.npz"][1]
    check("C2 orange-red alone: 15 separate pulses in every bright row, none low, threshold well below a row",
          r["runs"]["min"] == 15 and r["runs"]["max"] == 15 and r["rows_with_wrong_pulse_count"] == 0
          and r["rows_with_low_last_pulse"] == 0 and r["smallest_late_pulse_seen"] < 0.2)
    r = res["pd_C2x_orange-red_no_last.npz"][1]
    check("planted missing last pulse (record 11 edge 8): one row with a wrong pulse count, that one",
          r["rows_with_wrong_pulse_count"] == 1 and r["wrong_pulse_count_list"][0]["record"] == 11
          and r["wrong_pulse_count_list"][0]["edge"] == 8 and r["wrong_pulse_count_list"][0]["pulses"] == 14)
    r = res["pd_C2_two_levels.npz"][1]
    lf = {q["level"]: q for q in r["levels_found"]}
    check("C2 with levels 15 and 8 in turn: both found (16.2 and 8.6 us), no odd row, nothing late",
          lf[15]["bright_rows"] > 20 and lf[8]["bright_rows"] > 20 and near(lf[15]["light_s"], 16.24e-6, 0.1e-6)
          and near(lf[8]["light_s"], 8.63e-6, 0.1e-6) and r["odd_row_count"] == 0 and r["light_outside"] == 0)
    r = res["pd_C2z_two_levels_no_last.npz"][1]
    check("C2 with two levels and a planted missing last pulse: that row, and only it, is odd",
          r["odd_row_count"] == 1 and r["odd_rows"][0]["record"] == 11 and r["odd_rows"][0]["edge"] == 8)
    check("C2 with all four types lit: no pulse count is given out (not measurable), per level or per row",
          r["runs"] is None and r["rows_with_wrong_pulse_count"] is None and r["rows_with_low_last_pulse"] is None
          and all(q["pulses"] is None for q in r["levels_found"]))
    r = res["pd_C2a_all_no_last.npz"][1]
    check("last pulse missing in EVERY row, all four types: the rows are shorter than the model, said as a problem",
          any("the model says" in p for p in r["problems"]))
    r = res["pd_C2b_orange-red_all_no_last.npz"][1]
    check("last pulse missing in EVERY row, orange-red alone: every bright row has a wrong pulse count (14, not 15)",
          r["rows_with_wrong_pulse_count"] == r["bright_rows"] > 50 and r["runs"]["max"] == 14)
    r = res["pd_C2c_two_levels_cut11.npz"][1]
    check("a level 15 row cut to 11 rounds among levels 15 and 8: odd, 'fits no level', not counted as level 8",
          r["odd_row_count"] == 1 and r["odd_rows"][0]["record"] == 8 and r["odd_rows"][0]["edge"] == 1
          and "fits no level" in r["odd_rows"][0]["why"])
    r = res["pd_C2d_two_levels_cut8.npz"][1]
    check("a level 15 row cut to exactly 8 rounds: odd, 'alone in its level' between two level 15 rows",
          r["odd_row_count"] == 1 and r["odd_rows"][0]["record"] == 8 and r["odd_rows"][0]["edge"] == 1
          and "alone in its level" in r["odd_rows"][0]["why"])
    r = res["pd_C2e_level8_absent.npz"][1]
    lf = {q["level"]: q for q in r["levels_found"]}
    check("level 8 declared but never shown (the frames did not alternate): listed with 0 rows and said as a problem",
          lf[8]["bright_rows"] == 0 and any("level 8 is declared but no bright row" in p for p in r["problems"]))
    r = res["pd_C2f_level8_undeclared.npz"][1]
    check("level 8 shown but not declared: its rows fit no level and are odd",
          r["odd_row_count"] > 20 and all("fits no level" in o["why"] for o in r["odd_rows"]))
    r = res["pd_C2g_orange-red_two_levels.npz"][1]
    lf = {q["level"]: q for q in r["levels_found"]}
    check("orange-red alone with levels 15 and 8 in turn: 15 and 8 pulses, no wrong count, no odd row",
          lf[15]["pulses"] == 15 and lf[8]["pulses"] == 8 and r["rows_with_wrong_pulse_count"] == 0
          and r["odd_row_count"] == 0)
    r = res["pd_C2i_only15_cut8_at_edge.npz"][1]
    check("only level 15 shown, one row cut to 8 rounds at the start of a record: level 8 is not taken as seen "
          "(1 row is said to be too few)", any("level 8 has only 1 of" in p for p in r["problems"]))
    r = res["pd_C2j_two_levels_gaps.npz"][1]
    lf = {q["level"]: q for q in r["levels_found"]}
    check("two levels with unseen lines between the records: both found, no odd row, the neighbor check counted",
          lf[15]["bright_rows"] > 20 and lf[8]["bright_rows"] > 20 and r["odd_row_count"] == 0
          and 0 < r["rows_checked_by_neighbors"] < r["bright_rows"])
    r = res["pd_C1z_one_row_longer.npz"][1]
    check("one row lit 180 ns longer than the model (not late): odd for its length, against the model",
          r["odd_row_count"] == 1 and r["odd_rows"][0]["record"] == 8 and r["odd_rows"][0]["edge"] == 1
          and r["odd_rows"][0]["why"] == "length" and r["light_outside"] == 0)
    r = res["pd_C4_TB_rising.npz"][1]
    check("C4 rising edge: first light 1.0 to 2.1 us after the rising edge, rows 11.4 us",
          0.95e-6 < r["latency_s"]["min"] and r["latency_s"]["max"] < 2.15e-6
          and near(r["row_light_s"]["median"], 11.4e-6, 0.2e-6))
    check("both dark sets: no row found with the threshold of the first",
          res["pd_A4_dark1.npz"][1]["rows"] == 0 and res["pd_A4_dark2.npz"][1]["rows"] == 0)
    r = res["pd_C6_hold.npz"][1]
    check("C6: one hold found in spite of the glitches on the line, LOW 0.7 s and HIGH 0.7 s",
          len(r["holds"]) == 1 and near(r["holds"][0]["low_s"], 0.7, 0.01) and near(r["holds"][0]["high_s"], 0.7, 0.01))
    check("C6: no light while held", all(h["lit_runs_in_hold"] == 0 for h in r["holds"]))
    check("C6: light again within 3 us of the first edge after the hold",
          r["holds"][-1]["first_light_after_restart_s"] is not None
          and r["holds"][-1]["first_light_after_restart_s"] < 3e-6)
    r = res["pd_C6x_hold_light.npz"][1]
    check("planted light during the hold: found", any(h["lit_runs_in_hold"] > 0 for h in r["holds"]))

    print(f"\n{len(fails)} of the checks failed" if fails else "\nall checks passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
