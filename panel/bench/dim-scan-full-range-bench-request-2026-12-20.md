# Counted pulses at full brightness against the normal (BCM) scan: bench request (2026-12-20)

From the panel dim-scan session. Michael asked whether a "range" setting could replace the duty byte and
whether the BCM scan could then be retired. That depends on one thing nobody has measured: the counted-pulse
scan at full brightness. The widest table measured so far (453 580 940 660) gave 0.87 N.

No flash and no new image: panels 1 to 10 already run the per-frame image, and the table is set at run time.
Lower priority than the v0.4 calibration; run it when the bench is free.

Table for this run: **513 660 1073 753** (each v0.5 window / 15, so level 15 lights each LED type for its
whole window, as the normal scan does). Sum 2999 ns, inside the row budget. If the panel refuses it (PE05),
report that and use 500 647 1053 740.

Panel 3 only lit, the other 19 blocks dark `0x30`, Persistent, duty 255, unless stated. Counters of all 20
panels before and after each step. Supply current logged.

| Step | Scan | Frame | Expected |
|---|---|---|---|
| F1. normal reference | mode 1 standard | `0x30`, levels 15, 12, 8, 4, 2, 1 | N and the normal gray scale (level 4, 2, 1 read +1.6, +1.9, +0.5 % in the arena run) |
| F2. counted, full range | mode 0: 513 660 1073 753 | `0x34`, levels 15, 12, 8, 4, 2, 1 | level 15 between 0.95 N and N (predicted, not measured); levels proportional within 1 % |
| F3. normal, one type | mode 1: `7700 0 0 0`, `0 9900 0 0`, `0 0 16100 0`, `0 0 0 11300` | `0x30`, level 15 | as K1 |
| F3b. **standard table back** | mode 1: 7700 9900 16100 11300, read back | none | F3 leaves the normal scan at `0 0 0 11300`; without this step every later `0x30` frame (F5, F6) would light yellow-orange only |
| F4. counted, one type | mode 0: `513 0 0 0`, `0 660 0 0`, `0 0 1073 0`, `0 0 0 753` | `0x34`, level 15 | F4 / F3 per type: the color balance at full range (violet predicted lowest, about 0.96) |
| F5. One-shot 200 Hz and 400 Hz | mode 0: 513 660 1073 753 | `0x34` and `0x30`, level 15 and 1, display mode 0 | each 0.207 and 0.414 of its Persistent value; counters unchanged |

## Range ladder (added after Michael's "Can we test this?")

The idea under test: a frame's brightness is a **range number**, one factor of 2 per step, and each range is
one calibrated dim table (ranges 0 to 4) or the last table at a lower row density (ranges 5 and 6). All of it
can be measured on the current image, because the table is set at run time. Tables 1 to 3 are computed from
today's one-type data (lit time wanted plus the time each LED type loses at that width); they are a first
pass and I expect to correct some by one clock step.

| Range | Target | Dim table (ns) | Duty | Already measured |
|---|---|---|---|---|
| 0 | N | 513 660 1073 753 | 255 | no (steps F2, F4) |
| 1 | N / 2 | 287 347 547 380 | 255 | no |
| 2 | N / 4 | 160 180 280 193 | 255 | no |
| 3 | N / 8 | 100 107 153 100 | 255 | no |
| 4 | N / 15.3 | 73 67 93 60 | 255 | yes (K3, M, A5) |
| 5 | N / 30.5 | 73 67 93 60 | 128 | yes (R1) |
| 6 | N / 61 | 73 67 93 60 | 64 | no |

For ranges 1, 2 and 3, panel 3 only, Persistent, `0x34`:

- L1. All four types, levels 15 and 1.
- L2. One type at a time, level 15: the table with the other three values 0 (for range 1: `287 0 0 0`,
  `0 347 0 0`, `0 0 547 0`, `0 0 0 380`), against the normal one-type readings of F3.

For range 6: table 73 67 93 60, duty 64, levels 15 and 1.

Read-back after every table set as before. From L2 I compute each type's error and send corrected tables;
one more pass of L1 / L2 with those closes it.

## Second pass, on the 60-plane image (added after run 1 on the 75-plane image)

Run 1 (`dim-range_20261220_run1.csv`) put every range within 1.4 % of its target and every LED type within
4 %. Corrected tables, one or two clock steps:

| Range | Table for the second pass | Change |
|---|---|---|
| 0 | 533 660 1060 747 | violet +3 steps, green -2, yellow-orange -1 |
| 1 | 287 347 533 380 | green -2 steps |
| 2 | 160 180 280 193 | none |
| 3 | 100 107 147 100 | green -1 step |

Steps as in the first pass (F2, F4 with the range 0 table; L1, L2 for ranges 1 to 3), plus:

- F6e. The frame-change test of F6b / F6c with a **short** table: 73 67 93 60, `0x34`, Persistent, the two
  split patterns in turn at 200 and 400 /s, against their static readings. Expected: the same loss per frame
  as with the full-range table (the rebuild is done outside the padded period, whatever the row length).
- Please read each streamed point twice; run 1 had one sensor frame per point.

## F6. Cost of changing frames (the open risk of 75 planes per row)

Identical frames in a row are not rebuilt, so this needs two different frames with the same light on the
sensor: the split pattern of the arena run and its complement (lit where (row // 2 + column // 4) % 2 is 0,
and where it is 1), level 15.

| Step | Stream | Read |
|---|---|---|
| F6a | static: each of the two patterns alone, Persistent, `0x30`, then `0x34` (table 513 660 1073 753) | the two references per scan |
| F6b | the two patterns in turn at 200 /s and at 400 /s, Persistent, `0x30` | light against the mean of the two static readings |
| F6c | the same, `0x34` | the same |
| F6d | the same two streams in One-shot (display mode 0) at 200 /s and 400 /s, `0x30` and `0x34` | light against rate x static; counters (frames skipped, queue drops) |

If rebuilding a frame costs scan periods, the Persistent light in F6b / F6c falls below the static mean by
that share, and it falls more for `0x34` (75 planes) than for `0x30` (16). That ratio is the number I need.

## Afterwards

Mode 0 with 53 40 53 33, then mode 1 with 7700 9900 16100 11300, on panel 3 (and any other panel touched),
each read back; display stopped; no erase.
