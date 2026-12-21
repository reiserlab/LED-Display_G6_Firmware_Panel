#ifndef PLANE_BUILD_H
#define PLANE_BUILD_H
// Row builder of the counted scan (scan_logic.h) — pure math, no Arduino, so
// the host tests in test/test_plane_build/ can check it against the
// per-pixel reference (Scan::add_pixel() + Scan::row_planes()).
//
// Why: a per-pixel builder walks the 400 layout pixels and, for each one,
// loops over the 15 rounds with a branch and a load / OR / store per round:
// about 145 CPU cycles per pixel, 0.4 ms per frame, which a Persistent scan
// would wait for (10-10 bench 2026-12-20: 0.68 ms lost per frame change).
//
// Here a row is built from 16 "level masks": eq[v] = the columns of the row
// whose pixel value is v. That is one load / OR / store per pixel. The word
// of round j is the pixels with value > j: a running OR from level 15 down
// (14 ORs for the 15 rounds).
//
// The pixel behind a schematic (row, column) is found through a table made
// once at boot (PixelMap), so the builder walks schematic rows in order and
// needs no per-pixel layout lookups or matrix accessor calls.

#include <stdint.h>
#include "scan_logic.h"

namespace PlaneBuild {

constexpr int kSize   = 20;   // rows and columns of a panel
constexpr int kLevels = 16;   // pixel values 0..15
constexpr int kRounds = 15;   // rounds of the counted scan

// offs[r][c] = index, in the frame's pixel buffer, of the pixel that
// schematic row r, schematic column c lights.
struct PixelMap {
    uint16_t offs[kSize][kSize];
};

// Build the map from the layout -> schematic tables (layout.h). The pixel
// buffer index of layout (lr, lc) is lr * row_stride + lc * col_stride: for
// the Pattern's Eigen matrix (column-major) that is row_stride 1,
// col_stride 20.
inline void make_map(const uint8_t l2r[kSize][kSize], const uint8_t l2c[kSize][kSize],
                     int row_stride, int col_stride, PixelMap &map) {
    for (int lr = 0; lr < kSize; lr++) {
        for (int lc = 0; lc < kSize; lc++) {
            map.offs[l2r[lr][lc]][l2c[lr][lc]] =
                (uint16_t)(lr * row_stride + lc * col_stride);
        }
    }
}

// Level masks of one schematic row. Gray_16: the pixel's low nibble.
// Gray_2: a lit pixel (bit 0) is level 15.
inline void level_masks(const uint8_t *pix, const uint16_t offs[kSize], bool gray2,
                        uint32_t eq[kLevels]) {
    for (int v = 0; v < kLevels; v++) eq[v] = 0;
    if (gray2) {
        uint32_t lit = 0;
        for (int c = 0; c < kSize; c++) lit |= (uint32_t)(pix[offs[c]] & 0x01u) << c;
        eq[kLevels - 1] = lit;
        eq[0] = ~lit & ((1UL << kSize) - 1);
        return;
    }
    for (int c = 0; c < kSize; c++) eq[pix[offs[c]] & 0x0Fu] |= (1UL << c);
}

// One row of the counted scan: its 60 plane words (round-major, four banks
// per round; Scan::plane_word of the bank's columns and its unit pulse, as
// Scan::row_planes).
inline void counted_row_planes(const uint8_t *pix, const uint16_t offs[kSize], bool gray2,
                               const uint32_t bank_mask[4], const uint32_t bank_delay[4],
                               uint32_t out[]) {
    uint32_t eq[kLevels];
    level_masks(pix, offs, gray2, eq);
    // Masks and delays in locals: `out` could alias them as far as the
    // compiler knows, and it would reload them for every plane.
    const uint32_t m0 = bank_mask[0], m1 = bank_mask[1], m2 = bank_mask[2], m3 = bank_mask[3];
    const uint32_t d0 = bank_delay[0], d1 = bank_delay[1], d2 = bank_delay[2], d3 = bank_delay[3];
    uint32_t acc = 0;
    for (int j = kRounds - 1; j >= 0; j--) {
        acc |= eq[j + 1];
        uint32_t *p = &out[j * 4];
        p[0] = Scan::plane_word(acc & m0, d0);
        p[1] = Scan::plane_word(acc & m1, d1);
        p[2] = Scan::plane_word(acc & m2, d2);
        p[3] = Scan::plane_word(acc & m3, d3);
    }
}

} // namespace PlaneBuild

#endif // PLANE_BUILD_H
