# Per-frame dim image on the arena: bench results, 2026-12-20

Image `bankon-v05-dim-perframe.bin` (145976 bytes, CRC32 0x8DAF8E22) now on **panels 1 to 10** (the v0.5 panels),
each flashed with Michael's OK in the bench session's window and verified MATCH; page 0 on each: mode 1,
7700 9900 16100 11300, flags 0x09; counters 0. Michael: the panels keep this image.

**Panels 11 to 20 are v0.4** (configuration checksum 0x3D29, `bankon-v04-pr41.bin`, CRC 0x23E8FAC1, verified).
They were not flashed and got dark 0x30-family blocks in every frame. So "all" in this run = the 10 v0.5 panels,
not 20. A 20-panel run needs a v0.4 build of the image.

Script `bench-10-10-v2/dim_arena.py --dim-panels 1-10 --trigger-hz 8000` (worktree `panel-trig-identity`).
CSV `dim-arena_20261220_run1.csv`. Sensor on panel 3. N = panel 3 alone, normal, level 15 = 0.8456.
"one" = panel 3 only lit, "set" = panels 1 to 10 lit. Exit 0. Every dim table set was sent per panel and read
back on each of the 10 panels.

## Counters

Queue drops, errors shown, frames skipped, scan faults of all 20 panels, read before the run and after every
step (A1 to A10, R1 to R3): **no change on any panel**. Panels 1 to 10: (0, 0, 0, 0). Panels 11 to 20:
(0, 38, 0, 0) throughout (the 38 are from run 1 of the panel 3 test).

## Values

| Step | Result |
|---|---|
| A1 one, normal | level 15 = N; level 1 = N/14.9 |
| A2 one, dim, default table (never set since boot) | level 15 = N/37.9; level 1 = N/574.9 |
| A3 set, normal level 1 | 0.1144 = N/7.4; **s = 1.0186** |
| A4 set, dim, default table (never set on 9 of the panels) | level 15 = N/18.7 (1.002 of A2 x (1 + s)); level 1 = N/285.7 (0.997); **s = 1.0226, 1.0124** |
| A5 one, 73 67 93 60 | level 15 = N/15.3; level 1 = N/230.6 |
| A5 set, 73 67 93 60 | level 15 = N/7.6 (1.000); level 1 = N/114.0 (1.002); **s = 1.0196, 1.0230** |
| A6 set, One-shot 200 Hz | level 15 = N/36.4 (1.005 of A5 x 0.2069); level 1 = N/549.2 (1.003) |
| A7 set, duty 128, 53 | N/15.0 (1.003), N/36.2 (1.007) |
| A8 set, 0x36 / 0x37, trigger 8 kHz on DIO 2 | dark (0, -2.2e-06 N); no counter change |
| A9n set, normal level 1, One-shot 200 Hz | N/35.5 (1.007 of A3 x 0.2069) |
| A9 alternating 0x30 level 1 / 0x34 level 15, One-shot 200 Hz | 2000 frames in 10.0 s; N/36.1 = 0.997 of half A9n plus half A6 level 15 |
| A10 grating, normal levels 1/0 | 2000 frames in 10.00 s, 0 late; each dim panel counted 2005 messages over the step |
| A10 grating, dim levels 15/0 | 2000 frames in 10.00 s, 1 late; each dim panel counted 2004 messages |
| R1 one, 73 67 93 60, duty 128 | level 15 = N/30.4 (1.003); level 1 = N/457.8 (1.004) |
| R1 one, duty 53 | level 15 = N/73.1 (1.007); level 1 = N/1096.5 (1.012) |
| R2 one, default table, One-shot 200 Hz | level 15 = N/182.1 (1.005); level 1: see below |
| R3 one, normal | level 4 = N/3.7 (1.016), level 2 = N/7.4 (1.019), level 1 = N/14.9 (1.005) |

s (light of the other 9 dim panels on the sensor, as a fraction of panel 3's): 1.0186 normal; 1.0226 and 1.0124
dim default; 1.0196 and 1.0230 dim 73 67 93 60. All within 0.6 % of the normal-scan value.

**R2 level 1:** the run's reading was 0.001048 (3.4 x expected): an outlier. Repeated right after the run
(`dim-arena_20261220_R2_repeat_console.txt` in the worktree logs, console only, not in the CSV):
level 15 = N/182 twice; level 4 = N/680 (1.004); level 2 = N/1373 (0.994); level 1 = N/2793, N/2801, N/2801
(0.978, 0.975, 0.975 of level 15 / 15). Cause of the one outlier not known (nobody was at the bench; possibly
room light during that lit or dark reading). Use the repeats.

The supply current column (`ma`, lit minus dark) is in the CSV for every point; largest was +238 mA (A5 set level 15).

Notes on A10: the stream held 200 frames/s from the host. The grating runs over panels 1 to 10 in panel-number
order (panel p at columns (p - 1) x 20 ...); whether that is the physical order around the arena was not checked
by eye. "Messages" is the panel's message counter over the step, which includes a few diagnostics reads.

## Not done

By-eye list (evenness, color, flicker, grating, error pattern): nobody at the bench. The v0.4 panels.

## State afterwards

Panels 1 to 10: dim table 53 40 53 33 and mode 1 with 7700 9900 16100 11300, each read back; display stopped;
display mode, refresh rate and DIO role restored; no erase, nothing stored. SD /firmware/panel.bin = this image.
Bench state note: `bench-10-10-v2/PANEL-FIRMWARE-STATE.md` in the worktree.

## Console

```
dim panels [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]: page 0 mode 1, (flags & 0xC1) == 0x01, tables [(7700, 9900, 16100, 11300)]
counters at the start (drops, errors shown, frames skipped, scan faults): 1:(0, 0, 0, 0) 2:(0, 0, 0, 0) 3:(0, 0, 0, 0) 4:(0, 0, 0, 0) 5:(0, 0, 0, 0) 6:(0, 0, 0, 0) 7:(0, 0, 0, 0) 8:(0, 0, 0, 0) 9:(0, 0, 0, 0) 10:(0, 0, 0, 0) 11:(0, 38, 0, 0) 12:(0, 38, 0, 0) 13:(0, 38, 0, 0) 14:(0, 38, 0, 0) 15:(0, 38, 0, 0) 16:(0, 38, 0, 0) 17:(0, 38, 0, 0) 18:(0, 38, 0, 0) 19:(0, 38, 0, 0) 20:(0, 38, 0, 0)
-> bench-10-10-v2/logs/dim-arena_20261220_run1.csv
A1   one 0x31 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.8456           N/1.0  gain 32 x 356 ms, 14.7 % FS  +185 mA
A1   one 0x31 lvl  1 duty 255  7700 9900 16100 11300 VIS     0.05667          N/14.9  gain 32 x 2847 ms, 7.9 % FS  +75 mA
     A1 counters, all 20 panels: unchanged
A2   one 0x35 lvl 15 duty 255            53 40 53 33 VIS     0.02232          N/37.9  gain 32 x 2847 ms, 3.1 % FS  +81 mA
A2   one 0x35 lvl  1 duty 255            53 40 53 33 VIS    0.001471         N/574.9  gain 32 x 2847 ms, 0.2 % FS  +68 mA
     A2 counters, all 20 panels: unchanged
A3   set 0x31 lvl  1 duty 255  7700 9900 16100 11300 VIS      0.1144           N/7.4  gain 32 x 2847 ms, 15.9 % FS  +154 mA
     s from A3 = 1.0186
     A3 counters, all 20 panels: unchanged
A4   set 0x35 lvl 15 duty 255            53 40 53 33 VIS     0.04515          N/18.7  x1.002 of expected  gain 32 x 2847 ms, 6.3 % FS  +210 mA
A4   set 0x35 lvl  1 duty 255            53 40 53 33 VIS     0.00296         N/285.7  x0.997 of expected  gain 32 x 2847 ms, 0.4 % FS  +78 mA
     s from A4: level 15 1.0226, level 1 1.0124  (A3: 1.0186)
     A4 counters, all 20 panels: unchanged
     dim table (73, 67, 93, 60) set and read back on panels [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]
A5   one 0x35 lvl 15 duty 255            73 67 93 60 VIS      0.0553          N/15.3  gain 32 x 2847 ms, 7.7 % FS  +84 mA
A5   one 0x35 lvl  1 duty 255            73 67 93 60 VIS    0.003667         N/230.6  gain 32 x 2847 ms, 0.5 % FS  +68 mA
A5   set 0x35 lvl 15 duty 255            73 67 93 60 VIS      0.1117           N/7.6  x1.000 of expected  gain 32 x 2847 ms, 15.6 % FS  +238 mA
A5   set 0x35 lvl  1 duty 255            73 67 93 60 VIS    0.007417         N/114.0  x1.002 of expected  gain 32 x 2847 ms, 1.0 % FS  +80 mA
     s from A5: level 15 1.0196, level 1 1.0230
     A5 counters, all 20 panels: unchanged
A6   set 0x34 lvl 15 duty 255            73 67 93 60 VIS     0.02323          N/36.4  x1.005 of expected  gain 128 x 2847 ms, 13.0 % FS  +142 mA
A6   set 0x34 lvl  1 duty 255            73 67 93 60 VIS     0.00154         N/549.2  x1.003 of expected  gain 128 x 2847 ms, 0.9 % FS  +110 mA
     A6 counters, all 20 panels: unchanged
A7   set 0x35 lvl 15 duty 128            73 67 93 60 VIS     0.05623          N/15.0  x1.003 of expected  gain 128 x 2847 ms, 31.3 % FS  +151 mA
A7   set 0x35 lvl 15 duty  53            73 67 93 60 VIS     0.02338          N/36.2  x1.007 of expected  gain 128 x 2847 ms, 13.0 % FS  +100 mA
     A7 counters, all 20 panels: unchanged
A8   set 0x36 lvl 15 duty 255            73 67 93 60 VIS           0  dark (0.0e+00 N)  gain 128 x 2847 ms, 0.0 % FS  +71 mA  [trigger 8000 Hz on Digital IO 2]
A8   set 0x37 lvl 15 duty 255            73 67 93 60 VIS   -1.83e-06  dark (-2.2e-06 N)  gain 128 x 2847 ms, 0.0 % FS  +76 mA  [trigger 8000 Hz on Digital IO 2]
     A8 counters, all 20 panels: unchanged
A9n  set 0x30 lvl  1 duty 255  7700 9900 16100 11300 VIS     0.02383          N/35.5  x1.007 of expected  gain 128 x 2847 ms, 13.3 % FS  +125 mA  [One-shot reference for A9]
A9   alternating 0x30 level 1 / 0x34 level 15, One-shot 200 Hz: 2000 frames in 10.0 s = 200 /s; VIS 0.02346 = N/36.1, x0.997 of expected (half of A9n plus half of A6 level 15)
     A9 counters, all 20 panels: unchanged
     A10n counters, all 20 panels: unchanged
A10n grating 0x30 family levels 1/0, One-shot at 200 Hz: 2000 frames sent in 10.00 s = 200 /s (0 late); panel messages over the step: dim panels 2005..2005
     A10d counters, all 20 panels: unchanged
A10d grating 0x34 family levels 15/0, One-shot at 200 Hz: 2000 frames sent in 10.00 s = 200 /s (1 late); panel messages over the step: dim panels 2004..2004
R1   one 0x35 lvl 15 duty 128            73 67 93 60 VIS     0.02785          N/30.4  x1.003 of expected  gain 128 x 2847 ms, 15.6 % FS  +76 mA
R1   one 0x35 lvl  1 duty 128            73 67 93 60 VIS    0.001847         N/457.8  x1.004 of expected  gain 128 x 2847 ms, 1.1 % FS  +68 mA
R1   one 0x35 lvl 15 duty  53            73 67 93 60 VIS     0.01158          N/73.1  x1.007 of expected  gain 128 x 2847 ms, 6.5 % FS  +70 mA
R1   one 0x35 lvl  1 duty  53            73 67 93 60 VIS   0.0007712        N/1096.5  x1.012 of expected  gain 128 x 2847 ms, 0.5 % FS  +66 mA
     R1 counters, all 20 panels: unchanged
     dim table (53, 40, 53, 33) set and read back on panels [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]
R2   one 0x34 lvl 15 duty 255            53 40 53 33 VIS    0.004644         N/182.1  x1.005 of expected  gain 128 x 2847 ms, 2.6 % FS  +109 mA
R2   one 0x34 lvl  1 duty 255            53 40 53 33 VIS    0.001048         N/806.6  x3.444 of expected  gain 128 x 2847 ms, 1.4 % FS  +106 mA
     R2 counters, all 20 panels: unchanged
R3   one 0x31 lvl  4 duty 255  7700 9900 16100 11300 VIS      0.2292           N/3.7  x1.016 of expected  gain 32 x 2847 ms, 31.9 % FS  +99 mA
R3   one 0x31 lvl  2 duty 255  7700 9900 16100 11300 VIS      0.1149           N/7.4  x1.019 of expected  gain 32 x 2847 ms, 16.0 % FS  +82 mA
R3   one 0x31 lvl  1 duty 255  7700 9900 16100 11300 VIS     0.05666          N/14.9  x1.005 of expected  gain 32 x 2847 ms, 7.9 % FS  +76 mA
     R3 counters, all 20 panels: unchanged
counters at the end:   1:(0, 0, 0, 0) 2:(0, 0, 0, 0) 3:(0, 0, 0, 0) 4:(0, 0, 0, 0) 5:(0, 0, 0, 0) 6:(0, 0, 0, 0) 7:(0, 0, 0, 0) 8:(0, 0, 0, 0) 9:(0, 0, 0, 0) 10:(0, 0, 0, 0) 11:(0, 38, 0, 0) 12:(0, 38, 0, 0) 13:(0, 38, 0, 0) 14:(0, 38, 0, 0) 15:(0, 38, 0, 0) 16:(0, 38, 0, 0) 17:(0, 38, 0, 0) 18:(0, 38, 0, 0) 19:(0, 38, 0, 0) 20:(0, 38, 0, 0)
over the run: no counter changed on any panel
panels [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]: dim table (53, 40, 53, 33), scan mode 1 with the starting table; display stopped

R2 repeat one-shot 200 Hz default dim table lvl 15: VIS 0.004644  = N/182  x1.000 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl  1: VIS 0.0003028  = N/2793  x0.978 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl  2: VIS 0.0006157  = N/1373  x0.994 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl  4: VIS 0.001243  = N/680  x1.004 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl  1: VIS 0.0003019  = N/2801  x0.975 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl 15: VIS 0.004641  = N/182  x0.999 of level 15 x lvl/15  gain 128 x 2847 ms
R2 repeat one-shot 200 Hz default dim table lvl  1: VIS 0.0003019  = N/2801  x0.975 of level 15 x lvl/15  gain 128 x 2847 ms
```
