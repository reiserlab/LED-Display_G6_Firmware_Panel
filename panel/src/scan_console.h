#ifndef SCAN_CONSOLE_H
#define SCAN_CONSOLE_H
// LAB-286 — USB console commands for the bank-window scan mode.
//
//   B          print scan mode + window table
//   B0 / B1    scan mode 0 (one LED type on the panel) / 1 (bank windows)
//   W          print the window table
//   W<t0>,<t1>,<t2>,<t3>   set the window table, ns per row at level 15,
//              range 0, banks T0..T3 (the LED colors of a bank depend on
//              the panel type), e.g. W4200,5500,12700,22500
//
// The letters are free in every panel console (bcmtest, the PR #30 color
// commands, SPI_DIAG, PSRAM selftest). Both consoles that run on core 0 call
// scan_console_command(): the bcmtest selftest and the pico_v031_bankwin
// production-path console below.

#include <Arduino.h>

// Handle one console line if it is a 'B', 'W' or 'Y' command ('Y<code>': run
// a panel type's row until the next restart). Returns false (and
// prints nothing) for any other line.
bool scan_console_command(const String &line);

#if PANEL_CONSOLE
// pico_v031_bankwin: production SPI ingest plus a USB console. Call from the
// core 0 loop; it reads USB serial at most every 10 ms, assembles lines and
// handles B, W, S (frame-timing stats since the last S) and ? (help).
// Handling a line takes core 0 away from SPI reception for a moment, so a
// command typed while the arena is streaming can cost that panel one frame.
void panel_console_poll();

// PANEL_CONSOLE build, LONE PANEL ON USB: messages from the console
// take the place of SPI reception, so a panel with no arena can be given
// frames and commands.
//   X<hex>   one whole message, bytes as on the wire (header with its parity
//            bit, command, payload), e.g. a 0x05 request. At most 300 bytes.
//            Display commands and 0x04 / 0x05 / 0x07 / 0x08 only: a query or
//            an ISP command would wait forever for an SPI read of its reply.
//   G<op>,<range>,<rate>,<ms>[,<level>]   frame source: two built-in Gray_16
//            frames in turn (left half lit, right half lit, at <level>,
//            default 15) with display command <op> (hex: 30 31), <rate>
//            frames a second for <ms> ms (rate x ms / 1000 frames, rounded
//            down, at least one), then the 'S' lines for that run: from the
//            first frame to three scan periods after the last (the scan
//            counts are approximate: the statistics are reset and read while
//            the scan core runs). The last frame stays up. <rate> 0 sends the
//            first frame once.
// usb_bridge_take() is called by Messenger::update() in place of the SPI
// read: it fills `msg` and returns true when a console message is due. The
// message then runs through the same checks and handlers as one received
// over SPI. Replies are armed on the SPI side as usual and are NOT returned
// over USB. While the frame source runs the panel does not read SPI.
class Message;
bool usb_bridge_take(Message &msg);
#endif

#endif // SCAN_CONSOLE_H
