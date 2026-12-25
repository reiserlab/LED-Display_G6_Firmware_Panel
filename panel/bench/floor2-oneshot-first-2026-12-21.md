# Bench request: `floor2` on one panel, One-shot first (2026-12-21)

For the 10-10 arena session. This puts the One-shot steps of `floor2-bench-request-2026-12-21.md` first,
as Michael asked ("flash single panel and check light for the new levels", "One shot mode first"). The
rest of that request (Persistent, Triggered, Gated, pulse-width tables, photodetector) follows later
and is unchanged. Flash only with Michael's OK in your window. This file is not that OK.

## State of the image

`floor2` has now run on the lone panel on USB (console image, 2026-12-21 06:53 to 07:04): no scan
fault at any range byte, table or frame rate, and no scan longer than the model beyond the
measurement's tolerance (about 10 cycles a row), also at the fastest feed. That does not show that
the last pulse of a row is whole: a column word 11 cycles late cuts it without a fault and without a
visible change in scan length (host test). The 640 nm channel in O2 is the check for that. No light
has been measured on this image. The arena
image `bankon-v05-floor2.bin` (144792 bytes, CRC32 0xACB495AB) has not run on any panel.

## Steps, panel 3 (v0.5, under the sensor)

Keep one sensor step for a range across O1, O2 and O3 where the counts allow (a step change moved a
reading by up to 0.9 % in the soak). Dark before and after each range.

| Step | What | Expected |
|---|---|---|
| O1 | **Before the flash, on `range2`:** One-shot `0x30`, the same frame at 200 a second, levels 15 and 1, ranges 0 to 4; at 400 a second, level 15, ranges 0 and 4. VIS and the four channels | the references for O2 |
| O1b | **Still before the flash:** the other references of FL1 of the full request, so that its gate needs no second flash: Persistent `0x31`, level 15, ranges 0 to 4; Triggered `0x32`, 8 kHz, derived table, level 15, ranges 0 to 3. Then `0x02` and `0xD6` of all 20 panels | the references for FL2 and FL7 later |
| O2 | Flash `bankon-v05-floor2.bin` to panel 3 only; image CRC; pages 1 and 2; `0x02` and `0xD6` of all 20 panels after the reboot (the baseline for O6: the counters restart). Then the same readings as O1 | 0xACB495AB; 0x5790; derived. VIS and each channel within 2 % of its own O1 reading: **limit** (ranges 0 to 4 are the same clock-cycle counts as on `range2`; the 640 nm channel shows a cut last pulse of a row first) |
| O3 | **The new levels:** One-shot `0x30` at 200 a second, ranges 5 and 6, levels 15, 8, 4, 2, 1; at 400 a second, levels 15 and 1. Long integration, net counts reported | model: range 5 x 32 and range 6 x 64 about equal to range 0 (pulse minus dead time: 14, 22, 34, 20 ns and 8, 8, 14, 14 ns for violet, blue, yellow, orange-red; the dead time is not a sharp edge, so expect a difference, violet probably lower). Within a range, light proportional to the level within 3 % where the net counts are above 200: **limit** (the count is exact). 400 / 200 = 2.00 within 3 %. Level 1, range 6, 200 a second is the dimmest step: about level 15 Persistent range 0 / 4800 by the model |
| O4 | One-shot `0x30`, level 15, last byte 7 and 255 | as a dark reading, by the soak's dark limit (below 40 net counts; the soak's dark readings were at most 1): **limit** |
| O5 | One-shot, two patterns in turn at 200 a second, ranges 0, 5 and 6 | the mean of the two still frames within 1 % |
| O6 | `0x02` and `0xD6` of all 20 panels against the read after the reboot in O2 (the other 19 also against O1b) | panel 3 scan faults 0: **limit** |
| O7 | By eye if someone is at the bench: ranges 5 and 6, level 15 and level 1, One-shot 200 a second: evenness LED to LED and row to row | reported |

Range bytes 5 and 6 are dark on the other 19 panels (`range2`): that is expected.

**Stop rule:** O2, O4 or O6 outside its limit: stop, send the logs to the panel session, ask Michael
whether panel 3 goes back to `range2`. O3 is a measurement: report it whatever it reads.

Afterwards: shutdown as in the overnight plan; say in the summary that panel 3 is on `floor2` and the
other 19 on `range2`. If panel 3 goes back to `range2`, read its image CRC again: the configuration
checksum (0x5790) is the same on both images and does not tell them apart.
