// Host-side unit tests for the row builder in src/plane_build.h. It must
// give the same plane table, bit for bit, as the per-pixel reference builder
// in src/scan_logic.h.
// Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include <stdint.h>
#include <string.h>

#include "bank_logic.h"
#include "scan_logic.h"
#include "plane_build.h"

using namespace PlaneBuild;

void setUp() {}
void tearDown() {}

// --- helpers -----------------------------------------------------------------

static uint32_t rng_state = 0x12345678u;
static uint32_t rng() {                      // xorshift32, fixed seed
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 17;
  rng_state ^= rng_state << 5;
  return rng_state;
}

static uint8_t l2r[kSize][kSize];
static uint8_t l2c[kSize][kSize];

// The panel's layout -> schematic map: a copy of layout.cpp (which needs
// Arduino.h and cannot be built here).
static void panel_map() {
  const int nc = 4;
  for (int si = 0; si < kSize; si++) {
    for (int sj = 0; sj < kSize; sj++) {
      int li, lj;
      if (sj % nc < nc / 2) {
        if (si < kSize / 2) { li = 2 * si;                    lj = sj; }
        else                { li = 2 * (kSize - (si + 1));     lj = nc / 2 + sj; }
      } else {
        if (si < kSize / 2) { li = 2 * si + 1;                lj = sj - nc / 2; }
        else                { li = 2 * (kSize - (si + 1)) + 1; lj = sj; }
      }
      l2r[li][lj] = (uint8_t)si;
      l2c[li][lj] = (uint8_t)sj;
    }
  }
}

// Any one-to-one map: shuffle the 400 schematic positions.
static void random_map() {
  uint16_t pos[kSize * kSize];
  for (int i = 0; i < kSize * kSize; i++) pos[i] = (uint16_t)i;
  for (int i = kSize * kSize - 1; i > 0; i--) {
    int j = (int)(rng() % (uint32_t)(i + 1));
    uint16_t t = pos[i]; pos[i] = pos[j]; pos[j] = t;
  }
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      l2r[lr][lc] = (uint8_t)(pos[lr * kSize + lc] / kSize);
      l2c[lr][lc] = (uint8_t)(pos[lr * kSize + lc] % kSize);
    }
  }
}

// Pixel buffer as the Pattern's Eigen matrix stores it: column-major.
static uint8_t pix[kSize * kSize];
static uint8_t px(int lr, int lc) { return pix[lr + kSize * lc]; }

enum Fill { kRandom, kAllOff, kAllFull, kLevelByColumn, kSparse, kHighBits };
static void fill(Fill f) {
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      uint8_t v = 0;
      switch (f) {
        case kRandom:        v = (uint8_t)(rng() & 0x0F); break;
        case kAllOff:        v = 0; break;
        case kAllFull:       v = 15; break;
        case kLevelByColumn: v = (uint8_t)(lc % 16); break;
        case kSparse:        v = (rng() % 37 == 0) ? (uint8_t)(1 + rng() % 15) : 0; break;
        case kHighBits:      v = (uint8_t)(rng() & 0xFF); break;   // only the low nibble counts
      }
      pix[lr + kSize * lc] = v;
    }
  }
}

// --- reference builder: per pixel (scan_logic.h) --------------------------------

static void ref_counted(bool gray2, const Scan::Units &u, uint32_t out[kSize][Scan::kPlanes][2]) {
  static uint32_t words[kSize][Scan::kRounds];
  memset(words, 0, sizeof words);
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      Scan::add_pixel(words[l2r[lr][lc]], l2c[lr][lc], Scan::pulses_for(px(lr, lc), gray2));
    }
  }
  for (int r = 0; r < kSize; r++) Scan::row_planes(words[r], u, out[r]);
}

// --- the row builder, whole frame ----------------------------------------------

static PixelMap map;

static void fast_counted(bool gray2, const Scan::Units &u, uint32_t out[kSize][Scan::kPlanes][2]) {
  for (int r = 0; r < kSize; r++)
    counted_row_planes(pix, map.offs[r], gray2, u.mask, u.delay, out[r]);
}

// --- tests -------------------------------------------------------------------

void test_map_is_the_inverse_of_the_layout_tables() {
  panel_map();
  make_map(l2r, l2c, 1, kSize, map);
  bool seen[kSize * kSize] = {};
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      uint16_t o = map.offs[l2r[lr][lc]][l2c[lr][lc]];
      TEST_ASSERT_EQUAL_UINT16(lr + kSize * lc, o);
      TEST_ASSERT_FALSE(seen[o]);
      seen[o] = true;
    }
  }
}

void test_level_masks_partition_the_row() {
  panel_map();
  make_map(l2r, l2c, 1, kSize, map);
  fill(kRandom);
  for (int r = 0; r < kSize; r++) {
    uint32_t eq[kLevels];
    level_masks(pix, map.offs[r], false, eq);
    uint32_t all = 0;
    for (int v = 0; v < kLevels; v++) {
      TEST_ASSERT_EQUAL_UINT32(0, all & eq[v]);   // a column is in one level only
      all |= eq[v];
    }
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFu, all);
  }
}

static const uint16_t kDead[4] = {39, 25, 26, 13};

static void check_counted(bool gray2, const uint16_t table[4], bool per_bank, uint8_t range) {
  static uint32_t a[kSize][Scan::kPlanes][2];
  static uint32_t b[kSize][Scan::kPlanes][2];
  Scan::Units u = Scan::units_for(table, kDead, per_bank, range, 150);
  memset(a, 0xA5, sizeof a);
  memset(b, 0x5A, sizeof b);
  ref_counted(gray2, u, a);
  fast_counted(gray2, u, b);
  TEST_ASSERT_EQUAL_UINT32_ARRAY(&a[0][0][0], &b[0][0][0], kSize * Scan::kPlanes * 2);
}

static const Fill kFills[] = {kRandom, kAllOff, kAllFull, kLevelByColumn, kSparse, kHighBits};

void test_counted_scan_matches_the_reference_builder() {
  const uint16_t tables[][4] = {
    {7700, 9900, 16100, 11300}, {3200, 4500, 10200, 29900}, {2567, 3300, 5367, 3767},
    {7700, 9900, 0, 11300}, {0, 0, 0, 0}};
  panel_map();
  make_map(l2r, l2c, 1, kSize, map);
  for (const auto &t : tables) {
    for (Fill f : kFills) {
      for (int n = 0; n < 8; n++) {
        fill(f);
        uint8_t range = (uint8_t)(n % 7);            // 6 = a range that does not exist: dark
        check_counted(false, t, true, range);
        check_counted(true, t, true, range);
        check_counted(false, t, false, range);       // scan mode 0: all columns in every plane
        check_counted(true, t, false, range);
      }
    }
  }
}

void test_any_one_to_one_map() {
  const uint16_t t[4] = {7700, 9900, 16100, 11300};
  for (int m = 0; m < 50; m++) {
    random_map();
    make_map(l2r, l2c, 1, kSize, map);
    fill(kRandom);
    const uint8_t range = (uint8_t)(m % Scan::kNumRanges);
    check_counted(false, t, true, range);
    check_counted(true, t, true, range);
    check_counted(false, t, false, range);
  }
}

void test_row_major_pixel_buffer() {
  // The same builder reads a row-major buffer (the frame payload's order)
  // when the map is made with the other strides.
  panel_map();
  PixelMap rm;
  make_map(l2r, l2c, kSize, 1, rm);
  fill(kRandom);
  uint8_t row_major[kSize * kSize];
  for (int lr = 0; lr < kSize; lr++)
    for (int lc = 0; lc < kSize; lc++) row_major[lr * kSize + lc] = px(lr, lc);
  make_map(l2r, l2c, 1, kSize, map);
  for (int r = 0; r < kSize; r++) {
    uint32_t a[kLevels], b[kLevels];
    level_masks(pix, map.offs[r], false, a);
    level_masks(row_major, rm.offs[r], false, b);
    TEST_ASSERT_EQUAL_UINT32_ARRAY(a, b, kLevels);
  }
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_map_is_the_inverse_of_the_layout_tables);
  RUN_TEST(test_level_masks_partition_the_row);
  RUN_TEST(test_counted_scan_matches_the_reference_builder);
  RUN_TEST(test_any_one_to_one_map);
  RUN_TEST(test_row_major_pixel_buffer);
  return UNITY_END();
}
