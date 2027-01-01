# Dim scan: bench request for the 10-10 arena, panel 3 (2026-12-20, revision 3)

> **For the first image only** (session switch, `bankon-v05-dim-test.bin`, CRC 0x55361BD6). Do not run it on the
> per-frame image (`bankon-v05-dim-perframe.bin`): there a mode-0 set does not switch the scan, and the
> `0x30` family frames this request streams would light at full brightness. The per-frame image has its own
> request, `dim-scan-perframe-bench-request-2026-12-20.md`.
>
> Series H (checkerboard) does not test what it says: on this panel a one-pixel checkerboard lights two whole
> LED types and none of the other two, so every lit row still drives five LEDs per type. Skip H, or use the
> pattern lit where `(row / 2 + column / 4) % 2 == 0` (integer division, layout coordinates) and its
> complement: each lights 50 LEDs of every type, two or three per row and type; expected half of B3 level 15
> each.

From the panel dim-scan session. Design and wire meaning: `dim-scan-2026-12-20.md` (same folder) and
`panel/src/dim_logic.h` on branch `mreiser/panel-dim-linear` of the panel repo
(worktree `LED-Display_G6_Firmware_Panel/.claude/worktrees/panel-dim-linear`).

Revision 2 replaced the first request: new image (review fixes), the owner's rule that every LED must stay at
about 200 Hz or more, a One-shot series, and single-bank points.

Revision 3 (final image): the series are the same as in revision 2. Changed: the check after every set is
stricter, leaving the dim scan now makes the panel dark until the next frame, and a table with stray high bits
is refused.

## Image

`panel-dim-test-images/bankon-v05-dim-test.bin` in the shared notes folder. Raw .bin, no footer, as the PR 41
images. **v0.5 panel only.** Size and CRC32 are in `panel-dim-test-images/README.md`; check them before flashing.

- PR 41 (26a7e5a) plus the dim scan, env `pico_v031_dimscan`. Not run on hardware yet.
- The same source without the dim flag builds byte-identical to `bankon-v05-pr41.bin` (CRC 0x84EB9FA0).
- After any boot the panel behaves as PR 41. First check after flashing: it answers, and `0xDC` page 0 reads
  mode 1 with 7700, 9900, 16100, 11300.
- Flash panel 3 only. Flashing needs Michael's OK in the 10-10 session's window.

## How to select the dim scan

`0xDD` to panel 3, **action 0, mode 0**, four values. The panel reports mode 0 and the values as sent.

**Check after every set, before the frame:** read page 0 with `0xDC`. All three must hold:

1. mode 0,
2. the four values exactly as sent,
3. `(flags & 0x81) == 0x81`: bit 0 = the scan runs this configuration, bit 7 = dim scan on.

Only this image sets bit 7. Without it the panel is running the legacy scan (20 LEDs of a row at once, full
brightness), for example if the panel is still on the PR 41 image or was reset. A refused table leaves the
previous one active with bit 7 still set, which is why the values must be compared too. Stop if any of the
three fails.

- Each value: unit pulse width of that bank in ns (violet, blue, green, yellow-orange), rounded to 6.67 ns
  steps, minimum 33 ns; 0 = bank dark. First value + 4096 x n adds a dark gap of n x 200 ns after each round.
- Gray level g = g unit pulses per row slot (Gray_16 frames).
- Persistent frames: duty byte d = each row is scanned in d of every 255 scan periods (each LED lit at about
  967 x d/255 Hz). One-shot frames: every row once per frame, the duty byte is not used (send 255).
- The four widths plus the gap must total about 3090 ns or less. A longer table is refused: nothing changes,
  the panel shows the PE05 glyph for 3 s (and ignores display frames meanwhile) and `0xDD` reports "not as requested". All tables below fit.
- Bits 12 to 15 of the second, third and fourth value must be 0; a table with one set is refused the same way.
- Off again: `0xDD` action 0, mode 1, 7700 9900 16100 11300; also an erase, an ISP session or a reset. The
  panel then **drops the frame it was showing and stays dark until the next frame**, so a frame sent for the
  dim scan does not light at normal brightness. After switching off, read page 0 (mode 1, the standard table,
  `(flags & 0x81) == 0x01`) and only then send a frame; a frame sent in the same instant as the switch-off can
  be dropped.
- Never send "table, frame, table" without the read-back between them: the panel merges table requests to the
  latest one, and the frame could then show on the wrong scan.
- After any refused set, wait 4 s before the next point (the PE05 glyph shows at normal brightness for 3 s
  while the old table still reads back as active).
- Action 1 with mode 0 is refused by this image (PE05), so a dim table cannot be stored.
- While the dim scan is on, Gated and Triggered frames are dark.
- Send all-off before changing the table, then the table, then the frame (a table change re-reads the frame
  that is showing).

In `light_tests.py` terms: `rig.set_table(SET_STD, w, mode=0)` then `rig.stream(CMD_PERSIST, level, duty)`.

## Measurements

Panel 3 only lit, uniform Gray_16 frame at the given level, VIS lit minus dark, N taken again in this run.
Persistent unless stated. **For any point with duty below 255 use the longest integration** (the row pattern
repeats every 255 scan periods, 264 ms).

| Series | Mode | Table (ns) | Duty | Levels | Expected |
|---|---|---|---|---|---|
| R. reference | 1 | 7700 9900 16100 11300 | 255 | 15, 1 | N and N/15 |
| A. long unit pulses | 0 | 453 580 940 660 | 255 | 15, 8, 4, 2, 1 | N x 0.878 x level/15 |
| B1. gray scale, 1/4 | 0 | 127 167 267 187 | 255 | 15, 12, 8, 4, 2, 1 | proportional to level; level 1 near N/68 |
| B2. gray scale, 1/8 | 0 | 67 80 133 93 | 255 | 15, 12, 8, 4, 2, 1 | proportional to level; level 1 near N/160 |
| B3. gray scale, minimum pulse | 0 | 33 33 33 33 | 255 | 15, 12, 8, 5, 4, 2, 1 | proportional to level; level 15 near N/68, level 1 near N/1000 |
| C1. gap, 1/8 | 0 | 8259 80 133 93 (gap 400 ns), 20547 80 133 93 (gap 1000 ns) | 255 | 15, 1 | same light as B2 at each level |
| C2. gap, minimum pulse | 0 | 8225 33 33 33 (400 ns), 20513 33 33 33 (1000 ns) | 255 | 15, 1 | same light as B3 at each level |
| D1. density, 200 Hz or more per LED | 0 | 33 33 33 33 | 204, 153, 128, 102, 77, 64, 53 | 15 | B3 level 15 x duty/255 (N/85 to N/327) |
| D2. density, lower (for the record) | 0 | 33 33 33 33 | 32, 16, 4 | 15 | B3 level 15 x duty/255 |
| D3. density at level 1 | 0 | 33 33 33 33 | 128, 53 | 1 | N/2030, N/4900 |
| F. one bank at a time | 0 | 67 0 0 0; 0 80 0 0; 0 0 133 0; 0 0 0 93 | 255 | 15, 4, 1 | proportional to level for each color |
| G1. One-shot, 200 Hz refresh | 0 | 33 33 33 33 | 255 | 15, 8, 5, 4, 2, 1 | B3 x 200/967: level 15 near N/328, level 5 near N/984, level 1 near N/4900 |
| G2. One-shot, 400 Hz refresh | 0 | 33 33 33 33 | 255 | 15 | twice G1 level 15 |

G uses display mode one-shot and the controller's refresh rate, as `oneshot_rate.py` does.

What decides the result:

- B1 to B3, F: is light(level g) / light(level 15) = g/15 within a few percent? That is the gray scale by
  pulse count. F shows it per color (VIS weights the colors unequally and could hide opposite errors).
- C: if level 15 changes with the gap and level 1 does not, the pulses of one LED are not independent at gap 0,
  and the gap that makes them so is the one to keep.
- D1, G: is the light proportional to the duty byte, and to the refresh rate, at 200 Hz or more per LED?
  These are the states the owner wants: about N/330 to N/1000 and below, with every LED at 200 Hz.
- G1 level 15 / B3 level 15 = refresh rate / Persistent scan rate. With the refresh rate known, this gives the
  scan rate of the dim scan (967 Hz was measured with the normal scan only). Please log the refresh rate the
  controller really ran in G.
- The absolute light of each table at level 15, relative to N, is the calibration of the unit pulse. It is
  expected to be below "width x constant" for the short tables.

Read the panel's `0x02` diagnostics (errors, dropped and skipped frames, scan faults) before and after the run,
and if it costs little, around each series; an error glyph at normal brightness or a lost frame during a dim
point spoils that point. A series whose counters changed should be marked.

Optional, only if the script can send a frame that is not uniform (table 33 33 33 33, Persistent, duty 255):

| Series | Frame | Expected |
|---|---|---|
| H1. half the pixels | checkerboard of level 15 and level 0 | half of B3 level 15 |
| H2. mixed levels | checkerboard of level 15 and level 1 | (B3 level 15 + B3 level 1) / 2 |

H tests whether the light of a pixel depends on how many other LEDs of its row share the pulse (row driver
droop). Uniform frames cannot show that.

By eye or phone camera, a minute each (the sensor cannot see this):

- Uniform frame, table 33 33 33 33, level 15 and level 1, Persistent, duty 255: is the panel even, or are there
  bands or patches?
- The same at duty 128 and duty 53: any visible flicker or crawling rows?

## Afterwards

Set panel 3 back to mode 1 with the standard table and check that page 0 reads mode 1 with `(flags & 0x81) == 0x01`. Whether panel 3 keeps the test image or goes back to
`bankon-v05-pr41.bin` is Michael's call; the test image boots and scans as PR 41 unless the dim scan is
switched on in the session. Please send the log path and the table of measured values with their scatter; I
will write them into the report.
