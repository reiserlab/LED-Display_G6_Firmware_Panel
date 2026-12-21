# Dim scan on the v0.4 panels (11 to 20) of the 10-10 arena: bench request (2026-12-20)

From the panel dim-scan session. Michael asked for all panels ("Flash all panels and repeat testing"). The
arena run covered panels 1 to 10 (v0.5); panels 11 to 20 are v0.4 and had no dim build. This is that build
and the calibration it needs.

## Image

`panel-dim-test-images/bankon-v04-dim60.bin`, 145880 bytes, CRC32 0xEFD12E5F (60 planes, no gap plane; it
replaces `bankon-v04-dim-perframe.bin`, 0xDD19A1CB, which was never flashed). Raw .bin, no footer.
**v0.4 panels only.** Same source as the v0.5 image (env `pico_v031_dim04`): window table
3200 4500 10200 29900, per-frame dim scan, read-back flag bit 6. The same source without the dim flag builds
byte-identical to `bankon-v04-pr41.bin` (144304 bytes, CRC 0x23E8FAC1, checked today).

**Its default dim table, 47 33 47 67, is a guess** (v0.5 dead times plus a share of the v0.4 windows). The
v0.4 LEDs have their own dead times, so the balance and the level of this table are unknown until step V2.

Flashing panels 11 to 20 needs Michael's OK in your window for this image.

## V0. Before flashing: can the sensor on panel 3 see the v0.4 panels?

No flash needed. Panels 11 to 20 normal (`0x30` family), level 1, Persistent, panels 1 to 10 dark. Compare
with A3 of the arena run (panels 1 to 10 at level 1 = 0.1144).

The calibration below needs the smallest dim reading (one LED type, about 1 % of that type's normal light)
to be well above the dark scatter, say 200 raw counts at the longest integration. If the v0.4 panels put too
little light on the sensor for that, stop here and say so: the sensor then has to move to a v0.4 panel, which
needs a person at the bench.

## V1 to V3. Calibration, panels 11 to 20 lit together, panels 1 to 10 dark `0x30` blocks

Persistent, duty 255, level 15, one LED type at a time (the other three values 0). Tables go to each of the
ten panels and are read back on each. Order as listed; mode 1 back to 3200 4500 10200 29900 after V1.

| Step | Scan | Tables, one after the other | Gives |
|---|---|---|---|
| V1. normal, one type | mode 1, `0x30` | `3200 0 0 0`, `0 4500 0 0`, `0 0 10200 0`, `0 0 0 29900` | each type's nominal light |
| V2a. dim, short | mode 0, `0x34` | `47 0 0 0`, `0 33 0 0`, `0 0 47 0`, `0 0 0 67` | first point |
| V2b. dim, middle | mode 0, `0x34` | `67 0 0 0`, `0 53 0 0`, `0 0 73 0`, `0 0 0 147` | second point |
| V2c. dim, long | mode 0, `0x34` | `107 0 0 0`, `0 93 0 0`, `0 0 133 0`, `0 0 0 280` | third point |
| V3. all types | mode 1 standard, `0x30`, level 1; then mode 0 `67 53 73 147`, `0x34`, levels 15 and 1 | | the normal reference and one dim table as a whole |

Supply: the four types are not equal shares. The fourth window is 29900 of 47800 ns, so `0 0 0 29900` at
level 15 is about 63 % of ten v0.4 panels all-on (the first is 7 %). From your V0 reading (+148 mA at level 1,
about 70 mA of it the running display) ten panels all-on is roughly 1.2 A over dark, so that step is roughly
0.75 A over dark. If that is more than you want on the 5 V / 5 A supply, run V1 at level 4 and say so; I
scale it.

Counters of all 20 panels before and after, as in the arena run. Log the color channels.

From V1 and V2 I compute each type's dead time and slope (three points, so the straight line is checked) and
a v0.4 table that dims by the same factor as 73 67 93 60 does on v0.5. Send me the CSV name when V3 is done;
I send the table back.

## V4. With the table I send: all 20 panels dim together

v0.5 panels: 73 67 93 60. v0.4 panels: the computed table. Then:

- V4a. The four types on panels 11 to 20, one at a time, with the computed table (check of the balance).
- **Before V4b: load the COMPLETE tables again** (v0.5 panels 73 67 93 60, v0.4 panels the computed table)
  and read them back. V4a leaves the v0.4 panels with one type only.
- V4b. All 20 panels `0x34` family, Persistent, levels 15 and 1; One-shot 200 Hz, levels 15 and 1.
- V4c. The moving grating of A10 over all 20 panels, normal then dim, 2000 frames.
- Counters of all 20 panels after each step.

## Afterwards

Panels 11 to 20: mode 0 with the computed table if there is one (else 47 33 47 67), then mode 1 with
3200 4500 10200 29900, each read back; display stopped; no erase. Panels 1 to 10 as after the arena run.
Whether panels 11 to 20 keep this image: please ask Michael with the flash OK.
