# G6 Panel Firmware

Firmware for the Generation-6 modular LED-display **panels** (20×20, RP2354 /
RP2350 core). *In development.*

A panel runs as an **SPI peripheral**: the arena controller streams display
frames over SPI (MODE3), and the panel renders them on its 20×20 LED matrix.

- **Core 0** ingests SPI: a DMA-paced RX captures each frame, then the
  `Messenger` validity gate checks parity / length / protocol / opcode and
  either dispatches the frame or raises a `PEnn` error glyph.
- **Core 1** drives the display: a counted-pulse scan via PIO. A gray level is
  the number of equal pulses an LED gets per row; the last byte of every display
  command is a brightness range (see [`panel/README.md`](panel/README.md#scan-and-brightness)).

Wire-protocol reference: `docs/development/g6_01-panel-protocol.md` in the
[Modular-LED-Display](https://github.com/reiserlab) repo.

## Repository layout

| Path | What it is |
|---|---|
| `panel/` | The panel firmware — the SPI peripheral (the production target). |
| `panel_controller/` | Bench harness: turns one panel into a fake SPI controller to drive a second panel running `panel/`. See `panel_controller/README.md`. |
| `test_arena/` | Early standalone SPI sketch used during bring-up. |

## Hardware revisions

Selected at build time with `-DPANEL_REV` (set per PlatformIO env):

| Rev | `PANEL_REV` | SPI | Notes |
|---|---|---|---|
| v0.3.1 | `31` | SPI1, GP40–43 | PSRAM CS on GP47; columns GP0–19, rows GP20–39 |

v0.2.1 panels were retired in panel-fw v1.3.0; their envs and scan path are gone
(the last release that builds them is `panel-fw-v1.2.0`).

Pin tables: `docs/development/g6_02-led-mapping.md`.

## EINT trigger modes

Since panel-fw v1.3.0 there is one production build. The behavior that was the
2P line-sync variant (`eintlow_2p`) is now the standard behavior:

- **Triggered fires on the falling edge** of EINT (GP45) by default. Its
  only source is the ScanImage line clock, which is LOW during the resonant
  scanner's turnaround gap. A rig whose line clock is the other way round sets
  the **rising edge** at run time: flag bit 0 of the Triggered table command
  (`0x07`), applied for the session or stored on the panel with the table,
  read back on `0x06` page 1 and covered by the configuration checksum on
  page 2. No separate build. A line that stays at one level (a disconnected
  EINT is pulled LOW) gives no edge and the panel stays dark with either
  setting. Every `0x07` write sets the edge as well as the table, and a panel
  that has lost its stored record falls back to the falling edge: on a
  rising-edge rig the host reads page 1 of every panel before a Triggered
  display (`bank_store_logic.h`, TRIGGER EDGE).
- **Triggered** (panel display mode 2: `0x12`/`0x32`/`0x52`/`0x62`) drives one
  row per trigger edge, wrapping 19→0 and running until a non-Triggered pattern
  arrives. A re-streamed frame keeps the row position; an identical re-stream
  costs nothing, but a changed frame is rebuilt between rows (~100–150 µs,
  so 1–2 line edges at 15.8 kHz draw no row). After an error glyph, a
  Triggered panel stays dark until the next command. Triggered rows use
  the **Triggered window table** (`0x07`; the standard table / 3 when none
  is set): with the derived table a range-0 row is 16.4 µs on a v0.5 panel and
  17.3 µs on a v0.4 panel. Trigger latency (1 to 2 µs measured) comes on top:
  on a v0.5 panel the row fits an ~18 µs gap, on a v0.4 panel it is at or
  past it, so measure it on the rig or set a shorter Triggered table. The host checks the row against the rig's
  gap and line period.
- **Gated** (mode 3) is unchanged: lit while EINT is HIGH. A pull-down keeps
  an unconnected EINT dark in both modes.
- **Persistent, Oneshot and error glyphs** don't read EINT and use the
  standard window table.
- The controller's STOP / ALL_OFF sends an all-dark Persistent frame, which
  leaves Triggered mode and blanks the panel.

Background and rig measurements: `panel/bench/2p-line-sync-2026-09-22.md`.
Protocol: `g6_01-panel-protocol.md` in Modular-LED-Display.

## Toolchain

Build/flash tooling is provided through [pixi](https://pixi.sh), which installs
PlatformIO into the workspace:

```sh
pixi install
```

All commands below run through `pixi run …`; you can also invoke PlatformIO
directly once the environment is active.

## Build

```sh
pixi run platformio run -d panel -e pico_v031      # build v0.3.1
```

### PlatformIO environments

| Env | Build flags | Purpose |
|---|---|---|
| `pico_v031` | `PANEL_REV` | Production firmware, one image for every supported panel type. The type code in the panel's stored label selects the scan mode, window table and dead times; a panel without a known type shows `PE06` (see [`panel/README.md`](panel/README.md#scan-and-brightness)). Triggered free-runs one row per EINT trigger edge (falling, or rising if set with `0x07`) on the Triggered window table, sized for 2P line sync (see [EINT modes](#eint-trigger-modes)). |
| `pico_v031_spidiag` | `+ SPI_DIAG=1` | Production + SPI/validity-gate **serial diagnostics**. Same SPI ingest — safe to deploy — but per-1000-message `Serial` prints run on core 0 and can cost the occasional frame. |
| `pico_v031_bcmtest` | `+ STAGE2_SELFTEST=1` | Scan visual self-test (the env keeps its old name). **No SPI ingest — DO NOT DEPLOY** for bench testing; re-flash a production env first. |
| `pico_v031_bankwin` | `+ PANEL_CONSOLE=1` | LAB-286 bank-window bench build: production SPI ingest plus a USB console (`B0`/`B1` scan mode, `W` window table, `S` frame timing, `X`/`G` messages and frames for a lone panel on USB, `Y<code>` panel type for the session; see [`panel/README.md`](panel/README.md#scan-and-brightness)). An untyped panel runs as type 103 (single-color). A command typed while the arena streams can cost one frame; re-flash production over USB before any ISP session. |
| `pico_v031_twopiotimeouttest` | `+ TWOPIO_ROW_TIMEOUT_US=5` | Forced-fault repro for the two-PIO row-timeout recovery path (issue #21): every row burst times out, exercising the self-heal continuously. Same SPI ingest as production, but display timing is not representative — bench sessions only. Driven end-to-end by `tests/test_pr15_stuck_row_timeout.py` in [LED-Display_G6_Firmware_Arena](https://github.com/reiserlab/LED-Display_G6_Firmware_Arena). |
| `pico_v031_twopiotimeoutdiag` | `+ TWOPIO_ROW_TIMEOUT_US=5 SPI_DIAG=1` | The forced-fault repro plus the SPI_DIAG heartbeat, which adds a live pin-state line (`PINS r=<rows> c=<cols>`, bit i = `ROW_PIN[i]`/`COL_PIN[i]` level; rows active-LOW = ON) for observing the fault at the GPIO level. |

`pixi run release` builds+packages the production env into `dist/`:

- `dist/g6-panel-<rev>.uf2` — for the `g6-flash` CLI / WebUSB flasher / GitHub Release.
- `dist/g6-panel-<rev>.bin` — the same firmware wrapped in a 32-byte ISP footer
  (`{magic, version, image_crc32, image_size}`) the arena controller validates before
  reflashing a panel over SPI (see the Modular-LED-Display repo's
  `docs/development/g6_03-controller.md` § Panel firmware update (ISP)). Copy the
  chosen `.bin` to the controller SD card as `/firmware/panel.bin` (the controller
  holds a single firmware at a time).
- `dist/manifest.json` — one entry per build, each with a `uf2: {file, sha256}`
  and/or `bin: {file, sha256}`.

This is exactly what CI publishes. Releases:

- **`g6-panel-v*`** (G6 panel firmware, from 0.9.0): one image for every
  supported panel type. A tag `g6-panel-v<x.y.z>` builds and publishes it;
  the release text is `panel/release-notes/<tag>.md`, which must exist. 0.x
  tags are GitHub pre-releases and none is marked "Latest". The Pages site
  carries this series under `/g6-panel/`.
- **`panel-fw-v1.4.0`** stays the release for 10-10 v1 rigs (their controller
  sends a duty cycle, not a range). It stays GitHub's "Latest" and stays at
  the Pages site root, where the released flasher and Arena Studio read it.
  No more `panel-fw-v*` tags are built.

`pixi run diag` does the same for the
`_bcmtest`/`_spidiag` envs above — bench/diagnostic builds staged into the same
`dist/`, but never published by CI.

`panel/tools/build_release.py` discovers both catalogs directly from
`panel/platformio.ini`: an env belongs to `release` if it `extends = common`, or to
`diag` if it instead `extends` another `pico_v*` env — so a new rev or variant needs
no change to `build_release.py`/`pixi.toml` to be picked up. `python
panel/tools/build_release.py --list` shows the current catalog.

**CAUTION:** bcmtest firmware has **no SPI ingest** — a panel ISP'd with a bcmtest
`.bin` can no longer be reflashed over SPI afterwards. Recover it via
`flash31-g6-release` (USB) instead of a second ISP push.

## Flash & monitor

Flashing goes through `panel/tools/g6_flash.py`, not PlatformIO's own upload
target. On Linux it's `picotool`-based (see NOTE below); on macOS it instead
does a 1200-baud BOOTSEL touch + UF2 copy to the `/Volumes/RP2350` mount
(picotool's libusb backend can't reliably claim a CDC interface macOS's own
kernel driver already owns), which limits macOS to **one panel per
invocation** — `--serial`/`--port` is required there, and `flash31`
(which flashes every connected panel) is Linux-only. Windows is
unsupported. `flash31` flashes EVERY connected panel on Linux:

```sh
pixi run flash31                    # build the FULL release catalog, then flash all v0.3.1 panels
pixi run flash31-g6-release         # flash the newest PUBLISHED g6-panel-v* release, no local build
pixi run flash31-v1-release         # 10-10 v1 rigs: flash panel-fw-v1.4.0, no local build
```

`flash31` builds the
full release catalog first (`pixi run release`) and flash the resulting
`dist/g6-panel-<rev>.uf2` — the exact bytes `pixi run release`/CI would
publish, without needing to cut a release or have network access.
`flash31-g6-release` skips the local build
entirely and flash the newest published `g6-panel-v*` release (just `picotool` +
network needed). For a 10-10 v1 rig use `flash31-v1-release`. `g6_flash.py`
has no default series: exactly one of `--series g6`, `--series v1`,
`--fw-version` or `--uf2` (the old task name `flash31-github-release` is gone, so a script that used it
must choose).

> To flash **one specific device** instead of every connected panel,
> build+package just that catalog entry then call `g6_flash.py` directly:
> ```sh
> python panel/tools/build_release.py --only g6-panel-v0.3.1   # or -bcmtest / -spidiag / etc.
> python panel/tools/g6_flash.py --rev v0.3.1 \
>     --uf2 dist/g6-panel-v0.3.1.uf2 --serial <THAT_SERIAL>
> ```
> Find a board's serial with `python panel/tools/g6_flash.py --list`. A panel
> stuck in BOOTSEL is **not** a problem — `g6_flash.py` flashes it directly —
> it just can't be targeted by `--serial` (a blank board exposes no serial),
> so target it by `--port` instead (same `--list` output shows connected
> ports).

To open a serial console on one panel (cross-platform — matches by USB
serial number via `pyserial`, then hands off to `pio device monitor`):

```sh
pixi run monitor -- --serial <THAT_SERIAL>
```

Find a board's serial with `python panel/tools/monitor.py --list`.

> **NOTE:** on Linux, flashing needs `picotool` on PATH or in PlatformIO's package cache
> (`~/.platformio/packages/tool-picotool*/`, already present after any `pixi run
> release`/`diag`, since they build via `pio`). It's **not** a conda-forge package, so
> it isn't a pinned `pixi.toml` dependency — install it yourself only if neither
> location has it. macOS needs no extra tool beyond `pyserial` (already pulled in
> transitively by `platformio`).

### SPI diagnostics

With a `*_spidiag` build flashed, the panel prints terse histograms and the
last frame's validity-gate state every 1000 messages — SPI timing
(`gap`/`proc`/`spi` buckets), the `gate p/l/pr/cmd/cc` flags, leading bytes, and
a parity dump on a parity miss. Useful for diagnosing dropped/short frames and
parity mismatches. The instrumentation lives behind `#if SPI_DIAG` in
`panel/src/messenger.cpp`.

## License

MIT
