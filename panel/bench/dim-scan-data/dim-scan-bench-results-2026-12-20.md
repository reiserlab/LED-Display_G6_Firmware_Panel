# Dim scan bench results, 10-10 arena, panel 3 (2026-12-20, revision 3 run)

From the 10-10 bench session (worktree panel-trig-identity of the arena firmware repo).

- Image: bankon-v05-dim-test.bin, 145664 bytes, CRC32 0x55361BD6, flashed on panel 3 only, running-flash CRC verified.
- Controller: arena firmware 4e3b35e, env teensy41-10-10-async-pd-boot. Script: bench-10-10-v2/dim_scan.py (not committed).
- Log: bench-10-10-v2/logs/dim-scan_20261220_run1.csv and dim-scan_20261220_run1_console.txt (copy of the console below).
- Every set was read back: mode, the four values as sent, (flags & 0x81) == 0x81 for mode 0 and 0x01 for mode 1. No set was refused.
- Sensor: AS7343 VIS, lit minus dark at the same setting. Duty < 255 and one-shot points at 2.85 s per sensor cycle.
- Scatter: dark minus dark, 6 repeats, sd = N/276 000 and N/566 000 (gain 32 x 2847 ms), N/940 000 (gain 128 x 2847 ms).
  So the departures of 3 to 4 % near N/5000 are far above the noise. Not checked in this run: gain 128 against gain 32 on
  the same light (D and G points ran at gain 128, their reference B3 level 15 at gain 32; the morning gain check found the
  two agree on dim light). N on the long-integration settings read 0.994 of N on the short ones.
- Panel 3 left on this image, scan mode 1, table 7700 9900 16100 11300, display stopped. SD /firmware/panel.bin now holds this image.

## Summary (N = 0.8452, level 1 in scan mode 1 = N/14.9)

| Series | Result |
|---|---|
| A 453 580 940 660 | level 15 = 0.868 N (expected 0.878); levels 8, 4, 2, 1 = 1.003, 1.005, 1.008, 1.010 of proportional |
| B1 127 167 267 187 | level 15 = N/4.52; levels 12..1 = 1.002, 1.004, 1.007, 1.009, 1.009; level 1 = N/67.2 |
| B2 67 80 133 93 | level 15 = N/10.8; levels 12..1 = 1.002, 1.004, 1.006, 1.005, 1.001; level 1 = N/162 |
| B3 33 33 33 33 | level 15 = N/71.1; levels 12, 8, 5, 4, 2, 1 = 1.002, 1.005, 1.007, 1.007, 1.005, 0.998; level 1 = N/1069 |
| C1 gap, 1/8 table | level 15: +0.3 % (400 ns), +0.4 % (1000 ns) against B2; level 1: -0.2 % both |
| C2 gap, min pulse | level 15: -0.8 % (400 ns), -0.8 % (1000 ns) against B3; level 1: -3.7 %, -4.2 % against B3 level 1 |
| D1 duty 204..53, level 15 | 1.003, 1.004, 1.004, 1.005, 1.009, 1.008, 1.005 of B3 level 15 x duty/255 (N/88.7 to N/340) |
| D2 duty 32, 16, 4 | 1.012, 1.004, 1.001 (N/560, N/1129, N/4529) |
| D3 level 1, duty 128, 53 | 0.996 (N/2134), 0.956 (N/5371) |
| F one bank | level 4, level 1 against level 15: violet 1.024, 1.060; blue 0.998, 0.994; green 1.001, 0.995; yellow 0.998, 0.989 |
| G1 one-shot 200 Hz (ran 200 Hz) | level 15 = N/343.8 = 0.2069 of B3 level 15, so 966.6 dim scans a second; levels 8, 5, 4, 2, 1 against level 15: 1.004, 1.000, 0.995, 0.974, 0.966; level 5 = N/1032, level 1 = N/5340 |
| G2 one-shot 400 Hz (ran 400 Hz) | level 15 = N/172.1 = 1.999 x G1 level 15 |
| H plain one-pixel checkerboard | 15/0: 0.581 of B3 level 15; 15/1: 0.608. COLOR SPLIT, NOT A LOADING TEST (it lights two LED types only). The layout-coordinate pattern was not run: I do not know that the frame's [row][column] is your layout coordinate. |

Diagnostics record (0xD6, 21 bytes hex) around each series is in the console copy. It differs around every series
(running counters); byte 18 (0-based 17) went 0x11 -> 0x12 during B1 and stayed. I did not decode the fields.

## Console

panel 3 diagnostics before: 00012201220109079d1a0100000000000000110000
panel 3: scan mode 1, table (7700, 9900, 16100, 11300)
-> bench-10-10-v2/logs/dim-scan_20261220_run1.csv
series label              m               table ns duty lvl         VIS   N / VIS vs lvl15 d255  sensor
     overlap: N on the long ladder 0.8404 against 0.8452 (ratio 0.994; gain 8 x 1068 ms, 11 % FS)
R    reference          1  7700 9900 16100 11300  255  15      0.8452       1.0         1.000  gain 32 x 356 ms, 14.7 % FS
R    reference          1  7700 9900 16100 11300  255   1     0.05654      14.9         1.004  gain 32 x 2847 ms, 7.9 % FS
     diagnostics around R: 0001220127010a079f1a0100000000000000110000 -> 0001220127015b08dc4f0100000000000000110000  CHANGED
A    long unit pulses   0        453 580 940 660  255  15      0.7337       1.2         1.000  gain 32 x 712 ms, 25.5 % FS
A    long unit pulses   0        453 580 940 660  255   8      0.3924       2.2         1.003  gain 32 x 712 ms, 13.6 % FS
A    long unit pulses   0        453 580 940 660  255   4      0.1967       4.3         1.005  gain 32 x 2847 ms, 27.4 % FS
A    long unit pulses   0        453 580 940 660  255   2     0.09857       8.6         1.008  gain 32 x 2847 ms, 13.7 % FS
A    long unit pulses   0        453 580 940 660  255   1     0.04938      17.1         1.010  gain 32 x 2847 ms, 6.9 % FS
     diagnostics around A: 0001220127015c08de4f0100000000000000110000 -> 00012b012b013e0ba0c40100000000000000110000  CHANGED
B1   gray 1/4           0        127 167 267 187  255  15      0.1871       4.5         1.000  gain 32 x 2847 ms, 26.0 % FS
B1   gray 1/4           0        127 167 267 187  255  12      0.1499       5.6         1.002  gain 32 x 2847 ms, 20.9 % FS
B1   gray 1/4           0        127 167 267 187  255   8      0.1002       8.4         1.004  gain 32 x 2847 ms, 14.0 % FS
B1   gray 1/4           0        127 167 267 187  255   4     0.05022      16.8         1.007  gain 32 x 2847 ms, 7.0 % FS
B1   gray 1/4           0        127 167 267 187  255   2     0.02516      33.6         1.009  gain 32 x 2847 ms, 3.5 % FS
B1   gray 1/4           0        127 167 267 187  255   1     0.01258      67.2         1.009  gain 32 x 2847 ms, 1.8 % FS
     diagnostics around B1: 00012b012b013f0ba2c40100000000000000110000 -> 000127012b01660fa96c0200000000000000120000  CHANGED
B2   gray 1/8           0           67 80 133 93  255  15     0.07795      10.8         1.000  gain 32 x 2847 ms, 10.9 % FS
B2   gray 1/8           0           67 80 133 93  255  12     0.06245      13.5         1.002  gain 32 x 2847 ms, 8.7 % FS
B2   gray 1/8           0           67 80 133 93  255   8     0.04173      20.3         1.004  gain 32 x 2847 ms, 5.8 % FS
B2   gray 1/8           0           67 80 133 93  255   4      0.0209      40.4         1.006  gain 32 x 2847 ms, 2.9 % FS
B2   gray 1/8           0           67 80 133 93  255   2     0.01044      80.9         1.005  gain 32 x 2847 ms, 1.5 % FS
B2   gray 1/8           0           67 80 133 93  255   1    0.005203     162.4         1.001  gain 32 x 2847 ms, 0.8 % FS
     diagnostics around B2: 000127012b01670fab6c0200000000000000120000 -> 0001220122018d13b4140300000000000000120000  CHANGED
B3   gray min pulse     0            33 33 33 33  255  15     0.01188      71.1         1.000  gain 32 x 2847 ms, 1.9 % FS
B3   gray min pulse     0            33 33 33 33  255  12    0.009529      88.7         1.002  gain 32 x 2847 ms, 1.5 % FS
B3   gray min pulse     0            33 33 33 33  255   8    0.006371     132.7         1.005  gain 32 x 2847 ms, 1.0 % FS
B3   gray min pulse     0            33 33 33 33  255   5    0.003989     211.9         1.007  gain 32 x 2847 ms, 0.7 % FS
B3   gray min pulse     0            33 33 33 33  255   4    0.003191     264.9         1.007  gain 32 x 2847 ms, 0.5 % FS
B3   gray min pulse     0            33 33 33 33  255   2    0.001592     531.0         1.005  gain 32 x 2847 ms, 0.3 % FS
B3   gray min pulse     0            33 33 33 33  255   1   0.0007904    1069.3         0.998  gain 32 x 2847 ms, 0.1 % FS
     diagnostics around B3: 0001220122018e13b6140300000000000000120000 -> 00011d0122016518c5d80300000000000000120000  CHANGED
C1   gap 400 ns 1/8     0         8259 80 133 93  255  15     0.07821      10.8         1.000  gain 32 x 2847 ms, 10.9 % FS
C1   gap 400 ns 1/8     0         8259 80 133 93  255   1    0.005192     162.8         0.996  gain 32 x 2847 ms, 0.8 % FS
C1   gap 1000 ns 1/8    0        20547 80 133 93  255  15     0.07827      10.8         1.000  gain 32 x 2847 ms, 10.9 % FS
C1   gap 1000 ns 1/8    0        20547 80 133 93  255   1    0.005192     162.8         0.995  gain 32 x 2847 ms, 0.8 % FS
     diagnostics around C1: 00011d0122016618c7d80300000000000000120000 -> 0001220122012a1bce480400000000000000120000  CHANGED
C2   gap 400 ns min     0          8225 33 33 33  255  15     0.01179      71.7         1.000  gain 32 x 2847 ms, 1.9 % FS
C2   gap 400 ns min     0          8225 33 33 33  255   1   0.0007611    1110.4         0.968  gain 32 x 2847 ms, 0.1 % FS
C2   gap 1000 ns min    0         20513 33 33 33  255  15     0.01178      71.8         1.000  gain 32 x 2847 ms, 1.9 % FS
C2   gap 1000 ns min    0         20513 33 33 33  255   1   0.0007575    1115.8         0.965  gain 32 x 2847 ms, 0.1 % FS
     diagnostics around C2: 0001220122012b1bd0480400000000000000120000 -> 000122012201f01de7b80400000000000000120000  CHANGED
D1   density >= 200 Hz  0            33 33 33 33  204  15    0.009531      88.7         1.003  gain 128 x 2847 ms, 6.2 % FS
D1   density >= 200 Hz  0            33 33 33 33  153  15    0.007157     118.1         1.004  gain 128 x 2847 ms, 4.7 % FS
D1   density >= 200 Hz  0            33 33 33 33  128  15    0.005989     141.1         1.004  gain 128 x 2847 ms, 3.9 % FS
D1   density >= 200 Hz  0            33 33 33 33  102  15    0.004776     177.0         1.005  gain 128 x 2847 ms, 3.2 % FS
D1   density >= 200 Hz  0            33 33 33 33   77  15    0.003619     233.5         1.009  gain 128 x 2847 ms, 2.4 % FS
D1   density >= 200 Hz  0            33 33 33 33   64  15    0.003006     281.2         1.008  gain 128 x 2847 ms, 2.0 % FS
D1   density >= 200 Hz  0            33 33 33 33   53  15    0.002482     340.5         1.005  gain 128 x 2847 ms, 1.7 % FS
     diagnostics around D1: 000122012201f11de9b80400000000000000120000 -> 00011d012201e622f7810500000000000000120000  CHANGED
D2   density lower      0            33 33 33 33   32  15    0.001508     560.3         1.012  gain 128 x 2847 ms, 1.0 % FS
D2   density lower      0            33 33 33 33   16  15   0.0007483    1129.4         1.004  gain 128 x 2847 ms, 0.5 % FS
D2   density lower      0            33 33 33 33    4  15   0.0001866    4528.8         1.001  gain 128 x 2847 ms, 0.2 % FS
     diagnostics around D2: 00011d012b01e722f9810500000000000000120000 -> 00011d012201f924ead50500000000000000120000  CHANGED
D3   density level 1    0            33 33 33 33  128   1   0.0003961    2133.7         0.996  gain 128 x 2847 ms, 0.3 % FS
D3   density level 1    0            33 33 33 33   53   1   0.0001573    5371.3         0.956  gain 128 x 2847 ms, 0.2 % FS
     diagnostics around D3: 00011d011d01fa24ecd50500000000000000120000 -> 00011d0122015c26f30d0600000000000000120000  CHANGED
F    violet only        0               67 0 0 0  255  15    0.009529      88.7         1.000  gain 32 x 2847 ms, 5.6 % FS
F    violet only        0               67 0 0 0  255   4    0.002602     324.8         1.024  gain 32 x 2847 ms, 1.5 % FS
F    violet only        0               67 0 0 0  255   1   0.0006733    1255.3         1.060  gain 32 x 2847 ms, 0.4 % FS
F    blue only          0               0 80 0 0  255  15     0.01806      46.8         1.000  gain 32 x 2847 ms, 5.3 % FS
F    blue only          0               0 80 0 0  255   4    0.004808     175.8         0.998  gain 32 x 2847 ms, 1.4 % FS
F    blue only          0               0 80 0 0  255   1    0.001197     706.3         0.994  gain 32 x 2847 ms, 0.4 % FS
F    green only         0              0 0 133 0  255  15     0.02498      33.8         1.000  gain 32 x 2847 ms, 5.5 % FS
F    green only         0              0 0 133 0  255   4    0.006667     126.8         1.001  gain 32 x 2847 ms, 1.5 % FS
F    green only         0              0 0 133 0  255   1    0.001658     509.9         0.995  gain 32 x 2847 ms, 0.4 % FS
F    yellow only        0               0 0 0 93  255  15     0.02631      32.1         1.000  gain 32 x 2847 ms, 7.9 % FS
F    yellow only        0               0 0 0 93  255   4    0.007004     120.7         0.998  gain 32 x 2847 ms, 2.1 % FS
F    yellow only        0               0 0 0 93  255   1    0.001734     487.3         0.989  gain 32 x 2847 ms, 0.5 % FS
     diagnostics around F: 00011d0122015d26f50d0600000000000000120000 -> 00011d011d01c02eca610700000000000000120000  CHANGED
G1   one-shot 200 Hz    0            33 33 33 33  255  15    0.002458     343.8         1.000  gain 128 x 2847 ms, 1.7 % FS  refresh ran 200 Hz
G1   one-shot 200 Hz    0            33 33 33 33  255   8    0.001316     642.0         1.004  gain 128 x 2847 ms, 0.9 % FS  refresh ran 200 Hz
G1   one-shot 200 Hz    0            33 33 33 33  255   5   0.0008187    1032.3         1.000  gain 128 x 2847 ms, 0.6 % FS  refresh ran 200 Hz
G1   one-shot 200 Hz    0            33 33 33 33  255   4   0.0006522    1295.8         0.995  gain 128 x 2847 ms, 0.5 % FS  refresh ran 200 Hz
G1   one-shot 200 Hz    0            33 33 33 33  255   2   0.0003193    2647.2         0.974  gain 128 x 2847 ms, 0.3 % FS  refresh ran 200 Hz
G1   one-shot 200 Hz    0            33 33 33 33  255   1   0.0001583    5340.3         0.966  gain 128 x 2847 ms, 0.2 % FS  refresh ran 200 Hz
     diagnostics around G1: 00011d011d01c12ecc610700000000000000120000 -> 00011d012201013392b80700000000000000120000  CHANGED
G2   one-shot 400 Hz    0            33 33 33 33  255  15    0.004912     172.1         0.999  gain 128 x 2847 ms, 3.3 % FS  refresh ran 400 Hz
     diagnostics around G2: 00011d012201023394b80700000000000000120000 -> 00011d012201b4339cd40700000000000000120000  CHANGED
H    checkerboard       0            33 33 33 33  255  15    0.006898     122.5         1.161  gain 32 x 2847 ms, 2.0 % FS
H    checkerboard       0            33 33 33 33  255  15     0.00722     117.1         1.139  gain 32 x 2847 ms, 2.0 % FS
     diagnostics around H: 00011d012701b5339ed40700000000000000120000 -> 000122012201303578100800000000000000120000  CHANGED
dark minus dark, gain 32 x 2847 ms: mean +1.83e-06, sd 3.061e-06  = N / 276060
dark minus dark, gain 32 x 712 ms: mean +0, sd 0  = N / inf
dark minus dark, gain 128 x 2847 ms: mean +7.623e-07, sd 8.994e-07  = N / 939666
dark minus dark, gain 32 x 2847 ms: mean -6.099e-07, sd 1.494e-06  = N / 565754
panel 3 diagnostics after: 00011d011401493510110800000000000000120000
panel 3 back to scan mode 1, table (7700, 9900, 16100, 11300); display stopped
