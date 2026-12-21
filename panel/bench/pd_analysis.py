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
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import pd_plan_expected as model  # noqa: E402

VERSION = "2026-12-21.3"
OUTPUT_SCHEMA = 2      # of the JSON this script writes
TYPES = ("violet", "blue", "yellow", "orange-red")
K_SIGMA = 6.0          # a sample is light if it is this many noise sigmas above the dark level
MIN_RUN = 2            # ... for at least this many samples in a row (timing and stream)
MERGE_S = 5e-6         # bursts of light closer than this are one row
LAT_MAX_S = 3e-6       # the row is expected to start within this time of the edge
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
    if "table" not in meta:
        return None
    try:
        table = [int(x) for x in meta["table"]]
        rng = int(meta.get("range", 0))
        level = int(meta.get("level", 15))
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
    return {"unit_ns": ns, "round_s": rnd, "row_s": model.row_cycles(units) / model.CYCLES_PER_US * 1e-6,
            "level": level, "lit_ns": [max(x, 0.0) * level for x in lit], "first_light_in_row_s": first,
            "round_last_s": last_end, "last_unit_s": last_unit,
            "pulses": level * sum(1 for k in types if units[k]), "min_unit_s": min(
                (ns[k] * 1e-9 for k in types if units[k]), default=None)}


def lit_types(meta):
    """LED types a frame lights, from the words of meta["frame"]; all four if none is named."""
    f = str(meta.get("frame", ""))
    return [k for k, t in enumerate(TYPES) if t in f] or [0, 1, 2, 3]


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
    if light_trig:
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
               peak_v=float(np.percentile(peak[lit], 95)) if lit.any() else 0.0,
               area_vs=float(area.mean()))

    # area per line with its error from whole 20-row cycles; the row profile
    if R % 20 == 0 and R >= 40:
        cyc = area.reshape(-1, 20)
        res["area_sem_vs"] = float(cyc.mean(1).std(ddof=1) / np.sqrt(cyc.shape[0]))
        prof = cyc.mean(0)
        half = cyc.shape[0] // 2
        p1, p2 = cyc[:half].mean(0), cyc[half:].mean(0)
        res["row_profile"] = [float(v) for v in prof]
        res["row_profile_corr"] = float(np.corrcoef(p1, p2)[0, 1]) if p1.std() > 0 and p2.std() > 0 else float("nan")
        if not light_trig and lit.sum() > R // 4 and not res["row_profile_corr"] > 0.9:
            res["problems"].append("the 20-row profile of the first half does not repeat in the second half: "
                                   "the row order slipped (an edge the panel did not take, or a lost record)")
        if not light_trig:
            # Did every edge move the panel on by one row? The scope cannot say: the panel does not
            # see an edge during a rebuild. If it misses one, the row that each record shows moves
            # by one and the rows are no longer equally weighted. So the place of the 20-row profile
            # (the phase of its first harmonic) is followed through the set in up to ten blocks.
            ph = np.exp(2j * np.pi * np.arange(20) / 20)
            blocks = np.array_split(cyc, min(10, cyc.shape[0]))
            zb = np.array([b.mean(0) @ ph for b in blocks])
            sig_a = 1.5 * sigma * np.sqrt(float(np.mean(w1 - w0))) / fs          # noise of one record's area
            noise_rows = (np.sqrt(10.0 / min(b.shape[0] for b in blocks)) * sig_a
                          / max(float(np.median(np.abs(zb))), 1e-30) * 20 / (2 * np.pi))
            res["row_phase_noise_rows"] = float(noise_rows)
            if noise_rows > 0.1:
                res["row_phase_moved_rows"] = None
                res["problems"].append("the row phase cannot be followed (the 20-row profile is too flat or too "
                                       "noisy): a missed edge would not be seen in this condition")
            else:
                moved = float(np.max(np.abs(np.angle(zb * np.conj(zb[0])))) * 20 / (2 * np.pi))
                res["row_phase_moved_rows"] = moved
                if moved > 0.5:
                    res["void"].append(f"the 20-row profile moved by {moved:.1f} rows during the set: the panel did "
                                       f"not take every edge, so the rows are not equally weighted")
    else:
        res["area_sem_vs"] = float(area.std(ddof=1) / np.sqrt(R)) if R > 1 else float("nan")
        if not light_trig:
            res["problems"].append(f"{R} records are not whole 20-row cycles: the rows are not equally weighted")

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
    if light_trig:      # only width and spacing mean something: the rest is not a measurement here
        for k in ("area_vs", "area_sem_vs", "pulses", "row_light_s", "last_over_median_area", "min_over_median_area",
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
    raw_levels = meta.get("levels", [])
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

    mid = trig_mid(trig)
    fall = falling_edge(meta)
    rows, per_line, periods, outside, start_light = [], [], [], [], []
    lines = lit_lines = no_edges = 0
    fold_max = fold_sum = None
    fold_n = 0
    pre = int(round(2e-6 * fs))
    for k in range(R):
        ed = find_edges(trig[k], mid, fall, 1e-6 * fs)
        if ed.size < 2:
            no_edges += 1
            continue
        per = float(np.median(np.diff(ed)))
        periods.append(per)
        if fold_max is None:
            fold_max = np.full(int(round(per)) + pre, -np.inf)
            fold_sum = np.zeros(fold_max.size)
        s, t = runs_above(det[k], thr, MIN_RUN)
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
                         "cut": b >= N - 1})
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
    if lines == 0:
        raise Bad("no whole line in any record (trigger edges not found)")
    res.update(lines=lines, lit_lines=lit_lines, dark_lines=lines - lit_lines, rows=len(rows),
               period_s=float(np.median(periods) / fs), allowed_s=allow,
               light_outside=len(outside) if allow is not None else None, light_outside_list=outside[:20],
               light_before_first_edge=len(start_light), light_before_first_edge_list=start_light[:20])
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
        if modeled:
            span = exp["round_last_s"] - exp["first_light_in_row_s"]
            want = np.array([(L - 1) * exp["round_s"] + span for L in levels])
            which = np.argmin(np.abs(dur[:, None] - want[None, :]), axis=1)
            tol = max(3 / fs, 0.5 * exp["last_unit_s"])
            misfit = isb & (np.abs(dur - want[which]) > 0.5 * exp["round_s"])      # fits no declared level
        else:
            levels, which = [None], np.zeros(len(rows), dtype=int)
            want = np.array([float(np.median(dur[isb]))])
            tol = 0.1 * float(want[0])
            misfit = np.zeros(len(rows), dtype=bool)
        med_dur = want.copy()
        med_end = float(np.median(lat[isb])) + want      # until rows of the level are found: from the model
        found = []
        for q, L in enumerate(levels):
            m = isb & (which == q) & ~misfit
            if m.any():
                med_dur[q], med_end[q] = np.median(dur[m]), np.median(end[m])
            item = {"level": L, "bright_rows": int(m.sum()),
                    "light_s": float(med_dur[q]) if m.any() else None,
                    "model_light_s": float(want[q]) if modeled else None,
                    "pulses": float(np.median(nrun[m])) if (m.any() and one_type) else None}
            found.append(item)
            if modeled and not m.any():
                res["problems"].append(f"level {L} is declared but no bright row of its length was found")
            elif modeled and abs(med_dur[q] - want[q]) > tol:
                res["problems"].append(f"rows of level {L} are lit {med_dur[q] * 1e6:.3f} us, the model says "
                                       f"{want[q] * 1e6:.3f} us: more than {tol * 1e6:.3f} us apart")
            if modeled and len(levels) > 1 and 0 < m.sum() < 0.05 * isb.sum():
                res["problems"].append(f"level {L} has only {int(m.sum())} of {int(isb.sum())} bright rows: the frames "
                                       f"did not alternate as declared, or these are cut rows of another level")
        md = float(np.max(med_dur))
        res.update(latency_s=st(lat[isb]), row_light_s=st(dur[isb]), last_light_after_edge_s=st(end),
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
        late = end > float(np.max(med_end)) + max(1e-6, 0.1 * md)
        off = isb & (np.abs(dur - (want if modeled else med_dur)[which]) > tol)    # each row against the model
        odd = np.flatnonzero(misfit | off | lone | late
                             | (isb & ((lat > np.median(lat[isb]) + LAT_MAX_S) | (lat < 0))))
        why = lambda i: ", ".join(w for w, f in (("fits no level", misfit[i]), ("length", off[i] and not misfit[i]),
                                                 ("alone in its level", lone[i]), ("ends late", late[i])) if f) or "start"
        res["odd_rows"] = [{"record": rows[i]["record"], "edge": rows[i]["edge"],
                            "latency_us": float(lat[i] * 1e6), "light_us": float(dur[i] * 1e6),
                            "end_us": float(end[i] * 1e6), "cut_by_record_end": bool(cut[i]), "why": why(i)}
                           for i in odd[:20]]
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
                                                "pulses": int(nrun[i]), "level": levels[which[i]]} for i in few[:20]],
                       low_last_pulse_list=[{"record": rows[i]["record"], "edge": rows[i]["edge"],
                                             "last_over_median": float(last[i])} for i in low[:20]])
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
        res.update(holes=len(holes), hole_list=holes[:20])
    if fold_n:
        res.update(_fold_t=(np.arange(fold_max.size) - pre) / fs,
                   _fold_max=fold_max - base, _fold_mean=fold_sum / fold_n - base, fold_lines=fold_n)
    return res


# ---------------------------------------------------------------- stream (trigger held)

def analyze_stream(c, dark):
    fs, det, trig, meta = c["fs"], c["det"].reshape(-1), c["trig"].reshape(-1), c["meta"]
    res = {"kind": "stream", "samples": int(det.size), "problems": [], "void": []}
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
            print(f"  area per line {r['area_vs'] * 1e9:.4f} +- {r['area_sem_vs'] * 1e9:.4f} nV s")
            if "pulses" in r:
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
            if "row_profile_corr" in r:
                moved = r.get("row_phase_moved_rows")
                print(f"  20-row profile: first half against second half r = {r['row_profile_corr']:.3f}; moved through "
                      f"the set by {'n/a' if moved is None else '%.2f' % moved} rows "
                      f"(noise {r.get('row_phase_noise_rows', float('nan')):.2f})")
    elif r["kind"] == "timing":
        print(f"  records {r['records']}, period {us(r['period_s'])} us, lines {r['lines']}: lit {r['lit_lines']}, "
              f"dark {r['dark_lines']}; rows found {r['rows']}")
        print(f"  dark {r['dark_v'] * 1e3:.3f} mV, noise {r['noise_v'] * 1e3:.3f} mV, threshold {r['threshold_v'] * 1e3:.3f} mV "
              f"(from {r['threshold_from']})")
        if "latency_s" in r:
            for key, label in (("latency_s", f"edge to first light, {r['bright_rows']} bright whole rows"),
                               ("row_light_s", "first to last light, the same rows"),
                               ("last_light_after_edge_s", "edge to LAST light, all rows")):
                v = r[key]
                print(f"  {label}: {us(v['min'])} / {us(v['median'])} / {us(v['max'])} us (min / median / max)")
            for q in r["levels_found"]:
                print(f"  rows of level {q['level']}: {q['bright_rows']} bright, lit {us(q['light_s'])} us, "
                      f"model {us(q['model_light_s'])} us (a row is odd beyond +- {us(r['length_tolerance_s'])} us)")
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
            for o in r["odd_rows"]:
                print(f"    odd: record {o['record']} edge {o['edge']}: first light {o['latency_us']:.3f} us, "
                      f"lit {o['light_us']:.3f} us, last light {o['end_us']:.3f} us ({o['why']})"
                      f"{' or later (cut by the record end)' if o['cut_by_record_end'] else ''}")
            for h in r["hole_list"]:
                print(f"    skipped: record {h['record']} line {h['line']}")
            for h in r["wrong_pulse_count_list"]:
                print(f"    pulse count: record {h['record']} edge {h['edge']}: {h['pulses']} pulses in a level {h['level']} row")
            for h in r["low_last_pulse_list"]:
                print(f"    low last pulse: record {h['record']} edge {h['edge']}: {h['last_over_median']:.2f}")
        if r.get("allowed_s") is not None:
            print(f"  light later than {us(r['allowed_s'])} us after its edge (3 us + 1.1 x the model row), edge by edge: "
                  f"{r['light_outside']} lines; light before the first edge of a record: {r['light_before_first_edge']} records")
            for o in r["light_outside_list"]:
                print(f"    late light: record {o['record']} edge {o['edge']}: at {o['at_us']:.3f} us")
            for o in r["light_before_first_edge_list"][:5]:
                print(f"    before the first edge: record {o['record']}: {o['from_us']:.3f} to {o['to_us']:.3f} us")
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
    """Area of every valid shape condition against step B2 (level 15, range 0, standard table) of its frame."""
    ref, notes, rows = {}, [], []
    for name, meta, r in results:
        if r["kind"] != "shape" or r.get("void") or not r.get("expected") or meta.get("light_triggered"):
            continue
        if str(meta.get("step", "")).upper().startswith("B2") and meta.get("range", 0) == 0 \
                and meta.get("level") == 15 and list(meta.get("table", [])) == list(model.TABLES["standard"]):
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
        if r.get("void"):
            notes.append(f"{name}: void, no ratio")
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
        same = all(meta.get(k) == rm.get(k) for k in ("detector", "det_range_v"))
        rows.append({"file": name, "reference": rn, "ratio": float(got), "error": float(err), "model": float(want),
                     "same_detector_setting": bool(same)})
    if rows or notes:
        print("\nArea against step B2 of the same frame (model: lit time past the dead time)")
        for q in rows:
            print(f"  {q['file']} / {q['reference']}: {q['ratio']:.4f} +- {q['error']:.4f}   model {q['model']:.4f}   "
                  f"measured / model {q['ratio'] / q['model'] if q['model'] else float('nan'):.3f}"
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
    candidates = [pathlib.Path(a.dark)] if a.dark else [f for f in files if f.name.upper().startswith("PD_A4")]
    for dark_file in candidates:                            # the first dark set that can be read
        if dark is not None:
            break
        try:
            dark = dark_level(load(dark_file))
            print(f"dark set {dark['name']}: level {dark['base'] * 1e3:.3f} mV, noise {dark['sigma'] * 1e3:.3f} mV, "
                  f"highest sample {dark['max'] * 1e3:.3f} mV\n")
        except Exception as e:                              # noqa: BLE001  (a bad file must not stop the batch)
            integrity.append(f"{dark_file.name}: {type(e).__name__}: {e}")
    for f in files:                                         # one condition in memory at a time
        try:
            c = load(f)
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
    if a.figs:
        figures(results, a.figs)
    if a.json:
        clean = {"analysis": {"script": "pd_analysis.py", "version": VERSION, "output_schema": OUTPUT_SCHEMA, "k_sigma": K_SIGMA, "min_run": MIN_RUN,
                              "merge_s": MERGE_S, "lat_max_s": LAT_MAX_S, "dead_ns": list(model.DEAD_NS),
                              "dark_set": dark["name"] if dark else None},
                 "conditions": [{"file": n, "meta": m, "result": {k: v for k, v in r.items() if not k.startswith("_")}}
                                for n, m, r in results],
                 "ratios": rows, "ratio_notes": notes, "integrity": integrity}
        tmp = pathlib.Path(f"{a.json}.{os.getpid()}.tmp")
        tmp.write_text(json.dumps(clean, indent=1))
        tmp.replace(a.json)
    print(f"\nINTEGRITY problems: {len(integrity)}")
    for p in integrity:
        print(f"  {p}")
    return 1 if integrity else 0


if __name__ == "__main__":
    sys.exit(main())
