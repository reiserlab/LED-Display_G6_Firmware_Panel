G6 panel firmware 0.9.0 is the first release of the `g6-panel-v*` series: **one
image for every supported panel type**, on the way to 1.0.

**10-10 v1 rigs stay on [`panel-fw-v1.4.0`](https://github.com/reiserlab/LED-Display_G6_Firmware_Panel/releases/tag/panel-fw-v1.4.0).**
This release needs a controller that sends a brightness range (arena firmware
`main` from [pull request 93](https://github.com/reiserlab/LED-Display_G6_Firmware_Arena/pull/93)
on). A v1 controller sends a duty cycle in the same byte, which this firmware
reads as a range: most values are dark.

## Files

- `g6-panel-v0.3.1.bin`: for the controller's SD card, as `/firmware/panel.bin`.
- `g6-panel-v0.3.1.uf2`: for USB (`g6-flash`, or copy to the `RP2350` drive).

`v0.3.1` in the file names is the panel's pin map, not a firmware version.

## One image, panel types

The type code in the panel's stored label selects the scan mode, the standard
window table and the dead times.

| Code | Panel | Status |
|---|---|---|
| 205 | four-color v0.5 (violet, blue, yellow, orange-red) | measured 2026-12-21 |
| 204 | four-color v0.4 (violet, blue, green, yellow-orange) | measured 2026-12-21 |
| 103 | single-color v0.3 | supported, **not measured** |
| 900 | development (equal 8 µs windows, no dead time) | for new boards |

- **Set the type once per panel.** A panel with no label, or with a type code
  that is not in the table, shows the error glyph `PE06` in place of lit
  frames, for as long as they come. All-off frames stay dark. Such a panel
  runs a neutral scan only: tables stored on it are not applied until it has
  a type, and it refuses new ones. As every error glyph, `PE06` is lit
  whatever the display mode of the frame (also Triggered and Gated). On an
  arena:
  `python panel/tools/set_panel_type.py --set 1-10=205 11-20=204 --write`
  (needs the `arena-interface` Python library; `--show` lists the panels;
  without `--write` nothing is stored; on an arena whose controller drives
  more positions than it has panels, add `--expect 1-20`, the panels that
  are fitted, to `--show` and to `--write`). The label survives firmware updates
  and takes effect without a restart. A panel whose type changes, or is
  taken away, goes dark until the next display command.
- Types 204 and 205 give the same pulses and row lengths as the two trial
  builds measured on the 10-10 arena (`floor2`). A stored `0x05` or `0x07`
  record on a panel still replaces the type's table.
- **The configuration checksum changed**: it now covers the dead times too.
  With the derived Triggered table and the falling edge it is `0x7BB8` on a
  v0.5 panel, `0x082A` on a v0.4 panel and `0xDB55` on a single-color panel.
- Identity page 2 has two new flags: bit 2, the panel has a known type;
  bit 3, always set, this firmware has the type table (older firmware sets
  neither).
- Single-color panels run in scan mode 0 as before. Their gray levels and
  brightness ranges are not measured.
- Red + IR v0.4 panels (code 304) are not supported yet.

## Also in this release (since `panel-fw-v1.4.0`)

- Counted scan: a gray level is a number of equal pulses. The last byte of
  every display command is a brightness range, 0 (full) to 6 (1/64); any other
  value is dark.
- Stored panel label (`0x08`) and Triggered table with the trigger edge
  (`0x07`); read back with `0x06`.
- `g6-flash` no longer picks a release by itself: `--series g6` (the newest
  `g6-panel-v*` release; `pixi run flash31-g6-release`) or `--series v1`
  (`panel-fw-v1.4.0`; `pixi run flash31-v1-release`). The task
  `flash31-github-release` is gone.

## Known limits

- **Lost trigger edge** ([issue 42](https://github.com/reiserlab/LED-Display_G6_Firmware_Panel/issues/42),
  LAB-237): in Triggered mode a trigger edge that comes more than 1 ms after
  the one before can be lost (about 2 % measured), so that row is not lit.
  Not fixed in this release.
- **Triggered at ranges 5 and 6**: with the derived Triggered table (standard
  table / 3) the pulses are near the LEDs' dead times, so ranges 5 and 6 are
  too bright (range 6 is about 1/24 of range 0 on v0.4 and 1/35 on v0.5, not
  1/64) and the color balance moves from range 4 on. Use ranges 0 to 4 when
  the summed brightness matters and 0 to 3 when the color balance matters.
- Ranges 5 and 6 are coarse in every mode (one or two clock cycles per pulse).
