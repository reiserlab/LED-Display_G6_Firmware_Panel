# Dim scan with 60 planes (no gap plane): bench request for the 10-10 arena (2026-12-20)

From the panel dim-scan session. Michael: "drop the gap plane and go to 60". The dim scan now has 15 rounds
of four unit pulses, 60 planes per row, and no gap plane (the measured images had 75).

## Images (flashing needs Michael's OK in your window, per image)

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-dim60.bin` | v0.5 (1 to 10) | 145880 bytes | 0x0797A23F |
| `bankon-v04-dim60.bin` | v0.4 (11 to 20) | 145880 bytes | 0xEFD12E5F |

They replace `bankon-v05-dim-perframe.bin` (0x8DAF8E22) and `bankon-v04-dim-perframe.bin` (0xDD19A1CB). If
the v0.4 panels are not flashed yet, flash them with the 60-plane image and skip the 75-plane one.

## What changed for a script

- Nothing in the frame commands, the default tables, the read-back or the flags.
- **Bits 12 to 15 of every table value must be 0.** The gap in the first value is gone; a table with a gap
  is refused (PE05, wait 4 s). No request since the first image used a gap.
- The row budget is a little larger (four widths up to about 3130 ns together).
- The read-back cannot tell this image from the 75-plane one. Check the running image's CRC (0xC9) before
  the first dim frame, as your scripts now do.

## Why a re-run is needed

The dark time between two pulses of one LED was at least 200 ns and is now at least 153 ns. Your gap series
showed that more gap changes nothing; less was never tested. So the short tables have to be read again.

## Q. Quick check, panel 3 (15 minutes): does the light per pulse change?

Panel 3 only lit, Persistent, duty 255. Compare with run 2 of the per-frame test and the arena run.

| Step | Table | Frame | Levels | 75-plane value |
|---|---|---|---|---|
| Q1 | standard | `0x30` | 15, 1 | N, N / 14.9 |
| Q2 | default 53 40 53 33 (not set) | `0x34` | 15, 4, 1 | N / 37.9, proportional, N / 573 |
| Q3 | 73 67 93 60 | `0x34` | 15, 4, 1 | N / 15.3, N / 57.2, N / 230.5 |
| Q4 | 33 33 33 33 | `0x34` | 15, 1 | N / 71.5, N / 1113 |
| Q5 | one type at a time: `73 0 0 0`, `0 67 0 0`, `0 0 93 0`, `0 0 0 60` | `0x34` | 15 | K3: dim / normal 0.0687, 0.0650, 0.0678, 0.0648 |
| Q6 | normal, one type (as K1) | `0x30` | 15 | the reference for Q5 |
| Q7 | 73 67 93 60, One-shot 200 Hz | `0x34` | 15, 1 | N / 73.5, N / 1111 |
| Q8 | `0x36` / `0x37` with the trigger running | `0x34` | 15 | dark |

Counters of all 20 panels before and after. If Q2 to Q5 agree with the 75-plane values within 1 %, the
earlier numbers carry over and the tables stand. If not, Q5 says how to correct the table.

## Then, on this image instead of the 75-plane one

- The range ladder and F1 to F6 of `dim-scan-full-range-bench-request-2026-12-20.md`. If you have already
  run them on the 75-plane image, keep those numbers (they are the before); F6 (cost of changing frames)
  and the ladder's one-type readings are worth repeating here, the rest only if Q shows a difference.
- The v0.4 calibration (`dim-scan-v04-bench-request-2026-12-20.md`), unchanged.

## Afterwards

As before: default dim table, then the standard scan, each read back; display stopped; no erase.
