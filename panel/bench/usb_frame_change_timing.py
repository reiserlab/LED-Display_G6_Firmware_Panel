#!/usr/bin/env python3
"""Frame-change timing on a LONE PANEL ON USB (console build, range byte).

Needs a PANEL_CONSOLE image with the range byte on the panel (pico_v031_bankwin
of the counted-scan firmware; console commands X, G, S; see
panel/src/scan_console.h). It refuses the older dim-scan test images, whose G
command took a duty (their logs in dim-scan-data/usb-timing_* were made with
the version of this script in commit 4460c53). Sends the console's frame source through a fixed
list of runs and logs every line the panel prints.

    python3 usb_frame_change_timing.py /dev/cu.usbmodemXXXX <label>

<label> names the image under test (for example "fast" or "old"); the log goes
to dim-scan-data/usb-timing_<label>_<time>.txt next to this script.

Never point this at an arena controller's port: it only talks to a panel's
own USB console.
"""
import os
import sys
import time

import serial  # pyserial


class Panel:
    def __init__(self, port, log):
        self.ser = serial.Serial(port, 115200, timeout=0.05)
        self.log = log

    def note(self, text):
        line = f"# {text}"
        print(line)
        self.log.write(line + "\n")
        self.log.flush()

    def send(self, line):
        self.note(f"> {line if len(line) < 70 else line[:60] + '...'}")
        self.ser.write((line + "\n").encode())
        self.ser.flush()

    def read_for(self, seconds, until=None):
        """Log lines for `seconds`; stop early after a line containing `until`
        plus the three stats lines that follow it."""
        out = []
        end = time.time() + seconds
        tail = None
        while time.time() < end:
            raw = self.ser.readline()
            if not raw:
                if tail is not None and time.time() > tail:
                    break
                continue
            text = raw.decode(errors="replace").rstrip()
            if not text:
                continue
            print(text)
            self.log.write(text + "\n")
            self.log.flush()
            out.append(text)
            if until and until in text:
                tail = time.time() + 0.5      # the S lines follow at once
        return out

    def cmd(self, line, wait=0.4):
        self.send(line)
        return self.read_for(wait)

    def static(self, op, rng, settle=1.0, measure=3.0):
        """One frame, then the scan stats of `measure` seconds of it."""
        self.cmd(f"G{op:02X},{rng},0,0")
        time.sleep(settle)
        self.cmd("S")                          # discard: resets the stats
        time.sleep(measure)
        self.note(f"static op=0x{op:02X} range={rng}: stats of {measure} s")
        return self.cmd("S")

    def stream(self, op, rng, rate, ms=3000):
        self.send(f"G{op:02X},{rng},{rate},{ms}")
        return self.read_for(ms / 1000.0 + 3.0, until="GEN done")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    port, label = sys.argv[1], sys.argv[2]
    here = os.path.dirname(os.path.abspath(__file__))
    stamp = time.strftime("%Y%m%d_%H%M%S")
    path = os.path.join(here, "dim-scan-data", f"usb-timing_{label}_{stamp}.txt")
    with open(path, "w") as log:
        p = Panel(port, log)
        p.note(f"usb_frame_change_timing.py label={label} port={port} {stamp}")
        p.read_for(0.5)
        help_lines = p.cmd("?", 1.0)
        if not any("LONE PANEL" in ln for ln in help_lines) or not any("<range>" in ln for ln in help_lines):
            p.note("ERROR: no range-byte console on this port (need a PANEL_CONSOLE build of the counted scan)")
            sys.exit(1)
        p.cmd("B")

        # 1. Range 0: the scan fills most of the 1 ms period.
        p.note("=== 1. Persistent 0x31, range 0 ===")
        p.static(0x31, 0)
        p.stream(0x31, 0, 200)
        p.stream(0x31, 0, 400)

        # 2. Range 4: the scan leaves most of the period free.
        p.note("=== 2. Persistent 0x31, range 4 ===")
        p.static(0x31, 4)
        p.stream(0x31, 4, 200)
        p.stream(0x31, 4, 400)

        # 3. One-shot frames (no period to keep): build time only.
        p.note("=== 3. One-shot 0x30 at 400 /s, range 0 and 4 ===")
        p.stream(0x30, 0, 400)
        p.stream(0x30, 4, 400)

        # 4. Leave the panel dark: one frame at gray level 0.
        p.note("=== 4. dark ===")
        p.cmd("G31,0,0,0,0")
        p.note(f"log: {path}")


if __name__ == "__main__":
    main()
