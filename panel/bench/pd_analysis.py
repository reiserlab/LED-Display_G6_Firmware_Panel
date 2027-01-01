#!/usr/bin/env python3
"""Photodetector records of photodetector-plan-2026-12-21.md: every number from the raw samples.

Input: a folder of pd_<step>_<label>.npz files in the format of the plan's Data section (int16
records of the trigger line and the detector, scale factors, sample rate, one JSON meta string).

Three kinds of condition, told apart by meta["kind"] if present, else by the step name:
  shape   (A3, B*, D*)  one row per record. Pulse count, width, spacing, area per line, the time
                        from the trigger edge to the first light, the 20-row profile.
  timing  (A4, C1..C5, C7)  several consecutive lines per record. Rows found as bursts of light;
                        for each: edge to first light, length, edge to last light. Skipped lines.
  stream  (C6)          one long record across a held trigger: light while the line is held.

    python3 pd_analysis.py <folder> [--dark pd_A4_dark1.npz] [--figs <folder>] [--json out.json]

Exit code 0: read and analyzed; 1: a file could not be read, or a condition is void (edges sent
and records got differ, records without a trigger edge): listed as INTEGRITY, void ones get no ratio.
Nothing here grades a result against a limit: the report does that, with the numbers printed.
"""
import argparse
import json
import os
import pathlib
import re
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import pd_plan_expected as model  # noqa: E402

VERSION = "2026-12-21.8"
OUTPUT_SCHEMA = 5      # of the JSON this script writes
TYPES = ("violet", "blue", "yellow", "orange-red")
K_SIGMA = 6.0          # a sample is light if it is this many noise sigmas above the dark level
MIN_RUN = 2            # ... for at least this many samples in a row (timing and stream)
MERGE_S = 5e-6         # bursts of light closer than this are one row
LAT_MAX_S = 3e-6       # the row is expected to start within this time of the edge
TYPE_GAP_S = 33e-9     # dark time between the light of two LED types in a round: 3 clock cycles and the next
                       # type's dead time (13 ns at least); a slower detector does not show the pulses apart
TAIL_SPREAD_S = 0.1e-6    # the detector's tail must agree this well between the timing sets of a run
DET_TAIL_MAX_S = 0.8e-6   # a row measured from threshold to threshold may be this much longer than the model:
                       # the detector's tail (0.26 us fall) down to a threshold of under 1 % of the row's level
KEYS = ("trig", "det", "trig_scale", "trig_offset", "det_scale", "det_offset", "fs_hz", "pre_s",
        "meta")


class Bad(Exception):
    pass


def robust_sigma(x):
    med = np.median(x)
    return 1.4826 * float(np.median(np.abs(x - med)))


def load(path):
    z = np.load(path, allow_pickle=False)
    missing = [k for k in KEYS if k not in z.files]
    if missing:
        raise Bad(f"missing keys {missing}")
    try:
        meta = json.loads(str(z["meta"]))
    except ValueError as e:
        raise Bad(f"meta is not JSON: {e}")
    if not isinstance(meta, dict):
        raise Bad("meta is not a JSON object")
    for k in ("trig_scale", "trig_offset", "det_scale", "det_offset", "fs_hz", "pre_s"):
        if not np.isfinite(float(z[k])):
            raise Bad(f"{k} is not a finite number")
    c = {
        "name": pathlib.Path(path).name, "meta": meta,
        "fs": float(z["fs_hz"]), "pre": float(z["pre_s"]),
        "trig": z["trig"].astype(np.float32) * float(z["trig_scale"]) + float(z["trig_offset"]),
        "det": z["det"].astype(np.float32) * float(z["det_scale"]) + float(z["det_offset"]),
        "t_host": z["t_host"] if "t_host" in z.files else None,
    }
    if "det_last_volts" in z.files:
        # the last record (of a stream: its last samples) in volts as the scope gave it, against
        # counts x scale + offset in float64; two counts apart are allowed
        want = np.asarray(z["det_last_volts"], dtype=np.float64).reshape(-1)
        raw = z["det"][-1] if z["det"].ndim == 2 else z["det"].reshape(-1)[-want.size:] if want.size else z["det"][:0]
        got = raw.astype(np.float64).reshape(-1) * float(z["det_scale"]) + float(z["det_offset"])
        if want.size == 0 or want.size != got.size or not np.all(np.isfinite(want)):
            raise Bad("det_last_volts has another length than a record, or holds a value that is not a number")
        if not np.max(np.abs(want - got)) <= 2.01 * abs(float(z["det_scale"])):
            raise Bad("det_last_volts does not match the last record times det_scale: the scale is wrong")
    if c["trig"].shape != c["det"].shape:
        raise Bad(f"trig {c['trig'].shape} and det {c['det'].shape} differ in shape")
    if not c["fs"] > 0:
        raise Bad("fs_hz is not positive")
    if float(z["det_scale"]) == 0 or float(z["trig_scale"]) == 0:
        raise Bad("a scale factor is zero")
    c["det_lsb"] = abs(float(z["det_scale"]))
    return c


def kind_of(c):
    k = c["meta"].get("kind")
    if k in ("shape", "timing", "stream"):
        return k
    step = str(c["meta"].get("step", "")).upper()
    if c["det"].ndim == 1 or step.startswith("C6"):
        return "stream"
    if step.startswith("A4") or step.startswith("C"):
        return "timing"
    return "shape"


def expected(meta):
    """Model numbers for the condition, or None if the meta does not say enough."""
    # the windows as four numbers (`windows`, or `table`); `table` may also be a name
    tab = meta.get("windows") if meta.get("windows") is not None else meta.get("table")
    if tab is None:
        return None
    if isinstance(tab, str):
        name = {"std": "standard"}.get(tab, tab)
        if name not in model.TABLES:
            raise Bad(f"meta table {tab!r} is not a known name and no windows are given")
        tab = model.TABLES[name]
    try:
        table = [int(x) for x in tab]
        rng = int(meta.get("range", 0))
        level = gray_level(meta)
    except (TypeError, ValueError):
        raise Bad(f"meta table, range or level is not a number: {meta.get('table')!r}, {meta.get('range')!r}, "
                  f"{meta.get('level')!r}")
    if len(table) != 4 or not 0 <= rng <= 6 or not 0 <= level <= 15:
        raise Bad(f"meta needs a table of four windows, a range 0 to 6 and a level 0 to 15, not {table}, {rng}, {level}")
    units = [model.unit_on_cycles(w, d, rng) for w, d in zip(table, model.DEAD_NS)]
    ns = [u * 1000.0 / model.CYCLES_PER_US for u in units]
    rnd = sum((u + 3) if u else 5 for u in units) / model.CYCLES_PER_US * 1e-6
    lit = [ns[k] - model.DEAD_NS[k] if units[k] else 0.0 for k in range(4)]
    # where in the row the light of each type starts (the lit time first in a plane, then the dead time)
    starts, at = [], 0
    for k, u in enumerate(units):
        starts.append((at / model.CYCLES_PER_US * 1e-6 + model.DEAD_NS[k] * 1e-9) if u else None)
        at += u + 3 if u else 5
    types = lit_types(meta)
    first = min((starts[k] for k in types if starts[k] is not None), default=None)
    ends = [(starts[k] - model.DEAD_NS[k] * 1e-9 + ns[k] * 1e-9, ns[k] * 1e-9) for k in types if starts[k] is not None]
    last_end, last_unit = max(ends) if ends else (None, None)
    return {"table": table, "range": rng, "unit_ns": ns, "round_s": rnd, "row_s": model.row_cycles(units) / model.CYCLES_PER_US * 1e-6,
            "level": level, "lit_ns": [max(x, 0.0) * level for x in lit], "first_light_in_row_s": first,
            "round_last_s": last_end, "last_unit_s": last_unit,
            "type_start_s": starts,
            "type_end_s": [(starts[k] - model.DEAD_NS[k] * 1e-9 + ns[k] * 1e-9) if units[k] else None for k in range(4)],
            "pulses": level * sum(1 for k in types if units[k]), "min_unit_s": min(
                (ns[k] * 1e-9 for k in types if units[k]), default=None)}


def gray_level(meta):
    """The gray level of the condition. `gray_level` if given, else `level`. In the first records of
    2026-12-21 the scope's trigger level (2.5 V) overwrote `level`: a value that is not a whole
    number is not a gray level, and the level is then read from the label (..._L15_...)."""
    m = re.search(r"(?:^|_)L(\d{1,2})(?:_|$)", str(meta.get("label", "")))
    named = int(m.group(1)) if m else None
    if meta.get("gray_level") is not None:
        v = meta["gray_level"]
        if isinstance(v, bool) or not isinstance(v, int):
            raise ValueError(f"gray_level {v!r} is not a whole number")
        return v
    v = meta.get("level", 15)
    whole = isinstance(v, (int, float)) and not isinstance(v, bool) and float(v) == int(v)
    if whole and (named is None or named == int(v)):
        return int(v)
    if whole:
        raise Bad(f"`level` in the meta is {v!r} but the label names level {named}: give `gray_level`")
    if named is not None:
        return named
    raise ValueError(f"level {v!r} is not a gray level and the label does not name one")


def lit_types(meta):
    """LED types a frame lights, from the words of meta["frame"]; all four if none is named."""
    f = str(meta.get("frame", ""))
    return [k for k, t in enumerate(TYPES) if t in f] or [0, 1, 2, 3]


def line_kinds(exp, types):
    """The lines a frame can show. A scan line holds two LED rows (violet and blue in one, yellow and
    orange-red in the other), so a line at the edge of a pattern can light only one of the two: it
    starts later (no violet, no blue) or ends earlier (no yellow, no orange-red) than a line with
    all the frame's types. First entry: all the frame's types."""
    out = []
    for sub in (list(types), [k for k in types if k < 2], [k for k in types if k >= 2]):
        sub = [k for k in sub if exp["type_start_s"][k] is not None]
        if sub and sub not in [o["types"] for o in out]:
            end, unit = max((exp["type_end_s"][k], exp["unit_ns"][k] * 1e-9) for k in sub)
            out.append({"types": sub, "first_s": min(exp["type_start_s"][k] for k in sub), "end_s": end, "unit_s": unit})
    return out


def trig_mid(trig):
    sub = trig.reshape(-1)[:: max(1, trig.size // 200000)]
    lo, hi = np.percentile(sub, [0.5, 99.5])
    if hi - lo < 0.2:
        raise Bad(f"the trigger channel does not swing ({lo:.3f} to {hi:.3f} V)")
    return 0.5 * (lo + hi)


def find_edges(v, mid, falling, min_sep):
    """Sample positions (fractional) where v crosses mid in the given direction."""
    above = v > mid
    idx = np.flatnonzero(above[:-1] & ~above[1:]) if falling else np.flatnonzero(~above[:-1] & above[1:])
    if idx.size == 0:
        return np.empty(0)
    # two samples on the old side before the crossing and two on the new side after it: a
    # one-sample glitch in either direction is no edge
    ok = (idx >= 1) & (idx + 2 < v.size)
    idx = idx[ok]
    if falling:
        stay = above[idx - 1] & ~above[idx + 1] & ~above[idx + 2]
    else:
        stay = ~above[idx - 1] & above[idx + 1] & above[idx + 2]
    idx = idx[stay]
    if idx.size == 0:
        return np.empty(0)
    den = v[idx] - v[idx + 1]
    pos = idx + np.where(den != 0, (v[idx] - mid) / np.where(den != 0, den, 1), 0.5)
    keep = [0]
    for i in range(1, pos.size):
        if pos[i] - pos[keep[-1]] >= min_sep:
            keep.append(i)
    return pos[keep]


def falling_edge(meta):
    return not (int(meta.get("flags", 0)) & 1)


# ---------------------------------------------------------------- shape

def pulses_of(tg, m):
    """Pulses of a mean trace: half-height crossings. Returns a list of dicts."""
    top = float(np.nanmax(m))
    if not top > 0:
        return []
    thr = 0.5 * top
    hi = np.nan_to_num(m, nan=0.0) >= thr
    up = np.flatnonzero(~hi[:-1] & hi[1:]) + 1
    dn = np.flatnonzero(hi[:-1] & ~hi[1:]) + 1
    if hi[0]:
        dn = dn[1:] if dn.size and (up.size == 0 or dn[0] < up[0]) else dn
    out = []
    for u in up:
        d = dn[dn > u]
        if d.size == 0:
            break
        out.append([u, int(d[0])])
    dt = tg[1] - tg[0]
    out = [p for p in out if (p[1] - p[0]) * dt >= 3e-9]
    res = []
    x = np.nan_to_num(m, nan=0.0)
    for i, (u, d) in enumerate(out):
        gap_l = (u - out[i - 1][1]) // 2 if i else None
        gap_r = (out[i + 1][0] - d) // 2 if i + 1 < len(out) else None
        if gap_l is None:
            gap_l = gap_r if gap_r is not None else int(0.3e-6 / dt)
        if gap_r is None:
            gap_r = gap_l
        a, b = max(0, u - gap_l), min(len(x), d + gap_r)
        res.append({"t_rise": float(tg[u]), "t_fall": float(tg[d]), "width": float((d - u) * dt),
                    "area": float(x[a:b].sum() * dt), "peak": float(x[u:d].max())})
    return res


def edge_times(tg, m, lo, hi, rising):
    """10-90 % time of the first rise or the first fall of the first pulse."""
    top = float(np.nanmax(m))
    x = np.nan_to_num(m, nan=0.0)
    i0 = int(np.argmax(x >= 0.5 * top))
    if rising:
        a = np.flatnonzero(x[:i0 + 1] <= lo * top)
        b = np.flatnonzero(x[i0:] >= hi * top)
        if a.size and b.size:
            return float(tg[i0 + b[0]] - tg[a[-1]])
    else:
        j = i0 + int(np.argmax(x[i0:] < 0.5 * top))
        a = np.flatnonzero(x[:j] >= hi * top)
        b = np.flatnonzero(x[j:] <= lo * top)
        if a.size and b.size:
            return float(tg[j + b[0]] - tg[a[-1]])
    return float("nan")


def track_rows(a, sig_a, lam=4.0, lam2=9.0, lam3=6.0):
    """Which of the 20 rows each record shows, from the areas `a` of the records in the order taken.

    Each edge lights the next row, so the areas repeat every 20 records, unless the panel does not
    take an edge (the record is dark and the same row is due again), moves on by two, or shows a
    row without light (dark, and the next row is due). The 20-row template is the lit stretch of
    40 records whose two halves agree best; the cheapest path through the records is then found
    (Viterbi over the row that is due: take; miss at a cost of lam; double step at lam2; dark but
    moved on at lam3; in units of the squared mismatch over s), and the template is refined once
    from the rows found. This is an inference from the light alone: a fault that repeats in every
    cycle becomes part of the template, and a miss and a double step in the same dark stretch
    cancel unseen.
    Returns row (0 to 19 per record, -1 for an edge that lit no row and moved nothing), the records
    missed, doubled and dark-but-moved-on, the template, the number of lit-as-due records that are
    off their row by more than 2 s, and how distinct the pattern is from itself shifted (in s).
    None if there are fewer than 40 records or no lit stretch.
    """
    R = a.size
    if R < 40:
        return None
    top = float(np.percentile(a, 99))
    if top < 6 * sig_a:
        return None
    d = np.array([np.abs(a[i:i + 20] - a[i + 20:i + 40]).sum() if a[i:i + 40].max() >= 0.5 * top else np.inf
                  for i in range(R - 39)])
    if not np.isfinite(d).any():
        return None
    i0 = int(np.argmin(d))
    tpl = 0.5 * (a[i0:i0 + 20] + a[i0 + 20:i0 + 40])
    tpl = np.roll(tpl, i0 % 20)                       # row index = record index mod 20 at the template
    for _ in range(2):
        s = max(0.05 * float(np.max(np.abs(tpl))), 4 * sig_a)
        ct = ((a[:, None] - tpl[None, :]) / s) ** 2                       # the row due is shown
        cdark = (a / s) ** 2                                              # no light in the record
        cd = ((a[:, None] - np.roll(tpl, -1)[None, :]) / s) ** 2 + lam2   # the row after the one due is shown
        V = np.zeros(20)
        act = np.empty((R, 20), dtype=np.int8)
        for k in range(R):                            # V[q]: cheapest way to have row q due at record k
            cand = np.stack([np.roll(V + ct[k], 1), V + cdark[k] + lam, np.roll(V + cd[k], 2),
                             np.roll(V + cdark[k] + lam3, 1)])
            act[k] = np.argmin(cand, axis=0)
            V = cand[act[k], np.arange(20)]
        q = int(np.argmin(V))
        row = np.full(R, -1)
        dbl = np.zeros(R, dtype=bool)
        drop = np.zeros(R, dtype=bool)
        for k in range(R - 1, -1, -1):
            w = act[k, q]
            if w in (0, 3):
                q = (q - 1) % 20
                row[k] = q
                drop[k] = w == 3
            elif w == 2:
                q = (q - 2) % 20
                row[k] = (q + 1) % 20
                dbl[k] = True
        for r in range(20):
            m = (row == r) & ~drop
            if m.sum() >= 3:
                tpl[r] = np.median(a[m])
    ok = (row >= 0) & ~drop
    off = int((np.abs(a[ok] - tpl[row[ok]]) > 2 * s).sum())
    distinct = min(float(np.sqrt(np.mean((tpl - np.roll(tpl, r)) ** 2))) for r in range(1, 20)) / s
    return {"row": row, "missed": np.flatnonzero(row < 0), "doubled": np.flatnonzero(dbl),
            "dropped": np.flatnonzero(drop), "template": tpl, "off": off, "distinct": distinct}


def analyze_shape(c):
    fs, det, trig, meta = c["fs"], c["det"], c["trig"], c["meta"]
    if det.ndim != 2:
        raise Bad("shape condition needs [records, samples]")
    R, N = det.shape
    exp = expected(meta)
    row_s = exp["row_s"] if exp else (N / fs - c["pre"] - LAT_MAX_S) / 1.1
    light_trig = bool(meta.get("light_triggered"))
    res = {"kind": "shape", "records": R, "expected": exp, "problems": [], "void": []}

    n0 = c["pre"] * fs
    if meta.get("gray_level") is None and meta.get("level") is not None and exp and meta.get("level") != exp["level"]:
        res["problems"].append(f"`level` in the meta is {meta.get('level')!r}, not a gray level: level {exp['level']} "
                               f"was read from the label")
    if meta.get("_level_from_index"):
        res["problems"].append(f"`level` in the file's meta is {meta.get('level')!r}, not a gray level: level "
                               f"{meta['gray_level']} was read from pd_index.jsonl")
    no_trig = meta.get("trigger_line_recorded") is False
    if no_trig and not light_trig:
        e = np.full(R, n0)
        res["trigger_line_recorded"] = False
        res["problems"].append("the trigger line was not recorded: the edge is taken at the scope's trigger point, "
                               "so every time 'after the edge' holds an unmeasured fixed delay and cannot show its jitter")
    elif light_trig:
        e = np.full(R, n0)
        if c["pre"] < 0.3e-6:
            res["void"].append(f"only {c['pre'] * 1e9:.0f} ns before the trigger point: the rise of the pulse "
                               f"the scope triggered on is not in the record (0.3 us is needed)")
    else:
        mid = trig_mid(trig)
        fall = falling_edge(meta)
        e = np.full(R, np.nan)
        for k in range(R):
            ed = find_edges(trig[k], mid, fall, 1e-6 * fs)
            if ed.size:
                j = int(np.argmin(np.abs(ed - n0)))
                if abs(ed[j] - n0) <= 0.5e-6 * fs:
                    e[k] = ed[j]
        nbad = int(np.isnan(e).sum())
        if nbad:
            res["void"].append(f"{nbad} of {R} records have no trigger edge at the trigger point")
            e[np.isnan(e)] = n0
    sent, got = meta.get("edges_sent"), meta.get("records_got")
    if sent is not None and (sent != got or got != R):
        res["void"].append(f"edges sent {sent}, records got {got}, records in file {R}")

    # window of the row and the dark samples around it
    w0 = np.maximum(0, np.floor(e - (0.3e-6 * fs if light_trig else 0)).astype(int))
    w1 = np.minimum(N, (e + (LAT_MAX_S + 1.1 * row_s) * fs).astype(int))
    n = np.arange(N)
    area = np.empty(R)
    peak = np.empty(R)
    base = np.empty(R)
    dark_pool = []
    for k in range(R):
        if light_trig:
            # the trigger lands on any pulse of any lit row: no dark time is known, so the dark
            # level is taken from the lowest fifth of the samples
            dark = det[k] <= np.percentile(det[k], 20)
        else:
            dark = (n < w0[k] - 0.2e-6 * fs) | (n > w1[k] + 1e-6 * fs)
            if dark.sum() < 100:
                dark = n < w0[k] - 0.2e-6 * fs
        if dark.sum() < 20:
            raise Bad("fewer than 20 dark samples before the edge: record starts too late")
        base[k] = det[k][dark].mean()
        if k < 200:
            dark_pool.append(det[k][dark] - base[k])
        x = det[k, w0[k]:w1[k]] - base[k]
        area[k] = x.sum() / fs
        sm = np.convolve(x, np.ones(3) / 3, mode="same") if x.size >= 3 else x
        peak[k] = sm.max() if sm.size else 0.0
    # never below one count of the scope: quantized noise can make the robust estimate collapse
    sigma = max(robust_sigma(np.concatenate(dark_pool)) * (2.5 if light_trig else 1.0), c["det_lsb"])
    if light_trig:
        res["problems"].append("scope triggered on the light: a record holds pulses of several rows; "
                               "only width and spacing mean something, not the count, the area or the row profile")
    lit = peak > K_SIGMA * sigma
    res.update(noise_v=sigma, lit_records=int(lit.sum()),
               peak_v=float(np.percentile(peak[lit], 95)) if lit.any() else 0.0)

    # Area. Two numbers, because the scope cannot tell whether the panel took an edge and the first
    # real record (2026-12-21) showed that about 1.5 % of the edges light no row and do not move the
    # panel on:
    #   per edge: the plain mean over all records, dark ones included: the light per trigger edge
    #     sent. With edges not taken the rows are not seen equally often.
    #   per row shown: the row of every record is found (track_rows) and the area is the mean over
    #     the 20 rows of each row's mean. A record that is dark while its row moved on stays in its
    #     row's mean as no light; only an edge that moved nothing is left out. This is the number
    #     the ratios use; it rests on the inference of track_rows.
    # Errors: leaving out each of ten stretches of the set in turn, which keeps what the rows of one
    # scan share (drift, a change of gain).
    def jack(fn):
        th = [fn(np.setdiff1d(np.arange(R), b)) for b in np.array_split(np.arange(R), 10)]
        if R < 20 or any(v is None for v in th):
            return float("nan")
        th = np.array(th)
        return float(np.sqrt(0.9 * ((th - th.mean()) ** 2).sum()))

    sig_a = 1.5 * sigma * np.sqrt(float(np.mean(w1 - w0))) / fs          # noise of one record's area
    res.update(area_per_edge_vs=float(area.mean()), area_per_edge_sem_vs=jack(lambda idx: float(area[idx].mean())),
               area_vs=None, area_sem_vs=None)
    random = bool(meta.get("records_random"))            # records taken at random: no row order to follow
    tr = None if light_trig or random else track_rows(area, sig_a)
    res["rows_followed"] = tr is not None
    if tr is not None:
        row, tpl = tr["row"], tr["template"]

        def row_mean(idx):
            m = [area[idx][row[idx] == q] for q in range(20)]
            return None if min(v.size for v in m) == 0 else float(np.mean([v.mean() for v in m]))

        per = [area[row == q] for q in range(20)]
        res.update(edges_not_taken=int(tr["missed"].size), edges_not_taken_list=[int(k) for k in tr["missed"]],
                   edges_taken_twice=int(tr["doubled"].size), edges_taken_twice_list=[int(k) for k in tr["doubled"]],
                   rows_dark_but_moved_on=int(tr["dropped"].size),
                   rows_dark_but_moved_on_list=[int(k) for k in tr["dropped"]],
                   rows_seen=[int(v.size) for v in per], row_of_record=[int(v) for v in row],
                   row_tracking_snr=float(np.max(np.abs(tpl)) / sig_a), rows_off_template=int(tr["off"]),
                   row_pattern_distinct=float(tr["distinct"]))
        if min(v.size for v in per) < 5:
            res.update(area_vs=None, area_sem_vs=None)
            res["problems"].append(f"a row was seen fewer than 5 times ({min(v.size for v in per)}): no area per row "
                                   f"shown, and no ratio against step B2")
        else:
            res["area_vs"] = float(np.mean([v.mean() for v in per]))
            res["area_sem_vs"] = jack(row_mean)
            res["row_profile"] = [float(v.mean()) for v in per]
            p1 = np.array([v[:v.size // 2].mean() for v in per])
            p2 = np.array([v[v.size // 2:].mean() for v in per])
            res["row_profile_corr"] = float(np.corrcoef(p1, p2)[0, 1]) if p1.std() > 0 and p2.std() > 0 else float("nan")
        if tr["off"] > 0.02 * R:
            res["void"].append(f"{tr['off']} of {R} records do not fit the row that was due (more than 2 %): the "
                               f"row order could not be followed, so the rows cannot be weighted")
        if res["row_tracking_snr"] < 10:
            res["problems"].append(f"the brightest row is only {res['row_tracking_snr']:.1f} x the noise of one record's "
                                   f"area: the count of edges not taken is uncertain")
        if tr["distinct"] < 2:
            res["problems"].append("the 20-row pattern is nearly the same when shifted by some rows (all rows alike, "
                                   "or a pattern that repeats within the 20): a slip by that many rows is not seen")
        if tr["missed"].size or tr["doubled"].size or tr["dropped"].size:
            res["problems"].append(f"of {R} edges, {tr['missed'].size} lit no row and did not move the panel on, "
                                   f"{tr['doubled'].size} moved it on by two rows, {tr['dropped'].size} moved it on "
                                   f"without light (inferred from the repeating 20-row pattern)")
    elif not light_trig:
        if random:
            res["problems"].append("records taken at random: the rows are not followed, no area per row shown")
        elif not lit.any():
            res["void"].append("no light in any record of a shape condition")
        else:
            res["void"].append("the row order could not be followed (fewer than 40 records, or no lit stretch of 40 "
                               "records): no area per row shown")

    # first light after the edge, record by record
    onset = np.full(R, np.nan)
    for k in np.flatnonzero(lit):
        x = det[k, w0[k]:w1[k]] - base[k]
        i = int(np.argmax(x >= 0.5 * peak[k]))
        if i > 0 and x[i] != x[i - 1]:
            onset[k] = w0[k] + i - 1 + (0.5 * peak[k] - x[i - 1]) / (x[i] - x[i - 1])
        else:
            onset[k] = w0[k] + i
    # edge to first light: only from records whose half height is well above the noise
    lat = (onset - e) / fs
    sure = lit & (0.5 * peak > 8 * sigma)
    if sure.any() and not light_trig:
        v = lat[sure]
        res["latency_s"] = {"min": float(v.min()), "median": float(np.median(v)), "max": float(v.max()),
                            "records": int(sure.sum())}
        if exp and exp["first_light_in_row_s"] is not None:
            off = exp["first_light_in_row_s"]
            res["row_start_s"] = {k: float(res["latency_s"][k] - off) for k in ("min", "median", "max")}

    # mean of the bright records, lined up on their first light, on a 1 ns grid
    if lit.any():
        sel = np.flatnonzero(lit & (peak >= 0.5 * np.percentile(peak[lit], 95)) & ~np.isnan(onset))
        tg = np.arange(-0.3e-6, min(N / fs, LAT_MAX_S + 1.1 * row_s + 1e-6), 1e-9)
        acc = np.zeros(tg.size)
        cnt = np.zeros(tg.size)
        for k in sel:
            y = np.interp(tg, (n - onset[k]) / fs, det[k] - base[k], left=np.nan, right=np.nan)
            ok = ~np.isnan(y)
            acc[ok] += y[ok]
            cnt[ok] += 1
        m = np.where(cnt > 0, acc / np.maximum(cnt, 1), np.nan)
        ps = pulses_of(tg, m)
        res.update(aligned_records=int(sel.size), pulses=len(ps), _tg=tg, _mean=m)
        if ps:
            w = np.array([p["width"] for p in ps])
            a = np.array([p["area"] for p in ps])
            if np.median(w) < 4 / fs:
                res["problems"].append("pulses shorter than four samples: width and edge times are not resolved, "
                                       "use the area only")
            res.update(width_s=float(np.median(w)), width_min_s=float(w.min()), width_max_s=float(w.max()),
                       last_over_median_area=float(a[-1] / np.median(a)),
                       min_over_median_area=float(a.min() / np.median(a)),
                       rise_10_90_s=edge_times(tg, m, 0.1, 0.9, True),
                       fall_90_10_s=edge_times(tg, m, 0.1, 0.9, False),
                       row_light_s=float(ps[-1]["t_fall"] - ps[0]["t_rise"]))
            if len(ps) > 1:
                res["spacing_s"] = float(np.median(np.diff([p["t_rise"] for p in ps])))
                # record by record: the last pulse against the one before it (a cut last pulse in
                # one row of many does not show in the mean)
                half = 0.25 * (ps[-1]["t_rise"] - ps[-2]["t_fall"])
                low = 0
                for k in sel:
                    def win(p):
                        a = int(onset[k] + (p["t_rise"] - half) * fs)
                        b = int(onset[k] + (p["t_fall"] + half) * fs) + 1
                        return (det[k, max(a, 0):min(b, N)] - base[k]).sum()
                    prev = win(ps[-2])
                    if prev > 0 and win(ps[-1]) < 0.8 * prev * (ps[-1]["width"] / ps[-2]["width"]):
                        low += 1
                res["last_pulse_low_records"] = low
    if len(lit_types(meta)) > 1 and not light_trig and "pulses" in res \
            and not (res.get("rise_10_90_s") is not None and res["rise_10_90_s"] < TYPE_GAP_S):
        # more than one LED type lit and a detector slower than the dark time between two types:
        # the pulses of a round run into each other, so the pulses found are not the LED pulses
        for k in ("pulses", "width_s", "width_min_s", "width_max_s", "last_over_median_area", "min_over_median_area",
                  "spacing_s", "last_pulse_low_records", "rise_10_90_s", "fall_90_10_s"):
            if k in res:
                res[k] = None
        res["pulse_by_pulse"] = False
    if light_trig:      # only width and spacing mean something: the rest is not a measurement here
        for k in ("area_vs", "area_sem_vs", "area_per_edge_vs", "area_per_edge_sem_vs", "pulses", "row_light_s", "last_over_median_area", "min_over_median_area",
                  "last_pulse_low_records", "row_profile", "row_profile_corr"):
            if k in res:
                res[k] = None
    return res


# ---------------------------------------------------------------- timing

def dark_level(c):
    """Dark level and noise of a dark set (block all-off, trigger running)."""
    x = c["det"].reshape(-1)
    sub = x[:: max(1, x.size // 2000000)]
    return {"base": float(np.median(sub)), "sigma": robust_sigma(sub), "max": float(x.max()),
            "name": c["name"], "fs": c["fs"]}


def runs_above(x, thr, min_run):
    hi = x > thr
    d = np.diff(hi.astype(np.int8))
    s = np.flatnonzero(d == 1) + 1
    t = np.flatnonzero(d == -1) + 1
    if hi[0]:
        s = np.r_[0, s]
    if hi[-1]:
        t = np.r_[t, hi.size]
    keep = (t - s) >= min_run
    return s[keep], t[keep]


def bursts(x, thr, fs):
    s, t = runs_above(x, thr, MIN_RUN)
    if s.size == 0:
        return []
    out = [[int(s[0]), int(t[0])]]
    for a, b in zip(s[1:], t[1:]):
        if (a - out[-1][1]) / fs < MERGE_S:
            out[-1][1] = int(b)
        else:
            out.append([int(a), int(b)])
    return out


def analyze_timing(c, dark):
    fs, det, trig, meta = c["fs"], c["det"], c["trig"], c["meta"]
    if det.ndim != 2:
        raise Bad("timing condition needs [records, samples]")
    R, N = det.shape
    exp = expected(meta)
    res = {"kind": "timing", "records": R, "expected": exp, "problems": [], "void": [],
           "threshold_from": dark["name"] if dark else "this file"}
    raw_levels = [] if meta.get("levels") is None else meta["levels"]
    if not isinstance(raw_levels, list) or any(type(x) is not int or not 1 <= x <= 15 for x in raw_levels) \
            or len(set(raw_levels)) != len(raw_levels):
        raise Bad(f"meta levels must be a list of different gray levels 1 to 15, not {raw_levels!r}")
    if exp is None:
        res["problems"].append("no table in the meta: no model, so the length of a row and light after the "
                               "allowed time are not judged")
    if dark is None:
        sub = det.reshape(-1)[:: max(1, det.size // 2000000)]
        base = float(np.percentile(sub, 5))
        sigma = robust_sigma(sub[sub < np.percentile(sub, 20)]) * 2.5
        res["problems"].append("no dark set given: threshold from the lowest samples of this file")
    else:
        base, sigma = dark["base"], dark["sigma"]
    thr = base + K_SIGMA * sigma
    res.update(dark_v=base, noise_v=sigma, threshold_v=thr)
    if exp and exp["min_unit_s"] is not None and exp["min_unit_s"] < 3 / fs:
        res["problems"].append("the shortest pulse of this condition is under three samples long: "
                               "light can be missed at this sample rate")
    # light is allowed until this long after its edge; later light is counted edge by edge
    allow = LAT_MAX_S + 1.1 * exp["row_s"] if exp else None

    fall = falling_edge(meta)
    if meta.get("_level_from_index"):
        res["problems"].append(f"`level` in the file's meta is {meta.get('level')!r}, not a gray level: level "
                               f"{meta['gray_level']} was read from pd_index.jsonl")
    computed = meta.get("trigger_line_recorded") is False
    if computed:
        # the acquisition did not record the trigger line: it gives the place of the edges in the
        # record, computed from the start of the generator
        try:
            first = float(meta["first_falling_sample" if fall else "first_rising_sample"])
            step = float(meta["period_samples"])
        except (KeyError, TypeError, ValueError):
            raise Bad("the trigger line was not recorded and the meta does not give the place of the edges")
        if not (step > 10 and 0 <= first < N):
            raise Bad(f"edge positions in the meta make no sense: first {first}, period {step} samples")
        res["trigger_line_recorded"] = False
        res["problems"].append("the trigger line was not recorded: the edges are where the acquisition computed "
                               "them from the start of the generator. Every time 'after the edge' holds a fixed "
                               "delay of a few samples that was not measured, and an edge that the generator did "
                               "not make cannot be told from one the panel did not take")
    else:
        mid = trig_mid(trig)
    runs = [runs_above(det[k], thr, MIN_RUN) for k in range(R)]
    short = np.zeros(R, dtype=bool)
    if computed:
        # Records cut short. The acquisition restarts the generator for every record and arms the
        # scope before it stops the generator of the record before, so a record can start on the old
        # train, which then stops: such a record shows light in its first part at most. The edges of
        # these records are not where the meta says, so they are left out, and counted. This rests
        # on two things the files do show: no two such records follow each other, and they are
        # finished sooner on the host clock.
        tail0 = int(0.2 * N)
        has_tail = np.array([bool((t > tail0).any()) for s, t in runs])
        lit_set = not (str(meta.get("step", "")).upper().startswith("A4") or bool(meta.get("dark"))
                       or (exp is not None and exp["level"] == 0))
        if lit_set and int((N - first) / step) >= 9 and has_tail.mean() < 0.25:
            res["void"].append(f"only {int(has_tail.sum())} of {R} records show light after their first fifth: the "
                               f"condition was not seen in most records, and the records are not sorted")
        if int((N - first) / step) >= 9 and 0.25 <= has_tail.mean() < 1.0:
            short = ~has_tail
            pairs = int((short[1:] & short[:-1]).sum())
            item = {"records": int(short.sum()), "two_in_a_row": pairs, "list": [int(k) for k in np.flatnonzero(short)]}
            th = c.get("t_host")
            if th is not None and len(th) == R:
                d = np.diff(np.asarray(th, dtype=np.float64))
                if short[1:].any() and (~short[1:]).any():
                    others = float(np.median(d[~short[1:]]))
                    item.update(host_cycle_s=float(np.median(d[short[1:]])), host_cycle_others_s=others)
                    # record by record: a cut record that took as long as a whole one is not explained
                    item["not_sooner"] = [int(k) + 1 for k in np.flatnonzero(short[1:] & (d >= others))]
            res["records_cut_short"] = item
            sooner = item.get("host_cycle_others_s", 0.0) - item.get("host_cycle_s", 0.0)
            fits = pairs == 0 and sooner > 0.5e-3
            if item.get("not_sooner"):
                res["problems"].append(
                    f"{len(item['not_sooner'])} of the records left out took as long on the host clock as a whole "
                    f"record (records {item['not_sooner'][:12]}{' ...' if len(item['not_sooner']) > 12 else ''}): for "
                    f"these the acquisition is not shown to be the cause; the host clock scatters by about 1 ms, so a "
                    f"few are expected by chance")
                if len(item["not_sooner"]) > max(2, 0.1 * item["records"]):
                    res["void"].append("more than a tenth of the records without light after their first fifth took as "
                                       "long as a whole record: not explained by the acquisition")
            res["problems"].append(
                f"{item['records']} of {R} records show no light after their first fifth and are left out; their light "
                f"is not judged. Two such records follow each other {pairs} times; they were finished "
                + (f"{sooner * 1e3:.2f} ms sooner than the others on the host clock (median). " if "host_cycle_s" in item
                   else "at host times that were not saved. ")
                + ("That fits a scope that started on the train of the record before, which the acquisition then "
                   "stopped (it arms the scope first and stops the generator after)" if fits else
                   "That does NOT fit a scope that started on the train of the record before: the panel may have "
                   "stopped showing rows")
                + "; the trigger line was not recorded, so it is not shown directly")
            if not fits:
                res["void"].append("records without light after their first fifth are not explained by the acquisition")
        # Which edge the light follows. The computed places hold for the scope trigger in the middle
        # of a generator period (measured for the falling condition). If the rows start half a period
        # away from the computed edges and not at them, the places are moved by half a period.
        starts = []
        for k in np.flatnonzero(~short):
            s, t = runs[k]
            if s.size:
                keep = np.r_[True, (s[1:] - t[:-1]) / fs >= MERGE_S]
                starts.append(s[keep][s[keep] >= first])
        starts = np.concatenate(starts) if starts else np.empty(0)
        if starts.size >= 20:
            at0 = float((((starts - first) % step) < LAT_MAX_S * fs).mean())
            at_half = float((((starts - first - 0.5 * step) % step) < LAT_MAX_S * fs).mean())
            res["rows_starting_at_computed_edges"] = at0
            if at_half > 0.8 and at0 < 0.2:
                first += 0.5 * step
                res["edge_places_moved_half_period"] = True
                # with a wave that is HIGH for half of its period the other edge is half a period away:
                # light there can as well follow the wrong edge, and the move would hide that
                duty = meta.get("trigger_duty_high")
                duty = None if not isinstance(duty, (int, float)) or isinstance(duty, bool) else (duty / 100 if duty > 1 else duty)
                if duty is None or abs(duty - 0.5) < 0.1:
                    res["void"].append("the rows start half a period from the computed edges, and the other edge of the "
                                       "trigger wave is there too (or the wave's duty is not in the meta): which edge "
                                       "the light follows cannot be told")
                res["problems"].append(
                    f"{100 * at_half:.0f} % of the rows start within 3 us after a point half a period from the computed "
                    f"edges, {100 * at0:.0f} % at the computed edges: the edge places were moved by half a period "
                    f"(the scope trigger sits at the start of a generator period here, not in its middle). The time "
                    f"from the edge to the light of this set is therefore not an independent measurement")
            elif at0 < 0.5:
                res["problems"].append(f"only {100 * at0:.0f} % of the rows start within 3 us after a computed edge: "
                                       f"the computed edge places do not fit the light")
        ed_all = first + step * np.arange(int((N - 1 - first) / step) + 1)
    rows, per_line, periods, outside, start_light = [], [], [], [], []
    lines = lit_lines = no_edges = 0
    fold_max = fold_sum = None
    fold_n = 0
    pre = int(round(2e-6 * fs))
    # a row whose light stops less than one round before the end of the record may go on after it
    # (a line without violet and blue is dark for part of every round)
    cut_margin = int((exp["round_s"] if exp else MERGE_S) * fs) + 1
    for k in range(R):
        if short[k]:
            continue
        ed = ed_all if computed else find_edges(trig[k], mid, fall, 1e-6 * fs)
        if ed.size < 2:
            no_edges += 1
            continue
        per = float(np.median(np.diff(ed)))
        periods.append(per)
        if fold_max is None:
            fold_max = np.full(int(round(per)) + pre, -np.inf)
            fold_sum = np.zeros(fold_max.size)
        s, t = runs[k]
        groups = []                                    # runs closer than MERGE_S are one row
        for i in range(s.size):
            if groups and (s[i] - t[groups[-1][1]]) / fs < MERGE_S:
                groups[-1][1] = i
            else:
                groups.append([i, i])
        whole = [j for j in range(ed.size) if ed[j] + per <= N]      # lines wholly in the record
        started = {}
        for g0, g1 in groups:
            a, b = int(s[g0]), int(t[g1])
            j = int(np.searchsorted(ed, a + 0.5, side="right")) - 1
            if j < 0:                                  # light before the first edge of the record
                start_light.append({"record": k, "from_us": float((a - ed[0]) / fs * 1e6),
                                    "to_us": float((b - ed[0]) / fs * 1e6)})
                continue
            level = float(np.percentile(det[k, a:b], 90) - base)
            areas = [float((det[k, s[i]:t[i]] - base).sum()) for i in range(g0, g1 + 1)]
            rows.append({"record": k, "edge": j, "lat": (a - ed[j]) / fs, "dur": (b - a) / fs,
                         "end": (b - ed[j]) / fs, "level": level, "runs": g1 - g0 + 1,
                         "last": areas[-1] / float(np.median(areas)) if len(areas) >= 3 else float("nan"),
                         "cut": b >= N - 1 - cut_margin})      # the row can go on after the record
            started[j] = level
        lines += len(whole)
        lit_lines += sum(1 for j in whole if j in started)
        per_line.append((k, [started.get(j, 0.0) for j in whole]))
        if allow is not None:                          # independent of the rows found above
            for j in range(ed.size):
                a0 = int(ed[j] + allow * fs)
                b0 = int(ed[j + 1]) if j + 1 < ed.size else N
                if a0 < b0:
                    hit = np.flatnonzero((s < b0) & (t > a0))
                    if hit.size:
                        outside.append({"record": k, "edge": j,
                                        "at_us": float((max(int(s[hit[0]]), a0) - ed[j]) / fs * 1e6)})
        for j in whole:
            i0 = int(round(ed[j])) - pre
            if i0 >= 0 and i0 + fold_max.size <= N:
                seg = det[k, i0:i0 + fold_max.size]
                np.maximum(fold_max, seg, out=fold_max)
                fold_sum += seg
                fold_n += 1
    if no_edges:
        res["void"].append(f"{no_edges} of {R} records have fewer than two trigger edges and were not analyzed")
    res["records_analyzed"] = int(R - short.sum() - no_edges)
    if lines == 0:
        raise Bad("no whole line in any record (trigger edges not found)")
    res.update(lines=lines, lit_lines=lit_lines, dark_lines=lines - lit_lines, rows=len(rows),
               period_s=float(np.median(periods) / fs), allowed_s=allow,
               light_outside=len(outside) if allow is not None else None, light_outside_list=outside,
               light_before_first_edge=len(start_light), light_before_first_edge_list=start_light)
    is_dark = str(meta.get("step", "")).upper().startswith("A4") or bool(meta.get("dark")) \
        or (exp is not None and exp["level"] == 0)
    if not rows and not is_dark:
        res["void"].append("no light found, and this is not a dark set: the condition was not seen, so nothing "
                           "is shown about late light either")
    if rows:
        lat = np.array([r["lat"] for r in rows])
        dur = np.array([r["dur"] for r in rows])
        end = np.array([r["end"] for r in rows])
        lev = np.array([r["level"] for r in rows])
        cut = np.array([r["cut"] for r in rows])
        nrun = np.array([r["runs"] for r in rows])
        last = np.array([r["last"] for r in rows])
        bright = 0.5 * float(np.percentile(lev, 95))
        isb = (lev >= bright) & ~cut         # whole rows well above the threshold: start and length can be trusted
        if not isb.any():
            res["void"].append("no whole bright row found")
            return res
        st = lambda v: {"min": float(v.min()), "median": float(np.median(v)), "max": float(v.max())}
        # The frames of a condition can differ in gray level (C2: levels 15 and 8 in turn): a row
        # of level L is lit for (L - 1) rounds and one round's light. Each row goes to the level
        # whose MODEL length is nearest. Three checks that do not learn from the rows themselves:
        # the length against the model of that level, the pulse count against the level (one-type
        # frames), and a row whose level differs from both of its neighbors in the record (the
        # frame changes every 40 lines or so, never for one line). A level 15 row cut down to
        # exactly the length of level 8 cannot otherwise be told from a level 8 row.
        levels = raw_levels or ([exp["level"]] if exp else [])
        one_type = len(lit_types(meta)) == 1
        res["pulse_by_pulse"] = one_type
        modeled = bool(exp and levels and exp["round_last_s"] is not None)
        stretch = 0.0
        if modeled:
            # every level with every kind of line (all the frame's types, or one LED row of the two)
            kinds = line_kinds(exp, lit_types(meta))
            cq = np.repeat(np.arange(len(levels)), len(kinds))
            ck = np.tile(np.arange(len(kinds)), len(levels))
            cwant = np.array([(levels[q] - 1) * exp["round_s"] + kinds[i]["end_s"] - kinds[i]["first_s"]
                              for q, i in zip(cq, ck)])
            tol = max(3 / fs, 0.5 * exp["last_unit_s"])
            # A row measured from threshold to threshold is longer than its light by the detector's
            # tail. That one number is taken from the rows (the median over the bright rows of measured
            # minus model) and must lie between 0 and DET_TAIL_MAX_S; each row is then held against
            # the model plus that number. Two passes: the kinds differ by less than the tail.
            # The kinds can differ in length by less than the tolerance (TB table: 0.12 us), so from
            # the second pass on the start of the row counts as well (a line without violet and blue
            # starts later); a row that starts late as a whole is told by its length alone (the
            # start term is capped).
            coff = np.array([kinds[i]["first_s"] - kinds[0]["first_s"] for i in ck])
            lat0, cost = None, np.abs(dur[:, None] - cwant[None, :])
            for _ in range(3):
                cand = np.argmin(cost, axis=1)
                stretch = float(np.median((dur - cwant[cand])[isb]))
                lat0 = float(np.median((lat - coff[cand])[isb]))
                cost = np.abs(dur[:, None] - stretch - cwant[None, :]) \
                    + np.minimum(np.abs(lat[:, None] - lat0 - coff[None, :]), 2 * tol)
            which, kind, want_row = cq[cand], ck[cand], cwant[cand]
            want = np.array([(L - 1) * exp["round_s"] + kinds[0]["end_s"] - kinds[0]["first_s"] for L in levels])
            misfit = isb & (np.abs(dur - stretch - want_row) > 0.5 * exp["round_s"])       # fits no declared level
            res["row_stretch_s"] = stretch
            if not 0.0 <= stretch <= DET_TAIL_MAX_S:
                res["problems"].append(f"the bright rows are {stretch * 1e6:+.3f} us against the model (median), outside "
                                       f"the 0 to {DET_TAIL_MAX_S * 1e6:.1f} us that the detector's tail explains")
        else:
            kinds = [{"types": lit_types(meta)}]
            levels, which = [None], np.zeros(len(rows), dtype=int)
            kind = np.zeros(len(rows), dtype=int)
            want = np.array([float(np.median(dur[isb]))])
            want_row = np.full(len(rows), want[0])
            tol = 0.1 * float(want[0])
            misfit = np.zeros(len(rows), dtype=bool)
        med_dur = want + stretch
        med_end = float(np.median(lat[isb])) + want + stretch     # until rows of the level are found: from the model
        found = []
        for q, L in enumerate(levels):
            m_any = isb & (which == q) & ~misfit
            m = m_any & (kind == 0)
            if m.any():
                med_dur[q], med_end[q] = np.median(dur[m]), np.median(end[m])
            item = {"level": L, "bright_rows": int(m_any.sum()), "rows_with_all_types": int(m.sum()),
                    "light_s": float(med_dur[q]) if m.any() else None,
                    "model_light_s": float(want[q]) if modeled else None,
                    "pulses": float(np.median(nrun[m])) if (m.any() and one_type) else None}
            found.append(item)
            if modeled and not m_any.any():
                res["problems"].append(f"level {L} is declared but no bright row of its length was found")
            elif modeled and not m.any():
                res["problems"].append(f"level {L}: no bright row has the length of a line with all the frame's types "
                                       f"(model {want[q] * 1e6:.3f} us): every row is shorter than the model, or the "
                                       f"frame lights only one LED row of each scan line")
            elif modeled and m.any() and abs(med_dur[q] - stretch - want[q]) > tol:
                res["problems"].append(f"rows of level {L} are lit {med_dur[q] * 1e6:.3f} us, the model with the "
                                       f"detector's tail says {(want[q] + stretch) * 1e6:.3f} us: more than "
                                       f"{tol * 1e6:.3f} us apart")
            if modeled and len(levels) > 1 and 0 < m_any.sum() < 0.05 * isb.sum():
                res["problems"].append(f"level {L} has only {int(m_any.sum())} of {int(isb.sum())} bright rows: the frames "
                                       f"did not alternate as declared, or these are cut rows of another level")
        # the kinds of line, each with its start after the edge and its length
        res["line_kinds"] = []
        for i, kd in enumerate(kinds):
            m = isb & (kind == i) & ~misfit
            res["line_kinds"].append({
                "types": [TYPES[k] for k in kd["types"]], "bright_rows": int(m.sum()),
                "latency_s": st(lat[m]) if m.any() else None,
                "light_s": [float(np.median(dur[m & (which == q)])) if (m & (which == q)).any() else None
                            for q in range(len(levels))],
                "model_light_s": [float((L - 1) * exp["round_s"] + kd["end_s"] - kd["first_s"]) for L in levels] if modeled else None,
                "model_start_after_first_s": float(kd["first_s"] - kinds[0]["first_s"]) if modeled else None})
        md = float(np.max(med_dur))
        main_kind = isb & (kind == 0) if (isb & (kind == 0)).any() else isb
        res.update(latency_s=st(lat[main_kind]), latency_rows=int(main_kind.sum()),
                   row_light_s=st(dur[isb]), last_light_after_edge_s=st(end),
                   plateau_v=float(np.median(lev[isb])), bright_rows=int(isb.sum()), cut_rows=int(cut.sum()),
                   runs=st(nrun[isb]) if one_type else None, levels_found=found, length_tolerance_s=float(tol))
        res["smallest_late_pulse_seen"] = float((thr - base) / max(res["plateau_v"], 1e-12))
        if res["smallest_late_pulse_seen"] > 0.5:
            res["problems"].append("the threshold is more than half of a bright row's level: late light could be missed")
        # a row whose level differs from both neighbors in its record
        at = {(r["record"], r["edge"]): i for i, r in enumerate(rows)}
        lone = np.zeros(len(rows), dtype=bool)
        checked = 0
        if len(levels) > 1:
            for i, r in enumerate(rows):
                a, b = at.get((r["record"], r["edge"] - 1)), at.get((r["record"], r["edge"] + 1))
                if isb[i] and a is not None and b is not None and isb[a] and isb[b]:
                    checked += 1
                    lone[i] = which[a] == which[b] != which[i]
            # the others (first and last line of a record, rows next to a dim row) have no such check
            res["rows_checked_by_neighbors"] = checked
        # odd: a bright whole row whose length fits no level, or differs from the other rows of its
        # level, or stands alone in its level, or starts wrong; any row whose light ends late (for
        # a row cut by the record end the end is a lower bound). A dim row is seen only in part,
        # so its start and length say nothing, but its end cannot be later than the true one.
        # A line with one LED row only belongs at the edge of a lit stretch, with a dark line on one
        # side (which side changes from one stretch to the next: the frame's 20 lines show the pattern
        # twice, the second time in the other order). With a bright line on both sides it is a full
        # row that lost pulses; its length alone would pass it.
        inside = np.zeros(len(rows), dtype=bool)
        if modeled and len(kinds) > 1:
            for i, r in enumerate(rows):
                if not isb[i] or kind[i] == 0:
                    continue
                a, b = at.get((r["record"], r["edge"] - 1)), at.get((r["record"], r["edge"] + 1))
                inside[i] = a is not None and b is not None and bool(isb[a]) and bool(isb[b])
        late = end > float(np.max(med_end)) + max(1e-6, 0.1 * md)
        off = isb & (np.abs(dur - stretch - want_row) > tol)    # each row against the model (and the tail)
        odd = np.flatnonzero(misfit | off | lone | late | inside
                             | (isb & ((lat > np.median(lat[isb]) + LAT_MAX_S) | (lat < 0))))
        why = lambda i: ", ".join(w for w, f in (("fits no level", misfit[i]), ("length", off[i] and not misfit[i]),
                                                 ("alone in its level", lone[i]), ("ends late", late[i]),
                                                 ("one LED row only, inside a lit stretch", inside[i])) if f) or "start"
        res["odd_rows"] = [{"record": rows[i]["record"], "edge": rows[i]["edge"],
                            "latency_us": float(lat[i] * 1e6), "light_us": float(dur[i] * 1e6),
                            "end_us": float(end[i] * 1e6), "cut_by_record_end": bool(cut[i]), "why": why(i)}
                           for i in odd]
        res["odd_row_count"] = int(odd.size)
        # pulse by pulse, only for a frame of one LED type (with several types lit the pulses follow
        # each other within 20 ns and the runs break up by chance): the count of separate pulses
        # against the row's level, and the last pulse against the row's median pulse
        if one_type:
            need = np.array([L if L is not None else np.median(nrun[isb]) for L in levels])[which]
            few = np.flatnonzero(isb & (nrun != need))
            low = np.flatnonzero(isb & (nrun >= 3) & (last < 0.7))
            res.update(rows_with_wrong_pulse_count=int(few.size), rows_with_low_last_pulse=int(low.size),
                       wrong_pulse_count_list=[{"record": rows[i]["record"], "edge": rows[i]["edge"],
                                                "pulses": int(nrun[i]), "level": levels[which[i]]} for i in few],
                       low_last_pulse_list=[{"record": rows[i]["record"], "edge": rows[i]["edge"],
                                             "last_over_median": float(last[i])} for i in low])
        else:
            res.update(rows_with_wrong_pulse_count=None, rows_with_low_last_pulse=None,
                       wrong_pulse_count_list=[], low_last_pulse_list=[])
        # Rows far from the detector can be below the threshold, so a dark line is not yet a skipped
        # one. A hole is a dark line between two bright ones: the rows follow each other, so the
        # neighbors of a bright row are not dark.
        holes = []
        for k, pl in per_line:
            for i in range(1, len(pl) - 1):
                if pl[i] == 0.0 and pl[i - 1] >= bright and pl[i + 1] >= bright:
                    holes.append({"record": int(k), "line": int(i)})
        res.update(holes=len(holes), hole_list=holes)
        if len(levels) > 1:
            # frames of two levels in turn: where the level changes between two lit lines of a record,
            # with one dark line between them or with none (a change inside the dark lines of the
            # pattern is not seen)
            def lv(k, j):
                i = at.get((k, j))
                return None if i is None or not isb[i] or misfit[i] else int(which[i])
            direct = same_hole = change_hole = 0
            for (k, j), i in at.items():
                a, b = lv(k, j), lv(k, j + 1)
                if a is not None and b is not None and a != b:
                    direct += 1
            for h in holes:
                a, b = lv(h["record"], h["line"] - 1), lv(h["record"], h["line"] + 1)
                h["levels"] = [None if a is None else levels[a], None if b is None else levels[b]]
                if a is not None and b is not None:
                    change_hole += a != b
                    same_hole += a == b
            # every change of level between two successive bright rows of a record, by the number of
            # dark lines between them (the pattern's own dark lines are among them)
            by_gap = {}
            seq = {}
            for (k, j), i in at.items():
                if isb[i] and not misfit[i]:
                    seq.setdefault(k, []).append((j, int(which[i])))
            for k, v in seq.items():
                v.sort()
                for (j0, l0), (j1, l1) in zip(v[:-1], v[1:]):
                    if l0 != l1:
                        by_gap[j1 - j0 - 1] = by_gap.get(j1 - j0 - 1, 0) + 1
            res["level_changes"] = {"between_adjacent_lit_lines": int(direct), "across_one_dark_line": int(change_hole),
                                    "one_dark_line_same_level": int(same_hole),
                                    "by_dark_lines_between": {str(g): int(n) for g, n in sorted(by_gap.items())}}
        # Lit and dark lines in a row, between lines of the other kind (a stretch at the start or the
        # end of a record is not counted: its length is not known). The frame repeats every 20 lines,
        # so an edge that lit no row, or a row shown twice, makes a stretch of a length of its own.
        lit_runs, dark_runs, rare = {}, {}, []
        seqs = []
        for k, pl in per_line:
            i = 0
            while i < len(pl):
                j = i
                while j < len(pl) and (pl[j] > 0) == (pl[i] > 0):
                    j += 1
                if i > 0 and j < len(pl):
                    seqs.append((int(k), i, j - i, pl[i] > 0))
                i = j
        for k, i, n_, is_lit in seqs:
            d = lit_runs if is_lit else dark_runs
            d[n_] = d.get(n_, 0) + 1
        for k, i, n_, is_lit in seqs:
            d = lit_runs if is_lit else dark_runs
            tot = sum(d.values())
            if d[n_] < 0.05 * tot or (d[n_] == 1 and tot >= 5):
                rare.append({"record": k, "line": i, "length": n_, "lit": bool(is_lit)})
        res.update(lit_line_runs={str(a): b for a, b in sorted(lit_runs.items())},
                   dark_line_runs={str(a): b for a, b in sorted(dark_runs.items())},
                   rare_line_runs=len(rare), rare_line_run_list=rare)
    if fold_n:
        res.update(_fold_t=(np.arange(fold_max.size) - pre) / fs,
                   _fold_max=fold_max - base, _fold_mean=fold_sum / fold_n - base, fold_lines=fold_n)
    return res


# ---------------------------------------------------------------- stream (trigger held)

def stream_by_light(c, res):
    """The held trigger without a record of the trigger line: the rows themselves show where the
    light stops and starts again; the acquisition's `events` say when it changed the line."""
    fs, det, meta = c["fs"], c["det"].reshape(-1), c["meta"]
    sub = det[:: max(1, det.size // 2000000)]
    base = float(np.median(sub))
    sigma = robust_sigma(sub[sub < np.percentile(sub, 60)]) * 1.6
    thr = base + K_SIGMA * sigma
    s, t = runs_above(det, thr, MIN_RUN)
    if s.size < 20:
        raise Bad("fewer than 20 runs of light in the stream")
    keep = np.r_[True, (s[1:] - t[:-1]) / fs >= MERGE_S]          # runs closer than MERGE_S are one row
    rs, rt = s[keep], t[np.r_[keep[1:], True]]
    per = float(np.median(np.diff(rs)))
    gaps = np.flatnonzero(np.diff(rs) > 20 * per)
    ev = [e for e in meta.get("events", []) if isinstance(e, dict) and "sample" in e]
    res.update(by_light=True, period_s=per / fs, dark_v=base, noise_v=sigma, threshold_v=thr, rows=int(rs.size),
               events=[{"sample": int(e["sample"]), "t_s": e["sample"] / fs, "w1": e.get("w1")} for e in ev],
               gaps=[{"last_light_ends_s": float(rt[g] / fs), "first_light_starts_s": float(rs[g + 1] / fs),
                      "length_s": float((rs[g + 1] - rt[g]) / fs)} for g in gaps])
    res["problems"].append("the trigger line was not recorded: the hold is read from the light and from the times "
                           "the acquisition logged; which edge the last and the first row followed is not shown")
    if len(ev) >= 2:
        a, b = int(ev[0]["sample"]), int(ev[-1]["sample"])
        guard = int(4 * per)                       # the events are timed by the host
        es = [int(e["sample"]) for e in ev]
        if es != sorted(es) or a < 0 or b >= det.size or b - a <= 2 * guard:
            res["void"].append("the events in the meta are not in order, not inside the record, or leave no hold "
                               "between them: the hold cannot be placed")
        inside = (rs < b - guard) & (rt > a + guard)        # any row that overlaps the held stretch
        res.update(rows_between_events=int(inside.sum()),
                   rows_between_events_at_s=[float(v / fs) for v in rs[inside][:20]],
                   last_light_after_first_event_s=float((rt[rs <= a + guard][-1] - a) / fs) if (rs <= a + guard).any() else None,
                   first_light_after_last_event_s=float((rs[rs >= b - guard][0] - b) / fs) if (rs >= b - guard).any() else None)
        # the largest sample in the held stretch, above the dark level
        res["highest_sample_in_hold_v"] = float(det[a + guard:b - guard].max() - base) if b - guard > a + guard else None
        # Steady light in the hold would set the "dark" level of the whole stream (the hold is most of
        # it). So the level of the hold is held against the dark between the rows of the running
        # stretches: from 10 us after a row's light to 2 us before the next row.
        out = np.flatnonzero((rt[:-1] < a - guard) | (rs[:-1] > b + guard))
        out = out[(rs[out + 1] - rt[out]) / fs < 2 * per / fs][:4000]
        pool = [det[int(rt[i] + 10e-6 * fs):int(rs[i + 1] - 2e-6 * fs)] for i in out]
        pool = np.concatenate(pool) if pool else np.empty(0)
        if pool.size >= 200 and b - guard > a + guard:
            diff = float(np.median(det[a + guard:b - guard]) - np.median(pool))
            res["hold_level_minus_dark_between_rows_v"] = diff
            if abs(diff) > 3 * sigma:
                res["void"].append(f"the level in the hold is {diff * 1e3:+.2f} mV against the dark between the rows of "
                                   f"the running line: steady light in the hold, or a drift of the detector")
        else:
            res["problems"].append("too few dark samples between rows outside the hold: the level in the hold is not "
                                   "compared with the dark of the running line (steady light in the hold would not be seen)")
    else:
        res["problems"].append("no events in the meta: the gaps in the light are listed, not compared with the line")
    return res


def analyze_stream(c, dark):
    fs, det, trig, meta = c["fs"], c["det"].reshape(-1), c["trig"].reshape(-1), c["meta"]
    res = {"kind": "stream", "samples": int(det.size), "problems": [], "void": []}
    lo, hi = np.percentile(trig[:: max(1, trig.size // 1000000)], [0.5, 99.5])
    if meta.get("trigger_line_recorded") is False:
        return stream_by_light(c, res)
    if hi - lo < 1.0:
        if meta.get("trigger_line_recorded") is not None:
            raise Bad(f"the meta says the trigger line was recorded, but the channel does not swing "
                      f"({lo:.3f} to {hi:.3f} V)")
        # the stream of 2026-12-21 has no such key in its meta, and an open input as its trigger channel
        res["problems"].append(f"the trigger channel does not swing ({lo:.3f} to {hi:.3f} V) and the meta does not "
                               f"say whether the line was recorded: taken as not recorded")
        return stream_by_light(c, res)
    mid = trig_mid(trig)
    ed = find_edges(trig, mid, falling_edge(meta), 1e-6 * fs)
    if ed.size < 20:
        raise Bad("fewer than 20 trigger edges in the stream")
    per = float(np.median(np.diff(ed)))
    gaps = np.flatnonzero(np.diff(ed) > 20 * per)
    # dark level and noise from the end of running lines: 20 to 2 us before the next edge
    run = np.flatnonzero(np.diff(ed) < 1.5 * per)[:4000]
    pool = [det[int(ed[j + 1] - 20e-6 * fs):int(ed[j + 1] - 2e-6 * fs)] for j in run]
    pool = np.concatenate(pool) if pool else np.empty(0)
    if pool.size < 200:
        raise Bad("too few dark samples before the edges of the stream")
    base, sigma = float(np.median(pool)), robust_sigma(pool)
    thr = base + K_SIGMA * sigma
    res.update(period_s=per / fs, dark_v=base, noise_v=sigma, threshold_v=thr, holds=[])
    if gaps.size == 0:
        res["problems"].append("no hold found: the trigger never stops for 20 periods")
    for g in gaps:
        a, b = int(ed[g]), int(ed[g + 1])
        high = float((trig[a:b] > mid).mean()) * (b - a) / fs
        guard = int(100e-6 * fs)                      # the last row after the last edge
        s, t = runs_above(det[a + guard:b], thr, MIN_RUN)
        s2, t2 = runs_above(det[a:a + guard], thr, MIN_RUN)
        s3, _ = runs_above(det[b:b + guard], thr, MIN_RUN)
        res["holds"].append({
            "start_s": a / fs, "length_s": (b - a) / fs, "high_s": high, "low_s": (b - a) / fs - high,
            "lit_runs_in_hold": int(s.size),
            "first_lit_run_s": float((a + guard + s[0]) / fs) if s.size else None,
            "last_light_after_last_edge_s": float(t2[-1] / fs) if t2.size else None,
            "first_light_after_restart_s": float(s3[0] / fs) if s3.size else None})
    return res


# ---------------------------------------------------------------- output

def us(x):
    return "n/a" if x is None or (isinstance(x, float) and np.isnan(x)) else f"{x * 1e6:.3f}"


def report(name, meta, r):
    head = f"{name}  [{r['kind']}] step {meta.get('step', '?')} {meta.get('label', '')}"
    print(head)
    exp = r.get("expected")
    if r["kind"] == "shape":
        print(f"  records {r['records']} (lit {r['lit_records']}, lined up {r.get('aligned_records', 0)}), "
              f"noise {r['noise_v'] * 1e3:.3f} mV, peak {r['peak_v'] * 1e3:.2f} mV")
        if meta.get("light_triggered"):
            print(f"  width {us(r.get('width_s'))} us ({us(r.get('width_min_s'))} to {us(r.get('width_max_s'))}), "
                  f"spacing {us(r.get('spacing_s'))} us; rise 10-90 % {us(r.get('rise_10_90_s'))} us, "
                  f"fall {us(r.get('fall_90_10_s'))} us")
        else:
            nv = lambda key: "n/a" if r.get(key) is None else f"{r[key] * 1e9:.4f}"
            print(f"  area per row shown {nv('area_vs')} +- {nv('area_sem_vs')} nV s (rows weighted equally); "
                  f"per edge sent {nv('area_per_edge_vs')} +- {nv('area_per_edge_sem_vs')} nV s")
            if r.get("pulse_by_pulse") is False:
                print(f"  pulses not measured one by one: more than one LED type is lit (the pulses run into each "
                      f"other); first to last light {us(r.get('row_light_s'))} us"
                      + (f" (model row {us(exp['row_s'])} us)" if exp else ""))
            elif "pulses" in r:
                want = f" (model: {exp['pulses']} pulses, round {us(exp['round_s'])} us, row {us(exp['row_s'])} us)" if exp else ""
                print(f"  pulses {r['pulses']}, width {us(r.get('width_s'))} us "
                      f"({us(r.get('width_min_s'))} to {us(r.get('width_max_s'))}), spacing {us(r.get('spacing_s'))} us, "
                      f"first to last light {us(r.get('row_light_s'))} us{want}")
                print(f"  last pulse / median area {r.get('last_over_median_area', float('nan')):.3f}, "
                      f"smallest / median {r.get('min_over_median_area', float('nan')):.3f}; "
                      f"rise 10-90 % {us(r.get('rise_10_90_s'))} us, fall {us(r.get('fall_90_10_s'))} us")
                if "last_pulse_low_records" in r:
                    print(f"  records with the last pulse below 0.8 of the one before it: {r['last_pulse_low_records']} "
                          f"of {r['aligned_records']} lined up")
            if "latency_s" in r:
                v = r["latency_s"]
                print(f"  edge to first light {us(v['min'])} / {us(v['median'])} / {us(v['max'])} us (min / median / max, {v['records']} records)")
                if "row_start_s" in r:
                    w = r["row_start_s"]
                    print(f"  edge to row start (first light minus the model's place of this frame's first pulse) "
                          f"{us(w['min'])} / {us(w['median'])} / {us(w['max'])} us")
            if "edges_not_taken" in r:
                seen = r["rows_seen"]
                print(f"  rows followed through the set: {r['edges_not_taken']} edges lit no row and moved nothing "
                      f"(records {r['edges_not_taken_list'][:12]}{' ...' if r['edges_not_taken'] > 12 else ''}), "
                      f"{r['edges_taken_twice']} moved on by two, {r['rows_dark_but_moved_on']} dark but moved on; "
                      f"each row seen {min(seen)} to {max(seen)} times; {r['rows_off_template']} records off their row")
            if r.get("row_profile_corr") is not None:
                print(f"  20-row profile: first half against second half r = {r['row_profile_corr']:.3f}")
    elif r["kind"] == "timing":
        print(f"  records {r['records']} ({r['records_analyzed']} analyzed), period {us(r['period_s'])} us, lines {r['lines']}: lit {r['lit_lines']}, "
              f"dark {r['dark_lines']}; rows found {r['rows']}")
        print(f"  dark {r['dark_v'] * 1e3:.3f} mV, noise {r['noise_v'] * 1e3:.3f} mV, threshold {r['threshold_v'] * 1e3:.3f} mV "
              f"(from {r['threshold_from']})")
        if "latency_s" in r:
            for key, label in (("latency_s", f"edge to first light, {r['latency_rows']} bright whole rows with all the frame's types"),
                               ("row_light_s", f"first to last light, all {r['bright_rows']} bright whole rows"),
                               ("last_light_after_edge_s", "edge to LAST light, all rows")):
                v = r[key]
                print(f"  {label}: {us(v['min'])} / {us(v['median'])} / {us(v['max'])} us (min / median / max)")
            for q in r["levels_found"]:
                print(f"  rows of level {q['level']}: {q['bright_rows']} bright, {q['rows_with_all_types']} of them with all "
                      f"the frame's types: lit {us(q['light_s'])} us, model {us(q['model_light_s'])} us")
            if r.get("row_stretch_s") is not None:
                print(f"  measured minus model, median over the bright rows: {us(r['row_stretch_s'])} us (the detector's tail; "
                      f"a row is odd beyond +- {us(r['length_tolerance_s'])} us from the model plus this)")
            for q in r.get("line_kinds", []):
                if q["bright_rows"] and len(r["line_kinds"]) > 1:
                    v = q["latency_s"]
                    print(f"  lines with {' + '.join(q['types'])}: {q['bright_rows']} rows, first light {us(v['min'])} / "
                          f"{us(v['median'])} / {us(v['max'])} us after the edge (model: {us(q['model_start_after_first_s'])} us "
                          f"after a full line's), lit {', '.join(us(x) for x in q['light_s'])} us (model {', '.join(us(x) for x in q['model_light_s'])} us)")
            if "rows_checked_by_neighbors" in r:
                print(f"  rows with two bright neighbors in their record (checked for a level of their own): "
                      f"{r['rows_checked_by_neighbors']} of {r['bright_rows']}")
            if r["pulse_by_pulse"]:
                v = r["runs"]
                print(f"  separate pulses per bright row {v['min']:.0f} / {v['median']:.0f} / {v['max']:.0f}; "
                      f"rows whose count is not their level {r['rows_with_wrong_pulse_count']}; "
                      f"rows with the last pulse below 0.7 of the row's median {r['rows_with_low_last_pulse']}")
            else:
                print("  pulses not counted row by row: more than one LED type is lit (the pulses run into each other)")
            print(f"  smallest late pulse that would be seen: {100 * r['smallest_late_pulse_seen']:.1f} % of a bright row's level; "
                  f"odd rows {r['odd_row_count']}; dark lines between two bright ones (skipped) {r['holes']}; "
                  f"rows cut by the record end {r['cut_rows']}")
            if "lit_line_runs" in r:
                print(f"  lit lines in a row (between dark ones): {r['lit_line_runs']}; dark lines in a row (between lit "
                      f"ones): {r['dark_line_runs']} (length: count); stretches of a rare length: {r['rare_line_runs']}")
                for h in r["rare_line_run_list"][:20]:
                    print(f"    rare stretch: record {h['record']} from line {h['line']}: {h['length']} "
                          f"{'lit' if h['lit'] else 'dark'} lines")
            for o in r["odd_rows"][:20]:
                print(f"    odd: record {o['record']} edge {o['edge']}: first light {o['latency_us']:.3f} us, "
                      f"lit {o['light_us']:.3f} us, last light {o['end_us']:.3f} us ({o['why']})"
                      f"{' or later (cut by the record end)' if o['cut_by_record_end'] else ''}")
            for h in r["hole_list"][:20]:
                print(f"    skipped: record {h['record']} line {h['line']}"
                      + (f" (levels {h['levels'][0]} before, {h['levels'][1]} after)" if "levels" in h else ""))
            if "level_changes" in r:
                q = r["level_changes"]
                print(f"  level changes between two lit lines of a record: {q['between_adjacent_lit_lines']} with no dark "
                      f"line between them, {q['across_one_dark_line']} across one dark line; single dark lines with the "
                      f"same level on both sides: {q['one_dark_line_same_level']}")
                print(f"  level changes between successive bright rows of a record, by the dark lines between them "
                      f"(lines: count): {q['by_dark_lines_between']}")
            for h in r["wrong_pulse_count_list"][:20]:
                print(f"    pulse count: record {h['record']} edge {h['edge']}: {h['pulses']} pulses in a level {h['level']} row")
            for h in r["low_last_pulse_list"][:20]:
                print(f"    low last pulse: record {h['record']} edge {h['edge']}: {h['last_over_median']:.2f}")
        if r.get("allowed_s") is not None:
            print(f"  light later than {us(r['allowed_s'])} us after its edge (3 us + 1.1 x the model row), edge by edge: "
                  f"{r['light_outside']} lines; light before the first edge of a record: {r['light_before_first_edge']} records")
            for o in r["light_outside_list"][:20]:
                print(f"    late light: record {o['record']} edge {o['edge']}: at {o['at_us']:.3f} us")
            for o in r["light_before_first_edge_list"][:5]:
                print(f"    before the first edge: record {o['record']}: {o['from_us']:.3f} to {o['to_us']:.3f} us")
    elif r.get("by_light"):
        print(f"  rows {r['rows']}, period {us(r['period_s'])} us, threshold {r['threshold_v'] * 1e3:.3f} mV; "
              f"line changed at {', '.join('%.4f s (%s)' % (e['t_s'], e['w1']) for e in r['events'])}")
        for g in r["gaps"]:
            print(f"    no light from {g['last_light_ends_s']:.6f} s to {g['first_light_starts_s']:.6f} s ({g['length_s']:.4f} s)")
        if "rows_between_events" in r:
            hv = r["highest_sample_in_hold_v"]
            if r.get("hold_level_minus_dark_between_rows_v") is not None:
                print(f"  level in the hold against the dark between the rows of the running line: "
                      f"{r['hold_level_minus_dark_between_rows_v'] * 1e3:+.3f} mV")
            print(f"  rows of light while the line was held: {r['rows_between_events']}"
                  f"{' at ' + str(r['rows_between_events_at_s']) + ' s' if r['rows_between_events'] else ''}; "
                  f"highest sample in the hold {'n/a' if hv is None else '%.2f mV' % (hv * 1e3)} above dark; "
                  f"last light {us(r['last_light_after_first_event_s'])} us after the line was set LOW, "
                  f"first light {us(r['first_light_after_last_event_s'])} us after it was set running")
    else:
        print(f"  period {us(r['period_s'])} us, threshold {r['threshold_v'] * 1e3:.3f} mV, holds {len(r['holds'])}")
        for h in r["holds"]:
            print(f"    hold at {h['start_s']:.3f} s for {h['length_s']:.3f} s (line LOW {h['low_s']:.3f} s, HIGH {h['high_s']:.3f} s): lit runs {h['lit_runs_in_hold']}"
                  f"{'' if h['first_lit_run_s'] is None else ' (first at %.6f s)' % h['first_lit_run_s']}; "
                  f"last light {us(h['last_light_after_last_edge_s'])} us after the last edge; "
                  f"first light {us(h['first_light_after_restart_s'])} us after the first edge")
    for p in r["problems"]:
        print(f"  NOTE: {p}")
    for p in r.get("void", []):
        print(f"  VOID: {p}")


def ratios(results):
    """Area per row shown of every valid shape condition against step B2 (level 15, range 0, standard table)
    of its frame; the same for the area per edge sent; and how far the 20-row profile is from the reference's."""
    ref, notes, rows = {}, [], []
    usable = lambda r: not r.get("void") and r.get("rows_followed") and r.get("area_vs") is not None
    for name, meta, r in results:
        exp = r.get("expected")
        if r["kind"] != "shape" or not exp or meta.get("light_triggered") or not usable(r):
            continue
        if str(meta.get("step", "")).upper().startswith("B2") and exp["range"] == 0 and exp["level"] == 15 \
                and exp["table"] == list(model.TABLES["standard"]):
            key = tuple(lit_types(meta))
            if key in ref:
                notes.append(f"two B2 references for {[TYPES[k] for k in key]}: {ref[key][0]} used, {name} not")
            elif not r["area_vs"] > 0:
                notes.append(f"{name}: reference area is not positive, not used")
            else:
                ref[key] = (name, meta, r)
    for name, meta, r in results:
        if r["kind"] != "shape" or not r.get("expected") or meta.get("light_triggered"):
            continue
        key = tuple(lit_types(meta))
        if not usable(r):
            notes.append(f"{name}: {'void' if r.get('void') else 'rows not followed'}, no ratio")
            continue
        if key not in ref:
            notes.append(f"{name}: no B2 reference for {[TYPES[k] for k in key]}")
            continue
        rn, rm, rr = ref[key]
        if rn == name:
            continue
        want = sum(r["expected"]["lit_ns"][k] for k in key) / max(sum(rr["expected"]["lit_ns"][k] for k in key), 1e-9)
        got = r["area_vs"] / rr["area_vs"]
        err = abs(got) * np.hypot(r["area_sem_vs"] / max(abs(r["area_vs"]), 1e-30), rr["area_sem_vs"] / rr["area_vs"])
        edge = r["area_per_edge_vs"] / rr["area_per_edge_vs"] if rr["area_per_edge_vs"] > 0 else float("nan")
        # the share of each row in the light, against the reference's: a row that is dark or dim in every
        # cycle of this condition is part of its own template and shows only here
        a, b = np.array(r["row_profile"]), np.array(rr["row_profile"])
        best = min(float(np.max(np.abs(np.roll(a, q) / a.sum() - b / b.sum()))) for q in range(20)) \
            / float(np.max(b / b.sum())) if a.sum() > 0 and b.sum() > 0 else float("nan")
        same = all(meta.get(k) == rm.get(k) for k in ("detector", "det_range_v"))
        rows.append({"file": name, "reference": rn, "ratio": float(got), "error": float(err), "model": float(want),
                     "ratio_per_edge": float(edge), "row_profile_dev": best, "same_detector_setting": bool(same)})
        if not best <= 0.1:
            notes.append(f"{name}: the share of a row in the light differs from the reference's by {100 * best:.0f} % "
                         f"of the brightest row's share: a row is dark or dim in every cycle, or the detector moved")
    if rows or notes:
        print("\nArea per row shown against step B2 of the same frame (model: lit time past the dead time)")
        for q in rows:
            print(f"  {q['file']} / {q['reference']}: {q['ratio']:.4f} +- {q['error']:.4f}   model {q['model']:.4f}   "
                  f"measured / model {q['ratio'] / q['model'] if q['model'] else float('nan'):.3f}   "
                  f"per edge sent {q['ratio_per_edge']:.4f}   row profile off by {100 * q['row_profile_dev']:.1f} %"
                  f"{'' if q['same_detector_setting'] else '   DIFFERENT detector or scope setting in the meta'}")
        for q in notes:
            print(f"  NOTE: {q}")
    return rows, notes


def figures(results, outdir):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    outdir = pathlib.Path(outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    ink, grid = "#1f3a5f", "#d9d9d9"
    for name, meta, r in results:
        stem = pathlib.Path(name).stem
        if r["kind"] == "shape" and "_mean" in r:
            fig, ax = plt.subplots(figsize=(9, 3))
            ax.plot(r["_tg"] * 1e6, r["_mean"] * 1e3, color=ink, lw=1)
            ax.set_xlabel("time after the first light (µs)")
            ax.set_ylabel("detector (mV)")
            n_p = "" if r.get("pulses") is None else f"{r['pulses']} pulses, "
            ax.set_title(f"{'VOID  ' if r.get('void') else ''}{meta.get('step', '')} {meta.get('label', stem)}: {n_p}"
                         f"width {us(r.get('width_s'))} µs", loc="left", fontsize=10)
        elif r["kind"] == "timing" and "_fold_t" in r:
            fig, ax = plt.subplots(figsize=(9, 3))
            ax.plot(r["_fold_t"] * 1e6, r["_fold_max"] * 1e3, color="#b0b7c3", lw=1, label="highest sample of any line")
            ax.plot(r["_fold_t"] * 1e6, r["_fold_mean"] * 1e3, color=ink, lw=1, label="mean of all lines")
            ax.axhline((r["threshold_v"] - r["dark_v"]) * 1e3, color="#c0392b", lw=0.8, ls="--", label="threshold")
            ax.axvline(0, color="#555555", lw=0.8)
            ax.set_xlabel("time after the trigger edge (µs)")
            ax.set_ylabel("detector above dark (mV)")
            last = r.get("last_light_after_edge_s", {}).get("max")
            ax.set_title(f"{'VOID  ' if r.get('void') else ''}{meta.get('step', '')} {meta.get('label', stem)}: {r['lines']} lines, "
                         f"latest light {us(last)} µs after the edge", loc="left", fontsize=10)
            ax.legend(frameon=False, fontsize=8, loc="upper right")
        else:
            continue
        ax.grid(color=grid, lw=0.5)
        for s in ("top", "right"):
            ax.spines[s].set_visible(False)
        fig.tight_layout()
        fig.savefig(outdir / f"{stem}.png", dpi=150)
        plt.close(fig)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folder")
    ap.add_argument("--dark", help="dark set for the timing threshold (default: the first A4 file in the folder)")
    ap.add_argument("--figs", help="folder for the figures")
    ap.add_argument("--json", help="write the numbers here")
    a = ap.parse_args(argv)
    folder = pathlib.Path(a.folder)
    files = sorted(folder.glob("pd_*.npz"))
    if not files:
        print(f"no pd_*.npz in {folder}")
        return 1
    integrity, results, dark = [], [], None
    index, index_conflict = {}, set()
    if (folder / "pd_index.jsonl").exists():                # the acquisition's own list of what it ran
        for line in (folder / "pd_index.jsonl").read_text().splitlines():
            try:
                q = json.loads(line)
                name = pathlib.PurePosixPath(str(q["file"])).name
            except (ValueError, KeyError, TypeError):
                continue                                    # lines without a file (the baseline, notes)
            if name in index and index[name].get("level") != q.get("level"):
                index_conflict.add(name)                    # the same file twice with two levels
            index[name] = q

    def fix_level(c):
        # in the first run the scope's trigger level overwrote `level` in the file's meta; the index has it
        # order: `gray_level` in the file, the label (..._L15_...), the index; label and index must agree
        m, q = c["meta"], index.get(c["name"])
        if c["name"] in index_conflict:
            raise Bad("pd_index.jsonl lists this file twice with different levels")
        v = m.get("level")
        whole = isinstance(v, int) and not isinstance(v, bool)
        if m.get("gray_level") is None and not whole and q is not None \
                and isinstance(q.get("level"), int) and not isinstance(q.get("level"), bool):
            named = re.search(r"(?:^|_)L(\d{1,2})(?:_|$)", str(m.get("label", "")))
            if named is None:
                m["gray_level"], m["_level_from_index"] = q["level"], True
            elif int(named.group(1)) != q["level"]:
                raise Bad(f"the label names level {int(named.group(1))}, pd_index.jsonl says {q['level']}")

    candidates = [pathlib.Path(a.dark)] if a.dark else [f for f in files if f.name.upper().startswith("PD_A4")]
    for dark_file in candidates:                            # the first dark set that can be read
        if dark is not None:
            break
        try:
            dc = load(dark_file)
            fix_level(dc)
            expected(dc["meta"])                            # a dark set with a bad meta is not used
            dark = dark_level(dc)
            del dc
            print(f"dark set {dark['name']}: level {dark['base'] * 1e3:.3f} mV, noise {dark['sigma'] * 1e3:.3f} mV, "
                  f"highest sample {dark['max'] * 1e3:.3f} mV\n")
        except Exception as e:                              # noqa: BLE001  (a bad file must not stop the batch)
            integrity.append(f"{dark_file.name}: {type(e).__name__}: {e}")
    for f in files:                                         # one condition in memory at a time
        try:
            c = load(f)
            fix_level(c)
            k = kind_of(c)
            if k == "timing" and dark is not None and abs(dark["fs"] - c["fs"]) > 1:
                r = analyze_timing(c, None)
                r["problems"].append("the dark set has another sample rate: not used")
            else:
                r = analyze_shape(c) if k == "shape" else analyze_timing(c, dark) if k == "timing" \
                    else analyze_stream(c, dark)
        except Exception as e:                              # noqa: BLE001
            msg = f"{f.name}: {type(e).__name__}: {e}"
            if msg not in integrity:                        # a bad dark set is already listed
                integrity.append(msg)
            continue
        results.append((c["name"], c["meta"], r))
        report(c["name"], c["meta"], r)
        for v in r.get("void", []):
            integrity.append(f"{c['name']}: VOID: {v}")
        del c
    rows, notes = ratios(results)
    # The detector's tail (row_stretch_s) is learned from each timing set's own rows, so a fault that
    # shortens or lengthens EVERY row of one set by less than the tail would hide in it. The tail is
    # a property of the detector: it must be the same in every timing set of the run.
    tails = [(n, r["row_stretch_s"]) for n, m, r in results
             if r["kind"] == "timing" and r.get("row_stretch_s") is not None and not r.get("void")]
    tail_check = {"sets": [{"file": n, "row_stretch_s": v} for n, v in tails], "median_s": None, "notes": []}
    if len(tails) >= 3:
        med = float(np.median([v for _, v in tails]))
        tail_check["median_s"] = med
        print(f"\nMeasured minus model row length in the timing sets (the detector's tail): median {med * 1e6:.3f} us")
        for n, v in tails:
            if abs(v - med) > TAIL_SPREAD_S:
                tail_check["notes"].append(f"{n}: {v * 1e6:+.3f} us, more than {TAIL_SPREAD_S * 1e6:.1f} us from the other "
                                           f"sets: every row of this set is shorter or longer than the model")
        for q in tail_check["notes"]:
            print(f"  NOTE: {q}")
    elif tails:
        tail_check["notes"].append("fewer than three timing sets with rows: the detector's tail is not compared between "
                                   "sets, so a fault in every row of a set that is smaller than the tail is not seen")
        print(f"\nNOTE: {tail_check['notes'][0]}")
    if a.figs:
        figures(results, a.figs)
    if a.json:
        clean = {"analysis": {"script": "pd_analysis.py", "version": VERSION, "output_schema": OUTPUT_SCHEMA, "k_sigma": K_SIGMA, "min_run": MIN_RUN,
                              "merge_s": MERGE_S, "lat_max_s": LAT_MAX_S, "det_tail_max_s": DET_TAIL_MAX_S,
                              "tail_spread_s": TAIL_SPREAD_S, "dead_ns": list(model.DEAD_NS),
                              "dark_set": dark["name"] if dark else None},
                 "conditions": [{"file": n, "meta": m, "result": {k: v for k, v in r.items() if not k.startswith("_")}}
                                for n, m, r in results],
                 "ratios": rows, "ratio_notes": notes, "tail_check": tail_check, "integrity": integrity}
        tmp = pathlib.Path(f"{a.json}.{os.getpid()}.tmp")
        tmp.write_text(json.dumps(clean, indent=1))
        tmp.replace(a.json)
    print(f"\nINTEGRITY problems: {len(integrity)}")
    for p in integrity:
        print(f"  {p}")
    return 1 if integrity else 0


if __name__ == "__main__":
    sys.exit(main())
