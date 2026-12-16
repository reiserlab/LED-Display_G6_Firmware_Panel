// Host-side unit tests for the debug single-LED hold in src/single_led_logic.h.
// Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include "single_led_logic.h"

using namespace SingleLed;

void setUp() {}
void tearDown() {}

void test_position_limits() {
  TEST_ASSERT_TRUE(position_ok(0, 0));
  TEST_ASSERT_TRUE(position_ok(19, 19));
  TEST_ASSERT_FALSE(position_ok(20, 0));
  TEST_ASSERT_FALSE(position_ok(0, 20));
  TEST_ASSERT_FALSE(position_ok(255, 255));
}

void test_hold_default_and_limit() {
  TEST_ASSERT_EQUAL_UINT16(100, hold_ms(0));     // default
  TEST_ASSERT_EQUAL_UINT16(10, hold_ms(1));
  TEST_ASSERT_EQUAL_UINT16(100, hold_ms(10));
  TEST_ASSERT_EQUAL_UINT16(1000, hold_ms(100));
  TEST_ASSERT_EQUAL_UINT16(1000, hold_ms(101));  // limit
  TEST_ASSERT_EQUAL_UINT16(1000, hold_ms(255));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_position_limits);
  RUN_TEST(test_hold_default_and_limit);
  return UNITY_END();
}
