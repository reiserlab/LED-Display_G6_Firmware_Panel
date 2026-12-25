#ifndef SCAN_BUILD_H
#define SCAN_BUILD_H
// Scan data for the PIO column scanner: the counted scan (scan_logic.h).
//
// Builds `scan_plane_data[row][plane]` (one word per plane) from a Pattern's
// 20x20 layout-indexed pixel matrix: 15 rounds of four unit pulses (60 planes
// per row); a pixel at gray level g is lit in g rounds, a lit Gray_2 pixel in
// all 15. Each row's planes are one contiguous run of plane words
// (Scan::plane_word: the delay in bits 0 to 11, the column pattern above),
// DMA'd straight to the column state machine.

#include <Arduino.h>
#include "constants.h"
#include "scan_logic.h"
#include "pattern.h"

// System clock cycles per microsecond. Set in setup1() from
// clock_get_hz(clk_sys) / 1000000UL (typically 150 on RP2350).
extern uint32_t cycles_per_us;

// Planes per row, always (scan_logic.h).
constexpr int SCAN_PLANES = Scan::kPlanes;

// [schematic_row][plane], each a Scan::plane_word:
// columns: 20-bit mask, 1 = col HIGH = ON under normal polarity.
// delay:   count of the column program's loop (lit cycles minus 2).
extern uint32_t scan_plane_data[PANEL_SIZE][SCAN_PLANES];

// Make the pixel map of the row builder (plane_build.h). Call once from
// setup1(), after init_index_maps(); until then every frame is dark.
void plane_build_init();

// Build scan_plane_data[] for `pat` with the four unit pulses `units`
// (Scan::units_for(): the window table, the dead times, the scan mode and
// the pattern's range; dark units for a range or table it does not accept).
// Returns the planes per row (SCAN_PLANES).
int precompute_scan_data(Pattern &pat, const Scan::Units &units);

#endif
