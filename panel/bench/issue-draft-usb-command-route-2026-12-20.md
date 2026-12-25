# Draft issue (not filed): one panel firmware, every SPI command also reachable over USB

Draft for `reiserlab/LED-Display_G6_Firmware_Panel`. Written 2026-12-20 from the
dim-scan bench work (branch `mreiser/panel-dim-linear`, report
`panel/bench/dim-scan-2026-12-20.md`). Owner's direction: get to a point where
there is no debug build if it can be avoided.

## Title

One firmware, no debug builds: route every SPI command over USB

## Problem

A panel on USB cannot be given the commands an arena gives it. Each bench
question has grown its own build instead:

| Build (`platformio.ini`) | What it adds | SPI ingest |
|---|---|---|
| `pico_v031_bcmtest` | test patterns from core 0, serial tuning commands | none |
| `pico_v031_spidiag` | SPI histograms, heartbeat, `F` = show a stored frame | production |
| `pico_v031_spidiag` + `CS_LATCH_BENCH` | `M<hex>`: the panel sends itself one message of at most 16 bytes over its own SPI pins and captures the reply | production |
| `pico_v031_bankwin` | console `B` / `W` / `S` | production, bounded bus waits |
| `pico_v031_psramtest`, `pico_v031_twopiotimeout*` | single-purpose tests | varies |
| `pico_v031_dimcon` (this branch) | `X<hex>` any message in place of the SPI read, `G` frame source, build timing | production, bounded bus waits |

None of them can send a display frame (203 bytes) to a lone panel through the
normal handlers except the last, which exists only on the dim-scan branch.

## Proposal

In the one production firmware, accept a message over USB serial and run it
through the same path as a message received over SPI:

- Entry point: after reception. `Messenger::update()` already has one place
  where a received `Message` is checked (parity, length, version) and
  dispatched. A USB message fills the same `Message`.
- Replies: return what the panel would put on CIPO (the 3-byte confirmation,
  and the extended replies of `0x02`, `0x06`, ISP) over USB. Today the replies
  are queued for the next SPI transaction only.
- Framing: binary or hex lines; a frame stream of 400 frames a second is
  about 80 kB/s, well inside USB CDC.
- Everything else the bench builds add (timing statistics, scan settings)
  becomes ordinary commands with replies, available on both transports.

## What it does and does not test

- Tests: every command's handler, the display path, scan timing, stored
  configuration, on a lone panel with no arena.
- Does not test: the SPI hardware path (clocking, chip select shared by two
  panels, reply alignment), the trigger line, or frame timing as an arena
  produces it (USB adds about 1 ms of jitter). Those still need an arena, or
  the self-send over the panel's own SPI pins extended past 16 bytes.

## Open points

- Core 0 must not lose SPI messages while it services USB: the console builds
  use bounded bus waits and say a typed command can cost a frame. The
  production path would need USB input that costs nothing while the bus is
  busy.
- Whether USB input should be accepted at all times or only after an unlock
  command.
- Which debug builds can then be deleted.
