# Flashing from a fast-path image: panel-side fix, test on one panel (2026-12-20, late)

From the panel dim-scan session. Michael: "Build panel side fix now -- just waiting longer to display
during flashing and send this to arena session to test on one panel".

## Images (flashing needs Michael's OK in your window)

| File | Panels | Size | CRC32 |
|---|---|---|---|
| `bankon-v05-dim60-tg2.bin` | v0.5 (1 to 10) | 146896 bytes | 0xB5C0EF67 |
| `bankon-v04-dim60-tg2.bin` | v0.4 (11 to 20) | 146896 bytes | 0xE7E540DA |

Source: branch `mreiser/panel-dim-linear`, commit dc8ca47 (local, not pushed). The only difference
from the tg images (0x27405AA6, 0x6693B6C4) is the flashing indicator; the scan, the commands and the
tables are the same code, so the Triggered and Gated request applies to either image unchanged.

## What changed

The progress bar and the two faces are no longer built and queued by the SPI core inside the page
handler. That core now stores one word (how many columns, or which face); the scan core makes the frame
0.6 ms after it first sees the request. The frame build and the queue insert are gone from the path
between arming a page receipt and parking to drive it; the store and the normal return path remain. A
display command that arrives while a bar is waiting wins over it. By eye the bar should look as before.

Not known: whether this removes the failures. Your flash log (every failed page 0 or 36k - 1) says
where it happens; why the fast path is late there was never measured, and the 0.6 ms is counted from
the scan core's first look, which a scan can delay by up to about 1 ms. So the scan core's rebuild can
land on the page after a bar page.

## Test (one v0.5 panel that runs tg; panel 8 or 13, the two that failed most, is the sharpest test)

| Step | What | Expect |
|---|---|---|
| F1 | Program tg2 onto the panel. This flash still runs FROM tg, so it can fail on a bar page; recover with one all-off and program again. Verify. | MATCH (attempts noted) |
| F2 | With the panel on tg2: program tg2 onto it again, 20 times in a row (10 if time is short), each from the running tg2, 15 s apart, no recovery step in between unless one fails. Record for each: the controller's result, failing page if any, stream time, verify MATCH after the reboot. errors_shown resets at the reboot, so read it only after a FAILED attempt (before the recovery step: the all-off first, then 0xD6). | every attempt succeeds first time. On tg this panel failed most first attempts |
| F3 | Control, same sitting if time allows: a panel on tg, program tg onto it 10 times the same way. | about half fail, on pages 0, 35, 71, ... (page + 1 a multiple of 36) |
| F4 | During one F2 flash, by eye or camera: the bar fills left to right, the smiley shows after the reboot and stays until the first display command. | as before the change |
| F5 | After F2: all-off, then one `0x31` frame (standard table, duty 255, level 15) and one `0x35` frame; 0xD6 counters. | light as on tg; counters unchanged |

If an F2 attempt fails, please record the page number and its distance from the last bar page (bar
pages: 0, 35, 71, 107, ... 539). On a bar page: the change did not work. One or two pages after a bar
page: the delayed rebuild has moved the problem (then the next thing to try is posting the request after
the receipt has gone out, or no upload bar at all as a control). Anywhere else: something new.

How much this proves: 20 clean attempts on a panel that failed most attempts is strong for that panel;
it is not a fleet number (no failure in 20 still allows a rate up to about 14 %). If it holds, the same
test on one v0.4 panel (13) is the next step, then all 20 on Michael's word.

If time is short: F1, F2, F5.

## Correction to the Triggered and Gated request

T33 (33 33 33 33) at level 15, duty 255 in Persistent is about N / 71, not N / 350 (N / 344 is its
One-shot 200 Hz value). Steps R2 and the table are corrected in the copy in this folder; `0x36` with
Triggered table T33 at 8 kHz is then 0.400 x that.
