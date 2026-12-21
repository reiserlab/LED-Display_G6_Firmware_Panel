# Counted scan only, range byte: first test on one panel (2026-12-20, night)

From the panel dim-scan session. Michael: "Start cleanup in parallel converting duty into range", and
"How soon until we can test on 10-10?". This build has NOT run on any panel. Flashing needs Michael's OK
in your window, per image.

## Images

| File | Panels | Size | CRC32 | Build |
|---|---|---|---|---|
| `bankon-v05-range.bin` | v0.5 (1 to 10) | 144440 bytes | 0xF83CB649 | `pico_v031_bankon`, `-DBANK_WINDOWS_NS=7700,9900,16100,11300` |
| `bankon-v04-range.bin` | v0.4 (11 to 20) | 144440 bytes | 0xD919FE72 | `pico_v031_bankon`, `-DBANK_WINDOWS_NS=3200,4500,10200,29900 -DDEAD_NS=37,23,26,20` |
| `panel-usb-console-v05-range.uf2` | a lone v0.5 panel on USB | 152088 bytes (.bin) | 0x8DF10535 | `pico_v031_bankwin`, `-DSCAN_BANK_WINDOWS_DEFAULT=1` and the v0.5 table |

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

## Test: panel 3 (v0.5, the panel under the sensor)

Corrected after the 10-10 session's note that the sensor sits on panel 3 and sees panel 8 by cross-light
only (3655 counts at level 15: range 4, level 1 would be about 15 counts). Panel 3 already has its
references from `tg-priority_20261220_run1`: B15 = N = 0.925402 (`0x31`, BCM), C15 = 0.99170 N (`0x35`,
table 7700 9900 16100 11300, the counted scan at the pulse widths of range 0). If the sensor has been
touched since, read both again before the flash, plus `0x35` level 1 (C1). Panel 3 then has no BCM scan
any more; panels 1, 2, 4 to 7, 9, 10 keep it.

| Step | What | Expect |
|---|---|---|
| RG0 | Flash panel 3 to the v0.5 image. It runs tg (no flashing fix), so this flash can fail on a bar page: recover with one all-off and program again. Verify. Then 5 times from itself, 15 s apart. | MATCH; the 5 from the new image on the first attempt |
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

If time is short: RG0, RG2, RG3 (range 4 only), RG4, RG5, RG8, RG11 (gate HIGH and LOW).

**Then, on Michael's word:** one v0.4 panel with the v0.4 image (its row is 48.67 µs, longer than any
row measured so far): the BCM reference before the flash, then RG2, RG3 at range 0, RG5 and the
counters.

Not in this request: the other 18 panels, the arena's own commands (ALL_ON, SD patterns: dark until
the arena firmware sends ranges).
