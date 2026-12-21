// Host-side unit tests for the dim-scan math in src/dim_logic.h (bench test
// build). Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include "dim_logic.h"

using namespace Dim;

void setUp() {}
void tearDown() {}

void test_table_decode() {
  const uint16_t t[4] = {64, 83, 134, 94};
  TEST_ASSERT_EQUAL_UINT32(64, unit_ns(t[0]));
  TEST_ASSERT_EQUAL_UINT32(83, unit_ns(t[1]));
  const uint16_t plain[4] = {513, 660, 1073, 753};
  TEST_ASSERT_EQUAL_UINT32(513, unit_ns(plain[0]));
  TEST_ASSERT_EQUAL_UINT32(4095, unit_ns(4095));           // the widest value
  // A value above 4095 has a reserved bit set: the table is refused.
  const uint16_t big[4] = {4096, 0, 0, 0};
  TEST_ASSERT_FALSE(table_valid(big, 150));
}

void test_unit_cycles_at_150_mhz() {
  TEST_ASSERT_EQUAL_UINT32(0, unit_on_cycles(0, 150));     // bank dark
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles(1, 150));     // floor: 5 cycles = 33 ns
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles(33, 150));
  TEST_ASSERT_EQUAL_UINT32(10, unit_on_cycles(67, 150));
  TEST_ASSERT_EQUAL_UINT32(20, unit_on_cycles(133, 150));
  TEST_ASSERT_EQUAL_UINT32(77, unit_on_cycles(513, 150));
}

void test_plane_layout() {
  TEST_ASSERT_EQUAL(60, kPlanes);                          // 15 rounds x 4 banks, no gap plane
  TEST_ASSERT_EQUAL(4, kPlanesPerRound);
  TEST_ASSERT_EQUAL(0, plane_index(0, 0));
  TEST_ASSERT_EQUAL(3, plane_index(0, 3));
  TEST_ASSERT_EQUAL(4, plane_index(1, 0));
  TEST_ASSERT_EQUAL(59, plane_index(14, 3));
}

void test_pulse_count_is_the_gray_level() {
  for (int g = 0; g <= 15; g++) {
    TEST_ASSERT_EQUAL(g, pulses_for((uint8_t)g, false));
    int lit = 0;
    for (int j = 0; j < kRounds; j++) lit += lit_in_round(g, j) ? 1 : 0;
    TEST_ASSERT_EQUAL(g, lit);
    // The pulses are the first g rounds.
    for (int j = 0; j < kRounds; j++) TEST_ASSERT_EQUAL(j < g, lit_in_round(g, j));
  }
  TEST_ASSERT_EQUAL(15, pulses_for(1, true));
  TEST_ASSERT_EQUAL(0, pulses_for(0, true));
  TEST_ASSERT_EQUAL(7, pulses_for(0xF7, false));   // only the low nibble counts
}

void test_units() {
  const uint16_t t[4] = {67, 80, 0, 33};
  Units u = units_for(t, 150);
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[0], u.mask[0]);
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[1], u.mask[1]);
  TEST_ASSERT_EQUAL_UINT32(0, u.mask[2]);                  // width 0: bank dark
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[3], u.mask[3]);
  TEST_ASSERT_EQUAL_UINT32(5, u.delay[0]);                 // 10 cycles on
  TEST_ASSERT_EQUAL_UINT32(7, u.delay[1]);                 // 12 cycles on
  TEST_ASSERT_EQUAL_UINT32(0, u.delay[3]);                 // 5 cycles on, the floor
}

// A row with every gray level in it: column c is lit in exactly level(c)
// planes, all of them its own bank's, each with that bank's delay; no plane
// lights two banks.
void test_row_planes_count_the_gray_level() {
  const uint16_t t[4] = {67, 80, 133, 93};
  Units u = units_for(t, 150);
  uint32_t words[kRounds] = {};
  int level[20];
  for (int c = 0; c < 20; c++) {
    level[c] = (c * 7) % 16;                               // 0..15, mixed over the banks
    add_pixel(words, c, level[c]);
  }
  uint32_t planes[kPlanes][2];
  row_planes(words, u, planes);
  for (int c = 0; c < 20; c++) {
    int lit = 0;
    for (int p = 0; p < kPlanes; p++) {
      if (!((planes[p][0] >> c) & 1u)) continue;
      lit++;
      TEST_ASSERT_EQUAL(c % 4, p % kPlanesPerRound);       // its own bank's slot
      TEST_ASSERT_EQUAL_UINT32(u.delay[c % 4], planes[p][1]);
      TEST_ASSERT_TRUE(p / kPlanesPerRound < level[c]);    // the first level(c) rounds
    }
    TEST_ASSERT_EQUAL(level[c], lit);
  }
  for (int j = 0; j < kRounds; j++) {
    for (int k = 0; k < 4; k++) {                          // never two banks in one plane
      TEST_ASSERT_EQUAL_UINT32(0, planes[plane_index(j, k)][0] & ~Bank::kBankMask[k]);
      TEST_ASSERT_EQUAL_UINT32(u.delay[k], planes[plane_index(j, k)][1]);
    }
  }
}

void test_dark_bank_and_empty_row() {
  const uint16_t t[4] = {33, 0, 33, 33};
  Units u = units_for(t, 150);
  uint32_t words[kRounds] = {};
  for (int c = 0; c < 20; c++) add_pixel(words, c, 15);
  uint32_t planes[kPlanes][2];
  row_planes(words, u, planes);
  uint32_t any = 0;
  for (int p = 0; p < kPlanes; p++) any |= planes[p][0];
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFu & ~Bank::kBankMask[1], any);   // bank 1 never lit
  uint32_t none[kRounds] = {};
  row_planes(none, u, planes);
  for (int p = 0; p < kPlanes; p++) TEST_ASSERT_EQUAL_UINT32(0, planes[p][0]);
}

// Exactly `duty` lit periods in every 255, from any start phase.
void test_density_is_exact() {
  for (int row = 0; row < 20; row++) {
    for (int duty = 0; duty <= 255; duty++) {
      uint16_t acc = density_phase(row);
      int lit = 0;
      for (int i = 0; i < 255; i++) lit += density_step(acc, (uint8_t)duty) ? 1 : 0;
      TEST_ASSERT_EQUAL(duty, lit);
      TEST_ASSERT_EQUAL_UINT16(density_phase(row), acc);   // back where it started
    }
  }
}

// Lit periods are evenly spaced: the gap between two lit periods is
// floor(255/duty) or that plus one.
void test_density_is_evenly_spaced() {
  for (int duty = 1; duty <= 255; duty++) {
    uint16_t acc = 0;
    int last = -1, lo = 255 / duty, hi = (255 + duty - 1) / duty;
    for (int i = 0; i < 4 * 255; i++) {
      if (density_step(acc, (uint8_t)duty)) {
        if (last >= 0) {
          TEST_ASSERT_TRUE(i - last >= lo);
          TEST_ASSERT_TRUE(i - last <= hi);
        }
        last = i;
      }
    }
  }
}

// At any density the lit rows are spread over the periods: with duty d the
// number of rows lit in one period is 20*d/255 rounded down or up.
void test_rows_are_staggered() {
  uint16_t acc[20];
  for (int duty = 1; duty <= 255; duty++) {
    for (int r = 0; r < 20; r++) acc[r] = density_phase(r);
    for (int i = 0; i < 255; i++) {
      int lit = 0;
      for (int r = 0; r < 20; r++) lit += density_step(acc[r], (uint8_t)duty) ? 1 : 0;
      int ideal_lo = 20 * duty / 255, ideal_hi = (20 * duty + 254) / 255;
      TEST_ASSERT_TRUE(lit >= ideal_lo);
      TEST_ASSERT_TRUE(lit <= ideal_hi);
    }
  }
}

// The panel-wide step is the 20 single-row steps, taken together.
void test_step_rows_matches_single_rows() {
  uint16_t a[20], b[20];
  for (int r = 0; r < 20; r++) a[r] = b[r] = density_phase(r);
  for (int i = 0; i < 600; i++) {
    uint8_t duty = (uint8_t)((i * 37) % 256);
    uint32_t lit = density_step_rows(a, duty);
    for (int r = 0; r < 20; r++) {
      TEST_ASSERT_EQUAL(density_step(b[r], duty), (lit >> r) & 1u);
      TEST_ASSERT_EQUAL_UINT16(b[r], a[r]);
    }
    TEST_ASSERT_EQUAL_UINT32(0, lit >> 20);
  }
}

// Row length, as twopio_precompute() adds it up, and the 48 us budget.
void test_row_budget() {
  const uint16_t floor_t[4] = {33, 33, 33, 33};
  Units u = units_for(floor_t, 150);
  TEST_ASSERT_EQUAL_UINT32(15 * (4 * 7) + 10, row_cycles(u));            // 430 cycles = 2.87 us
  const uint16_t series_a[4] = {453, 580, 940, 660};
  u = units_for(series_a, 150);
  TEST_ASSERT_EQUAL_UINT32(15 * (68 + 87 + 141 + 99 - 20 + 28) + 10, row_cycles(u));
  TEST_ASSERT_TRUE(row_fits(u, 150));
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[2], u.mask[2]);

  // Every table of the bench requests fits, also the full-brightness one
  // (each v0.5 window / 15) and the range ladder.
  const uint16_t bench[][4] = {{127, 167, 267, 187}, {67, 80, 133, 93}, {73, 67, 93, 60},
                               {513, 660, 1073, 753}, {287, 347, 547, 380}, {160, 180, 280, 193},
                               {100, 107, 153, 100}, {33, 33, 33, 33}};
  for (const auto &t : bench) {
    u = units_for(t, 150);
    TEST_ASSERT_TRUE(row_fits(u, 150));
    TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[0], u.mask[0]);
  }

  // Over the budget: dark, and the dark row is short.
  const uint16_t wide[4] = {3000, 100, 100, 100};                              // 3300 ns
  const uint16_t just_over[4] = {800, 800, 800, 800};                          // 3200 ns
  const uint16_t *over[] = {wide, just_over};
  for (const uint16_t *t : over) {
    TEST_ASSERT_FALSE(table_fits(t, 150));
    TEST_ASSERT_FALSE(table_valid(t, 150));
    u = units_for(t, 150);                                 // the scan would be dark
    for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(0, u.mask[k]);
    TEST_ASSERT_TRUE(row_fits(u, 150));
  }
  // The normal window table sent by mistake: reserved bits set, refused, dark.
  const uint16_t std_table[4] = {7700, 9900, 16100, 11300};
  TEST_ASSERT_FALSE(table_valid(std_table, 150));
  u = units_for(std_table, 150);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(0, u.mask[k]);
  const uint16_t just_under[4] = {780, 780, 780, 780};                         // 3120 ns
  TEST_ASSERT_TRUE(table_fits(just_under, 150));
  u = units_for(just_under, 150);
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[3], u.mask[3]);
  for (const auto &t : bench) TEST_ASSERT_TRUE(table_fits(t, 150));
  const uint16_t one_bank[4] = {0, 0, 133, 0};
  TEST_ASSERT_TRUE(table_valid(one_bank, 150));
  for (const auto &t : bench) TEST_ASSERT_TRUE(table_valid(t, 150));
}

// The build default is a table the handler would accept, with every bank
// lit. Its widths come from the bench (dim_logic.h): the pulse of
// each LED type is its dead time plus a share of its window, so the order of
// the widths is not the order of the windows.
void test_default_table() {
  TEST_ASSERT_TRUE(table_valid(kDefaultUnitNs, 150));
  Units u = units_for(kDefaultUnitNs, 150);
  const uint32_t on_cycles[4] = {8, 6, 8, 5};              // 53, 40, 53, 33 ns at 150 MHz
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[k], u.mask[k]);
    TEST_ASSERT_EQUAL_UINT32(on_cycles[k], u.delay[k] + Bank::kOnOverheadCycles);
  }
}

// Bits 12 to 15 are reserved in every value (the first builds read a gap from
// the first value's): set anywhere, the table is invalid and the scan dark.
void test_reserved_bits() {
  const uint16_t ok[4]  = {33, 33, 33, 33};
  const uint16_t old_gap[4] = {(uint16_t)(5u << 12 | 33u), 33, 33, 33};   // a gap table of the first builds
  const uint16_t bad[4] = {33, (uint16_t)(1u << 12 | 33u), 33, 33};
  const uint16_t bad3[4] = {33, 33, 33, (uint16_t)(8u << 12 | 33u)};
  TEST_ASSERT_TRUE(table_valid(ok, 150));
  TEST_ASSERT_FALSE(table_valid(old_gap, 150));
  TEST_ASSERT_FALSE(table_valid(bad, 150));
  TEST_ASSERT_FALSE(table_valid(bad3, 150));
  Units u = units_for(bad, 150);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(0, u.mask[k]);
  u = units_for(ok, 150);
  TEST_ASSERT_EQUAL_UINT32(Bank::kBankMask[1], u.mask[1]);
}

// Row lengths of the tables the bench requests use:
// row = 15 x (the four unit ON times + 4 x 2 cycles) + 10 cycles.
void test_bench_row_lengths() {
  struct { uint16_t t[4]; uint32_t cycles; } rows[] = {
      {{513, 660, 1073, 753}, 6880},   // 45.87 us: the full-brightness table
      {{173, 207, 327, 227}, 2230},    // 14.87 us
      {{133, 153, 233, 160}, 1660},    // 11.07 us
      {{73, 67, 93, 60}, 790},         //  5.27 us
      {{33, 33, 33, 33}, 430},         //  2.87 us: the floor
      {{53, 47, 73, 153}, 865},        //  5.77 us: the v0.4 build's default (platformio.ini)
      {{0, 0, 0, 60}, 15 * (3 * 7 + 9 + 2) + 10},   // a dark bank still takes 7 cycles a round
  };
  for (const auto &r : rows) {
    TEST_ASSERT_TRUE(table_valid(r.t, 150));
    TEST_ASSERT_EQUAL_UINT32(r.cycles, row_cycles(units_for(r.t, 150)));
  }
}

// Triggered dim frames take their unit pulses from the Triggered window
// table: a 15th of each window. The row a trigger edge lights is then
// 15 x 4 x 2 cycles + 10 = 130 cycles (0.87 us) longer than the windows
// themselves; the normal scan's row is 16 x 2 + 10 = 42 cycles longer.
void test_triggered_units_from_windows() {
  TEST_ASSERT_EQUAL_UINT32(0, unit_on_cycles_of_window(0, 150));      // bank dark
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles_of_window(1, 150));      // floor: 5 cycles
  TEST_ASSERT_EQUAL_UINT32(5, unit_on_cycles_of_window(500, 150));    // 33.3 ns unit
  TEST_ASSERT_EQUAL_UINT32(26, unit_on_cycles_of_window(2600, 150));  // 173.3 ns unit
  TEST_ASSERT_EQUAL_UINT32(77, unit_on_cycles_of_window(7700, 150));
  TEST_ASSERT_EQUAL_UINT32(450, unit_on_cycles_of_window(45000, 150));

  struct { uint16_t w[4]; uint32_t cycles; } rows[] = {
      {{2600, 3100, 4900, 3400}, 2230},     // the units 173 207 327 227: 14.87 us
      {{2000, 2300, 3500, 2400}, 1660},     // 133 153 233 160: 11.07 us
      {{1100, 1000, 1400, 900}, 790},       // 73 67 93 60
      {{500, 500, 500, 500}, 430},          // the floor
      {{7700, 9900, 16100, 11300}, 6880},   // the v0.5 standard table: 45.87 us
      {{2567, 3300, 5367, 3767}, 15 * (26 + 33 + 54 + 38 + 8) + 10},   // v0.5 standard / 3: 15.97 us
      {{0, 0, 0, 900}, 15 * (3 * 7 + 9 + 2) + 10},
      // One lit bank of 16 us: 18.37 us, where the normal scan's row is
      // 2400 + 8 + 3 x 28 + 10 = 2502 cycles = 16.68 us. Every dark bank
      // costs the counted row 15 x 7 cycles against 4 x 7.
      {{0, 0, 0, 16000}, 2755},
  };
  for (const auto &r : rows) {
    Units u = units_for_windows(r.w, 150);
    TEST_ASSERT_EQUAL_UINT32(r.cycles, row_cycles(u));
    for (int k = 0; k < 4; k++) {
      TEST_ASSERT_EQUAL_HEX32(r.w[k] ? Bank::kBankMask[k] : 0u, u.mask[k]);
    }
  }
  // The same units as the dim unit table with a 15th of each window.
  const uint16_t w[4] = {2600, 3100, 4900, 3400}, t[4] = {173, 207, 327, 227};
  Units a = units_for_windows(w, 150), b = units_for(t, 150);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_UINT32(b.delay[k], a.delay[k]);

  // A Triggered table the limits allow (each window up to 45 us, 48 us in
  // all) can make a counted row over the 48 us budget: dark, shortest row.
  const uint16_t over[4] = {12000, 12000, 12000, 11800};
  Units d = units_for_windows(over, 150);
  for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_HEX32(0u, d.mask[k]);
  TEST_ASSERT_EQUAL_UINT32(430, row_cycles(d));
  const uint16_t under[4] = {12000, 12000, 12000, 11000};   // 47.0 us of windows: 47.87 us row
  TEST_ASSERT_EQUAL_HEX32(Bank::kBankMask[0], units_for_windows(under, 150).mask[0]);
}

void test_phases_are_distinct_and_in_range() {
  bool seen[256] = {};
  for (int r = 0; r < 20; r++) {
    uint16_t p = density_phase(r);
    TEST_ASSERT_TRUE(p < kDensityFull);
    TEST_ASSERT_FALSE(seen[p]);
    seen[p] = true;
  }
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_table_decode);
  RUN_TEST(test_unit_cycles_at_150_mhz);
  RUN_TEST(test_plane_layout);
  RUN_TEST(test_pulse_count_is_the_gray_level);
  RUN_TEST(test_units);
  RUN_TEST(test_row_planes_count_the_gray_level);
  RUN_TEST(test_dark_bank_and_empty_row);
  RUN_TEST(test_density_is_exact);
  RUN_TEST(test_density_is_evenly_spaced);
  RUN_TEST(test_rows_are_staggered);
  RUN_TEST(test_step_rows_matches_single_rows);
  RUN_TEST(test_row_budget);
  RUN_TEST(test_reserved_bits);
  RUN_TEST(test_default_table);
  RUN_TEST(test_bench_row_lengths);
  RUN_TEST(test_triggered_units_from_windows);
  RUN_TEST(test_phases_are_distinct_and_in_range);
  return UNITY_END();
}
