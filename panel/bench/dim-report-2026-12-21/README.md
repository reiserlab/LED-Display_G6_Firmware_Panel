# Panel dimming page (2026-12-21)

`panel-dim-report-2026-12-21-v2.html` is a single-file page for readers outside the bench work:
how the range byte works (gray level, range, table) and what the light sensor and the
photodetector measured on the 10-10 arena on 2026-12-20 and 21. Open it in a browser; it needs
no network and no other file. The full record of the work is `../dim-scan-2026-12-20.md`.

## Where it comes from

- **First edition:** written by the bench session of the 10-10 arena from its own figure and
  page scripts (`report_figs.py`, `report_html.py` in the arena repo's bench folder
  `bench-10-10-v2/`). The first edition and those two scripts are not in this repo.
- **Second edition (this file):** made from the first edition by the scripts in this folder.
  It has a plainer summary at the top (why the duty cycle goes away, the brightness span, how
  exact the range steps are), a word list, three redrawn figures, plainer wording, and the
  results of the afternoon of 2026-12-21 at the end of section 7.

| File | What |
|---|---|
| `make_page_v2.py` | Takes the first edition's HTML, applies each text replacement exactly once (it stops if one does not match), swaps three figures after checking each by its caption, writes the page |
| `explainer_fig_v2.py` | First figure: one row after a trigger edge, and what gray level, range and table change (`00_explainer_v2.png`) |
| `small_figs_v2.py` | Panel temperatures and error counters of the overnight test (`02_soak_temps_counters_v2.png`); two rows that follow each other, in Persistent and One-shot mode (`13_pd_persistent_oneshot_v2.png`) |

## To rebuild

The figure scripts read the 10-10 session's bench folder: the photodetector records (`.npz`
files, not in this repo) and the read-back log of the overnight test (a copy of that log is in
`../dim-scan-data/range2-soak_20261221_run3_readbacks.jsonl`). `explainer_fig_v2.py` also
imports that folder's `report_figs.py` for its helpers (which record of a set is drawn: the one
with the most light). The page is a dated record: the scripts are here to show how it was made,
and they cannot be run from this repo alone.

```
python3.14 explainer_fig_v2.py <bench-10-10-v2 folder> 00_explainer_v2.png
python3.14 small_figs_v2.py    <bench-10-10-v2 folder> .
python3.14 make_page_v2.py     <first edition .html>
```

Needs numpy and matplotlib.

## Numbers in the summary and where they are from

- Ranges 1 to 4 within 5 % of the exact value (summed light x 2^range against range 0; worst
  1.043), gray levels within 2 % (ranges 0 to 5; level 1 at range 6 reads 2 to 4 % low), range 5 within 2 %, range 6 6 to 11 % too bright: light
  sensor, Persistent mode, one v0.4 and one v0.5 panel and the whole arena, report section 5y.
  It is not a step-to-step ratio: panel 16's step from range 3 to range 4 alone is 5.1 % short.
- By color on v0.5 (violet about 10 % low at range 4, up to 12 % at range 5, up to about 25 %
  at range 6): photodetector and light sensor on panel 3, section 5 of the page.
- v0.4 violet 23 % low, 31 % low, 36 % high at ranges 4 to 6: sensor channel 405 nm, Persistent,
  standard table (0.77, 0.69, 1.36), report section 5y. The v0.4 panels' slots 3 and 4 are
  green and yellow-orange, not yellow and orange-red.
- The 1,080 trials of the overnight test ran on the first build (`range2`, ranges 0 to 4). The
  newer build (`floor2`) has only the part cycle of 15 trials of section 5y.
- Useful pulse length at ranges 5 and 6 (7 to 33 ns): (window / 15 - dead time) / 2^range with
  the v0.5 table 7700, 9900, 16100, 11300 ns and dead times 39, 25, 26, 13 ns.
- Brightness span: 15 gray levels x 64 = 960 at one frame rate (a span; there are 105
  settings). Measured: range 6, level 1 is 1/939 of range 0, level 15, both One-shot at 200
  frames a second. 1/4,700 of Persistent full brightness is that times 5 (1000 scans a second
  against 200 frames); 1/9,400 at 100 frames a second is computed, not measured.
- "Row" on the page is a scan row: the 20 LEDs of one schematic row, 5 of each color, which
  `panel/src/layout.cpp` places in a band two LED lines high. The test pattern of the
  photodetector records was a block of 10 x 10 LEDs, so up to 10 LEDs of a row were lit.
- The step in the Persistent / One-shot figure is the change from one row to the next row of
  the same panel (only panel 3 was lit; rows follow each other without a gap). The lit rows
  read 0.31 to 0.54 V in the Persistent records, so the detector does not see them equally. The
  records are 79 us long: 15 pulses of one row and the first 11 of the next. The Persistent
  record is chosen to start on a row of the same height as the One-shot record (167 of 500
  records do); that the two are the same row is likely, not shown.
