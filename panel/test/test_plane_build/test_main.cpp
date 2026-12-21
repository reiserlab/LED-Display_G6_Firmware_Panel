// Host-side unit tests for the fast plane builders in src/plane_build.h
// (prototype). They must give the same plane tables, bit for bit, as the
// per-pixel builders the firmware runs today (bcm.cpp, dim_logic.h).
// Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include <stdint.h>
#include <string.h>

#include "bank_logic.h"
#include "dim_logic.h"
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

// --- reference builders: the firmware's own per-pixel code --------------------

// Counted scan, as precompute_dim_data() in bcm.cpp.
static void ref_counted(bool gray2, const Dim::Units &u, uint32_t out[kSize][Dim::kPlanes][2]) {
  static uint32_t words[kSize][Dim::kRounds];
  memset(words, 0, sizeof words);
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      Dim::add_pixel(words[l2r[lr][lc]], l2c[lr][lc], Dim::pulses_for(px(lr, lc), gray2));
    }
  }
  for (int r = 0; r < kSize; r++) Dim::row_planes(words[r], u, out[r]);
}

// Normal bank-window scan: build_plane_words() and the fill loop of
// precompute_bank_data() in bcm.cpp. bits = 4 (Gray_16) or 1 (Gray_2).
static void ref_bank(bool gray2, const uint32_t mask[4], const uint32_t delay[4][4],
                     uint32_t out[kSize][16][2]) {
  int bits = gray2 ? 1 : 4;
  uint32_t words[kSize][4];
  memset(words, 0, sizeof words);
  for (int lr = 0; lr < kSize; lr++) {
    for (int lc = 0; lc < kSize; lc++) {
      uint8_t v = px(lr, lc) & (gray2 ? 0x01 : 0x0F);
      for (int b = 0; b < bits; b++) {
        bool set = gray2 ? (v != 0) : ((v >> b) & 1);
        if (set) words[l2r[lr][lc]][b] |= (1UL << l2c[lr][lc]);
      }
    }
  }
  for (int r = 0; r < kSize; r++) {
    for (int k = 0; k < 4; k++) {
      for (int b = 0; b < bits; b++) {
        int p = Bank::plane_index(k, b, bits);
        out[r][p][0] = words[r][b] & mask[k];
        out[r][p][1] = delay[k][b];
      }
    }
  }
}

// --- the fast builders, whole frame --------------------------------------------

static PixelMap map;

static void fast_counted(bool gray2, const Dim::Units &u, uint32_t out[kSize][Dim::kPlanes][2]) {
  for (int r = 0; r < kSize; r++)
    counted_row_planes(pix, map.offs[r], gray2, u.mask, u.delay, out[r]);
}

static void fast_bank(bool gray2, const uint32_t mask[4], const uint32_t delay[4][4],
                      uint32_t out[kSize][16][2]) {
  for (int r = 0; r < kSize; r++)
    bank_row_planes(pix, map.offs[r], gray2, mask, delay, out[r]);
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

static void check_counted(bool gray2, const uint16_t table[4]) {
  static uint32_t a[kSize][Dim::kPlanes][2];
  static uint32_t b[kSize][Dim::kPlanes][2];
  Dim::Units u = Dim::units_for(table, 150);
  memset(a, 0xA5, sizeof a);
  memset(b, 0x5A, sizeof b);
  ref_counted(gray2, u, a);
  fast_counted(gray2, u, b);
  TEST_ASSERT_EQUAL_UINT32_ARRAY(&a[0][0][0], &b[0][0][0], kSize * Dim::kPlanes * 2);
}

static void check_bank(bool gray2, const uint32_t mask[4]) {
  // Planes the builder does not write (Gray_2 writes 4 of 16) must be left
  // alone: both tables start from the same fill.
  static uint32_t a[kSize][16][2];
  static uint32_t b[kSize][16][2];
  const uint32_t delay[4][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}, {13, 14, 15, 16}};
  memset(a, 0x3C, sizeof a);
  memset(b, 0x3C, sizeof b);
  ref_bank(gray2, mask, delay, a);
  fast_bank(gray2, mask, delay, b);
  TEST_ASSERT_EQUAL_UINT32_ARRAY(&a[0][0][0], &b[0][0][0], kSize * 16 * 2);
}

static const Fill kFills[] = {kRandom, kAllOff, kAllFull, kLevelByColumn, kSparse, kHighBits};

void test_counted_scan_matches_the_firmware_builder() {
  const uint16_t tables[][4] = {
    {53, 40, 53, 33}, {73, 67, 93, 60}, {513, 660, 1073, 753}, {67, 80, 0, 33}, {0, 0, 0, 0}};
  panel_map();
  make_map(l2r, l2c, 1, kSize, map);
  for (const auto &t : tables) {
    for (Fill f : kFills) {
      for (int n = 0; n < 20; n++) {
        fill(f);
        check_counted(false, t);
        check_counted(true, t);
      }
    }
  }
}

void test_normal_scan_matches_the_firmware_builder() {
  const uint32_t dark_blue[4] = {Bank::kBankMask[0], 0, Bank::kBankMask[2], Bank::kBankMask[3]};
  panel_map();
  make_map(l2r, l2c, 1, kSize, map);
  for (Fill f : kFills) {
    for (int n = 0; n < 20; n++) {
      fill(f);
      check_bank(false, Bank::kBankMask);
      check_bank(false, dark_blue);
      check_bank(true, Bank::kBankMask);
      check_bank(true, dark_blue);
    }
  }
}

void test_any_one_to_one_map() {
  const uint16_t t[4] = {73, 67, 93, 60};
  for (int m = 0; m < 50; m++) {
    random_map();
    make_map(l2r, l2c, 1, kSize, map);
    fill(kRandom);
    check_counted(false, t);
    check_counted(true, t);
    check_bank(false, Bank::kBankMask);
    check_bank(true, Bank::kBankMask);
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
  RUN_TEST(test_counted_scan_matches_the_firmware_builder);
  RUN_TEST(test_normal_scan_matches_the_firmware_builder);
  RUN_TEST(test_any_one_to_one_map);
  RUN_TEST(test_row_major_pixel_buffer);
  return UNITY_END();
}
