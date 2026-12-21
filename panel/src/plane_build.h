#ifndef PLANE_BUILD_H
#define PLANE_BUILD_H
// Fast plane builders (2026-12-20) — pure math, no Arduino, so the host tests
// in test/test_plane_build/ can check them against the per-pixel builders
// (bcm.cpp without the flag, dim_logic.h). Used by bcm.cpp in the
// -DDIM_SCAN_TEST=1 bench build only.
//
// Why: the builders in bcm.cpp walk the 400 layout pixels and, for each one,
// loop over its planes (4 bit planes, or 15 rounds in the counted scan) with
// a branch and a load / OR / store per plane. That is about 70 CPU cycles per
// pixel for the normal scan and 145 for the counted scan (disassembly of the
// -Os build), 0.2 to 0.4 ms per frame, and in Persistent the scan waits for
// it (10-10 bench 2026-12-20: 0.36 ms and 0.68 ms lost per frame change).
//
// Here a row is built from 16 "level masks": eq[v] = the columns of the row
// whose pixel value is v. That is one load / OR / store per pixel. Every
// plane word is then a few ORs of whole 20-bit masks:
//   - counted scan, round j: the pixels with value > j, a running OR from
//     level 15 down (14 ORs for the 15 rounds);
//   - normal scan, bit plane b: the OR of the eight masks whose level has
//     bit b set.
// The work per row no longer depends on the number of planes, except for
// writing the planes themselves (column word and delay word of each).
//
// The pixel behind a schematic (row, column) is found through a table made
// once at boot (PixelMap), so the builder walks schematic rows in order and
// needs no per-pixel layout lookups or matrix accessor calls.

#include <stdint.h>

namespace PlaneBuild {

constexpr int kSize   = 20;   // rows and columns of a panel
constexpr int kLevels = 16;   // pixel values 0..15
constexpr int kRounds = 15;   // rounds of the counted scan
constexpr int kBits   = 4;    // bit planes of the normal Gray_16 scan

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
// Gray_2: a lit pixel (bit 0) is level 15, as in both scans.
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

// Normal scan, Gray_16: w[b] = columns whose pixel value has bit b set.
inline void bit_words(const uint32_t eq[kLevels], uint32_t w[kBits]) {
    w[0] = eq[1] | eq[3] | eq[5] | eq[7] | eq[9]  | eq[11] | eq[13] | eq[15];
    w[1] = eq[2] | eq[3] | eq[6] | eq[7] | eq[10] | eq[11] | eq[14] | eq[15];
    w[2] = eq[4] | eq[5] | eq[6] | eq[7] | eq[12] | eq[13] | eq[14] | eq[15];
    w[3] = eq[8] | eq[9] | eq[10] | eq[11] | eq[12] | eq[13] | eq[14] | eq[15];
}

// One row of the counted scan: its 60 {column word, delay} pairs (round-major,
// four banks per round; delay = the bank's unit pulse, as Dim::row_planes).
inline void counted_row_planes(const uint8_t *pix, const uint16_t offs[kSize], bool gray2,
                               const uint32_t bank_mask[4], const uint32_t bank_delay[4],
                               uint32_t out[][2]) {
    uint32_t eq[kLevels];
    level_masks(pix, offs, gray2, eq);
    // Masks and delays in locals: `out` could alias them as far as the
    // compiler knows, and it would reload them for every plane.
    const uint32_t m0 = bank_mask[0], m1 = bank_mask[1], m2 = bank_mask[2], m3 = bank_mask[3];
    const uint32_t d0 = bank_delay[0], d1 = bank_delay[1], d2 = bank_delay[2], d3 = bank_delay[3];
    uint32_t acc = 0;
    for (int j = kRounds - 1; j >= 0; j--) {
        acc |= eq[j + 1];
        uint32_t (*p)[2] = &out[j * 4];
        p[0][0] = acc & m0;  p[0][1] = d0;
        p[1][0] = acc & m1;  p[1][1] = d1;
        p[2][0] = acc & m2;  p[2][1] = d2;
        p[3][0] = acc & m3;  p[3][1] = d3;
    }
}

// One row of the normal bank-window scan: bank-major {column word, delay}
// pairs, plane = bank * bits + bit (Bank::plane_index). Gray_16: 4 bit
// planes per bank, 16 planes. Gray_2: 1 plane per bank (a lit pixel), 4
// planes. delay[k][b] = PIO delay of bank k, bit plane b.
inline void bank_row_planes(const uint8_t *pix, const uint16_t offs[kSize], bool gray2,
                            const uint32_t bank_mask[4], const uint32_t delay[4][kBits],
                            uint32_t out[][2]) {
    uint32_t eq[kLevels];
    level_masks(pix, offs, gray2, eq);
    if (gray2) {
        const uint32_t lit = eq[kLevels - 1];
        for (int k = 0; k < 4; k++) {
            out[k][0] = lit & bank_mask[k];
            out[k][1] = delay[k][0];
        }
        return;
    }
    uint32_t w[kBits];
    bit_words(eq, w);
    const uint32_t w0 = w[0], w1 = w[1], w2 = w[2], w3 = w[3];
    for (int k = 0; k < 4; k++) {
        const uint32_t m = bank_mask[k];
        const uint32_t *d = delay[k];
        uint32_t (*p)[2] = &out[k * kBits];
        const uint32_t e0 = d[0], e1 = d[1], e2 = d[2], e3 = d[3];
        p[0][0] = w0 & m;  p[0][1] = e0;
        p[1][0] = w1 & m;  p[1][1] = e1;
        p[2][0] = w2 & m;  p[2][1] = e2;
        p[3][0] = w3 & m;  p[3][1] = e3;
    }
}

} // namespace PlaneBuild

#endif // PLANE_BUILD_H
