# Photodetector session, limited: single pulses, Triggered timing, level against window (2026-12-21)

For the 10-10 arena session and Michael at the bench. From the panel dim-scan session.

Michael, 2026-12-21: "we will do a limited photo detector measurement today. [...] I am most curious
about looking at the single pulses for each LED type and also comparing checking that the trigger mode
works as we expect it to, and that no light will come after the configured time interval. And just
some measurements to clarify for me how the interaction between the intensity level and the window
length work."

This plan replaces the PD steps of `floor2-bench-request-2026-12-21.md` for today. The PW steps
(light against pulse width, one clock cycle at a time) are not in it.

**Nothing is flashed and nothing is stored.** Panel 3 stays on `floor2`, the other 19 on `range2`.
Tables are set with `0x07` action 0 only (session, not stored). This note is not an OK for
anything; it asks for bench time. Expected numbers: `pd_plan_expected.py` (the arithmetic of
`Scan::unit_on_cycles` and `Scan::row_cycles`).

## What each of the three questions needs

| Question | Measurement | Part |
|---|---|---|
| The single pulse of each LED type | One LED type lit, gray level 1: one pulse per row. Width, shape, delay of the light | B |
| Triggered works as expected, no light after the interval | Light against the trigger edge over thousands of consecutive lines: first light, last light, nothing in the rest of the line period, nothing while the trigger is held | C |
| How gray level and window length work together | One row on the scope at levels 1, 4, 8, 15, at three tables and at ranges 0, 1, 4 | D |

## Setup

Triggered mode is the scope setup for all three: one row starts on each trigger edge, so the
electrical trigger is the time zero, and the Triggered table can be any table the panel accepts
(also the standard one). B5 ties it to Persistent and One-shot.

- **Panel:** arena panel 3 (v0.5, `floor2`, flashed and verified 07:15, 0xACB495AB). The page 2
  checksum does not tell `floor2` from `range2`; B3 does (ranges 5 and 6 are dark on `range2`). If
  the detector fits next to the AS7341, leave the sensor where it is. If the sensor has to move, log
  it: every AS7341 reference of this morning then ends.
- **Frames:** only panel 3 is lit, and on it only a block around the detector (ten rows or more, the
  columns under the detector); the other 19 panels are all-off in every frame. The arena runs from
  USB-C, and C5 would otherwise be close to all-on. "One-type frame" = in that block only the LEDs
  of one type lit (type = 2 x (row % 2) + (col % 2): violet, blue, yellow, orange-red).
- **Trigger:** the AD3 output on the trigger input, as in the earlier Triggered runs, 25 % HIGH (the
  two edges are then far apart: 31 µs at 8 kHz).
- **Scope:** channel 1 = the trigger line, channel 2 = the detector. The AD3 scope (125 MS/s, 8 ns a
  sample) is enough for parts C and D and for the pulses of ranges 0 to 3 in part B. Pulses of
  ranges 4 to 6 (27 to 93 ns) get 3 to 12 samples: area only, from many records (the panel clock
  and the scope clock are not locked, so the records sample the pulse at every phase), no shape. A
  faster bench scope, if one is at hand, is better for part B; then save its traces as files.
- **Detector:** amplified photodiode, bandwidth setting as high as the signal allows, one gain
  setting for the whole session if possible (log every change). Coax into the scope, terminated as
  the detector's manual says. Not the flying leads. Dark room or a shielded detector.
- **Single records, not averages.** The time from the edge to the first light is expected to move
  from row to row, so an averaged trace smears the pulses. The panel session lines the records up.
- **Before any acquisition, a gate:** change a Triggered table only with an all-off frame showing
  and no frames being sent; then read `0x06` page 1 of panel 3 and go on only if the reply is
  valid and shows the applied bit, the windows and the edge that were sent. Otherwise stop. Log the
  page.
- **Log for every condition:** command, table, flags, range, level, frame, trigger rate and duty,
  scope range and sample rate, detector setting, number of records taken and lost, file name.

Two kinds of acquisition:

- **Shape and area (parts B and D), trigger 2 kHz.** Each trigger lights the next of the 20 rows,
  and the rows are at different distances from the detector, so two conditions can be compared only
  if both saw the same rows. Either (a) the scope triggers once per 20 lines (a second AD3 output at
  a 20th of the trigger rate, its phase stepped until the record shows the brightest row): 200
  records, all of one row; or (b) the scope triggers on every line: 2000 records. Say which. With
  (a), check at the end of each condition that the record still shows the same row; a change is a
  result (an edge was missed or counted twice). Record length: 2 µs before the edge to the end of
  the row plus 20 %.
- **Timing (part C).** Records as long as the scope buffer allows at 25 MS/s or more, so that one
  record holds several **consecutive** lines; the scope triggers on the trigger line, not on the
  light, and dark records are kept. **Keep every record** (about 60 MB per 5000 lines at 25 MS/s).
  5000 lines for C1 and C2, 2000 for the others.

## A. Start (5 to 10 minutes, with Michael)

| Step | What | Result |
|---|---|---|
| A0 | Panel read-back (`0x02`, `0xD6`) of all 20; `0x06` pages 1 and 2 of panel 3. **Go on only if panel 3 has no stored Triggered table and runs the derived one** (page 1 flags 0x09, byte [2] = 0, byte [11] = 0xFF, checksum 0x5790). Otherwise stop and tell the panel session: this plan would not restore a stored table | the baseline for the end |
| A1 | Triggered table = standard table: `0x07` action 0, flags 0, windows 7700 9900 16100 11300; the gate. Trigger 2 kHz. `0x32`, the block lit with all four types, level 15, range 0 | lit |
| A2 | Move the detector for the largest signal. Note the peak voltage and the noise of a dark record. Not saturated (below the detector's limit and the scope range) | peak / noise: says which dim steps can be read at all |
| A3 | Response of detector and scope: one-type frame yellow, level 15, range 0 (1073 ns pulses): the 90 to 10 % fall of a pulse | an upper limit of the chain's response. Pulses longer than about 3 x this are resolved in shape; shorter ones in area only |
| A4 | Dark baseline for part C: table as C1 (below), trigger 8 kHz, block all-off: **two** sets of 5000 lines, timing acquisition | the noise, how much of the trigger edge couples into channel 2, and how much two dark sets differ. The panel session sets the detection threshold for late light from these, and reports the smallest late pulse the setup could have seen |

## B. The single pulse of each LED type

Table as A1 (standard), trigger 2 kHz, `0x32`, shape acquisition.

| Step | What | Expected |
|---|---|---|
| B1 | One-type frame, **level 1**, range 0, each of the four types | one pulse per row. Electrical width 513, 660, 1073, 753 ns (violet, blue, yellow, orange-red). Violet starts the row; blue, yellow and orange-red follow about 0.53, 1.21 and 2.31 µs later. The light should be shorter than the electrical pulse by about the dead time of the type (39, 25, 26, 13 ns, so far only inferred from the sensor): does the light start late, rise slowly, or both? |
| B2 | One-type frame, **level 15**, range 0, each of the four types. Then all four types lit | 15 equal pulses, 3.08 µs apart, **the last one whole** (orange-red is the last pulse of the row: the one a late column word would cut). These are also the references for B3 and D. All four: the four pulses of a round follow each other, the row ends 46.3 µs after it started |
| B3 | One-type frame, level 15, each type, ranges 4, 5 and 6 (if A2 says the signal is enough; else ranges 2 and 4) | 15 pulses of 67 67 93 60 ns (range 4), 53 47 60 33 ns (range 5), 47 33 40 27 ns (range 6). **Area against B2, per type, one detector at one setting**: the direct check of 1/16, 1/32, 1/64 that the sensor could not give (its gain steps differ). If the scope range has to change, record one condition at both ranges |
| B4 | Optional: B1 at range 6 | the dimmest pulse there is. Probably below the noise of one record; 200 records lined up on the edge may show it |
| B5 | The tie to the modes experiments use: Persistent `0x31`, one-type frame yellow, level 15, range 0, the scope triggered on the detector signal. Then One-shot `0x30` at 200 a second, the same frame | the same 15 pulses of 1073 ns, 3.08 µs apart, as B2. Persistent: the 20 rows follow each other and the scan repeats every 1000 µs. One-shot: one scan per frame, 5 ms apart |

## C. Triggered timing: where the light is in the line period

What the firmware does, to check: a row starts a short time after the configured edge (an
estimate, not a guarantee: 0.9 µs on a prototype, about 2 µs from an earlier arena scope note; the
panel polls the line); the row is the table sum plus about 1.3 µs; an edge that comes while a row
runs is not seen (that line is skipped, the running row is not cut); with the line held at one
level the panel is dark. **So the last light of a line is at edge + latency + row length, not at
edge + table sum,** and nothing in the firmware ends a row at a deadline.

The result of each step is absolute: **the latest light after the edge** (and the earliest), over
all lines, with the number of lines seen, lit and skipped. No gap length has been named for a
pass, so the report gives the smallest gap that would have held all the light, and the margin
against 18 µs for the derived table. Timing acquisition; the derived table is set by its windows
(`0x07` action 0, flags 0, 2567 3300 5367 3767: the same pulses, 26 33 54 38 cycles), not by an
erase.

| Step | What | Expected |
|---|---|---|
| C1 | Derived windows. Trigger 8 kHz. `0x32`, all four types lit, level 15, range 0 | first light 1 to 2 µs after the **falling** edge (distribution reported); row 16.37 µs, so last light about 17.4 to 18.4 µs after the edge; a row on every line; no light above the A4 threshold in the rest of the 125 µs period |
| C2 | As C1, two different frames sent in turn at about 190 a second (not a divisor of 8 kHz, so the frame change falls at every phase of a line). Once more with the one-type frame orange-red | as C1. A frame change may cost lines (an earlier run lost light here): skipped lines are counted and reported apart from late light. Orange-red: the last pulse whole in every lit row |
| C3 | Table TB (2000 2300 3500 2400, sum 10.2 µs), falling. Then the standard table (sum 45 µs) | the last light moves with the table: row 11.47 µs, then 46.27 µs |
| C4 | Table TB, **rising** (`0x07` flags 1); the gate must show the edge | first light after the **rising** edge: 31 µs (the HIGH time) before where it was in C3. Open since 5s (setting and light level were confirmed, the edge the light follows was not) |
| C5 | Standard table, falling, trigger 32 kHz (period 31 µs, shorter than the 46 µs row). Each record at least four periods long | a whole row on every second edge. The light does run past the next edge: the firmware does not cut a row, the host must choose a table that fits |
| C6 | Derived windows, falling, 8 kHz, all four types lit. **One continuous record** (1 MS/s or more, not triggered by the line) across: running, trigger held LOW 2 s, held HIGH 2 s, running again | dark while the line is held at either level, from the first missing falling edge; lit again with the first falling edge |
| C7 | Optional: C1 at ranges 2 and 4 | the row gets shorter with the range (6.17 µs, 3.67 µs): light ends earlier, never later |

What part C can and cannot show: a row at the wrong time at level 15 is as high as the rows at the
right time and will be seen. Light below the threshold of A4 is not seen, conditions that were not
run are not covered, and no late light in 5000 lines puts the rate below about 0.06 % of lines (95 %),
not at zero.

## D. Gray level and window length

Trigger 2 kHz, `0x32`, one-type frame **yellow** (the longest pulse), shape acquisition, one record
length that holds the whole 46 µs row for every step. Reference: B2 yellow.

| Step | What | Expected |
|---|---|---|
| D1 | Standard table, range 0, levels 1, 4, 8 (15 is B2). Optional: the same with all four types lit, for the picture of a whole row | 1, 4, 8, 15 pulses, **all the same width** (1073 ns), 3.08 µs apart, from the start of the row. The level is the number of pulses. The row takes 46.3 µs at every level (the unlit rounds still take their time). Area in proportion to the level |
| D2 | Level 15, range 0, two more tables: half (3850 4950 8050 5650) and derived (2567 3300 5367 3767) | always 15 pulses; the width is a 15th of the window: 1073, 540, 360 ns; the row is the table sum + 1.3 µs: 46.3, 24.0, 16.4 µs. The window sets the pulse width and the row length |
| D3 | Standard table, level 15, ranges 1 and 4 (optional: 2) | always 15 pulses; width 547 and 93 ns (287); row 24.4 and 5.6 µs (13.8). The range shortens the pulse so that the **light** halves, so it keeps the dead time: range 1 is 547 ns where half the window gives 540 ns (before rounding to a clock cycle of 6.7 ns: 550 against 537, half the dead time apart) |
| D4 | The comparison (no new record for yellow): area of D3 range 1 and of D2 half table, both against B2. Optional: both with the one-type frame violet (273 against 260 ns), against B2 violet | model (the dead time is lost once per pulse; pulses rounded to a clock cycle): range 1 0.497 for yellow and 0.494 for violet; half table 0.491 for yellow and 0.466 for violet. The violet pair is the one that can show the difference |

## End: restore and read back. Always, also after a stop or a failed step

The shutdown of `overnight-panel-test-plan-2026-12-20.md` (trigger LOW, all-off, 6 s, all-off, a
reply from every panel). Then `0x07` action 2 on panel 3 (back to the derived table and the falling
edge; A0 made sure there is no stored table to lose; wait and read again if the first read-back
does not answer, as in RG21); `0x06` pages 1 and 2 (flags 0x09, byte [2] = 0, checksum 0x5790);
panel read-back of all 20 against A0 (panel 3: scan faults 0); the sensor dark if the AS7341 was
not moved.

## If time is short

A, then B1, B2, C1, C2 (first half), C3, C4, D1, D2, D3: about 20 conditions. Then the end
sequence. Everything else is second.

## Not in this session

The PW steps (pulse width one clock cycle at a time); the electrical pulse at a column pin; Gated;
the AS7341 runs of the bench request; ranges 5 and 6 on another panel; v0.4 panels.

## Data

Records, logs and the acquisition script in the 10-10 session's durable folder, copies in the notes
folder `panel-dim-test-images/`. Raw samples (volts and time, both channels), not screenshots only.
The panel session computes every number from the raw records, keeps the analysis script with them,
and makes the figures.
