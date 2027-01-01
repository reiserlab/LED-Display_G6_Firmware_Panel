# Bench results: one panel image on the 10-10 v2 arena (2027-01-01)

Request: `one-image-bench-request-2027-01-01.md`. Run by Claude on Michael's OK of 12:33
("Yes run it now"), 12:34 to 13:03, through the controller with the `arena-interface` library.

- Arena: bench 10-10 v2, 40 positions, 20 panels (1 to 10 v0.5, 11 to 20 v0.4).
- Controller: firmware `main` `1ab2495`. It was not flashed.
- Panel image: `g6-panel-v0.3.1.bin` of commit `aede9a9` (file 145856 bytes, CRC32 0x9AECBEBD;
  image 145824 bytes, CRC 0x86E15C94).
- Scripts and logs: the session notes folder `panel-one-image-2027-01-01/bench/` (not in this
  repository). Bring-up reports: `~/g6-rigs/bench-10-10-v2/reports/2027-01-01_125157` and
  `2027-01-01_125301`.

**Result: the image, the type labels and the no-type behavior work on all 20 panels.**

**Against the request's own "done when" the test is INCOMPLETE:** one panel counted a scanner
self-heal where the request asks for none, the power-cycle was replaced by a restart of three
panels, light was measured in One-shot only, and the steps that need a person were not done. Two
observations are open (section "Open"). Whether that is enough for the tag is Michael's call.

## Steps

| Step | Result |
|---|---|
| 1. Read all 20 panels before any flash | Done. `floor2` on all (CRC 0xACB495AB on 1 to 10, 0xCB0A8D8B on 11 to 20). No panel had a label. No panel had a stored `0x05` or `0x07` record. Checksums 0x5790 and 0x3D29. |
| 2. Program all 20 panels | PASS. Every panel on the first attempt (about 5 s each), each verifies as 0x86E15C94, inventory: 20 of 20 match. Panel 3 first: no label, checksum 0x2251, neutral scan 8000 x 4. |
| 3. Panels with no type | PASS, with two parts not reachable (below). Page 2 of all 20: type table bit set, type known bit clear, checksum 0x2251. A lit frame at range 4: the glyph and no frame (the light of one panel is 2.5 times that of its full frame at range 4, and `errors_shown` rises on that panel only); dark within 3 s of all-off. 15 s of lit frames on one panel: 6 glyph starts. All 20 panels lit: 3 glyphs each in 7 s, the light is the sum of the 20 single glyphs. A new scan table (`0x05`): refused, page 0 unchanged, `errors_shown` +1. `scan_faults` 0. |
| 4. Set the types | PASS. `set_panel_type.py --set 1-10=205 11-20=204 --write`: 20 labels stored in 10 s, each read back with its checksum (0x7BB8, 0x082A). The script then returned 1 because the 20 empty positions do not answer: fixed (see "Script"). |
| 5. Read back | PASS but for one counter. All 20: label, type known bit, checksum, mode 1, the table of the type (7700, 9900, 16100, 11300 and 3200, 4500, 10200, 29900), derived Triggered tables, no stored record, `queue_drops` 0. Panel 19: `scan_faults` 1 (see "Open"). |
| 6. Power-cycle and read again | NOT DONE as written (nobody at the arena). In its place: panels 3, 13 and 19 were programmed again with the same image, which restarts them. Each came back with its type, checksum and table loaded from flash. So a label survives a restart and a firmware update. |
| 7. One bring-up pass | Two passes (panel query and display checks; the test kit was not stated, so its 9 checks did not run). Pass 1: 25 passed, 1 FAILED: "Panel reply errors", one bad reply each on panels 3, 13, 19, the three restarted a minute before. Pass 2: 25 passed, 0 failed, 6 to check (none from the image but "Same on every panel": tables and checksum differ by panel type, as they must). 351 080 replies checked in 25 s, none bad. |
| 8. Light | Done in One-shot only, with the sensor where it is now (nearest panels 1 and 11, so no absolute comparison with 2026-12-21). Panel 1 (v0.5), level 15, range r x 2^r against range 0: 0.995, 1.018, 1.042, 1.007, 1.007, 1.016 (ranges 1 to 6); levels 8 and 1 against 15: 1.003, 1.010; first and last reading equal. Panel 11 (v0.4): ranges 1 to 3: 1.002, 1.031, 1.006; levels 1.006, 1.029; ranges 4 to 6 not graded (the room light moved by more than the signal). All inside the December limits (5 % for ranges 1 to 3, 10 % for range 4, 2 % for levels but level 1 on panel 11). |
| 9. Type change with no restart | PASS, 3 cycles on panel 3, 12 changes: store 204 (checksum 0x082A, v0.4 table, and the light of the same frame changes), store 205, erase (PE06 for a lit frame, type known bit clear, 0x2251), store 205 while the glyph shows: a lit frame 0.7 s later shows as a frame, no further glyph. `scan_faults` stayed 0. |
| 10. Range byte 7 and 255 | NOT REACHABLE on an arena: the controller refuses them itself ("range must be 0 to 6 ... not sent"), for a streamed frame and for all-on. Nothing invalid reaches a panel. |
| End | All 20 panels read again at 13:01: as expected. Controller as found (Standard mode, all-on range 2, Analog Out 0, Digital IO roles). |

## Open

1. **One scanner self-heal on one panel.** Panel 19 counted `scan_faults` 1 between 12:46 and
   12:48. In that time its first label was stored (no type to type 204) with the display stopped.
   Not seen again: 16 stores of an unchanged label (panels 19 and 3), 13 type changes on panel 3,
   and the first label of the 19 other panels gave none. One in 33 type changes. The scanner code
   is unchanged from `main`; the counter means a row burst did not end in 2 ms and the scanner
   started again. Cause not found.
2. **One bad reply on each restarted panel in the next display.** The first bring-up pass ran a
   minute after panels 3, 13 and 19 were restarted (programmed again). Its 4 s test frame counted 3
   bad replies, one on each of those three panels and none on the 17 others; the pass after it
   counted none in 64 120 and 351 080 replies. Which frame of the 4 s it was is not recorded. The
   firmware has a known stall after an update (`messenger.cpp`: the first display command after
   an update erases the update mark in flash and can hold up the next reply), which fits; it was
   not proven, and not compared with `floor2`.

## Seen, as designed

- While lit frames came to a panel with no type, the controller counted a bad reply for about
  every frame on that panel (6060 in 15 s at 400 frames a second; 0 on the 19 others). The panel
  README says why: a display command that arrives while an error glyph shows is neither run nor
  answered. A rig with an untyped panel shows up in the controller's reply counters as well as
  by the glyph.
- The error glyph is brighter than a full frame at range 4.

## Not done

- Power-cycle (step 6): replaced by a restart of three panels.
- Light in Persistent, Gated and Triggered: the library has no command for the panel display mode,
  and a frame with block opcode 0x31 in the stream read as One-shot (ratio 1.00). Not measured.
- Case (e) of step 3 (an invalid range as the first command after an update): not reachable, as
  step 10. Covered by the host tests only.
- Steps 11 and 12 (a look at the glyph and the faces; a single-color v0.3 panel on its own): need a
  person. Type 103 ran on no hardware today.
- The 9 bring-up checks of the test kit.

## Script

`set_panel_type.py` failed on this arena after it had stored and proven all 20 labels: the
controller drives 40 positions and the 20 empty ones do not answer. Changed after the run, with
five Codex reviews:

- A silent position is not proof of an empty one (a fitted panel that is dead reads the same), so
  the script does not guess: every position must answer unless `--expect 1-20` names the panels
  that are fitted. That holds for `--show` and for `--write`.
- A write reads every position that must answer before the first store, and writes nothing if one
  does not. It reads them again at the end.
- A position counts as silent only for the controller's "no valid reply" to the label query with
  24 zero bytes (what the 20 empty positions gave). Any other failed read fails the run wherever
  it is: bytes that are not zero, an error reply, a time-out, a lost link, a failed recovery after
  a silent position.
- On this arena the commands are now `--show --expect 1-20` and
  `--set 1-10=205 11-20=204 --write --expect 1-20`.
- A write also reads every other position before the first store and writes nothing if one has a
  read fault. A run that fails later has changed labels; it says which.
- Checked on the arena, read only, at 13:03 with the version before the last two reviews: `--show
  --expect 1-20` returns 0, `--show` returns 1 and names positions 21 to 40. The last version was
  not run on the arena (the port was in use by another session); its test for a silent position
  was checked against the library's error class and the text read at 13:03. A write with
  `--expect` has run on no hardware.

## State of the arena after the test

All 20 panels run the one image and carry a label (205 on 1 to 10, 204 on 11 to 20, serial 0, date
2027-01-01). The panel image stored on the controller's card is the one image. Back-out images
(`floor2`): session notes folder `library-panel-fw-test-2026-12-31/`.
