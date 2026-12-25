# Counted scan only, range byte: first test on one panel (2026-12-20, night)

From the panel dim-scan session. Michael: "Start cleanup in parallel converting duty into range", and
"How soon until we can test on 10-10?". This build has NOT run on any panel. Flashing needs Michael's OK
in your window, per image.

## Images

**Replaced late 2026-12-20: use the `range2` images.** They are the `range` images plus the run-time
trigger edge (steps RG17 to RG21). The `range` images (0xF83CB649, 0xD919FE72, 0x8DF10535) are
superseded; if one is already on a panel, its results for RG0 to RG16 stand (the scan is the same), and
only RG17 to RG21 need the new image.

| File | Panels | Size | CRC32 | Build |
|---|---|---|---|---|
| `bankon-v05-range2.bin` | v0.5 (1 to 10) | 144784 bytes | 0xB971EA36 | `pico_v031_bankon`, `-DBANK_WINDOWS_NS=7700,9900,16100,11300` |
| `bankon-v04-range2.bin` | v0.4 (11 to 20) | 144784 bytes | 0x7E4C0779 | `pico_v031_bankon`, `-DBANK_WINDOWS_NS=3200,4500,10200,29900 -DDEAD_NS=37,23,26,20` |
| `panel-usb-console-v05-range2.uf2` | a lone v0.5 panel on USB | 152528 bytes (.bin) | 0x7C8C45FC | `pico_v031_bankwin`, `-DSCAN_BANK_WINDOWS_DEFAULT=1` and the v0.5 table |

In this folder. None has been flashed.

Source: branch `mreiser/panel-dim-linear` (local, not pushed), the commit named in the panel session's
message. The flashing fix of tg2 is kept (it is the only indicator path now).

## What changed for your scripts (please read before sending anything)

1. **The last byte of every display command is a range, not a duty:** `0` = full, `1` = 1/2, `2` = 1/4,
   `3` = 1/8, `4` = 1/16. **Any other value is dark** (not an error: no glyph, no counter). So duty 255
   is dark and **duty 0 is full brightness**. All-off frames (no lit pixel) stay dark with any byte.
2. **`0x34` to `0x37` are gone** (unknown command, error glyph). Use `0x30` to `0x33` (and `0x10` to
   `0x13`): they are the counted scan now. There is no BCM scan to compare with in this image.
3. **Do NOT send the dim-table request** (`0xDD` / `0x05`, action 0, mode 0, small table). It no longer
   loads a dim table: it now sets **scan mode 0** (all 20 columns lit in every window) with that table
   until the next reboot. Your scripts send it at the end of each run ("default dim table and mode 1
   on [..]"): that line must go. Page 0 flag bit 6 is always 0.
4. There is no dim table. The pulse width comes from the window table: a 15th of the window at range 0.
   Standard table for One-shot, Persistent, Gated; Triggered table (or standard / 3) for Triggered.
5. The controller's own ALL_ON (duty 255) is dark on this image. Error glyphs and the flashing bar and
   faces are at range 1 (half).
6. Triggered: the row is longer than the table sum (sum + 0.2 µs per lit type + 0.7 µs per dark type
   + 0.07 µs at range 0). With short windows the high ranges are coarse. Computed for the v0.5 standard
   table / 3 (pulses 26 33 54 38 cycles at range 0): each LED type within 4 % of its halving down to
   range 2; at range 3 (8 7 10 6 cycles) up to 13 % low; at range 4 (7 6 7 5 cycles) up to 37 % high,
   and orange-red is at the 5-cycle floor. So in Triggered expect the color to shift at ranges 3 and 4.
7. A table is refused only by the old limits (45 µs a window, 48 µs in all). The extra "counted row over
   48 µs is dark" rule is gone: the row slot is 50 µs and every accepted table fits.
8. **`0x07` byte [1] is a flags byte now** (it was reserved, 0): bit 0 = 1 makes Triggered fire on the
   RISING edge of the trigger; 0 = falling, as before. Bits 1 to 7 must be 0. Your existing `0x07`
   payloads (byte [1] = 0) mean what they did. Page 1 byte [2] reports the active flags and byte [11]
   the stored flags (0xFF = no stored table, as before). The page 2 checksum covers the edge: its
   Triggered state byte is bit 0 = table set, bit 1 = rising; with the falling edge the checksum of a
   configuration is what it was.

## Test: panel 3 (v0.5, the panel under the sensor)

Corrected after the 10-10 session's note that the sensor sits on panel 3 and sees panel 8 by cross-light
only (3655 counts at level 15: range 4, level 1 would be about 15 counts). Panel 3 already has its
references from `tg-priority_20261220_run1`: B15 = N = 0.925402 (`0x31`, BCM), C15 = 0.99170 N (`0x35`,
table 7700 9900 16100 11300, the counted scan at the pulse widths of range 0). If the sensor has been
touched since, read both again before the flash, plus `0x35` level 1 (C1). Panel 3 then has no BCM scan
any more; the other v0.5 panels keep it.

| Step | What | Expect |
|---|---|---|
| RG0 | Flash panel 3 (on tg2) to the v0.5 image, verify. Then 5 times from itself, 15 s apart. If a page fails, please record the page number: this image has only the scan-core indicator path, as tg2. | MATCH each time, first attempt |
| RG1 | `0x06` pages 0 to 2 | mode 1, table 7700 9900 16100 11300, flag bit 6 clear, Triggered table as before |
| RG2 | Persistent `0x31`, level 15, range 0, 1, 2, 3, 4 | C15 x 1, 1/2, 1/4, 1/8, 1/16: within 5 % down to range 3, 10 % at range 4. Range 0 = C15 within 1 %, about 0.99 of B15. Please report the four LED channels as well as VIS: the ranges should keep the color. |
| RG3 | Persistent `0x31`, ranges 0, 2, 4: levels 15, 8, 4, 2, 1 | level / 15 of that range's level 15, within 2 % (reading 1 to 2 % high towards level 1, as before) |
| RG4 | Persistent `0x31`, level 15, range byte 5, 16, 128, 255 | dark; counters unchanged, no glyph |
| RG5 | One-shot `0x30`, the same frame re-sent at 200 and at 400 frames a second: ranges 0, 2, 4, levels 15 and 1 | the Persistent reading of that range and level x frames per second / 1000 |
| RG6 | One-shot `0x30`, two patterns in turn (your left / right halves) at 200 and 400 a second, range 0 and range 4 | as the still frames (the frame change costs One-shot nothing) |
| RG7 | Gray_2: `0x11` range 0 and range 3 | as `0x31` level 15 at that range |
| RG8 | Triggered `0x32`, AD3 8 kHz, standard / 3 (no Triggered table): range 0 to 4 at level 15; range 0 and 4 at level 1. Ranges 0 to 2 should halve within 5 %; 3 and 4 are coarse (item 6): please report the LED channels. | range 0 = your TR1 `0x36` reading (0.1252 N) |
| RG9 | Triggered `0x32`, range 0, level 15: trigger 8, 16, 32 kHz | the open point of TR4: now with the only scan. Light / trigger rate constant, or the same fall (1.5 % at 16 kHz, 5.5 % at 32 kHz) |
| RG10 | Triggered with table TB (2000 2300 3500 2400), 8 kHz, range 0 and 2 | 0.400 x the Persistent reading of that table at that range |
| RG11 | Gated `0x33`, gate HIGH: range 0 to 4; gate LOW; gate 500 Hz half HIGH at range 2 | as Persistent `0x31` of that range; dark; half |
| RG12 | Persistent `0x31`, two patterns in turn at 200 and 400 a second, range 0 | 0.98 and 0.96 of the still mean (as the fast images, 5m) |
| RG13 | Table at the old dark limit: Triggered table 12000 12000 12000 11800, `0x32` 8 kHz, level 15, range 0 | lit now (it was dark for `0x36` in TR10): 48.67 µs row |
| RG14 | Scan mode 0 on panel 3, session only (`0x05` action 0, mode 0, table 7700 9900 16100 11300), a frame with every fourth LED lit or your half pattern, range 3 then range 4, levels 15 and 8. Then mode 1 again (action 0, mode 1, same table) and RG2 range 0 once more. | lit and even over all LED types; level 8 = 8/15; range 4 = about half of range 3; after the return, range 0 as in RG2. (Mode 0 lights every LED for all four windows: keep the pattern sparse and the range at 3 or 4; the arena runs from USB-C.) |
| RG15 | By eye: an error glyph (send one bad command), the flashing bar during RG0, level 1 at range 4 One-shot 200 a second in a dark room | glyph and bar visible at half brightness; the dimmest step visible or not, flicker or not |
| RG16 | `0xD6` counters on all 20 panels at the end; panel 3 alone was changed | unchanged |

**Trigger edge** (new in the `range2` image). Table TB = 2000 2300 3500 2400 as in RG10, trigger
8 kHz, `0x32` level 15 range 0. `0x07` payloads (11 bytes after the v3 header and the command id; the
last byte is the CRC-8 over `07` + the ten bytes before it):

- TB, falling, action 0: `00 00 D0 07 FC 08 AC 0D 60 09 FB`
- TB, rising, action 0: `00 01 D0 07 FC 08 AC 0D 60 09 D2`
- TB, reserved flag bit 1 set (must be rejected): `00 02 D0 07 FC 08 AC 0D 60 09 A9`
- erase: `02 00 D0 07 FC 08 AC 0D 60 09 ED`

**Before RG17:** read page 1. If flag bit 1 is set (a stored Triggered table exists on panel 3), do
not run RG21: note the stored table and tell the panel session instead. (At 22:30 page 1 read
"derived" on all 20 panels, so none is expected.) Send every `0x07` with no Triggered frame showing
(an all-off frame first), read back, then start the Triggered frame.

| Step | What | Expect |
|---|---|---|
| RG17 | TB falling. Read pages 1 and 2. Light. | page 1: flags 0x01 (applied; set, nothing stored), byte [2] = 0, table TB; checksum 0x7305; light as RG10 |
| RG18 | TB rising. Read pages 1 and 2. Light. Then the trigger held LOW, then held HIGH (no edges). | page 1 byte [2] = 1, flags 0x01, table TB; checksum 0xB562; light as RG17 within 1 % (one row per period either way); dark with the line held at either level |
| RG19 | The reserved-bit payload, once. Wait 6 s (the glyph shows for 3 s and the panel ignores SET commands meanwhile). Read page 1. | PE05 glyph; page 1 unchanged (byte [2] = 1, TB) |
| RG20 | Only if a fast light detector can go on the AD3 scope next to the trigger: trigger 8 kHz with 25 % HIGH; TB falling, then TB rising | the light pulse of a row starts about 1 to 2 µs after the falling edge, then after the rising edge: it moves by 31 µs between the two. Without such a detector please say so: the sensor's mean light cannot tell the edges apart, and the edge the light follows stays unmeasured. |
| RG21 | Erase (last step, leaves panel 3 as it was). Read pages 1 and 2. | page 1 flags 0x09 (applied, derived), byte [2] = 0, byte [11] = 0xFF, table 2567 3300 5367 3767; checksum 0x5790 (RG13's table is gone too: before RG17 the checksum was 0x8FF8) |

Not asked: storing the edge (action 1) and a reboot. It writes flash on panel 3; do it only if Michael
wants the stored path checked now (expect page 1 flags 0x07 and bytes [2] and [11] = 1 after a power
cycle; then RG21).

If time is short: RG0, RG2, RG3 (range 4 only), RG4, RG5, RG8, RG11 (gate HIGH and LOW), RG17, RG18,
RG21.

**Then, on Michael's word:** one v0.4 panel with the v0.4 image (its row is 48.67 µs, longer than any
row measured so far): the BCM reference before the flash, then RG2, RG3 at range 0, RG5 and the
counters.

Not in this request: the other 18 panels, the arena's own commands (ALL_ON, SD patterns: dark until
the arena firmware sends ranges).

## Range 5 image (2026-12-21): panel 3, after the overnight run

Michael asked for one more range ("Build it", "non-linear is OK"). Built as a separate image set; it
is **not** part of the overnight run, which checks that last byte 5 is dark on `range2`. Flash only
with Michael's OK in your window, and only when the overnight run has ended.

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-range5.bin` | v0.5 | 144784 bytes | 0xAFB5D35D |
| `bankon-v04-range5.bin` | v0.4 | 144784 bytes | 0x68883E12 |
| `panel-usb-console-v05-range5.bin` | USB panel | 152528 bytes | 0xFA178A82 |
| `panel-usb-console-v05-range5.uf2` (the same firmware) | USB panel | 305152 bytes | 0xAE70862B |

**The only change against `range2`:** last byte 5 is a range (1/32). Bytes 6 to 255 are dark. Commands,
`0x07`, stored records and page 2 checksums are as on `range2` (derived, falling: 0x5790 on v0.5).
Unit pulses at range 5, v0.5: 8, 7, 9, 5 clock cycles (violet, blue, yellow, orange-red); derived
Triggered table: 6, 5, 5, 5.

Expected numbers are from the pulse model (pulse minus dead time), not from a measurement. Report what
you read; a range 5 that is 20 % off is a result, not a failure. Limits apply only where a row says so.

| Step | What | Expected |
|---|---|---|
| R5-1 | Flash panel 3 with `bankon-v05-range5.bin`; image CRC; page 2. Then read `0x02` of all 20 panels: this read, after the flash and its reboot, is the baseline for R5-10 | 0xAFB5D35D; 0x5790 |
| R5-2 | Persistent `0x31`, level 15, ranges 0 to 5: VIS and the four channels, as RG2 | ranges 0 to 4 as measured on `range` (5r) within 2 %: **limit**. Range 5 x 32 / range 0: VIS about 1.0; 405 nm about 0.97 or lower, 450 nm 1.09, 600 nm 1.04, 640 nm 0.88 (model; the channels are sensor channels, not single LED types) |
| R5-3 | Persistent `0x31`, range 5, levels 15, 8, 4, 2, 1 | proportional to the level within 3 %: **limit** (the pulse count is exact; this is the check that the gray scale holds inside the range) |
| R5-4 | One-shot `0x30` at 200 and 400 a second, range 5, levels 15 and 1; long integration, net counts reported | level 1 at 200 a second about B15 / 2350; 400 / 200 = 2.00 within 3 %: **limit** |
| R5-5 | Persistent `0x31`, level 15, last byte 6, 7, 16, 128, 255 | 0 net counts: **limit** |
| R5-6 | Triggered `0x32`, 8 kHz, derived table, level 15, ranges 4 and 5 | range 5 about 0.58 of range 4 (three types on the 33 ns floor), not 0.50 |
| R5-7 | Gated `0x33`, line HIGH, range 5, level 15 | as R5-2 range 5 within 2 %: **limit**; LOW dark |
| R5-8 | By eye, Persistent, range 5, level 15 and level 1, whole panel lit: evenness LED to LED and row to row, and the color against range 4 | reported (pulses this close to the dead time may show LED-to-LED differences) |
| R5-9 | The overnight plan's shutdown procedure (trigger LOW, all-off, 6 s, all-off, sensor dark, a reply from every panel). Also run it if any step above stops early | dark, all answer |
| R5-10 | `0x02` of all 20 panels, against the R5-1 baseline | fields as the overnight plan's rules |

Darkness in these steps is always an all-off frame, never a range byte. After R5-10 the arena is mixed
again: last byte 5 lights panel 3 and is dark on the other 19. Ask Michael whether panel 3 goes back to
`range2` (one more flash, uniform arena) or stays on `range5`; until he answers, send range 5 to panel 3
only, and say in the summary which image panel 3 is on.

