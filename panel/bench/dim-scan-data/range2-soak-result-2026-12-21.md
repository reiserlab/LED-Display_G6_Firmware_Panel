# range2 overnight soak result, 2026-12-21 (bench session)

All 20 panels on range2 (v0.5 0xB971EA36 on 1-10, v0.4 0x7E4C0779 on 11-20), controller on
feat/panel-trig-identity bench build (3e72dde), sensor on panel 3. Files: `range2-soak_20261221*`.

| Run | Time (ET) | Cycles | Trials | Outside limits | Why it ended |
|---|---|---|---|---|---|
| 1 | 00:35-01:59 | 7 | 280 | 0 | Test-script bug: read-back sent while a frame showed |
| 2 | 02:00-02:30 | 2 | 80 | 0 | Test-script bug: frame-pacing timing race |
| 3 | 02:31-06:27 | 22 | 720 | 0 | Planned end |

Run 3 trials: One-shot 300, Persistent 107, two-pattern Persistent 70, dark checks 70,
Triggered 102 (derived, TB falling, TB rising via raw 0x07), Gated 71. Repeats 0.

- Read-backs (29 in run 3, every cycle start and after each long run): pages 0/1 and checksums
  (0x5790 / 0x3D29) as baseline on all 20; queue_drops, scan_faults, frames_skipped 0 everywhere;
  errors_shown 0 except panel 3 = 1 (the deliberate glyph test before the soak), unchanged.
- Checkpoints on panel 3 alone, relative to first cycle of run 3: Persistent 0.994-1.007 at
  ranges 0, 2, 4 and levels 15, 1; One-shot 200 /s 0.987-1.004. No trend.
- Long runs in run 3 (10 min each, 4 of them): One-shot 400 /s largest change 0.64 % and 0.70 %;
  Triggered 8 kHz derived 0.05 %; transition lists 12 pairs each, 0 outside 5 %.
- Temperature: 30.4-39.8 C across panels (warmest panel 17, coolest panel 3).
- Shutdown procedure each time: arena dark, every panel answers.

Not covered: Gray_2, Triggered ranges 3-4, controller frame count, supply current, power-cut
fallback. Morning repeats (range 4 levels 3-5 with darks before/after; A4 with lit before/after)
and floor2 not started; floor2 needs Michael's OK in the bench session.
