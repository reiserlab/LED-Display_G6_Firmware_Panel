// Host tests for the Triggered trigger edge: the wait loop the scan core runs
// (eint_edge_logic.h) against synthetic trigger lines, and the rule that an
// edge-only change costs no scan-data rebuild (scan_config.h).
//
// Run:  pixi run test   (= platformio test -d panel -e native)

#include <unity.h>

#include <functional>

#include "eint_edge_logic.h"
#include "scan_config.h"

void setUp() {}
void tearDown() {}

namespace {

// A trigger line as a function of time, read by a poll loop on a clock that
// moves `step_us` per clock read (the loop reads the clock once per poll).
struct Line {
  std::function<bool(uint64_t)> level;   // level at time t (µs)
  uint64_t t = 0;
  uint64_t step_us = 1;
  bool pin() const { return level(t); }
  uint64_t now() { uint64_t v = t; t += step_us; return v; }
  bool wait(uint32_t timeout_us, bool rising) {
    return EintEdge::wait([this] { return pin(); }, [this] { return now(); }, timeout_us, rising);
  }
};

// Square wave: period `period`, HIGH for the first `high` µs of each period.
std::function<bool(uint64_t)> square(uint64_t period, uint64_t high) {
  return [=](uint64_t t) { return (t % period) < high; };
}

}  // namespace

void test_falling_edge_from_high() {
  Line l{[](uint64_t t) { return t < 50; }};          // HIGH, falls at 50
  TEST_ASSERT_TRUE(l.wait(1000, false));
  TEST_ASSERT_UINT64_WITHIN(2, 50, l.t);
}

void test_falling_edge_needs_the_line_high_first() {
  // LOW at the start: that is the level after a falling edge, not an edge.
  Line l{[](uint64_t t) { return t >= 30 && t < 60; }};   // LOW, HIGH 30..60, LOW
  TEST_ASSERT_TRUE(l.wait(1000, false));
  TEST_ASSERT_UINT64_WITHIN(2, 60, l.t);
}

void test_rising_edge_from_low() {
  Line l{[](uint64_t t) { return t >= 50; }};         // LOW, rises at 50
  TEST_ASSERT_TRUE(l.wait(1000, true));
  TEST_ASSERT_UINT64_WITHIN(2, 50, l.t);
}

void test_rising_edge_needs_the_line_low_first() {
  Line l{[](uint64_t t) { return t < 30 || t >= 60; }};   // HIGH, LOW 30..60, HIGH
  TEST_ASSERT_TRUE(l.wait(1000, true));
  TEST_ASSERT_UINT64_WITHIN(2, 60, l.t);
}

void test_a_held_line_gives_no_edge() {
  for (bool level : {false, true}) {
    for (bool rising : {false, true}) {
      Line l{[level](uint64_t) { return level; }};
      TEST_ASSERT_FALSE(l.wait(1000, rising));
      TEST_ASSERT_TRUE(l.t >= 1000);            // waited the whole limit
      TEST_ASSERT_TRUE(l.t <= 1003);            // and no longer
    }
  }
}

void test_one_transition_of_the_other_kind_gives_no_edge() {
  Line up{[](uint64_t t) { return t >= 50; }};        // one rising edge only
  TEST_ASSERT_FALSE(up.wait(1000, false));
  Line down{[](uint64_t t) { return t < 50; }};       // one falling edge only
  TEST_ASSERT_FALSE(down.wait(1000, true));
}

void test_no_second_row_without_a_second_edge() {
  Line l{[](uint64_t t) { return t < 50; }};          // falls once, stays LOW
  TEST_ASSERT_TRUE(l.wait(1000, false));
  TEST_ASSERT_FALSE(l.wait(1000, false));
  Line r{[](uint64_t t) { return t >= 50; }};         // rises once, stays HIGH
  TEST_ASSERT_TRUE(r.wait(1000, true));
  TEST_ASSERT_FALSE(r.wait(1000, true));
}

// 8 kHz line clock, HIGH for a quarter of the period: one row per period with
// either edge, and each row starts at ITS edge (they are 31 µs apart).
void test_square_wave_one_row_per_period_at_the_chosen_edge() {
  const uint64_t period = 125, high = 31, row_us = 16;
  for (bool rising : {false, true}) {
    Line l{square(period, high)};
    l.t = 40;                                   // start mid-period, line LOW
    int rows = 0;
    while (l.t < 100 * period) {
      if (!l.wait(1000, rising)) break;
      if (l.t >= 100 * period) break;
      uint64_t phase = l.t % period;
      uint64_t want = rising ? 0 : high;        // phase of the chosen edge
      TEST_ASSERT_TRUE_MESSAGE(phase >= want && phase <= want + 2, rising ? "rising" : "falling");
      rows++;
      l.t += row_us;                            // the row is lit; no polling meanwhile
    }
    TEST_ASSERT_INT_WITHIN(1, 99, rows);
  }
}

// A row longer than the HIGH (or LOW) part of the clock still gives one row
// per period: the re-arm phase waits for the next cycle.
void test_row_longer_than_the_pulse() {
  const uint64_t period = 125, high = 10, row_us = 40;
  for (bool rising : {false, true}) {
    Line l{square(period, high)};
    int rows = 0;
    l.t = 60;
    while (l.t < 50 * period) {
      if (!l.wait(1000, rising)) break;
      if (l.t >= 50 * period) break;
      rows++;
      l.t += row_us;
    }
    TEST_ASSERT_INT_WITHIN(1, 49, rows);
  }
}

void test_timeout_spans_both_phases() {
  // The line reaches the pre-edge level late and the edge never comes: the
  // limit is counted from the call, not from the re-arm.
  Line l{[](uint64_t t) { return t >= 900; }};        // LOW, HIGH from 900 on
  TEST_ASSERT_FALSE(l.wait(1000, false));             // falling: armed at 900, no edge
  TEST_ASSERT_TRUE(l.t >= 1000 && l.t <= 1003);
}

void test_edge_only_change_keeps_the_plane_data() {
  ScanConfig a;
  a.trig_set = true;
  a.trig_ns[0] = 2000; a.trig_ns[1] = 2300; a.trig_ns[2] = 3500; a.trig_ns[3] = 2400;
  ScanConfig b = a;
  TEST_ASSERT_TRUE(scan_same_planes(a, b));           // the same request again
  b.trig_rising = true;
  TEST_ASSERT_TRUE(scan_same_planes(a, b));           // the edge alone
  TEST_ASSERT_FALSE(scan_trig_rising(a));
  TEST_ASSERT_TRUE(scan_trig_rising(b));

  b = a; b.trig_ns[3] = 2401;
  TEST_ASSERT_FALSE(scan_same_planes(a, b));
  b = a; b.window_ns[0] = (uint16_t)(a.window_ns[0] + 1);
  TEST_ASSERT_FALSE(scan_same_planes(a, b));
  b = a; b.mode = (a.mode == ScanMode::BankWindows) ? ScanMode::OneType : ScanMode::BankWindows;
  TEST_ASSERT_FALSE(scan_same_planes(a, b));
  b = a; b.trig_set = false;                          // back to the derived table
  TEST_ASSERT_FALSE(scan_same_planes(a, b));

  // No table set: the stale table bytes and the edge bit mean nothing.
  ScanConfig c, d;
  d.trig_ns[2] = 9999;
  d.trig_rising = true;
  TEST_ASSERT_TRUE(scan_same_planes(c, d));
  TEST_ASSERT_FALSE(scan_trig_rising(d));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_falling_edge_from_high);
  RUN_TEST(test_falling_edge_needs_the_line_high_first);
  RUN_TEST(test_rising_edge_from_low);
  RUN_TEST(test_rising_edge_needs_the_line_low_first);
  RUN_TEST(test_a_held_line_gives_no_edge);
  RUN_TEST(test_one_transition_of_the_other_kind_gives_no_edge);
  RUN_TEST(test_no_second_row_without_a_second_edge);
  RUN_TEST(test_square_wave_one_row_per_period_at_the_chosen_edge);
  RUN_TEST(test_row_longer_than_the_pulse);
  RUN_TEST(test_timeout_spans_both_phases);
  RUN_TEST(test_edge_only_change_keeps_the_plane_data);
  return UNITY_END();
}
