# Dim scan, per-frame image: bench request for the 10-10 arena, panel 3 (2026-12-20)

From the panel dim-scan session. This follows the revision 3 run on the first image (session switch,
CRC 0x55361BD6). Design: `dim-scan-2026-12-20.md` section 4a and `panel/src/dim_logic.h` on branch
`mreiser/panel-dim-linear` of the panel repo.

The pulse scheme is the same as in the first image, so the revision 3 light table stays valid. This run only
has to show that the per-frame control works and gives the same light. It is short.

## Image

`panel-dim-test-images/bankon-v05-dim-perframe.bin` in the shared notes folder. Size and CRC32 are in
`panel-dim-test-images/README.md`; check them before flashing. Raw .bin, no footer. **v0.5 panel only**, panel 3
only. Flashing needs Michael's OK in the 10-10 session's window (the OK given for the first image was for that
image).

## What is different from the first image

- The frame command chooses the scan. Send a frame of the **`0x34` family** (payload as `0x30`): the controller
  writes its display mode into the low 2 bits, so the panel gets `0x34` (One-shot, dim scan) in display mode 0
  and `0x35` (Persistent, dim scan, duty byte = row density) in display mode 1.
- Frames of the `0x30` family scan normally (bank windows) at all times. Nothing switches the panel between
  the two; a dim frame and a normal frame can follow each other directly.
- Display mode 2 or 3 with the `0x34` family reaches the panel as `0x36` / `0x37`: accepted, **dark**, no error.
- Dim unit table: build default **53 40 53 33** (a balanced estimate from your revision 3 color channels: each
  LED type's dead time plus a share of its window; the window-ratio table leaves violet dark). `0xDD` action 0, mode 0 loads another
  table and changes nothing else. Read-back after it: mode 0, the values as sent, **`(flags & 0xC1) == 0x41`**.
  After a `0xDD` with mode 1: mode 1, the values as sent, `(flags & 0xC1) == 0x01`. The dim flag moved from
  bit 7 to **bit 6** on purpose: the revision 3 script (which streams `0x30` family frames after a mode-0 set)
  must fail its check on this image and stop, not light the panel at full brightness.
- There is no "dark after switching off" any more, and the dim table stays loaded until another mode-0 set, an
  erase or a reset. **Do not use erase (action 2)**: it also erases the panel's stored record.
- Refused as before (PE05, wait 4 s): a table over the row budget, a reserved bit, a store of mode 0.

## Measurements

Panel 3 only lit, uniform Gray_16 frame, VIS lit minus dark, Persistent (display mode 1) unless stated, duty 255
unless stated. Longest integration for duty below 255 and for One-shot. N again in this run.

| Step | Table set before | Frame family | Mode, duty | Levels | Expected |
|---|---|---|---|---|---|
| P0. after boot | none | none | | | `0xDC` page 0: mode 1, 7700 9900 16100 11300, `(flags & 0xC1) == 0x01` |
| P1. reference | none | `0x30` | 1 | 15, 1 | N and N/15 |
| P2. default dim table | none | `0x34` | 1 | 15, 12, 8, 4, 2, 1 | proportional to level; level 15 predicted near N/36 (not measured before) |
| P3. normal again | none | `0x30` | 1 | 15 | N, as P1 (no command between P2 and P3 but the frame) |
| P4. dim again | none | `0x34` | 1 | 15 | as P2 level 15 |
| P5. table 33 33 33 33 | mode 0: 33 33 33 33 | `0x34` | 1 | 15, 1 | as B3 of revision 3 (pilot N/71.3 and N/1070) |
| P6. normal scan untouched | (still loaded) | `0x30` | 1 | 15 | **N**, as P1 |
| P7. density | (still loaded) | `0x34` | 1, duty 128 and 53 | 15 | as D1 of revision 3 |
| P8. One-shot 200 Hz | (still loaded) | `0x34` | 0 | 15, 1 | as G1 of revision 3; `0x02` dropped and skipped frame counters unchanged over the point |
| P9a. Triggered, Gated, control | (still loaded) | `0x30` | 2, then 3 | 15 | **light**, with trigger edges running (mode 2) and the gate high (mode 3) |
| P9b. Triggered, Gated, dim | (still loaded) | `0x34` | 2, then 3 | 15 | dark (0 within scatter) under the same trigger and gate, no glyph, `0x02` error counters unchanged |
| P10. back to default | mode 0: 53 40 53 33 | `0x34` | 1 | 15 | as P2 level 15 |
| M. balanced table, N/15 | mode 0: 73 67 93 60 | `0x34` | 1 | 15, 8, 4, 2, 1 | level 15 predicted near N/15; then One-shot 200 Hz (mode 0) at levels 15 and 1, level 1 predicted near N/1090 |

P3 and P6 are the main checks: a normal frame is at full nominal brightness right after dim frames and after a
dim table was loaded. P2 against P4 and P10 shows the default table.

P9: without trigger edges and with the gate low, Triggered and Gated are dark for any frame, so P9b proves
nothing without P9a. If the bench has no trigger and gate source today, run P9b anyway for "accepted, no glyph,
counters unchanged" and report "dark" as not tested.

Optional, if the script can alternate two frames, **here, while 33 33 33 33 is still loaded (before P10)**:
stream `0x30` level 1 and `0x34` level 15 alternately in One-shot at 200 Hz for 10 s and read the `0x02`
counters before and after (skipped and dropped frames, scan faults). Expected light: half of (P1 level 1 at
that rate) plus half of P8 level 15.

### Color balance (the owner's question)

Does the dim scan keep the balance between the four LED types? One LED type at a time, level 15, Persistent:

| Step | Table set before | Frame family | Expected |
|---|---|---|---|
| K1. normal, one type | mode 1: `7700 0 0 0`, then `0 9900 0 0`, `0 0 16100 0`, `0 0 0 11300` | `0x30` | the four parts of N |
| K2. dim, one type | mode 0: `53 0 0 0`, then `0 40 0 0`, `0 0 53 0`, `0 0 0 33` | `0x34` | each K2 / K1 is the dimming factor of that LED type; predicted 0.026, 0.025, 0.030, 0.029 |
| K3. dim, one type, N/15 table | mode 0: `73 0 0 0`, then `0 67 0 0`, `0 0 93 0`, `0 0 0 60` | `0x34` | predicted 0.068, 0.067, 0.068, 0.066 |

If the four ratios K2 / K1 are equal, the default table keeps the color balance. If not, the ratios say how to
correct the table. (The sensor weights the colors unequally; the ratio per type cancels that.) Please keep
logging the color channels (F1_405 to F6_640) for every point, as in revision 3: P2 and M then give the balance
a second way.

Order: K1 first, then mode 1 back to 7700 9900 16100 11300 (read-back checked), then K2.

Log, for every point, the frame family sent and the controller's display mode (so the opcode the panel got is
on record), and the table loaded. Load a table only between all-off and the next frame, as the controller
already enforces.

## Afterwards

Two steps, in this order, each with its read-back checked:

1. Mode 0 with **53 40 53 33** (the default dim table; a mode-1 set does not reset the dim table, so after K2
   the panel would otherwise keep `0 0 0 33`).
2. Mode 1 with 7700 9900 16100 11300 (`(flags & 0xC1) == 0x01`).

Do not use erase (action 2). Whether panel 3 keeps this image or goes back to
`bankon-v05-pr41.bin` is Michael's call; this image boots and scans as PR 41 for every command PR 41 knows.
Please send the log path and the table of values with scatter.
