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

Two kinds of acquisition (as agreed with the 10-10 session, 10:00; the AD3 scope holds 32,768
samples a channel and re-arms about 130 times a second, about 30 MHz with the BNC adapter):

- **Shape and area (parts B and D): one edge per scope record, every line recorded.** Each trigger
  lights the next of the 20 rows, and the rows are at different distances from the detector, so two
  conditions can be compared only if both saw the same rows. As the 10-10 session runs it (agreed
  11:15): the AD3 output holds a steady level; when the scope reports armed, the script makes exactly
  one edge, takes the record, and returns the line (about 50 to 150 a second, timed by software). So
  edges sent = records got by construction, and with 2000 records every row is in the set 100
  times if the panel takes every edge (it did not: see below). Both counts are still logged; a difference voids the condition. Record: 125 MS/s, 8192
  samples (65.5 µs), the edge 250 samples (2 µs) in. The meta names the level the line rests at
  (`idle_level`) and says if the return edge can fall inside a record. Fallback if the panel needs
  regular edges: free-running 2 kHz with 2000 records taken at random (areas then carry about 5 %
  of sampling noise). **The scope cannot tell whether the panel took an edge.** In the first real record
  (A3, 11:17) 29 of 2000 edges lit no row and the same row was due again. The analysis therefore
  finds the row of every record from the repeating 20-row pattern, counts the edges that lit no
  row (or moved the panel on by two), and takes the area as the mean over the 20 rows of each
  row's own mean, so every row has the same weight however often it was seen. Where the row that
  was due is dark or dim, the record of a miss is known only to a few records, and a miss at the
  last record of a dark stretch is not seen at all: the count is a lower bound by that much. A set
  with fewer than 5 looks at a row (under about 100 records) gives the pulses but no area per row.
- **Timing (part C): several consecutive lines in one record.** The trigger runs free at the rate
  of the step. 25 MS/s, 32,768 samples (1.31 ms: 10 lines at 8 kHz, 41 at 32 kHz), the trigger
  point 250 samples (10 µs) in, the scope triggered on the trigger line, not on the light, dark
  records kept, **every record kept**. 500 records (5000 lines) for C1, C2 and each set of A4; 200
  records for the others. C6: streaming at 2 MS/s for 6.5 s (line LOW at 1 s, HIGH at 3 s, running
  again at 5 s; the times in `meta.events`).

## A. Start (5 to 10 minutes, with Michael)

| Step | What | Result |
|---|---|---|
| A0 | Panel read-back (`0x02`, `0xD6`) of all 20; `0x06` pages 1 and 2 of panel 3. **Go on only if panel 3 has no stored Triggered table and runs the derived one** (page 1 flags 0x09, byte [2] = 0, byte [11] = 0xFF, checksum 0x5790). Otherwise stop and tell the panel session: this plan would not restore a stored table | the baseline for the end |
| A1 | Triggered table = standard table: `0x07` action 0, flags 0, windows 7700 9900 16100 11300; the gate. Trigger 2 kHz for the alignment (A1 to A3). `0x32`, the block lit with all four types, level 15, range 0 | lit |
| A2 | Move the detector for the largest signal. Note the peak voltage and the noise of a dark record. Not saturated (below the detector's limit and the scope range) | peak / noise: says which dim steps can be read at all |
| A3 | Response of detector and scope: one-type frame yellow, level 15, range 0 (1073 ns pulses): the 90 to 10 % fall of a pulse | an upper limit of the chain's response. Pulses longer than about 3 x this are resolved in shape; shorter ones in area only |
| A4 | Dark baseline for part C, taken directly before C1 with the detector where it is: table as C1 (below), trigger 8 kHz, block all-off: **two** sets of 5000 lines, timing acquisition | the noise, how much of the trigger edge couples into channel 2, and how much two dark sets differ. The panel session sets the detection threshold for late light from these, and reports the smallest late pulse the setup could have seen |

## B. The single pulse of each LED type

Table as A1 (standard), `0x32`, shape acquisition (one edge per record).

| Step | What | Expected |
|---|---|---|
| B1 | One-type frame, **level 1**, range 0, each of the four types | one pulse per row. Electrical width 513, 660, 1073, 753 ns (violet, blue, yellow, orange-red). Violet starts the row; blue, yellow and orange-red follow about 0.53, 1.21 and 2.31 µs later. The light should be shorter than the electrical pulse by about the dead time of the type (39, 25, 26, 13 ns, so far only inferred from the sensor): does the light start late, rise slowly, or both? |
| B2 | One-type frame, **level 15**, range 0, each of the four types. Then all four types lit | 15 equal pulses, 3.08 µs apart, **the last one whole** (orange-red is the last pulse of the row: the one a late column word would cut). These are also the references for B3 and D. All four: the four pulses of a round follow each other, the row ends 46.3 µs after it started |
| B3 | One-type frame, level 15, each type, ranges 4, 5 and 6 (if A2 says the signal is enough; else ranges 2 and 4) | 15 pulses of 67 67 93 60 ns (range 4), 53 47 60 33 ns (range 5), 47 33 40 27 ns (range 6). **Area against B2, per type, one detector at one setting**: the direct check of 1/16, 1/32, 1/64 that the sensor could not give (its gain steps differ). If the scope range has to change, record one condition at both ranges |
| B4 | Optional: B1 at range 6 | the dimmest pulse there is. Probably below the noise of one record; the records lined up on the edge may show it |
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
| C2 | As C1, two frames sent in turn at about 190 a second (not a divisor of 8 kHz, so the frame change falls at every phase of a line): the block at level 15 and the same block at level 8 (`"levels": [15, 8]` in the meta). Once more with the one-type frame orange-red | as C1. A frame change may cost lines (an earlier run lost light here): skipped lines are counted and reported apart from late light. Orange-red: the last pulse whole in every lit row |
| C3 | Table TB (2000 2300 3500 2400, sum 10.2 µs), falling. Then the standard table (sum 45 µs) | the last light moves with the table: row 11.47 µs, then 46.27 µs |
| C4 | Table TB, **rising** (`0x07` flags 1); the gate must show the edge | first light after the **rising** edge: 31 µs (the HIGH time) before where it was in C3. Open since 5s (setting and light level were confirmed, the edge the light follows was not) |
| C5 | Standard table, falling, trigger 32 kHz (period 31 µs, shorter than the 46 µs row). Each record at least four periods long | a whole row on every second edge. The light does run past the next edge: the firmware does not cut a row, the host must choose a table that fits |
| C6 | Derived windows, falling, 8 kHz, all four types lit. **One continuous record** (1 MS/s or more, not triggered by the line) across: running, trigger held LOW 2 s, held HIGH 2 s, running again | dark while the line is held at either level, from the first missing falling edge; lit again with the first falling edge |
| C7 | Optional: C1 at ranges 2 and 4, at 125 MS/s (two lines a record): at 25 MS/s the pulses of range 4 are under three samples and can be missed | the row gets shorter with the range (6.17 µs, 3.67 µs): light ends earlier, never later |

Rows far from the detector can be below the threshold, so a dark line is not yet a skipped line.
The analysis counts as skipped a dark line between two bright ones (the rows follow each other,
so the neighbors of a bright row are not dark), and judges the length of a row only on bright
rows; a late end counts on every row.

With two gray levels in turn (C2) a row is lit for 16.2 or 8.6 µs. Each row is given the level
whose **model** length is nearest and is then checked three ways that do not learn from the rows
themselves: its length against the model of that level (a row between the two fits no level), the
count of separate pulses against the level (one-type frames only: with all four types lit the
pulses run into each other at 25 MS/s and are not counted), and its neighbors (the frame changes
every 40 lines or so, so a row whose level differs from both neighbors is odd). A level that is
declared and never seen, or seen in under 5 % of the bright rows, is reported: the frames did not
alternate. What stays open: a level 15 row cut to exactly the length of level 8 is found only
where it has two bright neighbors in its record (not the first or last line of a record, not next
to a dim row, not at a frame change); the report gives the number of rows that had the check. C1
(one level) has no such gap. A condition that should be lit and shows no light at all is void: it
says nothing about late light.

What part C can and cannot show: a row at the wrong time at level 15 is as high as the rows at the
right time and will be seen. Light below the threshold of A4 is not seen, conditions that were not
run are not covered. No late light in 5000 lines puts the rate below about 0.06 % (95 %) only for
the lines whose rows the detector sees well, and only if the lines are independent; it is a
characterization, not a proof of zero.

## D. Gray level and window length

`0x32`, one-type frame **yellow** (the longest pulse), shape acquisition (one edge per record, 65.5 µs records).
Reference: B2 yellow.

| Step | What | Expected |
|---|---|---|
| D1 | Standard table, range 0, levels 1, 4, 8 (15 is B2). Optional: the same with all four types lit, for the picture of a whole row | 1, 4, 8, 15 pulses, **all the same width** (1073 ns), 3.08 µs apart, from the start of the row. The level is the number of pulses. The row takes 46.3 µs at every level (the unlit rounds still take their time). Area in proportion to the level |
| D2 | Level 15, range 0, two more tables: half (3850 4950 8050 5650) and derived (2567 3300 5367 3767) | always 15 pulses; the width is a 15th of the window: 1073, 540, 360 ns; the row is the table sum + 1.3 µs: 46.3, 24.0, 16.4 µs. The window sets the pulse width and the row length |
| D3 | Standard table, level 15, ranges 1 and 4 (optional: 2) | always 15 pulses; width 547 and 93 ns (287); row 24.4 and 5.6 µs (13.8). The range shortens the pulse so that the **light** halves, so it keeps the dead time: range 1 is 547 ns where half the window gives 540 ns (before rounding to a clock cycle of 6.7 ns: 550 against 537, half the dead time apart) |
| D4 | The comparison (no new record for yellow): area of D3 range 1 and of D2 half table, both against B2. Optional: both with the one-type frame violet (273 against 260 ns), against B2 violet | model (the dead time is lost once per pulse; pulses rounded to a clock cycle): range 1 0.497 for yellow and 0.494 for violet; half table 0.491 for yellow and 0.466 for violet. The violet pair is the one that can show the difference |

## End: shut down always; restore only what this session changed

Always, also after a stop or a failed step: the shutdown of `overnight-panel-test-plan-2026-12-20.md`
(trigger LOW, all-off, 6 s, all-off, a reply from every panel), and the panel read-back of all 20
against A0 (panel 3: scan faults 0); the sensor dark if the AS7341 was not moved.

**Only if A0 passed** (no stored Triggered table on panel 3) **and a `0x07` was sent:** `0x07`
action 2 on panel 3 (back to the derived table and the falling edge; wait and read again if the
first read-back does not answer, as in RG21), then `0x06` pages 1 and 2 (flags 0x09, byte [2] = 0,
checksum 0x5790). If A0 stopped because a stored table exists, send no `0x07` at all: action 2
would delete that table. No other session sends `0x05` or `0x07` to the arena during the run.

## Order, and if time is short

Agreed order: A0 to A3, B2, B1, A4, C1, C4, C3, D1, D2, D3; then C2, C5, C6, B3, B5; the end
sequence. The first group is the short list (about 20 conditions at about 1.5 minutes each, after
15 minutes of setup: 45 to 60 minutes with Michael; the whole plan about 2 hours). The end sequence
runs in every case.

**Before any of it (10-10 session, 10:00):** the arena controller was reflashed at about 08:30 with
a build that has neither the raw panel command nor the page reads this plan needs. The run waits
for the controller to be reflashed with the 10-10 session's bench build, which needs Michael's OK
in that session's window. The acquisition script is new (scope and trigger output in one process)
and untested until the rig is back: 10 to 15 minutes of shakedown first.

## Not in this session

The PW steps (pulse width one clock cycle at a time); the electrical pulse at a column pin; Gated;
the AS7341 runs of the bench request; ranges 5 and 6 on another panel; v0.4 panels.

## Data

One `.npz` per condition, `pd_<step>_<label>.npz`, in the 10-10 session's durable folder, copies in
the notes folder `panel-dim-test-images/`:

- `trig`, `det`: int16 [records, samples] (C6: one long record each)
- `trig_scale`, `trig_offset`, `det_scale`, `det_offset`: volts = counts x scale + offset
- `fs_hz`; `pre_s` (time from the first sample to the trigger point)
- `t_host`: host time of each record
- `meta`: one JSON object as a string: `schema` (1), `step`, `label`, `kind` (`shape`, `timing` or
  `stream`), `command`, `table` (four numbers), `flags`, `range`, `level`, `frame` (the type names
  lit: violet, blue, yellow, orange-red; none named = all four), `light_triggered` (true for B5),
  `trigger_hz` and duty, `edges_sent`, `records_got`, `detector` (model and setting), `det_range_v`
  and `trig_range_v` (scope ranges), sensor moved or not, the page 1 bytes read at the gate, time.
  Where they apply: `levels` (a list of the gray levels the frames show in turn, C2: `[15, 8]`;
  `level` stays the brightest), `idle_level` (shape records: the level the trigger line rests at),
  `events` (C6: the times the line was held and released), `dark` (true for a dark set that is
  not step A4: without it a timing condition with no light is void)
- `det_last_volts` (optional): the last record of `det` (C6: its last samples) in volts as the scope gave it. The analysis
  compares it with counts x scale + offset and rejects the file if they differ by more than two
  counts or if a value is not a number

As the files of run 1 (2026-12-21 11:18) were written, and what the analysis accepts: `table` as a
name (`std`, `half`, `derived`, `TB`) with `windows` as the four numbers; `level` holding the scope's
trigger level (the gray level is then taken from `gray_level` if given, else from `_L<n>_` in the
label, else from `pd_index.jsonl`); `levels: null`; `trigger_line_recorded: false` with
`first_falling_sample`, `first_rising_sample`, `period_samples` (timing) or the edge at the trigger
point (shape); `records_random: true` for shape records not taken one edge at a time. For the next
run: `gray_level` for the level and another key for the scope's trigger level.

Write each file under another name and rename it when it is complete, so a half-written file is
never read.

Plus `pd_index.jsonl` (the meta of every condition in the order run), the console log and the
acquisition script. The panel session computes every number from the raw records
(`pd_analysis.py`) and makes the figures. `pd_synth_test.py` checks that analysis on synthetic
records with planted faults (a late row, a skipped line, a cut or missing last pulse in one row
and in every row, a row cut to another level's length, a declared level that never shows, light
while the trigger is held, a glitch on the trigger line, a wrong scale, a lost record); it says
nothing about the panel. Since run 1 it also holds sets in the format of that run (trigger line not
recorded, records cut short, the rising-edge trigger place, lines that light one LED row only, a
detector as slow as the PDA100A2, edges that light no row). Keep the words of
`frame` in the meta to the type names (violet, blue, yellow, orange-red; none named = all four).

## Run 1 (2026-12-21, 11:18 to 11:33): what it showed about the method, and what to change

Results: `dim-scan-2026-12-20.md` section 5w; numbers in `pd-results-2026-12-21/`.

1. **The trigger line was not on the scope** (the scope was started by the generator; channel 1 was
   open). Every edge time is a computed one. Next run: the trigger line on scope channel 1 for
   every record, as this plan says, at least for C1, C4 and one shape set.
2. **Half of the timing records are cut short.** The capture loop arms the scope, then stops the
   generator of the record before; the scope starts on the old train, which stops within the
   record. Seen as: no light after the first fifth of the record, never two in a row, finished
   1.7 to 1.8 ms sooner on the host clock. The analysis leaves these records out and says so.
   Next run: stop the generator and wait before the scope is armed.
3. **Rising edge (C4):** with the scope's condition on "rise" its trigger sits at the start of a
   generator period, not in the middle, so the computed edge places were half a period off. The
   analysis moves them when the light says so, and says so.
4. **The first edge after a pause lit no row in 1.6 % of the single-edge records** (and in four
   timing records); in the second run (12:07, detector at 0 dB, records 10.4 ms apart instead of
   11.6 ms) in 11.6 %. So the rate follows the timing of the edges. With the trigger line recorded the next run shows whose edges these are. To
   check the likely cause (the 1 ms wait in `Display::update()`): the same shape set with the
   trigger line free-running at 2 kHz between the records.
5. **The detector** (PDA100A2 at the gain used, 0.26 us rise and fall) shows the pulses of range 0
   and 1 and of the half and derived tables; at ranges 4 to 6 only the area. A lower gain step is
   faster: worth one shape set at range 4 if the light allows. Note the gain switch as read.
6. **Not taken and still wanted:** level 1 at ranges 5 and 6; C7 (ranges 2 and 4 in Triggered);
   Gated.
