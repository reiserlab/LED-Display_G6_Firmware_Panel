#!/usr/bin/env python3
"""Expected pulse widths and row lengths for photodetector-plan-2026-12-21.md.

The arithmetic of Scan::unit_on_cycles and Scan::row_cycles (panel/src/scan_logic.h) for the
floor2 column program: a lit plane takes its ON cycles + 3, a dark bank's plane 5, a row 10 more.
150 MHz clock, v0.5 dead times. Prints, per table and range: the four unit pulses (cycles and ns),
the start of each type's pulse inside a round (taking the lit time first in a plane), the round and
the row.

    python3 pd_plan_expected.py
"""
DEAD_NS = (39, 25, 26, 13)      # violet, blue, yellow, orange-red (v0.5)
ROUNDS = 15
CYCLES_PER_US = 150
MIN_ON = 2

TABLES = {
    "standard": (7700, 9900, 16100, 11300),
    "half":     (3850, 4950, 8050, 5650),
    "derived":  (2567, 3300, 5367, 3767),   # standard / 3, as page 1 reports it
    "TB":       (2000, 2300, 3500, 2400),
}


def unit_on_cycles(window_ns, dead_ns, rng):
    if window_ns == 0:
        return 0
    dead = dead_ns * ROUNDS
    on = (dead << rng) + (window_ns - dead) if window_ns > dead else (window_ns << rng)
    den = (1000 * ROUNDS) << rng
    return max((on * CYCLES_PER_US + den // 2) // den, MIN_ON)


def row_cycles(units):
    return ROUNDS * sum((u + 3) if u else 5 for u in units) + 10


def main():
    for name, table in TABLES.items():
        print(f"{name} {table}  sum {sum(table) / 1000:.2f} us")
        for rng in range(7):
            units = [unit_on_cycles(w, d, rng) for w, d in zip(table, DEAD_NS)]
            starts, at = [], 0
            for u in units:
                starts.append(round(at * 1000 / CYCLES_PER_US))
                at += u + 3
            ns = [round(u * 1000 / CYCLES_PER_US, 1) for u in units]
            print(f"  range {rng}: cycles {units}  ns {ns}  starts_ns {starts}  "
                  f"round {at / CYCLES_PER_US:.3f} us  row {row_cycles(units) / CYCLES_PER_US:.2f} us")
        # light of range 1 and of the half-window pulse against range 0 (dead time lost per pulse)
        if name == "standard":
            half = TABLES["half"]
            for k, label in enumerate(("violet", "blue", "yellow", "orange-red")):
                full = unit_on_cycles(table[k], DEAD_NS[k], 0) * 1000 / CYCLES_PER_US - DEAD_NS[k]
                r1 = unit_on_cycles(table[k], DEAD_NS[k], 1) * 1000 / CYCLES_PER_US - DEAD_NS[k]
                hw = unit_on_cycles(half[k], DEAD_NS[k], 0) * 1000 / CYCLES_PER_US - DEAD_NS[k]
                print(f"  {label}: range 1 / range 0 = {r1 / full:.3f}, half table / standard = {hw / full:.3f}")


if __name__ == "__main__":
    main()
