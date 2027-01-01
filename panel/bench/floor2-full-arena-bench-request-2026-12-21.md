# Bench request: `floor2` on the whole 10-10 arena, as release candidate (2026-12-21)

**Status, 2026-12-21 16:55:** steps 1 and 2 done (19 panels flashed on the first attempt, each
reporting the image's running-app CRC; pages and counters of all 20 read back clean; transcripts
in `dim-scan-data/floor2-arena_20261221/`). Steps 3 to 5 were run as single-panel scans on panel 16 (v0.4) and panel 6
(v0.5), because the light sensor now sits between those two and no longer looks at panel 3. Results in report 5y:
Triggered at ranges 5 and 6 with the derived table is too bright (expected from the pulse
arithmetic, not a fault); on panel 16 One-shot at range 0 reads 3 % high (not explained) and
Triggered range 2 reads 0.940 (the v0.4 rounding), both past the overnight plan's limits; on
panel 6 level 1 at range 6 reads 0.978 (limit 2 %); the rest is inside those limits. One-shot was run at ranges 0, 4, 6 only. The whole arena lit together: a first attempt stopped on its ladder check (One-shot at range 0
reads 1.033, limit 3 %); with that limit at 5 % (a bench exception), 15 of 40 planned trials
ran 16:47 to 16:50 and all 15 pass their light limits; no read-back after them. Open: a whole
soak cycle with a read-back at the end also when interrupted, supply
current, a Triggered run with the table set equal to the standard table (asked for, not run: bench time
capped by the owner, the arena set stops at 16:50), step 6
(no controller with the range byte), the soak, the look by eye.

For the 10-10 session. Any flash needs Michael's OK in your window; this note is not that OK.
Michael's words to the panel session: "Can we test on full arena? coordinate w. 10-10 session
unless something else is urgent".

## Images

Source: panel repository branch `mreiser/panel-dim-linear`, firmware files as at 449b914.

| File (notes folder `panel-dim-test-images/`) | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-floor2.bin` | v0.5 (1 to 10) | 144792 bytes | 0xACB495AB |
| `bankon-v04-floor2.bin` | v0.4 (11 to 20); never on a panel before this test | 144792 bytes | 0xCB0A8D8B |

Arena before the test: `floor2` on panel 3, `range2` on the other 19. Back-out: the `range2`
images (`bankon-v05-range2.bin` 0xB971EA36, `bankon-v04-range2.bin` 0x7E4C0779).
(Added after review, 2026-12-21: a back-out must cover all 20 panels, panel 3 included, with the
running-app CRC read from every panel afterwards. `range2` shows range bytes 5 and 6 dark and has
the same configuration check sums, so a half-done back-out looks healthy with some panels dark.)

## Steps (stop and tell me at the first one that fails)

1. Flash panels 1, 2, 4 to 10 to the v05 image and 11 to 20 to the v04 image. Log every failed
   first attempt (panel, page).
2. Read-back of all 20: running-app CRC, identity pages 1 and 2, `scan_faults` 0, `queue_drops` 0.
3. Whole arena, the set of 5s again on this image: One-shot, Persistent, Gated 500 Hz, Triggered
   8 kHz (derived table), ranges 0 to 6, levels 1, 8, 15; sensor under panel 3 and supply current.
   New against 5s: ranges 5 and 6, and the v0.4 panels on the 2-cycle column program. Keep to the
   5 A limit as before (no all-on at range 0, level 15).
   (Added after review: this line was shorter than the standing rule of
   `overnight-panel-test-plan-2026-12-20.md` and does not replace it: no all-on frame at range 0,
   at most half the LEDs lit at range 0, all-on only at range 2 or higher.)
4. Changing frames on the whole arena, One-shot at 200 and 400 frames per second, ranges 0, 4, 6:
   mean light and the controller's frame count.
5. Range byte 7 and 255 to all panels: dark, no fault.
6. If the controller build with the range byte is ready for the bench (feature bit 14,
   `controller-modes-range-contract-2026-12-21.md`): its own commands on the whole arena (`0xFF`
   with a range, `0x3A`, TRIAL_PARAMS param[11], an old pattern file is refused, `0x30`). If not
   ready, say so; steps 1 to 5 use your bench frames.
7. Tonight: the interleaved soak of 5t on `floor2`, ranges 5 and 6 added, same pass limits.
   (Added after review: not literally. On `floor2` bytes 5 and 6 are valid ranges, so the dark
   test uses 7, 16, 128, 255. A soak trial is graded against the reference reading of the same
   condition taken in the same cycle (repeatability, as `range_soak.py` does), not against the
   halving: how far each range is from the halving is in report 5y and is not a soak criterion.
   Triggered with the derived table at ranges 5 and 6: report only. The One-shot ladder check at
   range 0 with the sensor at panel 16 reads 1.033; the 10-10 session set that limit to 5 %.
   Read-backs as the overnight plan's standing rules: scan_faults, queue_drops, errors_shown,
   frames_skipped, and `msg_count` and `samples` to catch a reboot, per panel, with the time.)
8. By eye, when Michael is at the arena: level 1 at ranges 4, 5, 6 on all panels, both revisions.

Records in the notes folder as before; the panel session writes the report. If your scripts make
another order cheaper, use it and say so.

## Not in this test

The trigger-edge latch (parked, panel repository issue 42). A detector run with the trigger line
recorded.
