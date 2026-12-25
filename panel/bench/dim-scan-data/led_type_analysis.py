#!/usr/bin/env python3
"""Per-LED-type light from the AS7343 color channels of a dim-scan bench run.

Usage: python3 led_type_analysis.py dim-scan_20261220_run1.csv

The one-bank series (F, level 15) gives the spectrum of each LED type as the
sensor's nine color channels see it. Every other point is fitted as a sum of
those four spectra (least squares), which gives the light of each LED type.
Pure Python, no numpy.
"""
import csv, sys

CH = ['F1_405', 'F2_425', 'FZ_450', 'F3_475', 'F4_515', 'F5_550', 'FY_555', 'FXL_600', 'F6_640']
NAMES = ['violet', 'blue', 'green', 'yellow']
WIN = (7700, 9900, 16100, 11300)
WIDTHS = {'A': (453, 580, 940, 660), 'B1': (127, 167, 267, 187),
          'B2': (67, 80, 133, 93), 'B3': (33, 33, 33, 33)}

rows = list(csv.DictReader(open(sys.argv[1])))

def spec(r):
    return [(float(r[c + '_raw']) - float(r[c + '_dark_raw'])) / (float(r['gain']) * float(r['tint_ms']))
            for c in CH]

def get(tag, level, duty=255):
    return [r for r in rows if r['label'].split()[0] == tag
            and int(r['level']) == level and int(r['duty']) == duty][0]

BASIS = [spec([r for r in rows if r['label'].startswith('F ' + n) and int(r['level']) == 15][0])
         for n in NAMES]

def solve(a, b):
    n = len(b)
    m = [row[:] + [b[i]] for i, row in enumerate(a)]
    for i in range(n):
        p = max(range(i, n), key=lambda k: abs(m[k][i]))
        m[i], m[p] = m[p], m[i]
        for k in range(i + 1, n):
            f = m[k][i] / m[i][i]
            for j in range(i, n + 1):
                m[k][j] -= f * m[i][j]
    x = [0.0] * n
    for i in reversed(range(n)):
        x[i] = (m[i][n] - sum(m[i][j] * x[j] for j in range(i + 1, n))) / m[i][i]
    return x

def decomp(r):
    y = spec(r)
    ata = [[sum(BASIS[i][c] * BASIS[j][c] for c in range(len(CH))) for j in range(4)] for i in range(4)]
    aty = [sum(BASIS[i][c] * y[c] for c in range(len(CH))) for i in range(4)]
    x = solve(ata, aty)
    fit = [sum(BASIS[i][c] * x[i] for i in range(4)) for c in range(len(CH))]
    err = (sum((fit[c] - y[c]) ** 2 for c in range(len(CH))) / sum(v * v for v in y)) ** 0.5
    return x, err

ref = [r for r in rows if r['label'] == 'R reference' and int(r['level']) == 15][0]
nominal, err = decomp(ref)
print('nominal, in units of the one-bank series light:', ' '.join('%.2f' % v for v in nominal),
      ' (fit error %.3f)' % err)

print('\nLight of each LED type at level 15, as a fraction of its nominal light,')
print('and the same divided by 15 x width / window (1.00 = light proportional to pulse width)')
print('%-3s %-20s %s | %s' % ('', 'widths ns', ' '.join('%9s' % n for n in NAMES), ' '.join('%7s' % n for n in NAMES)))
for t in ('A', 'B1', 'B2', 'B3'):
    x, err = decomp(get(t, 15))
    f = [x[k] / nominal[k] for k in range(4)]
    on = [round(WIDTHS[t][k] * 0.15) / 0.15 for k in range(4)]       # width as lit, 6.67 ns steps
    eff = [f[k] / (15 * on[k] / WIN[k]) for k in range(4)]
    print('%-3s %-20s %s | %s  (fit error %.3f)' % (t, ' '.join(str(w) for w in WIDTHS[t]),
          ' '.join('%9.5f' % v for v in f), ' '.join('%7.3f' % v for v in eff), err))

b3 = decomp(get('B3', 15))[0]
def line(label, r, base, exp):
    x = decomp(r)[0]
    print('%-36s %s' % (label, '  '.join('%s %.3f' % (NAMES[k], x[k] / base[k] / exp) for k in range(1, 4))))

print('\nRatio to proportional, per LED type (violet left out: too little light at 33 ns)')
for l in (12, 8, 5, 4, 2, 1):
    line('B3 level %d' % l, get('B3', l), b3, l / 15)
for d in (204, 128, 53):
    line('D1 level 15, duty %d' % d, get('D1', 15, d), b3, d / 255)
for d in (128, 53):
    line('D3 level 1, duty %d' % d, get('D3', 1, d), b3, d / 255 / 15)
g15 = decomp(get('G1', 15))[0]
for l in (8, 5, 4, 2, 1):
    line('G1 one-shot 200 Hz level %d' % l, get('G1', l), g15, l / 15)
for gap in (400, 1000):
    for r in [r for r in rows if r['label'].startswith('C2 gap %d' % gap)]:
        line('C2 gap %d ns level %s' % (gap, r['level']), r, b3, int(r['level']) / 15)
