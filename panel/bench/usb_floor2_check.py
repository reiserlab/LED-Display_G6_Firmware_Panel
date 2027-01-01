#!/usr/bin/env python3
"""Scan timing of the 2-cycle column program on a LONE PANEL ON USB (floor2 console image).

No light is measured. The panel's own counters are read: the length of a whole
scan in clock cycles, the scan period, the row timeouts (scan faults) and the
frame build time. The scan length is compared with the model of scan_logic.h:

    row cycles  = 15 x sum over the four LED types of (ON cycles + 3), a dark
                  type counting 5, plus 10
    scan cycles = 20 x row cycles + a fixed overhead per scan

The row state machine is loaded with that row count, and the firmware waits at
the end of each row for the column state machine and the row state machine. So
the scan length shows two things: the row count the firmware made from the
table and range, and that the column program was done by the end of the row.
A column program that took more cycles than the model, or column words that
came late by more than the row margin (10 cycles), would lengthen the scan. A
column program that took FEWER cycles than the model would not show. The overhead is not one
number: the wait is a polling loop, and where in its turn the row ends depends
on the row (about 84 to 96 cycles a row in the first runs on this panel). A
point is flagged when its scan is more than 200 cycles away from 20 x row +
1800, the middle of that band: a repeat check against this panel's first runs,
not an independent limit. (The first run used +-60 cycles around its first point
and flagged ten points for that; its log keeps that verdict.)
What this cannot show: the width of a pulse, that every pulse was made, or any
light. A column word up to about 10 cycles late per row is not seen, and 11
cycles late already cuts the last pulse of a row (host test).

A run fails (exit 1) on: a row timeout, a late frame, a gap, a missing or
incomplete reply, a refused command, a table or scan mode that was not applied,
or a scan length off the model. The statistics of a held frame cover its
measure time plus about 0.4 s (the wait for the reply of the S before it).
On any exit the script tries to leave the panel dark with the standard table.

    python3 usb_floor2_check.py /dev/cu.usbmodemXXXX <label> [soak <trials> [seed]]

With "soak": <trials> short trials in seeded random order, one straight after
the other (table, range, level, One-shot or Persistent, still or 200 / 400
frames a second, level 15, 8 or 1), each checked for row timeouts, late frames
and scan length (still frames: 20 x row + 1800 cycles within 200; streams:
loosely).

Log: dim-scan-data/usb-floor2_<label>_<time>.txt, summary table at its end.
Never point this at an arena controller's port.
"""
import os
import re
import sys
import time

import serial  # pyserial

CPU = 150                       # clock cycles per microsecond
DEAD = (39, 25, 26, 13)         # ns, the v0.5 build constants (DEAD_NS)
STD = (7700, 9900, 16100, 11300)
V04 = (3200, 4500, 10200, 29900)
ROUNDS, ROWS = 15, 20
NUM_RANGES = 7


def on_cycles(window, dead, rng):
    """scan_logic.h unit_on_cycles()."""
    if window == 0:
        return 0
    full, d = window, dead * ROUNDS
    on = (d << rng) + (full - d) if full > d else full << rng
    den = (1000 * ROUNDS) << rng
    return max(2, (on * CPU + den // 2) // den)


def row_cycles(table, rng):
    """scan_logic.h units_for() + row_cycles(): a range that does not exist is dark (310 cycles)."""
    if rng >= NUM_RANGES:
        return 310, (0, 0, 0, 0)
    on = tuple(on_cycles(w, d, rng) for w, d in zip(table, DEAD))
    row = ROUNDS * sum((c + 3) if c else 5 for c in on) + 10
    return row, on


class Panel:
    def __init__(self, port, log):
        self.ser = serial.Serial(port, 115200, timeout=0.05)
        self.log = log
        self.console = False                         # set once the range-byte console has answered

    def shutdown(self):
        """Best effort on any exit: dark frame first, then the standard table. Says so if it cannot confirm."""
        if not self.console:
            return
        try:
            got = self.cmd("G31,0,0,0,0")
            if not any("G one frame queued" in ln for ln in got):
                time.sleep(2.5)                      # a frame source of this script runs 2 s at most
                got = self.cmd("G31,0,0,0,0")
            dark = any("G one frame queued" in ln for ln in got)
            back = " ".join(self.cmd("W%d,%d,%d,%d" % STD, 0.6))
            self.note("shutdown: " + ("dark frame queued" if dark else "DARK FRAME NOT CONFIRMED") + ", "
                      + ("standard table set" if "T0" in back and "=7700" in back else "STANDARD TABLE NOT CONFIRMED"))
        except Exception as exc:                     # the port may be gone
            print(f"# shutdown not confirmed: {exc}")

    def note(self, text):
        print("# " + text)
        self.log.write("# " + text + "\n")
        self.log.flush()

    def read_for(self, seconds, until=None):
        out, end, tail = [], time.time() + seconds, None
        while time.time() < end:
            raw = self.ser.readline()
            if not raw:
                if tail is not None and time.time() > tail:
                    break
                continue
            text = raw.decode(errors="replace").rstrip()
            if not text:
                continue
            print(text)
            self.log.write(text + "\n")
            self.log.flush()
            out.append(text)
            if until and until in text:
                tail = time.time() + 0.5
        return out

    def cmd(self, line, wait=0.4):
        self.note("> " + line)
        self.ser.write((line + "\n").encode())
        self.ser.flush()
        return self.read_for(wait)


def parse(lines):
    """The S lines as a dict."""
    text = " ".join(lines)
    out = {}
    pats = {
        "frames": r"frames=(\d+)\s+period",          # the S line, not "GEN done frames="
        "period": r"period avg/min/max us=(\d+)/(\d+)/(\d+)",
        "scan_us": r"scan avg/min/max us=(\d+)/(\d+)/(\d+)",
        "scan_cyc": r"scan cyc avg/min/max=(\d+)/(\d+)/(\d+)",
        "timeouts": r"row timeouts=(\d+)",
        "changes": r"frame changes=(\d+)",
        "build": r"build cyc avg/min/max=(\d+)/(\d+)/(\d+)",
        "start": r"start-to-start us sum=\d+\s+n=(\d+)\s+avg=([\d.]+)\s+max=(\d+)\s+gaps=(\d+)",
        "gen": r"GEN done frames=(\d+) late=(\d+)",
    }
    for k, pat in pats.items():
        m = re.search(pat, text)
        if m:
            out[k] = tuple(float(x) if "." in x else int(x) for x in m.groups())
    return out


TOL = 10 * ROWS                 # cycles per scan: the row margin, per row
OVERHEAD = 1800                 # cycles per scan: the middle of the band of the first two timing runs (1688 to 1925)
NEED = ("frames", "period", "scan_cyc", "timeouts", "changes", "build", "start")


def faults(s, what, gen=None):
    """Problems of one statistics block: incomplete, no scans, a row timeout, a gap, a late or short stream."""
    out = [f"{what}: no {k} in the reply" for k in NEED if k not in s]
    if out:
        return out
    if s["frames"][0] == 0:
        out.append(f"{what}: no scans counted")
    if s["timeouts"][0]:
        out.append(f"{what}: row timeouts {s['timeouts'][0]}")
    if s["start"][3]:
        out.append(f"{what}: {s['start'][3]} gaps")
    if gen is not None:
        if "gen" not in s:
            out.append(f"{what}: no GEN done line")
        else:
            if abs(s["gen"][0] - gen) > 1:
                out.append(f"{what}: {s['gen'][0]} frames sent, {gen} asked")
            if s["gen"][1]:
                out.append(f"{what}: {s['gen'][1]} late frames")
    return out
SOAK_TABLES = (STD, V04, (2567, 3300, 5367, 3767), (200, 200, 200, 200), (300, 300, 300, 300), (500, 500, 500, 500),
               (800, 800, 800, 800), (0, 0, 0, 16000), (200, 0, 0, 0))


def main():
    if len(sys.argv) not in (3, 5, 6) or (len(sys.argv) > 3 and sys.argv[3] != "soak"):
        sys.exit(__doc__)
    port, label = sys.argv[1], sys.argv[2]
    soak = int(sys.argv[4]) if len(sys.argv) > 3 else 0
    if len(sys.argv) > 3 and soak < 1:
        sys.exit("soak needs a trial count of 1 or more")
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 20261221
    here = os.path.dirname(os.path.abspath(__file__))
    stamp = time.strftime("%Y%m%d_%H%M%S")
    path = os.path.join(here, "dim-scan-data", f"usb-floor2_{label}_{stamp}.txt")
    rows, streams, problems = [], [], []
    with open(path, "x") as log:                     # never over an existing log
        p = Panel(port, log)
        try:
            p.note(f"usb_floor2_check.py label={label} port={port} {stamp}")
            p.read_for(0.5)
            help_lines = p.cmd("?", 1.0)
            if not any("LONE PANEL" in ln for ln in help_lines) or not any("<range>" in ln for ln in help_lines):
                p.note("ERROR: no range-byte console on this port")
                return 1
            p.console = True                             # from here on the exit path may write to the port
            p.cmd("S")                                   # counters since the start, then reset
            table = [None]

            def set_table(t):
                """Set the session table and read it back with B: bank-window mode, applied, these four windows."""
                got = p.cmd("W%d,%d,%d,%d" % t, 0.6)
                if any(ln.startswith("ERR") for ln in got):
                    problems.append(f"table {t} refused: {got}")
                    return False
                time.sleep(0.2)
                back = " ".join(p.cmd("B"))
                m = re.search(r"T0 \w+=(\d+) T1 \w+=(\d+) T2 \w+=(\d+) T3 \w+=(\d+)", back)
                if "scan mode: bank windows" not in back or "pending" in back or not m or tuple(int(x) for x in m.groups()) != tuple(t):
                    problems.append(f"table {t} not applied: {back}")
                    return False
                table[0] = t
                return True

            if not set_table(STD):
                p.note("ERROR: the standard table in bank-window mode could not be set")
                return 1

            def static(rng, level=15, what="", measure=2.0):
                """One Persistent frame held; the scan statistics of `measure` seconds of it."""
                got = p.cmd(f"G31,{rng},0,0,{level}")
                if not any("G one frame queued" in ln for ln in got):
                    problems.append(f"{what} {table[0]} range {rng} level {level}: frame not taken: {got}")
                time.sleep(0.7)
                p.cmd("S")                               # discard: resets the statistics
                time.sleep(measure)
                s = parse(p.cmd("S"))
                row, on = row_cycles(table[0], rng)
                rows.append({"what": what, "table": table[0], "range": rng, "level": level, "on": on, "row": row, **s})
                problems.extend(faults(s, f"{what} {table[0]} range {rng} level {level}"))
                return s

            def stream(op, rng, rate, ms=2000, what="", level=15):
                line = f"G{op:02X},{rng},{rate},{ms},{level}"
                p.note("> " + line)
                p.ser.write((line + "\n").encode())
                p.ser.flush()
                s = parse(p.read_for(ms / 1000.0 + 3.0, until="GEN done"))
                row, on = row_cycles(table[0], rng)
                streams.append({"what": what, "table": table[0], "op": op, "range": rng, "rate": rate, "level": level, "row": row, **s})
                problems.extend(faults(s, f"{what} {table[0]} op 0x{op:02X} range {rng} rate {rate} level {level}", gen=rate * ms // 1000))
                return s

            if soak:
                import random
                rng_ = random.Random(seed)
                p.note(f"=== SOAK: {soak} trials, seed {seed} ===")
                ref, t0 = OVERHEAD, time.time()
                counts = {"still": 0, "Persistent stream": 0, "One-shot stream": 0}
                scans = 0
                for i in range(1, soak + 1):
                    t = rng_.choice(SOAK_TABLES)
                    rg = rng_.choice((0, 1, 2, 3, 4, 5, 6, 6, 5, 7, 255))
                    level = rng_.choice((15, 8, 1))
                    kind = rng_.choice(("still", "still", "Persistent stream", "One-shot stream"))
                    if t != table[0] and not set_table(t):
                        continue
                    counts[kind] += 1
                    if kind == "still":
                        s = static(rg, level, what=f"S{i}", measure=rng_.uniform(0.8, 2.0))
                        r = rows[-1]
                    else:
                        op, rate = (0x31 if kind.startswith("Pers") else 0x30), rng_.choice((200, 400))
                        s = stream(op, rg, rate, ms=int(rng_.uniform(800, 2000)), what=f"S{i} {kind}", level=level)
                        r = streams[-1]
                    scans += s.get("frames", (0,))[0]
                    if "scan_cyc" not in s:
                        continue                         # already a problem (faults())
                    # Scan length against the model. A still frame: the average, within the row margin of a fixed
                    # overhead. A stream: the average only loosely, because its first scan can be the last one of
                    # the trial before it and a scan that takes a new frame is longer.
                    over = s["scan_cyc"][0] - ROWS * r["row"]
                    if kind == "still":
                        if abs(over - ref) > TOL:
                            problems.append(f"trial {i}: scan {s['scan_cyc'][0]} cycles, model 20 x {r['row']} + {ref} ({t} range {rg} level {level})")
                    elif over < 500 or over > 8000:
                        problems.append(f"trial {i}: average scan {s['scan_cyc'][0]} cycles, model 20 x {r['row']} ({kind} {t} range {rg})")
                set_table(STD)
                p.cmd("G31,0,0,0,0")
                time.sleep(0.5)
                end = parse(p.cmd("S"))
                problems.extend(faults(end, "end"))
                overs = [r["scan_cyc"][0] - ROWS * r["row"] for r in rows if "scan_cyc" in r]
                for line in ("", f"SOAK SUMMARY: {soak} trials in {time.time() - t0:.0f} s, seed {seed}: {counts}; {scans} scans in the trials' own statistics",
                             f"still trials: overhead (scan cycles - 20 x row) {min(overs) if overs else None} to {max(overs) if overs else None} cycles",
                             f"row timeouts at the end: {end.get('timeouts')}", f"problems: {len(problems)}", *["  " + x for x in problems],
                             f"log: {path}"):
                    print(line)
                    log.write(line + "\n")
                return 1 if problems else 0

            p.note("=== A. standard table, level 15, every range byte 0 to 7 and 255 ===")
            for rng in (0, 1, 2, 3, 4, 5, 6, 7, 255):
                static(rng, what="A")
            p.note("=== B. gray levels at range 0 and range 6 (the planes of an unlit round keep their length) ===")
            for rng in (0, 6):
                for level in (8, 1):
                    static(rng, level, what="B")
            p.note("=== C. changing frames ===")
            for rng in (0, 6):
                stream(0x31, rng, 200, what="C Persistent")
                stream(0x31, rng, 400, what="C Persistent")
            for rng in (0, 6):
                stream(0x30, rng, 400, what="C One-shot")
            p.note("=== D. the v0.4 table (the longest standard row; pulse widths with this build's v0.5 dead times) ===")
            if set_table(V04):
                for rng in (0, 4, 5, 6):
                    static(rng, what="D")
                stream(0x31, 0, 200, what="D Persistent")
            p.note("=== E. the longest row a table can ask for ===")
            if set_table((44950, 3050, 0, 0)):
                static(0, what="E")
            p.note("=== F. pulse-width staircase: tables N00 N00 N00 N00, N clock cycles per pulse ===")
            for n in (2, 3, 4, 5, 6, 8, 10, 15, 20, 40):
                if set_table((n * 100,) * 4):
                    static(0, what="F")
            p.note("=== G. one LED type lit (three dark types) ===")
            for t in ((200, 0, 0, 0), (0, 0, 0, 200), (0, 0, 0, 16000)):
                if set_table(t):
                    static(0, what="G")
            p.note("=== H. back to the standard table, then dark ===")
            set_table(STD)
            static(0, what="H")
            p.cmd("G31,0,0,0,0")
            time.sleep(0.5)
            end = parse(p.cmd("S"))
            problems.extend(faults(end, "end"))

            # ---- summary ----
            def out(line):
                print(line)
                log.write(line + "\n")

            out("")
            out("SUMMARY (static Persistent frames, 2 s each)")
            out("step table                      range level  ON cycles        row   20 x row  scan cyc avg/min/max     overhead  "
                "period avg/min/max  start-to-start avg  timeouts")
            ref = OVERHEAD
            for r in rows:
                if "scan_cyc" not in r or "period" not in r:
                    continue                             # already a problem (faults())
                over = r["scan_cyc"][0] - ROWS * r["row"]
                flag = ""
                if abs(over - ref) > TOL:
                    flag = "  <-- scan length off the model"
                    problems.append(f"{r['what']} {r['table']} range {r['range']} level {r['level']}: scan {r['scan_cyc'][0]} cycles, "
                                    f"model 20 x {r['row']} + {ref}")
                st = r.get("start", (0, 0.0, 0, 0))
                out(f"{r['what']:4s} {str(r['table']):26s} {r['range']:5d} {r['level']:5d}  {str(r['on']):16s} {r['row']:5d} {ROWS * r['row']:9d}  "
                    f"{r['scan_cyc'][0]:7d}/{r['scan_cyc'][1]}/{r['scan_cyc'][2]}  {over:6d}  "
                    f"{r['period'][0]}/{r['period'][1]}/{r['period'][2]}  {st[1]:9.3f} (max {st[2]}, gaps {st[3]})  {r.get('timeouts', ('?',))[0]}{flag}")
            overs = [r["scan_cyc"][0] - ROWS * r["row"] for r in rows if "scan_cyc" in r]
            if overs:
                out(f"overhead (scan cycles - 20 x row): {min(overs)} to {max(overs)} cycles a scan, {min(overs) / ROWS:.1f} to "
                    f"{max(overs) / ROWS:.1f} a row; flagged beyond {TOL} cycles from {OVERHEAD}")
            slow = [r for r in rows if "start" in r and r["start"][1] > 1002.0]
            for r in slow:
                out(f"NOTE: {r['table']} range {r['range']}: scan every {r['start'][1]:.1f} us, {1e6 / r['start'][1]:.0f} a second (the scan is "
                    f"{r['scan_cyc'][0] / CPU:.1f} us long)")
            out("")
            out("STREAMS (two frames in turn)")
            for r in streams:
                st = r.get("start", (0, 0.0, 0, 0))
                out(f"{r['what']:14s} {str(r['table']):26s} op 0x{r['op']:02X} range {r['range']} rate {r['rate']}: sent/late {r.get('gen')}, "
                    f"scans {r.get('frames', ('?',))[0]}, scan cyc {r.get('scan_cyc')}, period {r.get('period')}, "
                    f"build cyc {r.get('build')} ({r.get('changes', ('?',))[0]} changes), start-to-start avg {st[1]} max {st[2]} gaps {st[3]}, "
                    f"timeouts {r.get('timeouts', ('?',))[0]}")
            out("")
            out(f"row timeouts at the end: {end.get('timeouts')}")
            out(f"problems: {len(problems)}")
            for x in problems:
                out("  " + x)
            out(f"log: {path}")
        finally:
            p.shutdown()
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
