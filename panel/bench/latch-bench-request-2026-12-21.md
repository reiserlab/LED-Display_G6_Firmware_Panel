# Bench request: the `latch` image on arena panel 3 (2026-12-21)

> **PARKED 2026-12-21 (Michael): no further runs.** Known issue 42 of the panel repository; the fix
> waits for LAB-237. Steps 1 to 4 and step 5 up to 10.670 ms were run on panel 3 before the cancel
> reached the bench (records `pd_20261221_latch/`; result in `dim-scan-2026-12-20.md` 5x: flag on,
> no edge lost). Panel 3 runs the `latch` image until it is flashed again. The firmware for this
> image is commit dbc9cb2 on the local branch `mreiser/panel-trig-latch`, not on
> `mreiser/panel-dim-linear`.

For the 10-10 session. The flash needs Michael's OK in your window; this note is not that OK.

## What changed against `floor2`

In Triggered mode the panel reads the trigger pin's latched edge event (set by the hardware on the
transition, kept until cleared) instead of the pin's level. Nothing else in the scan, the ranges,
the tables or the frame commands changed.

- **Default (flags as before): no row is ever shown late.** An edge that comes while the scan core
  is outside its 1 ms wait still gives no row, as on `floor2`. New: the panel counts it.
- **New flag, 0x07 flags bit 1 (value 0x02, "late rows"):** such an edge gives a row at the next
  wait, late by the time the core was outside the wait (expected 20 to 80 us, at most 500 us).
  For triggers with edges more than 1 ms apart. Not for a line clock: after a pause in the clock
  its first row could start late.
- Flags byte of 0x07 (payload byte [1]): bit 0 rising edge (as before), bit 1 late rows, bits 2 to
  7 must be 0. **The late flag is for the session only: action 0. Action 1 (store) with it set is
  rejected.** Page 1 byte [2] reports the active flags; the page 2 checksum covers them, so with
  the flag set the checksum differs from the one you know.
- An edge found after the scan core was held for more than 10 us (a flash write parks it) gives no
  row.

## Image

| File (`panel/bench/range-scan-images/`, copy in the notes folder) | Size | CRC32 |
|---|---|---|
| `bankon-v05-latch.bin` (v0.5 arena panel; replaces `bankon-v05-floor2.bin` on panel 3) | 145216 bytes | 0xBF4AD0E3 |

Back-out: flash `bankon-v05-floor2.bin` (144792 bytes, CRC32 0xACB495AB) on panel 3 again.

## Steps, in this order (stop and tell me at the first one that fails)

Panel 3 only; the other 19 panels stay as they are. Detector as it is (0 dB). "Flag off" = 0x07
flags 0x00, "flag on" = 0x07 flags 0x02 (action 0, session only), standard table unless said.

1. **A0, then a One-shot check**: yellow block, level 15, range 0 and range 4, as in B5/A3. Light as
   on `floor2` (this path is untouched; it shows the image scans at all). `scan_faults` 0.
2. **Held line, flag off and flag on**: Triggered 0x32, trigger line held HIGH 3 s, then LOW 3 s (the
   stream step of C6). No light, except one row at the HIGH to LOW change (that is a falling edge).
3. **Line clock, flag off** (the default must behave as `floor2`):
   8 kHz derived table (C1), 32 kHz standard table (C5), rising edge (C4, with the fixed trigger
   condition), two frames in turn at 8 kHz (C2). Rows at the chosen edge only, start 0.7 to 1.2 us
   after it; at 32 kHz every second edge; a new frame costs at most one edge at 8 kHz. The first
   row of a train counts most (each record starts the train from a standstill, which is the
   restart case): it must start at its edge like the others. I will report every row that starts
   more than 2 us after its edge (on `floor2` up to 0.4 % of rows started 2 to 4 us late); the image
   itself shows an edge up to 10 us after the poll before it.
4. **Period sweep, flag off**, 10.380 to 10.500 ms in 5 us steps (25 periods): the band of `floor2`
   is expected to be there still (about 50 % lost near 10.41 ms; the place can move by some tens of
   us).
5. **Period sweep T1, flag on**, 10.000 to 11.200 ms in 5 us steps: expect bursts / edges = 1.00 at
   every period, no band, and no burst at any other time (a burst 0.25 or 0.75 of a period after
   another would be a row at the wrong edge).
6. **Optional, only if it is easy: single edges, flag on.** Yellow on all rows (not the block: a dark
   row cannot be told from a lost edge), one host-timed edge every 10 ms or so, and a record long
   enough for a late row: at least 700 us after the edge (the row can start up to 500 us late and
   lasts 46 us). The 8192-sample shape record is too short for this. Step 5 is the test that counts.
7. END as in your earlier runs: the panel back to what A0 found (do not erase a stored table that was
   there before), read-back, `scan_faults` 0.

What these steps cannot show: the trigger line is not on the scope, so rows are counted against the
period, not matched to edges. A row at the wrong edge shows only where both edges differ in the
record (steps 3 and 5: spacing of 0.25 or 0.75 of a period).

Records in the notes folder as before (`pd_20261221_latch/`); I do the analysis.

## What I cannot see from here

The image is on no panel yet. The two counts the panel keeps (edges taken late, edges found in the
latch and not shown) are printed only by the USB console image (`B` command), not on the SPI
diagnostics page.
