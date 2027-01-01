#!/usr/bin/env python3
"""set_panel_type — read or write the panel type of the panels of an arena.

One panel firmware image serves every panel type. Which LEDs a panel carries
is stored on the panel: the type code of its label (panel command 0x08,
controller command 0xD9). The firmware takes the scan mode, the window table
and the LED dead times from the row of that code (panel/src/panel_types.h).
A panel with no label, or with a code its firmware has no row for, shows the
PE06 glyph in place of frames.

This script talks to the arena controller through the arena-interface Python
library (https://github.com/reiserlab/arena-interface), which the panel
repository's own environment does not carry. Run it with an environment that
has the library, for example from a checkout of it:

    pixi run --manifest-path /path/to/arena-interface python \\
        /path/to/panel/tools/set_panel_type.py --show

Usage
-----
    set_panel_type.py --show                      # every panel's label, nothing written
    set_panel_type.py --set 1-10=205 11-20=204    # what WOULD be written (dry run)
    set_panel_type.py --set 1-10=205 11-20=204 --write
    set_panel_type.py --simulate --set 1-20=205 --write   # the library's simulated controller
                                                  # (it models older panel firmware today:
                                                  # the run stops at panel 1 on the checksum)

--show and a dry run only read: this script does not stop or blank a display
for them. A label is read with the display stopped, so while a display runs
they fail and say so. (The library itself sends one dark frame when a panel
read times out.) --write blanks the arena first (all-off; analog and digital
outputs stay as they are), then reads, writes and reads back.

A write keeps a panel's serial number and date if it has a label (a label
with no date keeps none); a panel without one gets serial 0 and today's date.
Each label is one flash write on one panel (up to about 2.5 s). Every panel
named is read back, and all of this must hold or the run fails:
  - the label is as asked and the panel runs its configuration;
  - the configuration checksum is the one of the type's own table. That is
    the proof that the panel's firmware has the type table and took the type.
    It differs when the firmware is older (it stores the label and gives it
    no meaning), or when the panel has a stored table (0x05 / 0x07 record).
    For a panel that is meant to keep its own stored table, pass
    --allow-other-table: the difference is then named, not failed. That
    also gives up the proof that the firmware has the type table, unless
    the library reports the panel's type flags (identity page 2, bits 2 and
    3; arena-interface does not decode them yet). Without them such a
    panel is not proven and the run stops there, as for any other panel
    that fails a check.
A code without a row (--allow-unknown-code) must give the checksum of the
neutral scan; --allow-other-table does not waive that.
Nothing is written if a panel named reports a failed store (its label is
then not known, and a new one would replace serial and date blindly). The
run stops writing at the first panel that is not proven as asked: a write
that is not confirmed or raises an error (no reply: the write may or may not
have reached the panel), or a read-back that fails one of the checks above
(one such panel points at the wrong firmware on the arena). It names the
panels it did not try, lists every panel and fails; read the listing before
you write again. The final listing is judged with the same checks (and that
the same chip answers): a panel that passed and reads otherwise at the end
fails the run too.

Type codes: 103 single-color v0.3, 204 four-color v0.4, 205 four-color v0.5,
900 development. Keep this list in step with panel/src/panel_types.h.
"""

from __future__ import annotations

import argparse
import datetime
import sys
import time

# Keep in step with panel/src/panel_types.h (kRows).
PANEL_TYPES = {
    103: "single-color v0.3",
    204: "four-color v0.4 (violet, blue, green, yellow-orange)",
    205: "four-color v0.5 (violet, blue, yellow, orange-red)",
    900: "development (neutral scan; set tables with 0x05 / 0x07)",
}


# Configuration checksum of a panel that runs its type's own row: derived
# Triggered table, falling edge, no stored table. tools/test_release_tools.py
# computes these from panel_types.h.
TYPE_CHECKSUMS = {103: 0xDB55, 204: 0x082A, 205: 0x7BB8, 900: 0x2251}
# A panel with no label, or with a code that has no row, runs the neutral scan.
NEUTRAL_CHECKSUM = 0x2251


def type_name(code: int | None) -> str:
    if code is None:
        return "no label"
    return PANEL_TYPES.get(code, "NOT a type of this firmware")


def table_note(code: int | None, checksum: int) -> str:
    """'' if the checksum is the one this firmware gives the code, else what it means.

    A known type: the type's own table. No label, or a code without a row:
    the neutral scan (stored 0x05 / 0x07 records do not apply there).
    """
    if code in TYPE_CHECKSUMS:
        want = TYPE_CHECKSUMS[code]
        if checksum == want:
            return ""
        return (f"not the checksum of its type's own table (0x{want:04X}): firmware without "
                "the type table, or a stored 0x05 / 0x07 record")
    if checksum == NEUTRAL_CHECKSUM:
        return ""
    return (f"not the checksum of the neutral scan (0x{NEUTRAL_CHECKSUM:04X}) that this firmware "
            "runs without a known type: firmware without the type table")


def parse_assignments(items: list[str], panel_count: int, allow_unknown: bool) -> dict[int, int]:
    """'1-10=205' '11-20=204' -> {panel: code}. Exits on anything unclear."""
    out: dict[int, int] = {}
    for item in items:
        try:
            span, code_text = item.split("=")
            code = int(code_text)
            if "-" in span:
                first_text, last_text = span.split("-")
                first, last = int(first_text), int(last_text)
            else:
                first = last = int(span)
        except ValueError:
            sys.exit(f"set-panel-type: cannot read '{item}'. Write PANEL=CODE or FIRST-LAST=CODE, "
                     "for example 1-10=205.")
        if not 1 <= first <= last <= panel_count:
            sys.exit(f"set-panel-type: '{item}': panels are 1 to {panel_count}.")
        if code not in PANEL_TYPES and not allow_unknown:
            sys.exit(f"set-panel-type: '{item}': {code} is not a panel type of this firmware "
                     f"({', '.join(str(c) for c in sorted(PANEL_TYPES))}). "
                     "A panel with such a code shows PE06. Pass --allow-unknown-code to write it anyway.")
        if not 0 <= code <= 0xFFFF:
            sys.exit(f"set-panel-type: '{item}': a type code is 0 to 65535.")
        for panel in range(first, last + 1):
            if panel in out:
                sys.exit(f"set-panel-type: panel {panel} is named twice.")
            out[panel] = code
    return out


def show(dev, panel_count: int) -> tuple[int, dict]:
    """Print every panel's label. Returns (panels not read, {panel: label read})."""
    print(f"{'Panel':>5}  {'Chip id':16}  {'Type':>5}  {'Serial':>10}  {'Date':10}  Checksum  Meaning")
    unread = 0
    labels = {}
    for panel in range(1, panel_count + 1):
        try:
            label = dev.panels.label(panel)
        except Exception as exc:  # a panel that does not answer must not end the listing
            unread += 1
            print(f"{panel:>5}  not read: {exc}")
            continue
        labels[panel] = label
        code = label.panel_type if label.has_label else None
        notes = [type_name(code)]
        if table_note(code, label.checksum):
            notes.append(table_note(code, label.checksum))
        if not label.applied:
            notes.append("configuration NOT applied")
        if label.store_failed:
            notes.append("last store or erase FAILED")
        print(f"{panel:>5}  {label.chip_id:16}  "
              f"{'' if code is None else code:>5}  "
              f"{'' if label.serial is None else label.serial:>10}  "
              f"{str(label.date) if label.date else '':10}  "
              f"0x{label.checksum:04X}    {'; '.join(notes)}")
    return unread, labels


READ_HINT = ("A label is read with the display stopped. If a display runs, stop it and run "
             "again (--write stops it itself).")


def type_flags(label) -> tuple[bool, bool] | None:
    """(firmware has the type table, type known) if the library reports them, else None.

    Identity page 2, flag bits 3 and 2 (panel/src/bank_store_logic.h). The
    library's PanelLabel does not carry them yet; when it does, under these
    names, this script uses them.
    """
    table, known = getattr(label, "has_type_table", None), getattr(label, "type_known", None)
    if table is None or known is None:
        return None
    return bool(table), bool(known)


def label_fault(label, code: int, serial: int, date) -> str:
    """'' if `label` is the one asked for, stored and applied; else what is wrong."""
    if not label.has_label:
        return "no label"
    if (label.panel_type, label.serial, label.date) != (code, serial, date):
        return f"label is type {label.panel_type}, serial {label.serial}, date {label.date}"
    if label.store_failed:
        return "the panel reports a failed store"
    if not label.applied:
        return "the panel does not run the configuration yet"
    return ""


def check_label(label, code: int, serial: int, date, chip_id, allow_other_table: bool) -> tuple[str, str]:
    """The whole proof that a panel is as asked: (fault, note).

    fault '' = proven. Used for the read-back after a write and again for the
    final listing, so the two can never differ in what they check: the label,
    that it is stored and applied, that the same chip answers, the type flags
    (if the library reports them) and the configuration checksum. note: a
    checksum difference that --allow-other-table lets pass, for a known type.
    """
    why = label_fault(label, code, serial, date)
    if why:
        return why, ""
    if label.chip_id != chip_id:
        return f"another chip answers (id {label.chip_id}, was {chip_id})", ""
    flags = type_flags(label)
    if flags is not None and flags != (True, code in PANEL_TYPES):
        return ("the panel reports "
                + ("no type table in its firmware" if not flags[0] else "the type as not known")), ""
    note = table_note(code, label.checksum)
    # The waiver is for a known type that keeps a stored table. A code
    # without a row has no table to keep: its checksum must be right.
    if note and not (allow_other_table and code in PANEL_TYPES):
        return f"checksum 0x{label.checksum:04X} is {note}", ""
    # The waiver gives up the checksum as proof that the firmware has the
    # type table. Only the type flags can then give it: without them older
    # firmware, which stores a label too, looks the same.
    if note and flags is None:
        return (f"checksum 0x{label.checksum:04X} is {note}; --allow-other-table needs a library "
                "that reports the panel's type flags to prove the firmware (this one does not)"), ""
    return "", note


def read_back(dev, panel: int, code: int, serial: int, date) -> tuple[object, str]:
    """Read a panel's label until it is as asked and applied. ('' = as asked)."""
    label, why = None, "not read"
    for _ in range(10):                      # the panel applies a new type within one frame
        label = dev.panels.label(panel)
        why = label_fault(label, code, serial, date)
        if not why:
            return label, ""
        time.sleep(0.1)
    return label, why


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, allow_abbrev=False,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port of the arena controller (default: found by USB id)")
    ap.add_argument("--simulate", action="store_true",
                    help="use the library's simulated controller: no hardware is touched")
    what = ap.add_mutually_exclusive_group(required=True)
    what.add_argument("--show", action="store_true", help="print every panel's label and stop")
    what.add_argument("--set", nargs="+", action="extend", metavar="PANELS=CODE", default=[],
                      help="type code per panel or range of panels, e.g. 1-10=205 11-20=204")
    ap.add_argument("--write", action="store_true",
                    help="store the labels; without it --set only prints what it would write")
    ap.add_argument("--allow-unknown-code", action="store_true",
                    help="accept a type code that is not in this script's list")
    ap.add_argument("--allow-other-table", action="store_true",
                    help="do not fail a panel whose checksum is not the one of its type's own "
                         "table (a panel that keeps a stored 0x05 / 0x07 table)")
    args = ap.parse_args(argv)
    if args.write and not args.set:
        ap.error("--write goes with --set")

    try:
        from arena_interface import Device
    except ImportError:
        sys.exit("set-panel-type: the arena-interface library is not in this environment. "
                 "See the top of this file for how to run it.")

    # all_off_on_close=False: reading labels must not blank a running display.
    # A write stops the display itself, below.
    with Device.open(args.port, simulate=args.simulate, all_off_on_close=False) as dev:
        panel_count = dev.panel_count
        if not panel_count:
            sys.exit("set-panel-type: the controller did not report its number of panels.")
        print(f"Controller: {dev.firmware_version}; {panel_count} panels"
              f"{' (SIMULATED)' if args.simulate else ''}")
        if args.show:
            unread, _ = show(dev, panel_count)
            if unread:
                print(f"\n{unread} panel(s) NOT read. {READ_HINT}")
                return 1
            return 0

        wanted = parse_assignments(args.set, panel_count, args.allow_unknown_code)
        if args.write:
            # A label is read and stored with the display stopped. all_off()
            # blanks the arena and leaves the analog and digital outputs.
            dev.all_off()
        today = datetime.date.today()
        plan = []
        for panel, code in sorted(wanted.items()):
            try:
                label = dev.panels.label(panel)
            except Exception as exc:
                print(f"panel {panel:>2}: not read: {exc}")
                print(f"Nothing was written. {READ_HINT}")
                return 1
            if label.store_failed:
                # Its flash may hold a label that the panel could not read back.
                print(f"panel {panel:>2}: reports a FAILED store or erase, or a stored label it "
                      "cannot read: its label is not known.")
                print("Nothing was written. Restart the arena and read the labels (--show). If the "
                      "panel still reports it, its stored label is damaged: erase it on purpose "
                      "(the library's panels.erase_label) and run this again.")
                return 1
            serial = label.serial if label.has_label and label.serial is not None else 0
            date = label.date if label.has_label else today   # a label without a date keeps none
            same = label.has_label and label.panel_type == code
            plan.append((panel, code, serial, date, same, label.chip_id))
            was = f"type {label.panel_type}" if label.has_label else "no label"
            print(f"panel {panel:>2}: {was} -> type {code} ({type_name(code)}), "
                  f"serial {serial}, date {date or 'none'}{'  [already so]' if same else ''}")

        if not args.write:
            print("Dry run: nothing was written. Add --write to store these labels.")
            return 0

        # The run stops at the first panel that is not proven as asked: a
        # write that was not confirmed leaves a label that is not known, and
        # a panel that took the label but not the type points at the wrong
        # firmware on the arena. Neither is a reason to write more panels.
        failed = []
        passed = []
        other_table = []
        stopped_at = None
        for panel, code, serial, date, same, chip_id in plan:
            stopped_at = panel
            try:
                if not same:
                    result = dev.panels.set_label(panel, code, serial, date)
                    if not result.ok:
                        # Not confirmed is not "not written": a panel that gave
                        # no reply may hold the new label.
                        print(f"panel {panel:>2}: write NOT confirmed, its label is NOT known: "
                              f"{result.failed}")
                        break
                back, why = read_back(dev, panel, code, serial, date)   # also a panel already so
            except Exception as exc:
                # A timeout does not say whether the write reached the panel.
                print(f"panel {panel:>2}: ERROR, its label is NOT known: {exc}")
                break
            fault, note = check_label(back, code, serial, date, chip_id, args.allow_other_table)
            if fault:
                print(f"panel {panel:>2}: NOT as asked: {fault}")
                break
            if note:
                other_table.append(panel)
            print(f"panel {panel:>2}: {'as it was' if same else 'stored'}, type {code}, "
                  f"checksum 0x{back.checksum:04X}{'  NOTE: ' + note if note else ''}")
            passed.append((panel, code, serial, date, chip_id))
            stopped_at = None
        if stopped_at is not None:
            failed.append(stopped_at)
            not_tried = [p for p, *_ in plan if p > stopped_at]
            print(f"\nStopped at panel {stopped_at}. Not tried: "
                  f"{', '.join(str(p) for p in not_tried) or 'none'}.")
        print()
        try:
            unread, labels = show(dev, panel_count)
        except Exception as exc:
            print(f"The listing failed: {exc}")
            unread, labels = panel_count, {}
        # The listing is the last word, with the same check: a panel that
        # passed and reads otherwise now (a restart, a later fault) fails.
        for panel, code, serial, date, chip_id in passed:
            if panel in labels:
                fault, note = check_label(labels[panel], code, serial, date, chip_id,
                                          args.allow_other_table)
                if fault:
                    failed.append(panel)
                    print(f"panel {panel:>2}: passed its check, but the listing reads otherwise: {fault}")
                elif note and panel not in other_table:      # waived now, was right before
                    other_table.append(panel)
        if failed or unread:
            if failed:
                print(f"\nFAILED on panel(s) {', '.join(str(p) for p in failed)}. "
                      "Read the listing above before you write again.")
            if unread:
                print(f"\n{unread} panel(s) NOT read in the listing above.")
            return 1
        print("\nAll labels are as asked and every panel named runs its configuration.")
        if other_table:
            print(f"NOTE: panel(s) {', '.join(sorted(str(p) for p in other_table))} do not run "
                  "their type's own table (--allow-other-table). Read pages 0 and 1.")
        return 0

if __name__ == "__main__":
    raise SystemExit(main())
