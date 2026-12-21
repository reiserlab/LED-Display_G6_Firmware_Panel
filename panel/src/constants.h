#ifndef CONSTANTS_H
#define CONSTANTS_H
#include <Arduino.h>
#include <hardware/spi.h>
#include "protocol.h"

// Hardware revision. Only the v0.3.1 panel is supported (v0.2.1 was retired in
// panel-fw v1.3.0); PANEL_REV=31 is still passed from platformio.ini so a
// build for any other board fails here instead of mis-driving its pins.
#ifndef PANEL_REV
#error "PANEL_REV not defined. Build with -DPANEL_REV=31 (v0.3.1) from platformio.ini."
#endif

#if PANEL_REV != 31
#error "Unsupported PANEL_REV. Only 31 (v0.3.1) is supported."
#endif

// USB/Serial parameters
extern const uint32_t BAUDRATE;

// SPI peripheral instance (spi1) and pins
extern spi_inst_t *const SPI_INST;
extern const uint8_t SPI_SCK_PIN;
extern const uint8_t SPI_MOSI_PIN;
extern const uint8_t SPI_MISO_PIN;
extern const uint8_t SPI_CS_PIN;

// SPI clock speed (Hz)
extern const uint32_t SPI_SPEED;

// External trigger pin (GP45; Triggered/Gated modes)
extern const uint8_t EINT_PIN;

// EINT polarity. Triggered (0x12/0x32/0x52/0x62) fires one row per FALLING
// (HIGH->LOW) edge by default (panel-fw v1.3.0): its only source is the
// ScanImage line clock of the 2P rigs, which is LOW during the resonant
// scanner's turnaround gap — the window the display may light. A rig whose
// line clock is the other way round sets the rising edge at run time with the
// Triggered table (0x07 flags, bank_store_logic.h); no build flag. Gated
// (0x13/0x33/0x53/0x63) is lit while EINT is HIGH. A pull-down keeps a
// disconnected line dark in both modes and with either edge. (Until v1.3.0 an
// EINT_ACTIVE_LOW build flag flipped both modes together; production was
// rising-edge Triggered.)
//
// Triggered mode free-runs: one row per edge, wrapping 19->0, forever, with
// the row phase kept across re-streamed frames (display.cpp, Display::update).
// The old one-shot rule (20 edges, then dark until the controller re-streams)
// put a 300 Hz on/off envelope on the imaging data at a 300 Hz refresh.

// LED column and row pins (plain C arrays; matches Pico SDK conventions).
// Pattern matrix in pattern.h still uses Eigen for matrix math.
extern const uint8_t COL_PIN[PANEL_SIZE];
extern const uint8_t ROW_PIN[PANEL_SIZE];

// LED polarity: v0.3.1 is NORMAL polarity (col HIGH + row LOW = ON).
// Differs from the v0.1 Janelia batch (which was reversed).
constexpr bool COL_ON_LEVEL = true;   // column HIGH = ON
constexpr bool ROW_ON_LEVEL = false;  // row LOW = ON

// Display parameters
extern const size_t DISPLAY_QUEUE_SIZE;
extern const uint8_t NUM_COLOR;

// Error-display timing (V1 panel error glyphs).
//   Duration: how long the panel shows an error glyph in Persistent mode.
//   Rate-limit: minimum elapsed wall-clock between successive raises; errors
//   inside this window are silently counted (heartbeat) but not displayed,
//   so a noisy bus doesn't starve the panel of valid commands.
// Plan: 1 s display, 5 s rate-limit. Spec minimum is 500 ms per
// g6_01-panel-protocol.md:394.
extern const uint32_t ERROR_DISPLAY_DURATION_US;
extern const uint32_t ERROR_RATE_LIMIT_US;

// Cross-core error-request queue depth. Messenger (core 0) enqueues a
// pending error slot index; Display (core 1) drains. A small fixed depth is
// fine because the rate-limit guarantees fewer than ~1 enqueue per error-
// display window.
extern const size_t ERROR_REQUEST_QUEUE_SIZE;


#endif
