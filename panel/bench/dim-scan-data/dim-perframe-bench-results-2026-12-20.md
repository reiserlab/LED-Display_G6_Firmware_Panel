# Per-frame dim image: bench results, 2026-12-20

Image `bankon-v05-dim-perframe.bin`, 145976 bytes, CRC32 0x8DAF8E22, on panel 3 of the arena_10-10 v2 bench
(upload status 0, program status 0, verify MATCH). Controller build 4e3b35e (`teensy41-10-10-async-pd-boot`).
Script: `bench-10-10-v2/dim_perframe.py --panel 3 --trigger-hz 8000` in worktree `panel-trig-identity`.
Sensor AS7343 on panel 3, VIS channel, counts / (gain x ms). N = normal frame, level 15 = 0.8434.

## Use run 2. Run 1 has a floor.

- **Run 1** (`dim-perframe_20261220_run1.csv`): the 0x34-family frame went to all 20 panels. The other 19 panels
  (PR 41 images) do not know the command and show their error pattern. The sensor saw this as a constant floor of
  N/18.6 under every dim frame, also under 0x36 / 0x37. After the run, panels 2, 4 and 13 read errors_shown = 38;
  panel 3 read 0. Do not use the run 1 dim values.
- **Run 2** (`dim-perframe_20261220_run2.csv`): only the panel 3 block has the 0x34 family; the other 19 blocks are
  dark 0x30-family blocks. Floor gone; errors_shown on panels 2 and 4 stayed at 38. Exit 0, every table set read
  back OK, panel 3 counters (drops, errors shown, frames skipped, scan faults) 0 -> 0.

## Run 2 summary

| Step | Result |
|---|---|
| P0 | page 0: mode 1, table 7700 9900 16100 11300, flags 0x09 |
| P1 normal | level 15 = N; level 1 = N/14.9 (1.005) |
| P2 dim, default 53 40 53 33 | level 15 = N/37.9; levels 12, 8, 4, 2, 1 = 1.002, 1.004, 1.004, 1.001, 0.991 of proportional (level 1 = N/573) |
| P3 normal after dim, no command between | 0.996 N |
| P4 dim again | 0.996 of P2 |
| P5 dim 33 33 33 33 | level 15 = N/71.5; level 1 = N/1113 (0.963) |
| P6 normal with dim table loaded | 0.995 N |
| P7 duty 128, 53 | N/142.0 (1.003), N/340.3 (1.011) |
| P8 one-shot 200 Hz, 33x4 | level 15 = N/344.1 (1.004); level 1 = N/5391 (0.957); counters unchanged |
| P9a normal Triggered / Gated, 8 kHz on DIO 2 | 0x32 = N/7.2, 0x33 = N/1.4 |
| P9b dim 0x36 / 0x37 | dark (-3.3e-06 N, 0); counters unchanged |
| P10 default table restored | 0.997 of P2 |
| M 73 67 93 60 | level 15 = N/15.3; levels 8, 4, 2, 1 = 1.004, 1.005, 1.004, 0.997 (level 1 = N/230.5); one-shot 200 Hz level 15 = N/73.5 (1.007), level 1 = N/1111 (0.993) |
| L row loading, both halves | 0.02835, 0.02838 = 1.030, 1.031 of half of M level 15 |
| K1 single bank normal / N | violet 0.2026, blue 0.2452, green 0.2752, yellow 0.2742 (sum 0.997) |
| K2 / K1 (default dim table) | violet 0.0295, blue 0.0242, green 0.0265, yellow 0.0282 (sum K2 / P2 = 1.021) |
| K3 / K1 (73 67 93 60) | violet 0.0687, blue 0.0650, green 0.0678, yellow 0.0648 (sum K3 / M = 1.015) |
| dark minus dark, 2.85 s | sd N/282 000 (gain 32), N/753 000 (gain 128) |

Cleanup done: dim table 53 40 53 33, mode 1 standard table, display stopped, display mode / refresh / DIO role
restored. Panel 3 stays on this image; SD /firmware/panel.bin holds it too (name v05-dim-perframe).

Not done: by-eye evenness check; alternating 0x30 / 0x34 one-shot test.

## Console, run 2

```
P0   page 0: scan mode 1, table (7700, 9900, 16100, 11300), flags 0x09
     diagnostics: PanelDiag(status=0, format=1, temp_avg_c=28.1, temp_last_c=28.1, samples=7413, msg_count=284150, queue_drops=0, errors_shown=0, frames_skipped=0, sample_us_max=8, scan_faults=0)
-> bench-10-10-v2/logs/dim-perframe_20261220_run2.csv
P1   0x31 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.8434           N/1.0  gain 32 x 356 ms, 14.7 % FS
P1   0x31 lvl  1 duty 255  7700 9900 16100 11300 VIS      0.0565          N/14.9  x1.005 of expected  gain 32 x 2847 ms, 7.9 % FS
P2   0x35 lvl 15 duty 255            53 40 53 33 VIS     0.02226          N/37.9  gain 32 x 2847 ms, 3.1 % FS
P2   0x35 lvl 12 duty 255            53 40 53 33 VIS     0.01784          N/47.3  x1.002 of expected  gain 32 x 2847 ms, 2.5 % FS
P2   0x35 lvl  8 duty 255            53 40 53 33 VIS     0.01192          N/70.7  x1.004 of expected  gain 32 x 2847 ms, 1.7 % FS
P2   0x35 lvl  4 duty 255            53 40 53 33 VIS    0.005961         N/141.5  x1.004 of expected  gain 32 x 2847 ms, 0.8 % FS
P2   0x35 lvl  2 duty 255            53 40 53 33 VIS    0.002971         N/283.8  x1.001 of expected  gain 32 x 2847 ms, 0.4 % FS
P2   0x35 lvl  1 duty 255            53 40 53 33 VIS    0.001471         N/573.3  x0.991 of expected  gain 32 x 2847 ms, 0.2 % FS
P3   0x31 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.8402           N/1.0  x0.996 of expected  gain 32 x 712 ms, 29.2 % FS  [no command between P2 and P3 but the frame]
P4   0x35 lvl 15 duty 255            53 40 53 33 VIS     0.02217          N/38.0  x0.996 of expected  gain 32 x 2847 ms, 3.1 % FS
P5   0x35 lvl 15 duty 255            33 33 33 33 VIS      0.0118          N/71.5  gain 32 x 2847 ms, 1.9 % FS
P5   0x35 lvl  1 duty 255            33 33 33 33 VIS   0.0007575        N/1113.4  x0.963 of expected  gain 32 x 2847 ms, 0.1 % FS
P6   0x31 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.8388           N/1.0  x0.995 of expected  gain 32 x 712 ms, 29.2 % FS  [dim table loaded]
P7   0x35 lvl 15 duty 128            33 33 33 33 VIS     0.00594         N/142.0  x1.003 of expected  gain 128 x 2847 ms, 3.9 % FS
P7   0x35 lvl 15 duty  53            33 33 33 33 VIS    0.002478         N/340.3  x1.011 of expected  gain 128 x 2847 ms, 1.7 % FS
P8   0x34 lvl 15 duty 255            33 33 33 33 VIS    0.002451         N/344.1  x1.004 of expected  gain 128 x 2847 ms, 1.6 % FS
P8   0x34 lvl  1 duty 255            33 33 33 33 VIS   0.0001564        N/5391.3  x0.957 of expected  gain 128 x 2847 ms, 0.2 % FS
     P8 counters (drops, errors shown, frames skipped, scan faults): (0, 0, 0, 0) -> (0, 0, 0, 0)  unchanged
P9a  0x32 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.1174           N/7.2  gain 128 x 2847 ms, 65.4 % FS  [control, trigger 8000 Hz on Digital IO 2]
P9a  0x33 lvl 15 duty 255  7700 9900 16100 11300 VIS      0.5865           N/1.4  gain 32 x 1068 ms, 30.7 % FS  [control, trigger 8000 Hz on Digital IO 2]
P9b  0x36 lvl 15 duty 255            33 33 33 33 VIS  -2.744e-06  dark (-3.3e-06 N)  gain 128 x 2847 ms, 0.1 % FS  [trigger 8000 Hz on Digital IO 2]
P9b  0x37 lvl 15 duty 255            33 33 33 33 VIS           0  dark (0.0e+00 N)  gain 128 x 2847 ms, 0.1 % FS  [trigger 8000 Hz on Digital IO 2]
     P9 counters: (0, 0, 0, 0) -> (0, 0, 0, 0)  unchanged
P10  0x35 lvl 15 duty 255            53 40 53 33 VIS     0.02218          N/38.0  x0.997 of expected  gain 32 x 2847 ms, 3.1 % FS
M    0x35 lvl 15 duty 255            73 67 93 60 VIS     0.05505          N/15.3  gain 32 x 2847 ms, 7.7 % FS
M    0x35 lvl  8 duty 255            73 67 93 60 VIS     0.02948          N/28.6  x1.004 of expected  gain 32 x 2847 ms, 4.1 % FS
M    0x35 lvl  4 duty 255            73 67 93 60 VIS     0.01475          N/57.2  x1.005 of expected  gain 32 x 2847 ms, 2.1 % FS
M    0x35 lvl  2 duty 255            73 67 93 60 VIS    0.007366         N/114.5  x1.004 of expected  gain 32 x 2847 ms, 1.0 % FS
M    0x35 lvl  1 duty 255            73 67 93 60 VIS    0.003659         N/230.5  x0.997 of expected  gain 32 x 2847 ms, 0.5 % FS
M    0x34 lvl 15 duty 255            73 67 93 60 VIS     0.01147          N/73.5  x1.007 of expected  gain 128 x 2847 ms, 6.5 % FS
M    0x34 lvl  1 duty 255            73 67 93 60 VIS   0.0007593        N/1110.7  x0.993 of expected  gain 128 x 2847 ms, 0.5 % FS
L    0x35 lvl 15 duty 255            73 67 93 60 VIS     0.02835          N/29.7  x1.030 of expected  gain 32 x 2847 ms, 4.0 % FS  [lit where (row // 2 + column // 4) % 2 == 0]
L    0x35 lvl 15 duty 255            73 67 93 60 VIS     0.02838          N/29.7  x1.031 of expected  gain 32 x 2847 ms, 4.0 % FS  [lit where (row // 2 + column // 4) % 2 == 1]
K1v  0x31 lvl 15 duty 255             7700 0 0 0 VIS      0.1709           N/4.9  gain 32 x 712 ms, 25.1 % FS
K1b  0x31 lvl 15 duty 255             0 9900 0 0 VIS      0.2068           N/4.1  gain 32 x 712 ms, 15.2 % FS
K1g  0x31 lvl 15 duty 255            0 0 16100 0 VIS      0.2321           N/3.6  gain 32 x 712 ms, 12.9 % FS
K1y  0x31 lvl 15 duty 255            0 0 0 11300 VIS      0.2313           N/3.6  gain 32 x 712 ms, 17.4 % FS
K2v  0x35 lvl 15 duty 255               53 0 0 0 VIS    0.005039         N/167.4  gain 32 x 2847 ms, 2.9 % FS
K2b  0x35 lvl 15 duty 255               0 40 0 0 VIS    0.005013         N/168.2  gain 32 x 2847 ms, 1.5 % FS
K2g  0x35 lvl 15 duty 255               0 0 53 0 VIS    0.006151         N/137.1  gain 32 x 2847 ms, 1.4 % FS
K2y  0x35 lvl 15 duty 255               0 0 0 33 VIS    0.006532         N/129.1  gain 32 x 2847 ms, 2.0 % FS
K3v  0x35 lvl 15 duty 255               73 0 0 0 VIS     0.01175          N/71.8  gain 32 x 2847 ms, 6.9 % FS
K3b  0x35 lvl 15 duty 255               0 67 0 0 VIS     0.01344          N/62.8  gain 32 x 2847 ms, 3.9 % FS
K3g  0x35 lvl 15 duty 255               0 0 93 0 VIS     0.01573          N/53.6  gain 32 x 2847 ms, 3.5 % FS
K3y  0x35 lvl 15 duty 255               0 0 0 60 VIS     0.01498          N/56.3  gain 32 x 2847 ms, 4.5 % FS
     K2 / K1 per LED type (default dim table): violet 0.0295, blue 0.0242, green 0.0265, yellow 0.0282
     K3 / K1 per LED type (73 67 93 60):       violet 0.0687, blue 0.0650, green 0.0678, yellow 0.0648
     sum of K1 / N = 0.997, sum of K2 / P2 = 1.021, sum of K3 / M = 1.015
dark minus dark, gain 32 x 2847 ms: mean +1.22e-06, sd 2.99e-06  = N / 282279
dark minus dark, gain 128 x 2847 ms: mean -4.57e-07, sd 1.12e-06  = N / 752745
diagnostics at the end: PanelDiag(status=0, format=1, temp_avg_c=28.1, temp_last_c=28.1, samples=14651, msg_count=561549, queue_drops=0, errors_shown=0, frames_skipped=0, sample_us_max=14, scan_faults=0)
counters over the run: (0, 0, 0, 0) -> (0, 0, 0, 0)
panel 3: dim table (53, 40, 53, 33), scan mode 1, table (7700, 9900, 16100, 11300); display stopped
```
