# Dim scan, per-frame image: full-arena bench request for the 10-10 arena (2026-12-20)

From the panel dim-scan session, at Michael's request ("Can we test on full arena now?"). This follows the
panel 3 run of the per-frame image (`dim-perframe-bench-results-2026-12-20.md`, run 2). Design and the panel 3
numbers: `dim-scan-2026-12-20.md`, sections 4a and 5e.

Goal: show that all 20 panels take dim frames together: no error pattern, no lost frame, the same dimming
factor on the other panels as on panel 3, and a moving pattern that looks right. The light table of panel 3 is
not repeated.

## Before anything is flashed

Stop and report if a step fails.

1. **Panel revision.** The image is for v0.5 panels only (v0.5 layout and window table are built in). Read the
   revision of all 20 panels. Flash only v0.5 panels. If any panel is not v0.5, say which and do not flash it;
   the run then keeps sending that panel `0x30` family blocks.
2. **Way back.** Record the image each panel has now (name, size, CRC) so that it can be put back.
3. **Michael's OK in your window** for flashing the other panels with `bankon-v05-dim-perframe.bin`
   (145976 bytes, CRC32 0x8DAF8E22, in `panel-dim-test-images/`). His earlier OK was for panel 3. Please ask
   him in the same question whether the panels keep this image afterwards or go back (see "Afterwards").
4. Flash, verify each panel, then read on each panel: page 0 (mode 1, 7700 9900 16100 11300,
   `(flags & 0xC1) == 0x01`) and the `0x02` counters (queue drops, errors shown, frames skipped, scan faults).

## Rules for this run

- Supply is USB-C, 5 V / 5 A: **no normal frame above level 1 on all 20 panels**. The full nominal reference N
  is panel 3 alone, the other 19 blocks dark, as in run 2.
- The frame family is per block. "All dim" = all 20 blocks `0x34` family. "Panel 3 only" = panel 3 lit, the
  other 19 blocks dark `0x30` family.
- A dim table set must be read back on **every** panel (`(flags & 0xC1) == 0x41`, values as sent). If `0xDD`
  reaches one panel per call, call it for each panel.
- Read the `0x02` counters of all 20 panels before the first step and after every step. Any change in errors
  shown, frames skipped, queue drops or scan faults on any panel is a finding: report panel and step.
- Sensor on panel 3, VIS lit minus dark, color channels logged, longest integration for dim points. If the
  bench reads the arena supply current, log it for every point.

## Steps

Uniform Gray_16 frames, Persistent (display mode 1), duty 255, unless stated.

| Step | Dim table | Frame | Levels | Expected |
|---|---|---|---|---|
| A1. reference | default | panel 3 only, `0x30` | 15, 1 | N and N / 14.9, as run 2 |
| A2. dim, panel 3 only | default (no table set since boot) | panel 3 only, `0x34` | 15, 1 | N / 37.9 and N / 573, as run 2 |
| A3. normal, all 20 | default | all `0x30` | 1 | A1 level 1 x (1 + s): s is the light from the other panels on the sensor |
| A4. dim, all 20, default table | default (no table set since boot) | all `0x34` | 15, 1 | A2 x (1 + s), **the same s as A3**, if the other panels dim by the same factor as panel 3 |
| A5. table 73 67 93 60 on all 20 | mode 0: 73 67 93 60 | panel 3 only `0x34`, then all `0x34` | 15, 1 | N / 15.3 and N / 230 for panel 3 only; all 20 again x (1 + s) |
| A6. One-shot 200 Hz, all 20 | (still loaded) | all `0x34`, display mode 0 | 15, 1 | 0.207 of A5 all-20; counters unchanged on all panels |
| A7. density, all 20 | (still loaded) | all `0x34`, duty 128 and 53 | 15 | A5 all-20 x duty / 255 |
| A8. Triggered, Gated, all 20 | (still loaded) | all `0x34`, display mode 2, then 3, trigger running | 15 | dark, no error pattern on any panel |
| A9. alternating | (still loaded) | all 20, One-shot 200 Hz: `0x30` level 1 and `0x34` level 15 in turn, 10 s | | counters unchanged; light = half of (A3 x 0.207) plus half of A6 level 15 |
| A10. moving pattern | (still loaded) | all 20, One-shot at 200 Hz (or the highest rate the stream holds, say which): a square grating around the arena, 8 columns period, levels 15 and 0, moving one column per frame, 10 s. First `0x30` family at levels 1 and 0 for comparison, then `0x34` family. | | counters unchanged on all panels; frames sent = frames shown |

Range fill-ins, panel 3 only (the other 19 blocks dark `0x30`), for the statement of the full linear range:

| Step | Dim table | Frame | Levels | Expected |
|---|---|---|---|---|
| R1. density with the balanced table | 73 67 93 60 (still loaded) | `0x34`, Persistent, duty 128 and 53 | 15, 1 | level 15: N / 30.5, N / 73.7; level 1: N / 459, N / 1109 |
| R2. One-shot with the default table | mode 0: 53 40 53 33 | `0x34`, display mode 0, 200 Hz | 15, 1 | N / 183, N / 2770 |
| R3. normal scan, low end | none | `0x30`, Persistent, duty 255 | 4, 2, 1 | N / 3.75, N / 7.5, N / 15 (run 2: level 1 = N / 14.9) |

A4 is the main number: it says whether 19 panels that were never measured dim like panel 3. It also tests the
default table on panels where nobody has set a table. A3 and A4 at level 1 and A5 give s three times.

## By eye (Michael, or a phone camera; the sensor cannot do this)

Please hold each of these for as long as Michael wants to look, and note what he says:

1. All 20 dim, table 73 67 93 60, level 15, then level 1, Persistent duty 255: is the light even within a
   panel and from panel to panel? Does the color look like the normal scan's level 1 (A3)?
2. The same at duty 53 (each LED at 201 Hz, rows not in phase between panels): any flicker, banding or
   crawling rows?
3. One-shot 200 Hz, level 15 and level 1: any flicker?
4. The moving grating of A10, dim against normal: clean edges, no tearing between panels, no flashes?
5. Any error pattern on any panel at any time.

## Afterwards

On every panel, each read back: mode 0 with 53 40 53 33, then mode 1 with 7700 9900 16100 11300; display
stopped. Do not use erase (action 2).

Whether the panels keep this image is Michael's call (asked with the flash OK). It is an uncommitted test
build: it scans normal frames as PR 41, but other sessions that use this arena should know what is on it, so
please note the state where your bench notes live.

Please send the log and CSV names, the table of values, s from A3, A4 and A5, and the counters per panel.
