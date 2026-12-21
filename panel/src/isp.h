#ifndef ISP_H
#define ISP_H

#include "isp_logic.h"
#include "message.h"
#include "pattern.h"
#include "dim_logic.h"   // FRAME_FAST_PATH

// ───────────────────────────────────────────────────────────────────────────
// In-System Programming (ISP) receiver — reflash this panel's firmware over SPI
// on command from the arena controller (host command g6-program-panel / 0xC8).
//
// The panel stages the incoming image in PSRAM, verifies it (CRC-32), writes it
// to a LittleFS file + an OTA command (PicoOTA), then reboots: the arduino-pico
// OTA stub (ota.o, linked at flash offset 0) copies the staged image into the
// app region at clean early-boot and boots it. (Directly reprogramming the
// running image at offset 0 from the app does not survive the reboot.)
//
// WIRE PROTOCOL (must stay in sync with the controller's IspController.{h,cpp}).
//   Panel-protocol v1 header (0x01/0x81), opcode block 0xE4–0xE9. Each command
//   is one CS-asserted transaction (the panel ingests + processes it and ARMS a
//   reply). The controller then issues a SECOND CS-asserted transaction in which
//   the panel drives the armed reply on CIPO via panel_spi_drive_response().
//   Reply framing: [status(1)][payload...][crc8]   (CRC-8/AUTOSAR over the
//   leading bytes; status 0 == OK).
//
// Requires a LittleFS region (board_build.filesystem_size > 0 in platformio.ini)
// for OTA staging. Verified end-to-end on hardware via g6-verify-panel (0xC9).
// ───────────────────────────────────────────────────────────────────────────
namespace Isp {

// Pre-allocate the PSRAM staging buffer at boot. Call once from setup so
// ISP_ENTER doesn't stall mid-handshake allocating it (the controller's
// phase-A → phase-B gap is short; a late panel misses the reply window).
void init();

// Dispatch an ISP-opcode message (0xE4–0xE9). Validates, processes, and arms
// the reply (except ISP_EXIT_REBOOT, which reboots and never returns).
void handle(Message &msg);

// True when a reply is armed and waiting to be clocked out by the controller.
bool response_pending();

// Drive the armed reply on CIPO (one transaction), then — if an ISP_COMMIT is
// due — perform the flash erase+program. Call once per update() while a reply
// is pending, in place of the normal command read.
void service_pending();

// Visual programming indicator (LAB-44). One 20-column bar (central 10 rows)
// spans the visible update process: WRITE_PAGE upload fills 0..kUploadCols,
// VERIFY_STAGED lights kVerifyEntryCols, COMMIT's LittleFS staging animates
// up to a full bar (= staged, reboot imminent). The post-reboot OTA-copy
// window is dark; after the install the freshly-booted image shows a smiley
// until first use; a failed ISP_COMMIT (status 8) shows a sad smiley instead.
// Geometry, segment math, glyphs, and the retire filter live in isp_logic.h
// (shared with the unit tests).
//
// boot_indicator_check(): call ONCE from the production loop() (core 0, both
// cores in steady state — not from setup(); LittleFS ops idle the other
// core). Shows the smiley iff the just-flashed marker file exists.
void boot_indicator_check();

// notify_host_command(): call on the first content command (see
// retires_boot_indicator); retires the just-flashed marker so the smiley
// stays gone after power cycles. One-shot, cheap after the first call, but
// the first call does a LittleFS flash erase (tens of ms, parks core 1):
// call it only AFTER the current transaction's CIPO reply is armed.
void notify_host_command();

#if FRAME_FAST_PATH
// The indicator frames are made on the scan core (isp_logic.h, "Indicator
// hand-over"). These are for core 1 ONLY (Display::update()).
// indicator_snapshot(): the request as posted now; take it BEFORE looking at
//   the display queue.
// indicator_withdraw(): a frame from the queue took the display; drop the
//   request of that snapshot.
// indicator_poll(): true when `out` is the frame to show now.
uint16_t indicator_snapshot();
void indicator_withdraw(uint16_t snapshot);
bool indicator_poll(Pattern &out);
#endif

// Mount the panel's LittleFS region for another module (bank_store.cpp). With
// allow_format, an unformatted region is formatted first (hundreds of ms).
// Same rule as above: loop context on core 0 only, never from setup().
bool fs_mount(bool allow_format);

}  // namespace Isp

#endif
