#!/usr/bin/env python3
"""Frame-change timing on a LONE PANEL ON USB (dim-scan test build, console env).

Needs the pico_v031_dimcon image on the panel (console commands X, G, S; see
panel/src/scan_console.h). Sends the console's frame source through a fixed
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


def crc8_autosar(data):
    c = 0xFF
    for d in data:
        c ^= d
        for _ in range(8):
            c = ((c << 1) ^ 0x2F) & 0xFF if c & 0x80 else (c << 1) & 0xFF
    return c ^ 0xFF


def with_parity(msg):
    """Set the parity bit (bit 7 of byte 0) as Message::calculate_parity_bit()."""
    b = bytearray(msg)
    b[0] &= 0x7F
    ones = sum(bin(x).count("1") for x in b)
    b[0] |= (ones & 1) << 7
    return bytes(b)


def dim_table_message(table):
    """v3 0x05, action 0 (apply, do not store), scan mode 0 = dim unit table."""
    payload = bytearray([0, 0])
    for ns in table:
        payload += bytes([ns & 0xFF, ns >> 8])
    payload.append(crc8_autosar(payload))
    return with_parity(bytes([0x03, 0x05]) + bytes(payload))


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

    def static(self, op, duty, settle=1.0, measure=3.0):
        """One frame, then the scan stats of `measure` seconds of it."""
        self.cmd(f"G{op:02X},{duty},0,0")
        time.sleep(settle)
        self.cmd("S")                          # discard: resets the stats
        time.sleep(measure)
        self.note(f"static op=0x{op:02X} duty={duty}: stats of {measure} s")
        return self.cmd("S")

    def stream(self, op, duty, rate, ms=3000):
        self.send(f"G{op:02X},{duty},{rate},{ms}")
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
        if not any("LONE PANEL" in ln for ln in help_lines):
            p.note("ERROR: no dim-scan console on this port (need pico_v031_dimcon)")
            sys.exit(1)
        p.cmd("B")

        # 1. Normal scan, full window table (the scan fills the 1 ms period).
        p.note("=== 1. normal scan 0x31, duty 255 ===")
        p.static(0x31, 255)
        p.stream(0x31, 255, 200)
        p.stream(0x31, 255, 400)

        # 2. Counted scan at full brightness (table 513 660 1073 753).
        p.note("=== 2. counted scan 0x35, table 513 660 1073 753 ===")
        p.cmd("X" + dim_table_message([513, 660, 1073, 753]).hex(), 0.6)
        p.static(0x35, 255)
        p.stream(0x35, 255, 200)
        p.stream(0x35, 255, 400)

        # 3. Counted scan, short table (the scan leaves most of the period free).
        p.note("=== 3. counted scan 0x35, table 73 67 93 60 ===")
        p.cmd("X" + dim_table_message([73, 67, 93, 60]).hex(), 0.6)
        p.static(0x35, 255)
        p.stream(0x35, 255, 200)
        p.stream(0x35, 255, 400)
        p.note("--- row density: duty 53 ---")
        p.static(0x35, 53)
        p.stream(0x35, 53, 400)

        # 4. One-shot frames (no period to keep): build time only.
        p.note("=== 4. One-shot 0x34 and 0x30 at 400 /s ===")
        p.stream(0x34, 255, 400)
        p.stream(0x30, 255, 400)

        # 5. Leave the panel dark.
        p.note("=== 5. dark ===")
        p.cmd("G31,0,0,0")
        p.note(f"log: {path}")


if __name__ == "__main__":
    main()
