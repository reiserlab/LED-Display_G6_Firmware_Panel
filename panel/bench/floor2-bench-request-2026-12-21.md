# Bench request: the `floor2` image, shortest pulse 2 clock cycles (2026-12-21)

For the 10-10 arena session, and for a photodetector on the bench. Michael: "2 cycles as min on time
would be awesome! We should have it ready for photodetector measurements tomorrow".

**State: built, host tests pass, never run on a panel.** The column PIO program is new, so the first
step on hardware is a regression gate (FL1 to FL9), not the new ranges. Flash only with Michael's OK in
the window of the session that flashes, per image, and only after the overnight soak on `range2` has
ended. This message is not that OK.

## Images (`panel/bench/range-scan-images/`, copies in the notes folder `panel-dim-test-images/`)

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-floor2.bin` | v0.5 | 144792 bytes | 0xACB495AB |
| `bankon-v04-floor2.bin` | v0.4 | 144792 bytes | 0xCB0A8D8B |
| `panel-usb-console-v05-floor2.bin` | lone panel on USB | 152536 bytes | 0x25E96FDD |
| `panel-usb-console-v05-floor2.uf2` (the same firmware) | lone panel on USB | 305152 bytes | 0x514EED18 |

## What changed against `range2` and `range5`

1. **The column program.** One data word per plane (delay in bits 0 to 11, the 20 column bits above),
   and the columns are cleared by one instruction. A plane lights its columns for **delay + 2** cycles
   (was delay + 5): the shortest pulse is 2 cycles, 13.3 ns (was 5 cycles, 33.3 ns). A plane takes
   pulse + 3 cycles (was pulse + 2), so the columns are dark for 3 cycles (20 ns) between two pulses
   (was 2 cycles).
2. **Pulse widths of ranges 0 to 5 on the two standard tables are the same clock-cycle counts as
   before.** Only tables with short windows change in their high ranges (the derived Triggered table
   from range 4: orange-red 4 cycles where it was held at 5).
3. **Range 6 = 1/64** is new (last byte 6). Bytes 7 to 255 are dark. On `range2` byte 5 and 6 are dark,
   on `range5` byte 6 is dark: darkness is always an all-off frame, never a range byte, and ranges 5
   and 6 go only to panels whose image CRC you have checked.
4. **Rows are 60 cycles (0.4 µs) longer** with four lit banks: v0.5 standard 46.27 µs (was 45.87), v0.4
   standard 49.07 µs (was 48.67), v0.5 derived Triggered 16.37 µs (was 15.97). One lit bank and three
   dark ones: 0.5 µs shorter (`0 0 0 16000` is 17.87 µs, was 18.37). The Persistent scan stays at
   1000 a second.
5. **The `P` diagnostic** (only in the SPI diagnostic builds, not in these images) prints the PIO
   delay: lit cycles are now delay + 2, not + 5.
6. Commands, `0x05`, `0x07`, stored records and the page 2 checksums are unchanged (derived, falling:
   0x5790 on v0.5, 0x3D29 on v0.4).
7. **A table with windows below 500 ns now gives what it asks.** Earlier images made 33 ns pulses from
   any such window; this one makes 2, 3 or 4 cycles. A script that used a small table to get "the
   33 ns floor" must ask for it: window 500 ns.
8. **Two costs of the longer rows, both unmeasured.** (a) v0.4 standard table at range 0: 20 rows are
   981 µs (were 973) before the time between rows, so the Persistent scan may run slower than 1000 a
   second on v0.4 panels (never measured, also not on `range2`). (b) Triggered with the derived tables: the v0.5 row is 16.37 µs
   (was 15.97) and the v0.4 row 17.27 µs (was 16.87), plus the trigger latency (1 to 2 µs). On a rig
   with an 18 µs gap the v0.4 derived row does not fit any more with 1 µs latency (it had 0.1 µs to
   spare); such a rig sets its own Triggered table.
9. **Range 6 is in this image for the measurement.** Whether it stays a range is Michael's call after
   the numbers.

Unit pulses in clock cycles (violet, blue, yellow, orange-red), and the time past the dead time in ns:

| v0.5 standard table | range 4 | range 5 | range 6 |
|---|---|---|---|
| Pulse, cycles | 10, 10, 14, 9 | 8, 7, 9, 5 | 7, 5, 6, 4 |
| Pulse minus dead time, ns | 28, 42, 67, 47 | 14, 22, 34, 20 | 8, 8, 14, 14 |
| Against an exact halving, model | -7 %, +5 %, +3 %, +2 % | -3 %, +9 %, +4 %, -12 % | +3 %, -16 %, -14 %, +18 % |

Model only (pulse minus the build's dead time). The dead time is not a sharp edge, so ranges 5 and 6
will differ from it; that difference is what the measurement is for.

## FL. Regression gate on panel 3 (v0.5, under the sensor)

Report what you read. Limits apply where a row says so; they are the proof that the new program makes
the same pulses as the old one.

| Step | What | Expected |
|---|---|---|
| FL1 | **Before the flash, on `range2`:** Persistent `0x31`, level 15, ranges 0 to 4: VIS and the four channels, dark before and after each. Triggered `0x32`, 8 kHz, derived table, level 15, ranges 0 to 3. These are the references for FL2 and FL7 (the sensor may have moved since 5s). Then flash `bankon-v05-floor2.bin`; image CRC; pages 1 and 2. `0x02` and `0xD6` of all 20 panels after the reboot: the baseline for FL9 | 0xACB495AB; 0x5790; derived |
| FL2 | Persistent `0x31`, level 15, ranges 0 to 4: VIS and the four channels | VIS and each channel within 2 % of its own FL1 reading at that range: **limit** (same pulses, so the same light, channel by channel; the 640 nm channel is the one that shows a cut last pulse of a row). For information, VIS x 2^r in 5s: 0.993, 1.015, 1.035, 1.004 |
| FL3 | Persistent `0x31`, ranges 0 and 4, levels 15, 8, 4, 2, 1; dark before and after each level | level / 15 within 2 %: **limit** |
| FL4 | Persistent `0x31`, level 15, last byte 7, 8, 16, 128, 255 | 0 net counts: **limit** |
| FL5 | One-shot `0x30`, the same frame at 200 and 400 a second, ranges 0 and 4, levels 15 and 1 | Persistent x rate / 1000 within 2 %: **limit** |
| FL6 | One-shot `0x30`, two patterns in turn at 200 and 400 a second, range 0 | as the still frames within 1 % |
| FL7 | Triggered `0x32`, 8 kHz, derived table, level 15: ranges 0 to 6. Then range 0 at 16 and 32 kHz | ranges 0 to 3 within 2 % of FL1: **limit** (the same pulses). Ranges 4 to 6 reported (pulses 7 6 7 4, 6 5 5 3, 6 4 5 3 cycles: coarse; range 4 is one cycle shorter on orange-red than on `range2`) |
| FL8 | Gated `0x33`, line HIGH, ranges 0 and 4; line LOW; 500 Hz half HIGH | as Persistent within 2 %: **limit**; dark; half |
| FL9 | `0x02` and `0xD6` of all 20 panels against FL1: scan faults, queue drops, skipped frames, errors | panel 3 scan faults 0: **limit**. Note: a fault count of 0 does not prove every pulse was made (a column word that comes more than 10 cycles late costs the last pulse of a row without a fault; host test). FL2 is the check for that |

**Stop rule:** if a limit of FL2, FL3, FL4, FL5, FL7 or FL9 fails, stop, send the logs to the panel
session, and ask Michael whether panel 3 goes back to `range2`. FL6 and FL8 failing alone: report and
go on.

## R. Ranges 5 and 6 on panel 3 (after the gate)

| Step | What | Expected (model) |
|---|---|---|
| R1 | Persistent `0x31`, level 15, ranges 5 and 6: VIS and the four channels, long integration, dark before and after | range 5 x 32 / range 0 about 1.0; range 6 x 64 / range 0 about 1.0. Channels as the table above, violet probably lower |
| R2 | Persistent `0x31`, ranges 5 and 6, levels 15, 8, 4, 2, 1 | proportional to the level within 3 %: **limit** (the count is exact) |
| R3 | One-shot `0x30` at 200 and 400 a second, ranges 5 and 6, levels 15 and 1, net counts reported | level 1 at 200 a second: about B15 / 2400 (range 5), B15 / 4800 (range 6); 400 / 200 = 2.00 within 3 %: **limit** if the net counts are above 200 |
| R4 | By eye, dark room: Persistent ranges 5 and 6 at level 15 and level 1, the whole panel lit: evenness LED to LED and row to row, color against range 4 | reported |

## PW. Light against pulse width, one clock cycle at a time (the photodetector measurement)

This is the direct test of the short pulses. A window of N x 100 ns makes a unit pulse of exactly N
cycles at range 0 (N x 100 / 15 ns = N x 6.67 ns). Session tables only (`0x05` action 0, mode 1): nothing
is stored, and a reboot or the last step restores the panel.

| Step | What | Expected |
|---|---|---|
| PW1 | Table `N00 N00 N00 N00` for N = 2, 3, 4, 5, 6, 7, 8, 10, 12, 15, 20, 30, 50, 77 (windows 200 to 7700 ns), Persistent `0x31`, level 15, range 0. Sensor: VIS and the four channels, long integration at the low end, dark before and after each N. Read page 0 after each `0x05` | each LED gets 15 pulses of N cycles in every scan (15000 a second). Light per type about proportional to N x 6.67 ns minus its dead time (39, 25, 26, 13 ns): orange-red from N = 3, blue and yellow from N = 4 or 5, violet from N = 6 or 7. N = 5 is the old floor (33 ns, measured in 5b and 5k: compare). N = 77 is violet's range 0 pulse |
| PW2 | One LED type at a time, **with the same timing as PW1**: table `N00 N00 N00 N00`, and a frame that lights the LEDs of one type only (your one-type frames), N = 2 to 10, each of the four types | the same numbers per type, without the other types in the sensor's channels: the clean dead-time curve |
| PW2b | Optional, the recovery question: the same type alone by table (`N00 0 0 0` and so on, all LEDs lit), N = 3, 5, 10. Here the pulses of the LED are N + 18 cycles apart, in PW2 4 N + 12 | equal to PW2 if the light of a pulse does not depend on the pause before it; a difference is a result |
| PW3 | Level 1 at N = 2 to 6, all four types | 1/15 of PW1 at that N within 3 % where the net counts are above 200 |
| PW4 | Restore: `0x05` action 0, mode 1, table 7700 9900 16100 11300; page 2; FL2 range 0 once more | 0x5790; as FL2 |

**With a fast detector (photodiode and amplifier on a scope, 100 MHz or more), next to the panel:**

| Step | What | Expected |
|---|---|---|
| PD1 | PW1 at N = 2, 3, 5, 10, 30, one lit pixel block under the detector, scope triggered on a row: the pulse train of one row | an LED gets 15 pulses per row, (4 N + 12) cycles apart: 133 ns at N = 2, 213 ns at N = 5, 2.13 µs at N = 77. **All 15 the same height, the last included**: a last pulse that is lower or missing means the row switched off before its columns were done; tell the panel session. Best with SPI traffic running (One-shot frames at 200 a second) as well as with a still frame |
| PD2 | One type at a time (PW2 frames), N = 2 to 10: the shape and area of one optical pulse | area against N: the dead-time curve; the pulse may be a few ns wide and well below the electrical width |
| PD3 | Electrical, if a 200 MHz scope and probe are at hand (the AD3 scope, 125 MS/s, cannot resolve 13 ns): one column pin, N = 2, 3, 5 | 13.3, 20, 33.3 ns at the pin; 20 ns low between two pulses of adjacent planes when the pin is lit in both (scan mode 0 only) |
| PD4 | Which trigger edge the light follows (open since 5s, RG20): Triggered `0x32`, 8 kHz, 25 % HIGH, table TB falling, then TB rising (payloads in `range-scan-bench-request-2026-12-20.md`). Also with the derived table, falling: the time from the edge to the end of the last light of a row | the row starts 1 to 2 µs after the falling edge, then after the rising edge: 31 µs apart. Derived v0.5 table: last light about 16.3 µs after the first, plus the latency: the number a rig's gap is checked against |
| PD4b | **Restore after PD4** (it leaves TB rising in the panel's session): before PD4 read page 1 and note whether a stored Triggered table exists (flag bit 1; none expected). After PD4: erase, payload `02 00 D0 07 FC 08 AC 0D 60 09 ED`, as RG21, unless a stored table existed, in which case tell the panel session instead. Read pages 1 and 2 | page 1 flags 0x09 (applied, derived), byte [2] = 0; checksum 0x5790 |
| PD5 | Row length: Persistent, standard table, range 0: first to last pulse of a row | about 46.2 µs from the first pulse to the end of the last; the 20 rows follow each other directly and the scan repeats every 1000 µs |

**Lone panel on USB instead of the arena** (`panel-usb-console-v05-floor2`). This console has `B`, `W`,
`S`, `X` and `G` only (no `t`, `F` or `P`: those are other builds):

- `B` shows the scan mode and table (the image starts in bank-window mode with the v0.5 table).
- `W200,200,200,200` (or `W200,0,0,0` for one type by table) sets the window table; `W7700,9900,16100,11300`
  restores it.
- `G31,<range>,0,0,15`: one Persistent frame, half of the LEDs at level 15, at that range; it stays up
  until the next command. So `W500,500,500,500` then `G31,0,0,0,15` is 5-cycle pulses, and
  `W7700,9900,16100,11300` then `G31,6,0,0,15` is range 6. The detector goes over the lit half.
- `G31,0,200,2000,15`: two half-lit frames in turn at 200 a second for 2 s, then the `S` lines (scan
  period and frame times): the scan rate with changing frames. With `W3200,4500,10200,29900` first, this
  is the v0.4 row length on a v0.5 panel: **the scan period, reported** (1000 µs, or longer by what
  the 49.07 µs rows take; never measured).
- `X<hex>` sends one whole wire message (display commands, `0x05`, `0x07`), for a full-field frame.

Half of the LEDs at level 15, range 0, standard table is about half the full USB current: fine on a
USB port, but prefer the short windows or ranges 3 to 6 for long holds.

## Afterwards

Shutdown as in the overnight plan (trigger LOW, all-off, 6 s, all-off, sensor dark, a reply from every
panel), after PW4 and PD4b have put the table and the Triggered configuration back (page 2: 0x5790). The arena is then mixed: panel 3 on `floor2` (ranges 0 to 6), the other 19 on `range2` (0 to 4).
Ask Michael whether panel 3 stays or goes back; say in the summary which image it is on.
