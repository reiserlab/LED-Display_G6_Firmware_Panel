// Host-side unit tests for the counted scan math in src/scan_logic.h.
// Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "bank_logic.h"
#include "scan_logic.h"

using namespace Scan;

void setUp() {}
void tearDown() {}

static const uint16_t kV05[4]  = {7700, 9900, 16100, 11300};
static const uint16_t kV04[4]  = {3200, 4500, 10200, 29900};
static const uint16_t kDead[4] = {39, 25, 26, 13};

// --- layout ------------------------------------------------------------------

void test_plane_layout() {
  TEST_ASSERT_EQUAL(60, kPlanes);
  TEST_ASSERT_EQUAL(0, plane_index(0, 0));
  TEST_ASSERT_EQUAL(3, plane_index(0, 3));
  TEST_ASSERT_EQUAL(4, plane_index(1, 0));
  TEST_ASSERT_EQUAL(59, plane_index(14, 3));
}

void test_pulse_count_is_the_gray_level() {
  for (int v = 0; v < 16; v++) TEST_ASSERT_EQUAL(v, pulses_for((uint8_t)v, false));
  TEST_ASSERT_EQUAL(5, pulses_for(0xF5, false));        // low nibble only
  TEST_ASSERT_EQUAL(0, pulses_for(0, true));
  TEST_ASSERT_EQUAL(15, pulses_for(1, true));
  TEST_ASSERT_EQUAL(0, pulses_for(2, true));            // Gray_2: bit 0 only
  for (int g = 0; g <= 15; g++) {
    int lit = 0;
    for (int j = 0; j < kRounds; j++) lit += lit_in_round(g, j) ? 1 : 0;
    TEST_ASSERT_EQUAL(g, lit);
  }
}

// --- range -------------------------------------------------------------------

void test_ranges_0_to_5_exist() {
  for (int r = 0; r < 256; r++) TEST_ASSERT_EQUAL(r <= 5, range_valid((uint8_t)r));
}

void test_range_0_is_a_15th_of_the_window() {
  // 150 cycles per us: window / 15 ns = window / 100 cycles.
  TEST_ASSERT_EQUAL_UINT32(77, unit_on_cycles(7700, 39, 0, 150));
  TEST_ASSERT_EQUAL_UINT32(99, unit_on_cycles(9900, 25, 0, 150));
  TEST_ASSERT_EQUAL_UINT32(161, unit_on_cycles(16100, 26, 0, 150));
  TEST_ASSERT_EQUAL_UINT32(113, unit_on_cycles(11300, 13, 0, 150));
  TEST_ASSERT_EQUAL_UINT32(299, unit_on_cycles(29900, 20, 0, 150));
  // The dead time plays no part in range 0.
  for (uint32_t w = 600; w <= 45000; w += 37) {
    uint32_t want = (uint32_t)floor(w * 150.0 / 15000.0 + 0.5);
    if (want < 5) want = 5;
    TEST_ASSERT_EQUAL_UINT32(want, unit_on_cycles(w, 0, 0, 150));
    TEST_ASSERT_EQUAL_UINT32(want, unit_on_cycles(w, 39, 0, 150));
    TEST_ASSERT_EQUAL_UINT32(want, unit_on_cycles(w, 500, 0, 150));
  }
}

void test_range_halves_the_time_past_the_dead_time() {
  // on = dead + (window / 15 - dead) / 2^r, to the nearest cycle.
  TEST_ASSERT_EQUAL_UINT32(41, unit_on_cycles(7700, 39, 1, 150));   // 276.2 ns
  TEST_ASSERT_EQUAL_UINT32(24, unit_on_cycles(7700, 39, 2, 150));   // 157.6 ns
  TEST_ASSERT_EQUAL_UINT32(15, unit_on_cycles(7700, 39, 3, 150));   //  98.3 ns
  TEST_ASSERT_EQUAL_UINT32(10, unit_on_cycles(7700, 39, 4, 150));   //  68.6 ns
  TEST_ASSERT_EQUAL_UINT32(8,  unit_on_cycles(7700, 39, 5, 150));   //  53.8 ns
  const uint16_t *tables[] = {kV05, kV04};
  for (const uint16_t *t : tables) {
    for (int k = 0; k < 4; k++) {
      for (uint8_t r = 0; r < kNumRanges; r++) {
        double unit = t[k] / 15.0;
        double ns   = kDead[k] + (unit - kDead[k]) / (double)(1u << r);
        double cyc  = ns * 150.0 / 1000.0;
        uint32_t c  = unit_on_cycles(t[k], kDead[k], r, 150);
        TEST_ASSERT_TRUE(fabs((double)c - cyc) <= 0.5 + 1e-9);
      }
    }
  }
}

void test_a_higher_range_is_never_longer() {
  for (uint32_t w = 0; w <= 45000; w += 113) {
    for (uint32_t d = 0; d <= 60; d += 20) {
      uint32_t last = unit_on_cycles(w, d, 0, 150);
      for (uint8_t r = 1; r < kNumRanges; r++) {
        uint32_t c = unit_on_cycles(w, d, r, 150);
        TEST_ASSERT_TRUE(c <= last);
        last = c;
      }
    }
  }
}

void test_floor_and_dark_window() {
  // Window 0: the bank is dark in every range.
  for (uint8_t r = 0; r < kNumRanges; r++) TEST_ASSERT_EQUAL_UINT32(0, unit_on_cycles(0, 39, r, 150));
  // A unit below the 5 cycles of the column program is 5 cycles.
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles(15, 0, 0, 150));
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles(600, 0, 4, 150));     // 2.5 ns asked
  // A unit inside the dead time is not scaled: 900 / 15 = 60 ns < 100 ns.
  for (uint8_t r = 0; r < kNumRanges; r++) TEST_ASSERT_EQUAL_UINT32(9, unit_on_cycles(900, 100, r, 150));
}

// --- units -------------------------------------------------------------------

void test_units_one_type_per_column() {
  Units u = units_for(kV05, kDead, true, 0, 150);
  const uint32_t on[4] = {77, 99, 161, 113};
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[k], u.mask[k]);
    TEST_ASSERT_EQUAL_UINT32(on[k] - 5, u.delay[k]);
  }
  // 15 x (77 + 99 + 161 + 113 + 4 x 2) + 10 cycles = 45.87 us.
  TEST_ASSERT_EQUAL_UINT32(6880, row_cycles(u));
}

void test_units_one_type_on_the_panel() {
  // Scan mode 0: every bank plane lights all 20 columns; same pulse widths.
  Units a = units_for(kV05, kDead, true, 2, 150);
  Units b = units_for(kV05, kDead, false, 2, 150);
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT32(kAllColumns, b.mask[k]);
    TEST_ASSERT_EQUAL_UINT32(a.delay[k], b.delay[k]);
  }
  TEST_ASSERT_EQUAL_UINT32(row_cycles(a), row_cycles(b));
}

void test_dark_bank() {
  const uint16_t t[4] = {7700, 0, 16100, 0};
  for (int per_bank = 0; per_bank < 2; per_bank++) {
    Units u = units_for(t, kDead, per_bank != 0, 1, 150);
    TEST_ASSERT_TRUE(u.mask[0] != 0);
    TEST_ASSERT_EQUAL_UINT32(0, u.mask[1]);
    TEST_ASSERT_EQUAL_UINT32(0, u.delay[1]);
    TEST_ASSERT_TRUE(u.mask[2] != 0);
    TEST_ASSERT_EQUAL_UINT32(0, u.mask[3]);
    TEST_ASSERT_EQUAL_UINT32(0, u.delay[3]);
  }
}

void test_a_range_that_does_not_exist_is_dark() {
  const uint8_t bad[] = {6, 7, 15, 16, 64, 128, 192, 254, 255};
  for (uint8_t r : bad) {
    for (int per_bank = 0; per_bank < 2; per_bank++) {
      Units u = units_for(kV05, kDead, per_bank != 0, r, 150);
      for (int k = 0; k < 4; k++) {
        TEST_ASSERT_EQUAL_UINT32(0, u.mask[k]);
        TEST_ASSERT_EQUAL_UINT32(0, u.delay[k]);
      }
      // Shortest row: 60 planes x 7 cycles + 10.
      TEST_ASSERT_EQUAL_UINT32(430, row_cycles(u));
    }
  }
}

// --- row planes --------------------------------------------------------------

void test_row_planes_count_the_gray_level() {
  Units u = units_for(kV05, kDead, true, 0, 150);
  uint32_t words[kRounds];
  memset(words, 0, sizeof words);
  // Column c at gray level c % 16.
  for (int c = 0; c < kSize; c++) add_pixel(words, c, pulses_for((uint8_t)(c % 16), false));
  uint32_t out[kPlanes][2];
  row_planes(words, u, out);
  for (int c = 0; c < kSize; c++) {
    int lit = 0;
    for (int p = 0; p < kPlanes; p++) {
      if ((out[p][0] >> c) & 1u) {
        lit++;
        TEST_ASSERT_EQUAL(c % 4, p % 4);                 // only in its bank's planes
        TEST_ASSERT_EQUAL_UINT32(u.delay[c % 4], out[p][1]);
      }
    }
    TEST_ASSERT_EQUAL(c % 16, lit);
  }
}

void test_row_planes_one_type_lights_every_plane() {
  // Scan mode 0: a pixel at level g is lit in 4 x g planes (g rounds x four
  // windows), so its time is g / 15 of the sum of the windows.
  Units u = units_for(kV05, kDead, false, 0, 150);
  uint32_t words[kRounds];
  memset(words, 0, sizeof words);
  for (int c = 0; c < kSize; c++) add_pixel(words, c, pulses_for((uint8_t)(c % 16), false));
  uint32_t out[kPlanes][2];
  row_planes(words, u, out);
  for (int c = 0; c < kSize; c++) {
    int lit = 0;
    for (int p = 0; p < kPlanes; p++) lit += (out[p][0] >> c) & 1u;
    TEST_ASSERT_EQUAL(4 * (c % 16), lit);
  }
}

void test_empty_row_and_dark_units() {
  uint32_t words[kRounds];
  memset(words, 0, sizeof words);
  uint32_t out[kPlanes][2];
  Units u = units_for(kV05, kDead, true, 0, 150);
  row_planes(words, u, out);
  for (int p = 0; p < kPlanes; p++) TEST_ASSERT_EQUAL_UINT32(0, out[p][0]);
  // Dark units: a full row still lights nothing.
  for (int c = 0; c < kSize; c++) add_pixel(words, c, 15);
  row_planes(words, Units{}, out);
  for (int p = 0; p < kPlanes; p++) {
    TEST_ASSERT_EQUAL_UINT32(0, out[p][0]);
    TEST_ASSERT_EQUAL_UINT32(0, out[p][1]);
  }
}

// --- row budget --------------------------------------------------------------

static uint32_t rng_state = 0x2468ACE1u;
static uint32_t rng() {
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 17;
  rng_state ^= rng_state << 5;
  return rng_state;
}

static bool lit(const Units &u) {
  return (u.mask[0] | u.mask[1] | u.mask[2] | u.mask[3]) != 0;
}

void test_panel_tables_fit() {
  const uint16_t option_b[4] = {4200, 5500, 12700, 22500};
  const uint16_t *tables[] = {kV05, kV04, option_b};
  for (const uint16_t *t : tables) {
    for (uint8_t r = 0; r < kNumRanges; r++) {
      TEST_ASSERT_TRUE(lit(units_for(t, kDead, true, r, 150)));
      TEST_ASSERT_TRUE(lit(units_for(t, kDead, false, r, 150)));
    }
  }
  // v0.4: 15 x (32 + 45 + 102 + 299 + 8) + 10 cycles = 48.67 us.
  TEST_ASSERT_EQUAL_UINT32(7300, row_cycles(units_for(kV04, kDead, true, 0, 150)));
}

void test_every_accepted_table_fits_the_row_slot() {
  // The worst rows a table inside Bank::check_windows() can make.
  const uint16_t worst[][4] = {
    {12000, 12000, 12000, 12000}, {45000, 3000, 0, 0}, {45000, 0, 0, 3000},
    {45000, 1500, 1500, 0},       {45000, 0, 0, 0},    {45000, 1000, 1000, 1000},
    {11975, 11975, 11975, 12075}, {44975, 1475, 1475, 75}, {44950, 3050, 0, 0}};
  for (const auto &t : worst) {
    TEST_ASSERT_TRUE(Bank::check_windows(t) == Bank::WindowCheck::Ok);
    for (uint8_t r = 0; r < kNumRanges; r++) {
      Units u = units_for(t, kDead, true, r, 150);
      TEST_ASSERT_TRUE(lit(u));
      TEST_ASSERT_TRUE(row_fits(u, 150));
    }
  }
  // Random tables at or just under the limits.
  for (int n = 0; n < 20000; n++) {
    uint16_t t[4];
    uint32_t left = 48000;
    for (int k = 0; k < 4; k++) {
      uint32_t w = (rng() % 3 == 0) ? 0 : rng() % 45001u;
      if (w > left) w = left;
      t[k] = (uint16_t)w;
      left -= w;
    }
    if (rng() & 1u) {                          // push the last lit bank to the total limit
      for (int k = 3; k >= 0; k--) {
        if (t[k] != 0) {
          uint32_t w = t[k] + left;
          t[k] = (uint16_t)(w > 45000 ? 45000 : w);
          break;
        }
      }
    }
    TEST_ASSERT_TRUE(Bank::check_windows(t) == Bank::WindowCheck::Ok);
    uint32_t sum = Bank::window_total_ns(t);
    for (uint8_t r = 0; r < kNumRanges; r++) {
      Units u = units_for(t, kDead, (n & 1) != 0, r, 150);
      TEST_ASSERT_TRUE(row_fits(u, 150));
      TEST_ASSERT_EQUAL(sum != 0, lit(u));
    }
  }
}

void test_a_row_over_the_slot_is_dark() {
  // Not a table the panel accepts (check_windows refuses it); the scan's own
  // check still keeps it dark.
  const uint16_t t[4] = {13000, 13000, 13000, 13000};
  TEST_ASSERT_FALSE(Bank::check_windows(t) == Bank::WindowCheck::Ok);
  Units u = units_for(t, kDead, true, 0, 150);
  TEST_ASSERT_FALSE(lit(u));
  TEST_ASSERT_EQUAL_UINT32(430, row_cycles(u));
  // The same table two ranges down fits.
  TEST_ASSERT_TRUE(lit(units_for(t, kDead, true, 2, 150)));
}

void test_row_length_formula() {
  // Windows + 15 x 2 cycles per lit bank + 15 x 7 per dark bank + 10.
  Units u = units_for(kV05, kDead, true, 0, 150);
  TEST_ASSERT_EQUAL_UINT32(15u * (77 + 99 + 161 + 113) + 15u * 8 + 10, row_cycles(u));
  const uint16_t t[4] = {7700, 0, 0, 0};
  Units v = units_for(t, kDead, true, 0, 150);
  TEST_ASSERT_EQUAL_UINT32(15u * 77 + 15u * 2 + 3u * 15 * 7 + 10, row_cycles(v));
  // Range 4 of the v0.5 table: 10, 10, 14, 9 cycles (69, 65, 91, 59 ns asked).
  Units w = units_for(kV05, kDead, true, 4, 150);
  TEST_ASSERT_EQUAL_UINT32(10 - 5, w.delay[0]);
  TEST_ASSERT_EQUAL_UINT32(10 - 5, w.delay[1]);
  TEST_ASSERT_EQUAL_UINT32(14 - 5, w.delay[2]);
  TEST_ASSERT_EQUAL_UINT32(9 - 5, w.delay[3]);
}

void test_triggered_row_is_longer_than_the_table_sum() {
  // One lit bank, three dark: 16.00 us of light, 18.37 us of row. A host that
  // checks the bare sum plus 1 us latency against an 18.4 us gap would pass a
  // row that does not fit.
  const uint16_t t[4] = {0, 0, 0, 16000};
  Units u = units_for(t, kDead, true, 0, 150);
  TEST_ASSERT_EQUAL_UINT32(2755, row_cycles(u));
  // Four lit banks: the sum + 15 x 8 + 10 cycles (0.87 us).
  const uint16_t d[4] = {2600, 3300, 5400, 3700};        // 15.0 us
  TEST_ASSERT_EQUAL_UINT32(2250 + 130, row_cycles(units_for(d, kDead, true, 0, 150)));
}

void test_short_windows_make_the_high_ranges_coarse() {
  // v0.4 standard table / 3 (the derived Triggered table), v0.4 dead times:
  // violet and blue get the same pulse at ranges 3 and 4.
  const uint16_t t[4] = {1067, 1500, 3400, 9967};
  const uint16_t dead04[4] = {37, 23, 26, 20};
  Units r3 = units_for(t, dead04, true, 3, 150);
  Units r4 = units_for(t, dead04, true, 4, 150);
  TEST_ASSERT_EQUAL_UINT32(r3.delay[0], r4.delay[0]);
  TEST_ASSERT_EQUAL_UINT32(r3.delay[1], r4.delay[1]);
  TEST_ASSERT_TRUE(r4.delay[2] < r3.delay[2]);
  TEST_ASSERT_TRUE(r4.delay[3] < r3.delay[3]);
}

void test_range_5_is_the_last_step() {
  // v0.5 table: 8, 7, 9, 5 cycles (53.8, 44.8, 58.7, 36.1 ns asked); the
  // orange-red unit is on the 5-cycle floor.
  Units a = units_for(kV05, kDead, true, 5, 150);
  TEST_ASSERT_EQUAL_UINT32(8 - 5, a.delay[0]);
  TEST_ASSERT_EQUAL_UINT32(7 - 5, a.delay[1]);
  TEST_ASSERT_EQUAL_UINT32(9 - 5, a.delay[2]);
  TEST_ASSERT_EQUAL_UINT32(0, a.delay[3]);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[k], a.mask[k]);
  // v0.4 table with its dead times: 6, 5, 7, 12 cycles.
  const uint16_t dead04[4] = {37, 23, 26, 20};
  Units b = units_for(kV04, dead04, true, 5, 150);
  TEST_ASSERT_EQUAL_UINT32(6 - 5, b.delay[0]);
  TEST_ASSERT_EQUAL_UINT32(0, b.delay[1]);
  TEST_ASSERT_EQUAL_UINT32(7 - 5, b.delay[2]);
  TEST_ASSERT_EQUAL_UINT32(12 - 5, b.delay[3]);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[k], b.mask[k]);
  // The derived Triggered table of v0.5 (standard / 3): 6, 5, 5, 5 cycles,
  // three types on the floor. Range 5 is hardly below range 4 (7, 6, 7, 5).
  const uint16_t trig[4] = {2567, 3300, 5367, 3767};
  Units c = units_for(trig, kDead, true, 5, 150);
  TEST_ASSERT_EQUAL_UINT32(6 - 5, c.delay[0]);
  TEST_ASSERT_EQUAL_UINT32(0, c.delay[1]);
  TEST_ASSERT_EQUAL_UINT32(0, c.delay[2]);
  TEST_ASSERT_EQUAL_UINT32(0, c.delay[3]);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[k], c.mask[k]);
  // Range 6 does not exist: dark, not a guessed pulse.
  Units d = units_for(kV05, kDead, true, 6, 150);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(0, d.mask[k]);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_plane_layout);
  RUN_TEST(test_pulse_count_is_the_gray_level);
  RUN_TEST(test_ranges_0_to_5_exist);
  RUN_TEST(test_range_5_is_the_last_step);
  RUN_TEST(test_range_0_is_a_15th_of_the_window);
  RUN_TEST(test_range_halves_the_time_past_the_dead_time);
  RUN_TEST(test_a_higher_range_is_never_longer);
  RUN_TEST(test_floor_and_dark_window);
  RUN_TEST(test_units_one_type_per_column);
  RUN_TEST(test_units_one_type_on_the_panel);
  RUN_TEST(test_dark_bank);
  RUN_TEST(test_a_range_that_does_not_exist_is_dark);
  RUN_TEST(test_row_planes_count_the_gray_level);
  RUN_TEST(test_row_planes_one_type_lights_every_plane);
  RUN_TEST(test_empty_row_and_dark_units);
  RUN_TEST(test_panel_tables_fit);
  RUN_TEST(test_every_accepted_table_fits_the_row_slot);
  RUN_TEST(test_a_row_over_the_slot_is_dark);
  RUN_TEST(test_row_length_formula);
  RUN_TEST(test_triggered_row_is_longer_than_the_table_sum);
  RUN_TEST(test_short_windows_make_the_high_ranges_coarse);
  return UNITY_END();
}
