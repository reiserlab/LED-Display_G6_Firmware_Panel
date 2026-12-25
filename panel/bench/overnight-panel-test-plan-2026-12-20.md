# Panel test plan for the range image: gate, roll-out, overnight soak (2026-12-20)

From the panel dim-scan session, for the 10-10 arena session. Michael: "I suggest we move to get this
version as run-ready as possible. We need a full panel testing plan asap ... For overnight testing".

**Image under test** (branch `mreiser/panel-dim-linear`, commit 21124ca, local): counted scan only, the
last byte of every display command is a range (0 to 4, anything else dark), Triggered edge switchable
with `0x07`. Files in `panel/bench/range-scan-images/` and in the shared notes folder:

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-range2.bin` | v0.5 (1 to 10) | 144784 bytes | 0xB971EA36 |
| `bankon-v04-range2.bin` | v0.4 (11 to 20) | 144784 bytes | 0x7E4C0779 |

Nothing of this image has run on a panel. Every flash needs Michael's OK in the window of the session
that flashes; this plan is not that OK. Step details and expected numbers for stage A are in
`range-scan-bench-request-2026-12-20.md` (RG0 to RG21); "what changed for your scripts" there applies
to every stage. Way back: the tg2 images now on the arena (v0.5 `bankon-v05-dim60-tg2.bin` 0xB5C0EF67,
v0.4 `bankon-v04-dim60-tg2.bin` 0xE7E540DA); confirm each panel's image by CRC before its flash.
Panel 3 is the exception: since 22:37 it runs the earlier `range` image (0xF83CB649, measured in
section 5r of the report), so A1 flashes it from `range` to `range2`. Until stage B the arena is mixed:
last byte 255 is full brightness on the 19 tg2 panels and dark on panel 3, last byte 0 the reverse.

**Decisions for this image (Michael, 2026-12-20 late):** "let's start overnight testing" (said in the
panel dim-scan session; the flash OK is still given in the 10-10 window). Scan mode 0 stays in the
image and stays hidden: no step tonight sends it. Range bytes 0 to 4 as built. Dead times stay build
constants. None of this changes the images above.

Reference configuration checksums (page 2), worked out outside the firmware:

| Triggered configuration | v0.5 (7700 9900 16100 11300) | v0.4 (3200 4500 10200 29900) |
|---|---|---|
| derived, falling (v0.5: 2567 3300 5367 3767; v0.4: 1067 1500 3400 9967) | 0x5790 | 0x3D29 |
| TB (2000 2300 3500 2400), falling | 0x7305 | 0x11E8 |
| TB, rising | 0xB562 | 0xD78F |

## Limits known for tonight (2026-12-20, from the 10-10 session)

- **No fast light detector tonight.** Michael: "Tomorrow we'll have access to a photodiode. Save those
  experiments for then". RG20 and D4 (which edge the light follows) wait for it.
- **No Gray_2 trials:** the bench library cannot pack a Gray_2 frame yet, so the soak sends Gray_16
  only and the Gray_2 commands (`0x10` to `0x13`) stay unmeasured on this image (RG7 was not run
  either). The packing, for when it is added: the same pixel order as a Gray_16 frame (pixel number =
  20 x row index + column index, as the bench already orders them), one bit per pixel, 8 pixels per
  byte, first pixel in bit 7; 50 bytes, then the range byte. A lit Gray_2 pixel reads as Gray_16
  level 15.
- **Diagnostics come through the controller's `0xD6`.** It relays the panel's whole `0x02` record: your
  earlier logs decode `msg_count`, `samples`, `queue_drops`, `errors_shown`, `frames_skipped`,
  `scan_faults` and the temperatures from it (`dim60-perframe_20261220_run1_console.txt`). B3 must show
  all of these decoded for all 20 panels. If a field the stop rule needs is missing, do not start
  stage C: tell Michael, because a reboot or a fault on the 19 panels without a sensor could then pass
  unseen. (I considered a session Triggered table as a reboot marker and dropped it: the trials
  themselves rewrite it and can hide the reboot.)

## Standing rules

- **Supply.** The arena runs from USB-C (5 V, 5 A). No all-on frame at range 0. Range 0: at most half
  the LEDs lit. All-on only at range 2 or higher.
- **Frames come from the bench scripts** (raw panel frames through the controller). The controller's
  own ALL_ON, its error glyph and SD pattern playback are dark on this image until the controller sends
  ranges: not part of this plan (last section).
- Never send the old dim-table request. Send `0x07` only with no Triggered frame showing, then read
  page 1 of each panel it went to and require the applied bit, the edge and the table before the
  Triggered frame. One bus owner: a diagnostics or page query and its reply read go back to back, with
  no display frame in between.
- **Diagnostics (`0x02`) fields.** Must not grow: `queue_drops`, `scan_faults`. Grows only by the
  deliberate glyph tests (A8 and D2: one each, on the panel that got the bad command): `errors_shown`.
  Reboot signs (stop): `msg_count` or `samples` below the last value read, or `msg_count` grown by
  clearly less than the messages sent to that panel since the last read. A counter at its ceiling
  (0xFFFF) at the baseline cannot show a new fault: note it and tell Michael before the night.
  Report, no limit from me: `frames_skipped`, temperature.
- **Shutdown procedure** (the stop rule, and the end of every stage):
  1. Stop the AD3 output with the line LOW.
  2. Send all-off to all panels. Wait 6 s (a panel showing an error glyph ignores display commands for
     3 s and then brings a Persistent frame back). Send all-off again.
  3. Read the sensor (dark level) and one `0x02` reply from every panel.
  4. If the sensor is not dark or a panel does not answer: repeat 2 and 3 once.
  5. If that fails too, **tonight there is no power cut** (Michael, 2026-12-20 late: no outlet is
     named; "I am around for first 45 minutes if there is some power issue"). While he is at the
     bench, tell him at once: he can pull the supply. Later in the night, send all-off once more as
     the last display command, write `SHUTDOWN UNVERIFIED` with the sensor reading and the panels
     that did not answer to the log and the console, and end the run: nothing more is sent. What can
     then stay lit until someone is at the bench is the last trial frame, a frame inside the supply
     rule above. The 45 minutes do not cover stages A and B (stage A alone is about 40 minutes): do
     not hurry them, and run B6 before stage C whether or not he is still there.
- **Stop rule.** Run the shutdown procedure, log, and end the run if: a panel does not answer twice in
  a row; `queue_drops` or `scan_faults` grows; `errors_shown` grows outside a glyph test; a reboot
  sign; a page 2 checksum is not the one the last command should give; light shows in a step
  that must be dark; the sensor, the AD3 or the controller stops answering for 30 s; the log cannot be
  written.
- **Log** to a durable folder: script revision, random seed, sensor settings, and per step the time,
  cycle, step, what was sent, the sensor channels and the raw replies.

## Stage A. Gate on panel 3 (attended, about 40 minutes)

The panel under the sensor; all other panels all-off. Run in this order; stop at the first failure.

| Step | From the request | Pass |
|---|---|---|
| A1 | RG0: flash panel 3, verify, then 5 flashes from itself | CRC 0xB971EA36; no page failure |
| A2 | RG1: pages 0 to 2; `0x02` baseline of all 20 | mode 1, table 7700 9900 16100 11300, derived Triggered table, checksum 0x5790 |
| A3 | RG2, RG3 (ranges 0 and 4): Persistent ladder | range 0 = C15 within 1 %; ranges 1 to 3 within 5 % of the halving, range 4 within 10 %; levels within 2 % |
| A4 | Lit Persistent frame at range 0 (read: lit), the same frame with range byte 255, then 5, 16, 128 (read each: dark), range 0 again (lit) | dark for each bad byte, lit before and after; no glyph, no counter |
| A5 | RG5: One-shot at 200 and 400 frames a second | Persistent reading x frames per second / 1000, within 3 % |
| A6 | RG8, RG9: Triggered, derived table, 8 kHz ranges 0 to 4; 8, 16, 32 kHz at range 0 | ranges 0 to 2 halve within 5 %; report 3 and 4; light / trigger rate at 16 and 32 kHz reported (open point) |
| A7 | RG11: Gated HIGH, LOW, 500 Hz | as Persistent; dark; half |
| A8 | RG17, RG18, RG19, RG21: trigger edge | read-backs and checksums as listed; same light on both edges; dark with a held line; `errors_shown` on panel 3 up by exactly 1 (RG19) |
| A9 | The shutdown procedure, once, from a lit Persistent frame; then `0x02` of all 20 | dark, all answer; fields as the rules above |

The result of A6, A7 and A8 decides what stage C may send, in every part of it:

| Passed | Stage C may use |
|---|---|
| A1 to A5, A9 | One-shot and Persistent (the minimum to go on) |
| + A6 | Triggered with the derived table and TB, falling edge |
| + A6 and A8 | rising-edge Triggered trials (always with TB: the derived table is falling only) |
| + A7 | Gated |

A kind that is not allowed is replaced by One-shot trials.

## Stage B. Roll-out (attended, Michael's OK for each flash step)

| Step | What | Pass |
|---|---|---|
| B1 | One v0.4 panel first (your choice): flash, verify, pages 0 to 2, `0x02`. Then on it alone: Persistent half pattern level 15 at range 0 and range 4, One-shot at 400 a second range 0, the A4 bad-byte check by eye | CRC 0x7E4C0779; checksum 0x3D29; lit and even at both ranges, dark for bad bytes; `scan_faults` and `queue_drops` 0 (its row is 48.67 µs, the longest there is) |
| B2 | The other 18 panels; verify each | 20 of 20 MATCH; any page failure recorded with panel, page and attempt |
| B3 | Pages 0 to 2 and `0x02` of all 20 | v0.5 0x5790, v0.4 0x3D29; no stored Triggered table on any panel (page 1 flag bit 1 clear); this `0x02` read is the night's baseline |
| B4 | Whole-arena references by the sensor, half pattern: Persistent `0x31` level 15 at ranges 0 to 4, level 1 at range 0; One-shot `0x30` level 15 at 400 a second, range 0 | recorded as R(range, level): the references for C3 and C4 (the sensor on panel 3 also sees its neighbors, so the stage A numbers do not apply to whole-arena frames). Ladder within the A3 limits. Lit and even by eye on all 20. Supply current noted if it can be read. |
| B5 | Transition list, whole arena, 2 s each, no all-off in between: every ordered pair of the allowed kinds (One-shot, Persistent, Triggered, Gated) | each reads its expected value; nothing left lit that should be dark; fields as the rules |
| B6 | The shutdown procedure from a lit Persistent whole-arena frame, as it will run tonight (no power cut: step 5 of the procedure) | dark, all answer |

## Stage C. Overnight soak (unattended, all 20 panels)

One cycle takes about 15 minutes; repeat until the morning. No records are stored and nothing is
flashed during the night (the erase in a rising-edge trial removes no file: B3 showed there is none).

**C1. Read-back (every cycle).** Pages 0 to 2 and `0x02` of all 20 panels. Pass: checksums as the
table at the top (derived, falling), fields as the standing rules, every panel answers. Temperature
logged per panel.

**C2. Light checkpoints, panel 3 alone (every cycle).** The other 19 panels all-off. Eight frames, half
pattern, each held until one whole sensor integration lies inside the stable frame (about 6 s at the
dim end): Persistent `0x31` level 15 at ranges 0, 2, 4; level 1 at range 0 and range 4; One-shot `0x30`
level 15 at 200 a second, range 0 and range 4; all-off.
Pass: each within 5 % of its stage A value (10 % at range 4) and within 3 % of the first cycle; the
all-off frame at the dark level. The same checkpoint outside its limit in two cycles in a row: stop.

**C3. Interleaved short trials, whole arena (every cycle, about 8 minutes).** At least 40 trials of 5
to 15 s in seeded random order, one straight after the other (no all-off in between, except before a
`0x07`):

| Kind | Share | What varies |
|---|---|---|
| One-shot stream, two patterns in turn | 40 % | 200 or 400 frames a second; range 0 to 4; Gray_16 at level 15, 8 or 1 (Gray_2 too once the bench can pack it: lit = level 15 only) |
| Persistent hold | 15 % | range 0 to 4; Gray_16 level |
| Persistent, two patterns in turn at 200 a second | 10 % | range |
| Triggered `0x32` with the AD3 (if allowed) | 15 % | 8 or 16 kHz; range 0 to 2; derived table or TB, falling. Every fourth Triggered trial, if allowed: all-off, TB rising, read back (applied, edge, table, 0xB562 / 0xD78F), run, all-off, erase, wait 1 s, read back (derived, 0x5790 / 0x3D29) |
| Gated `0x33` with the AD3 (if allowed) | 10 % | gate HIGH, 500 Hz, LOW; range |
| Dark checks | 10 % | from a lit Persistent frame: range byte 5 or 255 (dark), then range 0 (lit again); all-off; the trigger stopped during a Triggered frame |

Pass per trial: the sensor reads what the B4 reference of that range and level predicts (x frames per
second / 1000 for One-shot; x trigger rate / 20 000 and the table ratio for Triggered; x the gate's HIGH
share for Gated) within 5 %, 10 % at range 4; dark trials read dark; the frame count the controller
reports matches what was sent. A trial outside its limit is logged and repeated once at the end of the
cycle; outside again: stop.

**C4. Long single-mode run (once an hour, 10 minutes, in place of C3).** In turn over the hours:
One-shot at 400 a second, range 0, half pattern, two patterns; Persistent range 4 level 1 (the dimmest
step, held); Triggered 8 kHz derived table range 0 (if allowed; else One-shot at 200 a second, range 4).
Then the B5 transition list once. Sensor read every 10 s. Pass: no step change over the run (within
3 % of its first minute), fields as the rules after it.

**End of the night:** the shutdown procedure, then C1 once more.

## Stage D. Morning (attended, 20 minutes)

| Step | What |
|---|---|
| D1 | Table: cycles run, trials run by kind, failures by kind, the checkpoint drift over the night, `frames_skipped` and temperature range per panel |
| D2 | By eye, dark room: error glyph (one bad command; `errors_shown` up by 1 on that panel), level 1 at range 4 One-shot 200 a second, a slow ramp of ranges on a half pattern: even, no flicker, no dead panel |
| D3 | A v0.4 panel by the sensor if it can be moved: RG2, RG3 at range 0, RG5 |
| D4 | With the photodiode (expected 2026-12-21): RG20 (which edge the light follows), then RG21 (erase; read back derived, falling). Then the open fall at high rates (5r), under the conditions of RG9: derived table, range 0, level 15, 8, 16 and 32 kHz, the detector at one fixed gain: count light pulses against trigger edges over at least 1000 edges (missed rows) and compare the area of one pulse (shorter rows). |

## What a pass shows, and what it does not

A pass is stated per kind, for the kinds stage A allowed and stage C actually ran:

- One-shot and Persistent: the range ladder and gray levels proportional within the limits above on
  v0.5 by measurement; invalid range bytes dark; a night of mode changes on 20 panels with no fault
  counter, checksum or light change.
- Triggered and Gated: the same, only if A6 / A7 passed and their trials ran. Triggered at ranges 3
  and 4 is not covered (coarse by design with short windows).
- Trigger edge: the setting is accepted, read back, runs rows at the same mean light and is restored.

Not shown by this plan:
- Which edge the light follows (needs a fast detector on a scope: D4).
- The Gray_2 commands (not in tonight's soak; see the limits at the top).
- v0.4 light numbers (no sensor on those panels: read-backs, fault counters and the eye only, unless D3
  is run). Scan mode 0 (single-color panels): only RG14.
- Stored records across a power cycle; a rising-edge record across a firmware change; flashing
  reliability beyond the roll-out itself.
- Anything driven by the controller's own frames or by Studio: ALL_ON, the controller's glyph, SD
  pattern playback and the YAML duty field still send duty values, which this image reads as ranges
  (duty 255 and 128 = dark, duty 0 = full, duty 1 to 4 = ranges 1 to 4). What each layer must change is
  in `panel-range-controller-changes-2026-12-20.md` in the shared notes folder. Until those changes are
  made, the panels are run-ready only for hosts that send the range byte themselves.
- More than 20 panels, the 10-14 arena, and rigs with a real line clock.
