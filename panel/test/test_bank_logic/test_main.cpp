// Host-side unit tests for the LED banks and the window-table limits in
// src/bank_logic.h (LAB-286). Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include "bank_logic.h"

using namespace Bank;

void setUp() {}
void tearDown() {}

// --- bank masks --------------------------------------------------------------

void test_masks_partition_the_20_columns() {
  uint32_t all = 0;
  for (int k = 0; k < kNumBanks; k++) {
    TEST_ASSERT_EQUAL_UINT32(0, all & kBankMask[k]);  // disjoint
    all |= kBankMask[k];
  }
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFu, all);
}

void test_mask_bank_is_column_mod_4() {
  for (int c = 0; c < 20; c++) {
    for (int k = 0; k < kNumBanks; k++) {
      bool in = (kBankMask[k] >> c) & 1u;
      TEST_ASSERT_EQUAL(c % 4 == k, in);
    }
  }
}

// --- window table limits -----------------------------------------------------

void test_option_b_defaults_are_valid() {
  TEST_ASSERT_EQUAL_UINT32(44900, window_total_ns(kDefaultWindowNs));
  TEST_ASSERT_TRUE(check_windows(kDefaultWindowNs) == WindowCheck::Ok);
}

void test_window_limits() {
  const uint16_t zeros[4] = {0, 0, 0, 0};
  TEST_ASSERT_TRUE(check_windows(zeros) == WindowCheck::Ok);
  const uint16_t one_full_row[4] = {45000, 0, 0, 0};
  TEST_ASSERT_TRUE(check_windows(one_full_row) == WindowCheck::Ok);
  const uint16_t too_long[4] = {45001, 0, 0, 0};
  TEST_ASSERT_TRUE(check_windows(too_long) == WindowCheck::WindowTooLong);
  const uint16_t at_total[4] = {12000, 12000, 12000, 12000};
  TEST_ASSERT_TRUE(check_windows(at_total) == WindowCheck::Ok);
  const uint16_t over_total[4] = {12000, 12000, 12000, 12001};
  TEST_ASSERT_TRUE(check_windows(over_total) == WindowCheck::TotalTooLong);
}

// --- PIO delay word ----------------------------------------------------------

void test_pio_delay_floor() {
  TEST_ASSERT_EQUAL_UINT32(40, pio_delay(42));
  TEST_ASSERT_EQUAL_UINT32(1, pio_delay(3));
  TEST_ASSERT_EQUAL_UINT32(0, pio_delay(2));
  TEST_ASSERT_EQUAL_UINT32(0, pio_delay(1));   // floor: the plane still lights 2 cycles
  TEST_ASSERT_EQUAL_UINT32(2, kOnOverheadCycles);
  TEST_ASSERT_EQUAL_UINT32(0, pio_delay(0));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_masks_partition_the_20_columns);
  RUN_TEST(test_mask_bank_is_column_mod_4);
  RUN_TEST(test_option_b_defaults_are_valid);
  RUN_TEST(test_window_limits);
  RUN_TEST(test_pio_delay_floor);
  return UNITY_END();
}
