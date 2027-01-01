# Bench request: the one image on all 20 panels of the 10-10 arena, before the `g6-panel-v0.9.0` tag (2027-01-01)

**Status: run on 2027-01-01, 12:34 to 13:03, with deviations: results in
`one-image-bench-results-2027-01-01.md` (incomplete against "done when" below).** Any flash and any open serial port on the bench arena needs
Michael's OK for that use in the window of the session that does it; this note is not that OK.

What it answers: does one image, with the type stored on each panel, run the 10-10 arena as the
two `floor2` trial images do today? The host tests say the pulses and row lengths are the same
numbers (`test/test_panel_types`); nothing of this branch has run on a panel.

## Image

Source: panel repository branch `claude/one-image-panel-types`, commit `aede9a9`, built with
`pixi run release`.

| File | Panels | Size | CRC32 of the file | Image CRC32 (footer) | Footer name |
|---|---|---|---|---|---|
| `g6-panel-v0.3.1.bin` | all 20 | 145856 bytes (image 145824 + footer 32) | 0x9AECBEBD | 0x86E15C94 | `aede9a93` |

Copy: notes folder `panel-one-image-2027-01-01/` (with the `.uf2`, 291840 bytes, CRC32
0xAEF54F49, and `manifest.json`). The image CRC does not depend on the commit: the application
does not carry the footer name. A build from a later commit or from the tag has another footer
name (`g6-panel-v0.9.0` from the tag) and so another file CRC, and must give the same image CRC
`0x86E15C94` if the firmware source is the same; check that in the release before a rig gets it.
The running-app CRC a panel reports after programming is the image CRC.

Arena before the test: `floor2` on all 20 panels (v0.5 image 0xACB495AB on 1 to 10, v0.4 image
0xCB0A8D8B on 11 to 20). Back-out: those two images
(notes folder `library-panel-fw-test-2026-12-31/`, `bankon-v05-floor2-footer.bin` and
`bankon-v04-floor2-footer.bin`), on all 20 panels, with the running-app CRC read from every
panel afterwards. The stored labels can stay: `floor2` gives the type code no meaning.

Controller: arena firmware `main` with the range byte (pull request 93 or later). Library:
`arena-interface` `main`.

## Steps (stop and report at the first one that fails)

1. **Before any flash, read all 20 panels** (`python panel/tools/set_panel_type.py --show --expect 1-20`, and pages 0
   and 1): label (type, serial, date), checksum, stored `0x05` and `0x07` records. Keep the
   listing. Expected checksums on `floor2`: `0x5790` (v0.5), `0x3D29` (v0.4). A panel with a stored
   `0x05` record keeps that table on the new image in place of its type's table: say which panels
   have one, and erase it (action 2) only with Michael's OK.
2. **Program all 20 panels with the one image** (the library session's `bench_panel_fw.py` does
   one panel: image to the card as `/firmware/panel.bin`, verify before, program, verify after).
   Log every failed first attempt (panel, page). Read the running-app CRC from every panel.
3. **Untyped panels.** Panels whose label has no type of the table (none, or an old code) must
   now show `PE06` when a lit frame is sent, and stay dark for an all-off frame. Read page 2 of
   every panel first: flag bit 3 set on all 20 (this firmware), bit 2 clear on the untyped ones,
   checksum `0x2251` on them whatever is stored (their stored tables are not applied). Then, on
   the untyped panels: (a) one lit frame at range 4: the glyph for 3 s, then dark; (b) lit frames
   streamed for 15 s at range 4: the glyph stays (it comes again every 3 s), and goes dark within
   3 s of the Stop; (c) a lit frame with range byte 255: dark, no glyph; (d) a `0x05` apply
   (action 0) of any valid table: refused, `PE05`, page 0 unchanged; (e) on one untyped panel
   that still shows the face of the update (program it again if the face is gone), a lit frame
   with range byte 255 as the first display command: the face goes dark, no glyph, and stays
   dark. Read the diagnostics: `errors_shown` counts the glyphs. (If every panel already carries 204 or 205, do this step on
   panel 3 after step 9's erase and say so.)
4. **Set the types** with the display stopped:
   `python panel/tools/set_panel_type.py --set 1-10=205 11-20=204` (prints the plan), then the
   same with `--write --expect 1-20` (the controller drives 40 positions; without `--expect`
   the script writes nothing when a position does not answer). Serial and date of existing labels must be kept. The script reads every
   label back and stops at the first panel whose checksum is not the one of its type's own table
   (`0x7BB8` / `0x082A`): that is a panel with a stored table (step 1 names them) or one that
   did not take the image. It names the panels it did not try. Say which; do not pass
   `--allow-other-table` without Michael's OK.
5. **Read-back of all 20:** page 2 flag bit 2 set; checksum `0x7BB8` on 1 to 10 and `0x082A` on
   11 to 20 (derived Triggered table, falling edge); page 0: mode 1 and the tables
   `7700, 9900, 16100, 11300` (1 to 10) and `3200, 4500, 10200, 29900` (11 to 20), flag bit 3 set
   (active = the row of the type); `scan_faults` 0, `queue_drops` 0.
6. **Power-cycle the arena**, read step 5 again: the type must come from the stored label at boot.
7. **One bring-up pass** of the kit (LAB-391) on the whole arena. Its panel checks will name the
   checksum and the type; the text "two panel versions have two firmware images" in its report is
   out of date and is not a failure.
8. **Short light check against 2026-12-21** (report 5y in `dim-scan-2026-12-20.md`; same sensor
   place, between panels 6 and 16, single-panel scans): One-shot at ranges 0, 4, 6 and Persistent
   at ranges 0 to 6, levels 1, 8, 15, on panel 6 (v0.5) and panel 16 (v0.4). Pass: each reading
   within 5 % of the 5y reading of the same condition (the soak's repeatability limit; the pulses
   are the same numbers, so a larger difference is a fault of this image, not of the ranges).
   Report 5y does not hold every one of these conditions: compare the ones it has, and record
   the others without a pass or fail (say which).
   Triggered 8 kHz with the derived table at ranges 0 to 4: the same limit; ranges 5 and 6:
   report only (known limit). Standing rule: no all-on frame at range 0; at most half the LEDs
   lit at range 0.
9. **Type change on one panel, without a restart** (panel 3): store 204 on it (a wrong type on
   purpose), read page 2 (checksum `0x082A`) and page 0 (the v0.4 table), store 205 again, read
   `0x7BB8`. Then erase the label (action 2): a lit frame shows `PE06`, page 2 flag bit 2 clear.
   Store 205 with its old serial and date again and read it back. Once more with the glyph
   showing: erase, stream lit frames, stop, and store 205 within the glyph's 3 s; then send one
   One-shot frame at range 4 as soon as the store is confirmed: the glyph is gone and the frame
   shows. (The controller takes a label
   command only while the arena is dark, so "a panel that loses its type while it shows a frame
   goes dark" cannot be tried through it. On a lone panel with the `pico_v031_bankwin` build it
   can: `Y205`, a Persistent frame with `G`, then with `X` a label with a code that has no row
   (999; an erase would not do, that build runs an unlabeled panel as type 103); the frame must
   go dark within the flash write and not come back. Another type does the same: `Y204` while
   the frame shows takes it off.)
10. **Range byte 7 and 255** to all panels: dark, no fault.
11. By eye, when Michael is at the arena: a level-1 pattern at ranges 4, 5, 6 on all panels, both
    revisions, and the `PE06` glyph of step 3 or 9 (whole, upright, no stripes).
12. **Single-color panel, if one is at hand** (not on the arena): the release image has no
    console, so a lone panel on USB cannot be given a label with it. Flash the `pico_v031_bankwin` build, which
    runs an unlabeled panel as type 103, and send frames from its console (`G`). By eye only: a
    frame lights evenly, no stripes, gray levels step. Nothing is measured; the release notes
    say so.

## Pass

Steps 2 to 10 as written, no panel left without a type, and the arena ends on the one image with
all 20 typed (or backed out to `floor2` on all 20 if a step failed).

## Not in this test

The lost trigger edge (panel issue 42, LAB-237) and the Triggered limit at ranges 5 and 6: both
are carried into the release notes, not fixed. Red + IR panels. A soak.
