# Faster frame changes: bench request for the 10-10 arena (2026-12-20)

From the panel dim-scan session. Michael asked what the fix for the light lost at frame changes looks
like, then: "Build the image". This image has the fix; nothing else changes.

## Images (flashing needs Michael's OK in your window, per image)

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-dim60-fast.bin` | v0.5 (1 to 10) | 146448 bytes | 0x27466C0C |
| `bankon-v04-dim60-fast.bin` | v0.4 (11 to 20) | 146448 bytes | 0xD56F51F9 |

They replace `bankon-v05-dim60.bin` (0x0797A23F) and `bankon-v04-dim60.bin` (0xEFD12E5F). Same commands,
tables, read-back and flags. Built from the same source with `-DFRAME_FAST_PATH=0` the two old images come
out byte for byte, so the only difference is the fix.

## What changed in the panel

1. The frame's plane table is built by a faster routine (same table, checked bit for bit on the host).
   Estimated 0.09 ms per frame change, was 0.36 ms (normal frames) and about 0.6 to 0.7 ms (counted).
2. The scan waits out its 1 ms period BEFORE a scan, measured from the start of the scan before it, and
   looks at the frame queue during that wait. Building a new frame is then inside the period.

Expected: no light lost at frame changes in Persistent whenever scan plus build fit in 1 ms (every range
from about N / 2 down). At full brightness the scan fills the period, and the build still adds: about 2 %
at 200 frame changes a second, 4 % at 400.

Run the 60-plane steps (Q, ladder, v0.4) on the 60-plane image first if they are not done: this image is
for the steps below only, until it has been measured.

## P. Does anything else change? (panel 3, 10 minutes)

| Step | What | Expect |
|---|---|---|
| P1 | Q1 to Q4 of the 60-plane request (static frames, Persistent, duty 255) | the 60-plane values within 1 % |
| P2 | row density: 73 67 93 60, `0x35`, duty 255, 128, 53, level 15 | proportional to duty as before (A7: +0.3 / +0.7 %) |
| P3 | One-shot at 200 Hz, 73 67 93 60, `0x34`, levels 15 and 1 | N / 73.5 and N / 1111 as before |
| P4 | counters of all 20 panels before and after | unchanged |

## F6 again: cost of changing frames

Exactly F6a to F6e of `dim-scan-full-range-bench-request-2026-12-20.md` (two half patterns in turn, two
sensor frames per streamed point).

| Step | 60-plane or 75-plane value | Expect now |
|---|---|---|
| F6b `0x31`, 200 /s and 400 /s | 0.925, 0.860 of the static mean | about 0.98, 0.96 |
| F6c `0x35`, table 513 660 1073 753, 200 /s and 400 /s | 0.862, 0.732 (75 planes) | about 0.98, 0.96 |
| F6e `0x35`, table 73 67 93 60, 200 /s and 400 /s | your 60-plane value | 1.00 |
| F6d One-shot | no loss | no loss |

## T again: frame order

T1 to T3 of the transition test (normal and dim frames in turn, mixed shares). The period wait moved, so
the test that a frame's light does not depend on the frame before it has to be repeated. Expect the same
ratios (0.996 to 1.007).

## By eye, if someone is at the bench

A slow moving grating in Persistent at 200 frames a second, normal and dim: no flicker, no tearing, no
difference between the left and right half of the arena.

## Afterwards

As before: default dim table, then the standard scan, each read back; display stopped; no erase.

## Added after the lone-panel timing test (report 5l)

- Expect every still Persistent frame about 0.4 % brighter than on the dim60 images: the scan period is now
  1000.1 to 1000.4 µs instead of about 1004.5 to 1004.9 µs on a lone panel. Compare ratios within this
  image, not absolute values against the dim60 runs.
- Timing on a lone panel: build 0.12 to 0.14 ms (was 0.37 normal, 0.66 counted); period with frame changes
  x1.020 / x1.041 at full brightness (200 / 400 per second) and x1.000 with table 73 67 93 60. So F6b and F6c
  should read about 0.98 / 0.96, and F6e about 1.00.
