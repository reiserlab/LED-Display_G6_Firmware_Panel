# Counted scan in Triggered and Gated: bench request for the 10-10 arena (2026-12-20, late)

From the panel dim-scan session. Michael: "build the triggered and gated modes and use the 10-10 session
to test everything you can. AD3 is connected".

## Images (flashing needs Michael's OK in your window, per image)

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-dim60-tg.bin` | v0.5 (1 to 10) | 146800 bytes | 0x27405AA6 |
| `bankon-v04-dim60-tg.bin` | v0.4 (11 to 20) | 146800 bytes | 0x6693B6C4 |

They replace `bankon-v05-dim60-fast.bin` (0x27466C0C) and `bankon-v04-dim60-fast.bin` (0xD56F51F9). Source:
branch `mreiser/panel-dim-linear`, commit 2125b9e (local, not pushed). Nothing in them has run on a
panel yet.

## What changed in the panel

1. `0x36` (dim frame, Triggered) and `0x37` (dim frame, Gated) are no longer dark: they run the counted
   scan (15 rounds of four unit pulses; a pixel at level g is lit in g rounds).
2. **Triggered (`0x36`)**: one row per falling edge, as `0x32`. Each LED is lit at trigger rate / 20.
   - It does NOT use the dim unit table. The unit pulse of an LED type is **a 15th of its Triggered
     window**: the table set with 0x07 (page 1 of 0x06), or, with none set, the standard table / 3, exactly
     the table a normal `0x32` frame uses. So level 15 lights a type for its Triggered window per row.
   - To dim a Triggered frame, set a shorter Triggered table (0x07, session-only, action 0). A window of
     500 ns gives the 33 ns unit (the floor); 0 keeps the type dark.
   - The duty byte has no effect (0 is dark).
   - Row length with four lit types = sum of the four windows + 0.87 us (the normal `0x32` row at duty
     255: sum + 0.28 us). In general: the windows + 0.2 us per lit type + 0.7 us per dark type (window 0)
     + 0.07 us, give or take the rounding of each unit pulse to a clock cycle. One 16 us type alone gives
     18.37 us where the normal row is 16.68 us. So a table checked for the normal scan is NOT checked for
     a `0x36` frame: work out the counted row before using it next to an acquisition window.
     A table whose counted row is over 48 us (four lit types: sum above 47.1 us) is dark.
3. **Gated (`0x37`)**: scanned while the gate is HIGH, as `0x33`, with the dim unit table (0xDD action 0,
   mode 0) and the duty byte as row density, as `0x35`.
4. Gated frames, normal and dim, now keep the 1 ms scan period the way Persistent does on the fast
   image (the wait is before a scan, counted from the start of the scan before it). Expect a still
   `0x33` frame with the gate HIGH to read like a still `0x31` frame (up to 4 % above the last image).
5. The v0.4 image boots with the measured dim table 53 47 73 153 (was the guess 47 33 47 67).
6. Nothing else: `0x30` to `0x35`, tables, read-back and flags are as on the fast image. Page 0 flag bit
   6 does not tell this image from the last one: go by the CRC you flashed.

## Tables (v0.5, ns)

Dim unit tables, for `0x35` / `0x37`, and the Triggered table that gives the same units in `0x36`:

| Name | Dim unit table | Triggered table (15 x) | Counted row | Level 15 light per row slot, of the full table |
|---|---|---|---|---|
| TF | 513 660 1073 753 | 7700 9900 16100 11300 | 45.9 us | 1 (measured 0.99 to 1.00 N in Persistent) |
| TA | 173 207 327 227 | 2600 3100 4900 3400 | 14.9 us | about 0.29 (computed from the dead times) |
| TB | 133 153 233 160 | 2000 2300 3500 2400 | 11.1 us | about 0.20 (computed) |
| TD | 73 67 93 60 | 1100 1000 1400 900 | 5.3 us | N / 15.3 (measured) |
| T33 | 33 33 33 33 | 500 500 500 500 | 2.9 us | about N / 71 (measured, color shifted; about N / 350 is its One-shot 200 Hz value) |
| (none set) | 173 220 360 253 | derived: 2567 3300 5367 3767 | 16.0 us | not measured |

TA and TB are new (the dead-time formula of report 5j at f = 0.290 and 0.198); their light and color
balance are part of the test (step R).

Before the test, read page 1 (Triggered table) of every panel and keep it. Afterwards page 1 has to read
as it did: a panel with a stored table gets its stored values applied again (action 0); a panel with none
goes back to "derived" by a power cycle (an erase is allowed only where page 1 showed no stored table).

## R. Reference and regression (v0.5 panels, Persistent, no trigger needed)

| Step | What | Expect |
|---|---|---|
| R1 | `0x31` standard table, duty 255, level 15 (N) | as on the fast image, within 1 % |
| R2 | `0x35` with dim unit tables TF, TA, TB, TD, T33 and 173 220 360 253, level 15, duty 255 | TF 0.99 to 1.00 N; TD N / 15.3; T33 about N / 71; TA about 0.29 N, TB about 0.20 N (within 5 %) |
| R3 | `0x35` TA and TB, one LED type at a time (other three widths 0), against the same type on `0x31` | the four types equal within 5 % for each table |
| R4 | `0x35` TA at levels 8, 4, 2, 1 | level / 15 of R2, within 2 % |
| R5 | counters of all 20 panels before and after the whole request | unchanged |

Each R2 value is the reference P(table) for the Triggered and Gated steps: ratios against it need no dead
times.

## TR. Triggered (`0x36`), trigger = AD3 square wave on Digital IO 2

| Step | What | Expect |
|---|---|---|
| TR1 | no Triggered table set: `0x32` duty 255 and `0x36`, 8 kHz, level 15 | `0x32`: as before this image. `0x36` = 0.400 x P(173 220 360 253) (8000 / 20 / 1000). `0x36` is BELOW `0x32` (see the note) |
| TR2 | Triggered table TA: `0x36` at 8 kHz, levels 15, 8, 4, 2, 1 | level 15 = 0.400 x P(TA); levels proportional within 2 % |
| TR3 | Triggered tables TB, TD, T33, TF: `0x36` at 8 kHz, level 15 and level 1 | 0.400 x P(table); level 1 = level 15 / 15 |
| TR4 | TA, `0x36`, level 15, trigger 1, 2, 4, 8, 16, 32 kHz | light proportional to the trigger rate (0.05 to 1.6 x P(TA)) |
| TR5 | TA and TF, `0x36`, level 15: raise the trigger rate until the light stops rising in proportion | the rate where edges start to be missed; expect above 50 kHz for TA and about 20 kHz for TF |
| TR6 | TA, `0x36` at 8 kHz, duty byte 255, 128, 1, 0 | 255, 128 and 1 equal; 0 dark |
| TR7 | TD, 8 kHz, two half-lit frames in turn at 200 and 400 frames a second, `0x36` and `0x32`, each against its still mean | both about 0.975 and 0.95: a frame change costs about one trigger edge (the build takes about 0.13 ms, an edge comes every 0.125 ms) |
| TR8 | trigger stopped during `0x36` | dark; light returns when the trigger returns |
| TR9 | `0x32` and `0x36` frames in turn at 8 kHz (as the transition test) | each frame's light as when shown alone |
| TR10 | Triggered table 12000 12000 12000 11800 (sum 47.8 us), `0x36` and `0x32` | `0x36` dark (counted row over 48 us); `0x32` lit |

Note for TR1: with the same Triggered table a `0x36` frame is dimmer than a `0x32` frame, and its color
differs, because 15 pulses lose 15 dead times where the normal scan's 4 planes lose 4. Computed from the
v0.5 dead times for the derived table: violet about 18 % less, blue 8 %, slot 3 5 %, slot 4 4 %. Please
record the four types one at a time for `0x32` and `0x36` at the derived table if time allows.

## GA. Gated (`0x37`)

| Step | What | Expect |
|---|---|---|
| GA1 | gate held HIGH: `0x33` standard table and `0x37` TF, TA, TD, level 15, duty 255 | `0x33` = R1 within 1 %; `0x37` = P(table) within 1 % |
| GA2 | gate held HIGH: `0x37` TD, duty 255, 128, 85, 51 | proportional to duty / 255 within 1 % |
| GA3 | gate held HIGH: `0x37` TD, levels 15, 8, 4, 2, 1 | proportional within 2 % |
| GA4 | gate held LOW | dark |
| GA5 | gate = 50 Hz square, 50 %: `0x37` TD and `0x33` | 0.500 of the gate-HIGH value within 2 % |
| GA6 | gate = 500 Hz square, 50 %: `0x37` TD | 0.500 of the gate-HIGH value (one whole scan per HIGH time) |
| GA7 | gate = 250 Hz square, 50 %: `0x37` TD, duty 85 | 0.500 x 85 / 255 of the gate-HIGH duty 255 value; by eye if possible: every row lit, none dark or twice as bright |
| GA8 | gate held HIGH: `0x37` TD, two half-lit frames in turn at 200 and 400 frames a second | 1.00 of the still mean within 1 % |
| GA9 | gate held HIGH: `0x37` TF, the same | about 0.98 and 0.96 (as `0x35` on the fast image) |

GA7 is there because a first version of this change let a gate that dropped just before a scan use up a
row's turn (found in review, fixed before this image): a 250 Hz gate with duty 85 left some rows dark.

If the gate can not be held HIGH with what is on the bench, say so and run GA5 to GA7 only.

## SC. Timing on the AD3 scope (only if a scope channel can see the light or an LED line)

With the trigger on one channel and, on the other, anything that follows the LEDs of one panel (a
photodiode, the panel's supply current, a row or column line):

| Step | What | Expect |
|---|---|---|
| SC1 | `0x32` at 8 kHz, duty 255, Triggered table TA: delay from the falling edge to first light, and time from the edge to the end of the row | the existing delay (about 1 us); row 14.3 us |
| SC2 | `0x36` at 8 kHz, Triggered tables TA and TB: the same | same delay as SC1; rows 14.9 us and 11.1 us |
| SC3 | jitter of the delay over at least 1000 edges, `0x32` and `0x36` | the same for both |

If no such signal is on the bench, skip SC and say so: TR5 bounds the row time from the other side.

## v0.4 panels (11 to 20), short

| Step | What | Expect |
|---|---|---|
| V1 | after the flash (no dim table loaded): `0x35`, level 15 | the 53 47 73 153 value of report 5n (0.072 of the v0.4 N), not the old default's |
| V2 | Triggered table 795 705 1095 2295 (15 x 53 47 73 153): `0x36` at 8 kHz, levels 15 and 1 | 0.400 of V1; level 1 = level 15 / 15 |
| V3 | gate HIGH, `0x37` (default dim table), duty 255 and 51 | 1.00 and 0.200 of V1 |

## By eye, if Michael is at the bench

`0x36` with Triggered table TD at 8 kHz and `0x37` TD with the gate HIGH, a still frame and a slow moving
grating: even, no flicker, no difference from `0x35` TD apart from the brightness in Triggered.

## Afterwards

Default dim table, then the standard scan, each read back; page 1 as it was before; display stopped;
trigger off. Please send the CSV and console logs, and say which steps were not run.
