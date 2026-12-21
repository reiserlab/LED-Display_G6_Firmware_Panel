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

using EintEdge::Got;

// A trigger line as a function of time (1 us steps), with the pin's edge
// latches as the hardware keeps them: set by a transition whether or not
// anybody is looking, kept until cleared. The poll loop's clock moves
// `step_us` per clock read (the loop reads the clock once per poll); time
// spent outside the wait (a row, a pass through update()) is added to `t`.
struct Line {
  std::function<bool(uint64_t)> level;   // level at time t (us)
  uint64_t t = 0;
  uint64_t step_us = 1;
  uint64_t seen = 0;                     // the latches are up to date to this time
  bool fall = false, rise = false;       // the latches
  bool late_ok = false;                  // the late flag of the Triggered configuration
  uint64_t held_at = UINT64_MAX;         // the core is held for held_us when the clock reaches held_at
  uint64_t held_us = 0;
  EintEdge::Wait w;

  void run_to_now() {
    for (; seen < t; seen++) {
      bool a = level(seen), b = level(seen + 1);
      if (a && !b) fall = true;
      if (!a && b) rise = true;
    }
  }
  bool latched(bool rising) { run_to_now(); return rising ? rise : fall; }
  void clear(bool rising) { run_to_now(); (rising ? rise : fall) = false; }
  uint64_t now() {
    if (t >= held_at) { t += held_us; held_at = UINT64_MAX; }
    uint64_t v = t; t += step_us; return v;
  }
  Got wait(uint32_t timeout_us, bool rising, uint32_t late_max_us = 500, uint32_t poll_gap_max_us = 10) {
    return EintEdge::wait(w, [&] { return latched(rising); }, [&] { clear(rising); },
                          [this] { return now(); }, timeout_us, late_ok, late_max_us, poll_gap_max_us);
  }
};

// Square wave: period `period`, HIGH for the first `high` us of each period.
std::function<bool(uint64_t)> square(uint64_t period, uint64_t high) {
  return [=](uint64_t t) { return (t % period) < high; };
}

}  // namespace

void test_falling_edge_from_high() {
  Line l{[](uint64_t t) { return t < 50; }};          // HIGH, falls at 50
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::Edge);
  TEST_ASSERT_UINT64_WITHIN(2, 50, l.t);
}

void test_falling_edge_with_the_line_low_at_the_start() {
  // LOW at the start: that is a level, not an edge. The rise at 30 is the
  // other kind. The fall at 60 is the edge.
  Line l{[](uint64_t t) { return t >= 30 && t < 60; }};   // LOW, HIGH 30..60, LOW
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::Edge);
  TEST_ASSERT_UINT64_WITHIN(2, 60, l.t);
}

void test_rising_edge_from_low() {
  Line l{[](uint64_t t) { return t >= 50; }};         // LOW, rises at 50
  TEST_ASSERT_TRUE(l.wait(1000, true) == Got::Edge);
  TEST_ASSERT_UINT64_WITHIN(2, 50, l.t);
}

void test_rising_edge_with_the_line_high_at_the_start() {
  Line l{[](uint64_t t) { return t < 30 || t >= 60; }};   // HIGH, LOW 30..60, HIGH
  TEST_ASSERT_TRUE(l.wait(1000, true) == Got::Edge);
  TEST_ASSERT_UINT64_WITHIN(2, 60, l.t);
}

void test_a_held_line_gives_no_edge() {
  for (bool level : {false, true}) {
    for (bool rising : {false, true}) {
      Line l{[level](uint64_t) { return level; }};
      TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::None);
      TEST_ASSERT_TRUE(l.t >= 1000);            // waited the whole limit
      TEST_ASSERT_TRUE(l.t <= 1003);            // and no longer
      TEST_ASSERT_TRUE(l.w.ran_out);
    }
  }
}

void test_one_transition_of_the_other_kind_gives_no_edge() {
  Line up{[](uint64_t t) { return t >= 50; }};        // one rising edge only
  TEST_ASSERT_TRUE(up.wait(1000, false) == Got::None);
  Line down{[](uint64_t t) { return t < 50; }};       // one falling edge only
  TEST_ASSERT_TRUE(down.wait(1000, true) == Got::None);
}

void test_no_second_row_without_a_second_edge() {
  Line l{[](uint64_t t) { return t < 50; }};          // falls once, stays LOW
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::Edge);
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
  Line r{[](uint64_t t) { return t >= 50; }};         // rises once, stays HIGH
  TEST_ASSERT_TRUE(r.wait(1000, true) == Got::Edge);
  TEST_ASSERT_TRUE(r.wait(1000, true) == Got::None);
}

// 8 kHz line clock, HIGH for a quarter of the period: one row per period with
// either edge, and each row starts at ITS edge (they are 31 us apart).
void test_square_wave_one_row_per_period_at_the_chosen_edge() {
  const uint64_t period = 125, high = 31, row_us = 16;
  for (bool rising : {false, true}) {
    Line l{square(period, high)};
    l.t = 40;                                   // start mid-period, line LOW
    l.clear(rising);                            // Triggered begins (Display::trig_restart)
    int rows = 0;
    while (l.t < 100 * period) {
      Got g = l.wait(1000, rising);
      if (g == Got::None) break;
      if (l.t >= 100 * period) break;
      TEST_ASSERT_TRUE(g == Got::Edge);         // never a late row on a line clock
      uint64_t phase = l.t % period;
      uint64_t want = rising ? 0 : high;        // phase of the chosen edge
      TEST_ASSERT_TRUE_MESSAGE(phase >= want && phase <= want + 3, rising ? "rising" : "falling");
      rows++;
      l.t += row_us + 3;                        // the row, then a pass through update()
    }
    TEST_ASSERT_INT_WITHIN(1, 99, rows);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.dropped);
  }
}

// A row longer than the clock period: the edge that comes during the row is
// dropped, not shown late, so every second edge gives a row and each row
// starts at an edge (32 kHz clock with the 46 us row of the standard table).
void test_row_longer_than_the_period_takes_every_second_edge() {
  const uint64_t period = 31, high = 8, row_us = 46;
  for (bool rising : {false, true}) {
    Line l{square(period, high)};
    l.t = 12;
    l.clear(rising);
    int rows = 0;
    while (l.t < 200 * period) {
      Got g = l.wait(1000, rising);
      if (g == Got::None) break;
      if (l.t >= 200 * period) break;
      TEST_ASSERT_TRUE(g == Got::Edge);
      uint64_t phase = l.t % period;
      uint64_t want = rising ? 0 : high;
      TEST_ASSERT_TRUE(phase >= want && phase <= want + 3);
      rows++;
      l.t += row_us + 3;
    }
    TEST_ASSERT_INT_WITHIN(1, 99, rows);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
    TEST_ASSERT_UINT32_WITHIN(2, (uint32_t)rows, l.w.dropped);
  }
}

// A row longer than the HIGH (or LOW) part of the clock still gives one row
// per period.
void test_row_longer_than_the_pulse() {
  const uint64_t period = 125, high = 10, row_us = 40;
  for (bool rising : {false, true}) {
    Line l{square(period, high)};
    int rows = 0;
    l.t = 60;
    l.clear(rising);
    while (l.t < 50 * period) {
      if (l.wait(1000, rising) == Got::None) break;
      if (l.t >= 50 * period) break;
      rows++;
      l.t += row_us;
    }
    TEST_ASSERT_INT_WITHIN(1, 49, rows);
  }
}

void test_timeout_is_counted_from_the_call() {
  Line l{[](uint64_t t) { return t >= 900; }};        // LOW, HIGH from 900 on: no falling edge
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
  TEST_ASSERT_TRUE(l.t >= 1000 && l.t <= 1003);
}

// The case of the bench, 2026-12-21: the wait runs out, and the edge comes
// while the scan core is outside the wait. With the late flag it is taken at
// the next wait, at once, and counted as late.
void test_an_edge_between_two_waits_is_taken_with_the_late_flag() {
  for (bool rising : {false, true}) {
    // the edge at 1015, inside a pass from about 1001 to 1031
    Line l{[rising](uint64_t t) { return (t < 1015) != rising; }};
    l.late_ok = true;
    TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::None);
    l.t += 30;                                  // the pass through update()
    uint64_t t_in = l.t;
    TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::Late);
    TEST_ASSERT_UINT64_WITHIN(2, t_in, l.t);    // no waiting
    TEST_ASSERT_EQUAL_UINT32(1, l.w.late);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.dropped);
    // and it is one row: nothing more without another edge
    l.t += 46;
    TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::None);
  }
}

// Without the late flag (the default) the same edge gives no row, and is
// counted.
void test_an_edge_between_two_waits_is_counted_without_the_late_flag() {
  for (bool rising : {false, true}) {
    Line l{[rising](uint64_t t) { return (t < 1015) != rising; }};
    TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::None);
    l.t += 30;
    TEST_ASSERT_TRUE(l.wait(1000, rising) == Got::None);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
    TEST_ASSERT_EQUAL_UINT32(1, l.w.dropped);
  }
}

// A steady slow train at every period of the bench sweep (10.000 to 11.200 ms
// in 5 us steps) and a few passes of different length.
// Late flag set: every edge gives exactly one row, late by at most the pass.
// Late flag clear: no row starts late; the edges that fall into a pass give no
// row and every one of them is counted (rows + dropped = edges).
void test_slow_train_at_every_period_of_the_sweep() {
  const uint64_t row_us = 46;
  for (bool late_ok : {true, false}) {
    int periods_with_a_lost_edge = 0;
    for (uint64_t pass_us : {3u, 25u, 80u, 230u}) {
      for (uint64_t period = 10000; period <= 11200; period += 5) {
        const uint64_t high = period / 4;
        Line l{[=](uint64_t t) { return (t % period) < high; }};   // falls at k * period + high
        l.late_ok = late_ok;
        l.t = high + 100;                         // just after an edge nobody saw: line LOW
        l.clear(false);                           // Triggered begins (Display::trig_restart)
        const int edges = 30;
        int rows = 0;
        uint64_t end = (uint64_t)edges * period + high + 500;
        while (l.t < end) {
          Got g = l.wait(1000, false);
          if (g != Got::None && l.t < end) {
            // the row belongs to the edge just before it
            uint64_t since = (l.t + period - high) % period;
            TEST_ASSERT_TRUE(since <= (late_ok ? pass_us + 6 : 3));
            rows++;
            l.t += row_us;
          }
          l.t += pass_us;
        }
        if (late_ok) {
          TEST_ASSERT_EQUAL_INT(edges, rows);
          TEST_ASSERT_EQUAL_UINT32(0, l.w.dropped);
        } else {
          TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
          TEST_ASSERT_EQUAL_INT(edges, rows + (int)l.w.dropped);
          if (rows < edges) periods_with_a_lost_edge++;
        }
      }
    }
    // without the flag the loss of the bench is still there (and now counted)
    if (!late_ok) TEST_ASSERT_TRUE(periods_with_a_lost_edge > 0);
  }
}

// A line clock that starts again after a pause, its first edge inside a pass
// of the scan core. Without the late flag that edge gives no row; every row
// starts at an edge. (With the flag the first row would start late, which is
// why the flag is not for a line clock.)
void test_a_line_clock_that_restarts_never_gives_a_late_row() {
  const uint64_t period = 125, high = 31, row_us = 16, start = 20000;
  // LOW (the clock's level in the turnaround gap) until `start`, then the clock;
  // its first falling edge is at start + high.
  auto clock = [=](uint64_t t) { return t >= start && ((t - start) % period) < high; };
  for (uint64_t first_wait_end = start + high - 40; first_wait_end <= start + high + 40; first_wait_end += 1) {
    Line l{clock};
    // waits that run out, arranged so that one of them ends at first_wait_end
    l.t = first_wait_end - 4 * 1030 - 1000;
    int rows = 0;
    while (l.t < start + 40 * period) {
      Got g = l.wait(1000, false);
      if (g == Got::None) { l.t += 30; continue; }       // the pass through update()
      if (l.t >= start + 40 * period) break;
      TEST_ASSERT_TRUE(g == Got::Edge);
      uint64_t phase = (l.t - start) % period;
      TEST_ASSERT_TRUE(phase >= high && phase <= high + 3);
      rows++;
      l.t += row_us + 3;
    }
    TEST_ASSERT_TRUE(rows >= 37);                        // at most the first edge or two are lost
    TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
  }
}

// A fast line clock and a pass with a frame build right after a row: the edge
// that came during the build is dropped. The next row starts at an edge, not
// late, with or without the late flag.
void test_an_edge_during_a_frame_build_after_a_row_is_not_shown_late() {
  const uint64_t period = 125, high = 31, row_us = 16;
  for (bool late_ok : {false, true}) {
    Line l{square(period, high)};
    l.late_ok = late_ok;
    l.t = 40;
    l.clear(false);
    TEST_ASSERT_TRUE(l.wait(1000, false) == Got::Edge);     // the fall at 156
    l.t += row_us + 150;                                    // row, then a build: the fall at 281 goes by
    TEST_ASSERT_TRUE(l.wait(1000, false) == Got::Edge);
    TEST_ASSERT_UINT64_WITHIN(3, 3 * period + high, l.t);   // the fall at 406
    TEST_ASSERT_EQUAL_UINT32(1, l.w.dropped);
    TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
  }
}

// The scan core is held while it polls (core 0 parks it for a flash write)
// and an edge comes meanwhile: the edge is old when the core runs again, and
// gives no row. A hold of a few microseconds is not that case.
void test_an_edge_during_a_hold_of_the_core_is_not_shown() {
  for (uint64_t hold : {5u, 10u, 11u, 400u, 20000u}) {
    Line l{[](uint64_t t) { return t < 303; }};            // falls at 303
    l.late_ok = true;                                      // the flag does not change it
    l.held_at = 300;
    l.held_us = hold;
    Got g = l.wait(1000, false);
    if (hold <= 6) {
      TEST_ASSERT_TRUE(g == Got::Edge);
      TEST_ASSERT_EQUAL_UINT32(0, l.w.dropped);
    } else if (hold <= 10) {
      TEST_ASSERT_TRUE(g == Got::Edge || g == Got::None);  // at the limit: either is right
    } else {
      // no row from this wait, and the edge is not handed to the next wait
      // as a late edge (a long hold ends the wait before the edge is seen)
      TEST_ASSERT_TRUE(g == Got::None);
      l.t += 30;
      TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
      TEST_ASSERT_EQUAL_UINT32(1, l.w.dropped);
      TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
    }
  }
}

// An edge from the latch is taken only if the wait before was left a short
// time ago: after a long stay outside the wait (an error display, a hold) it
// is old, and is dropped.
void test_an_old_edge_is_not_taken() {
  for (uint64_t away : {500u, 501u, 5000u}) {
    Line l{[](uint64_t t) { return t < 1200; }};          // falls at 1200
    l.late_ok = true;
    TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
    uint64_t left = l.w.left_us;
    l.t = left + away;                                    // the edge went by meanwhile
    Got g = l.wait(1000, false);
    if (away <= 500) {
      TEST_ASSERT_TRUE(g == Got::Late);
    } else {
      TEST_ASSERT_TRUE(g == Got::None);
      TEST_ASSERT_EQUAL_UINT32(1, l.w.dropped);
      TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
    }
  }
}

// restart(): Triggered begins, or another edge is chosen. What the latch
// holds then is not a late edge, whatever the wait before did.
void test_restart_forgets_that_the_wait_ran_out() {
  Line l{[](uint64_t t) { return t < 1010; }};            // falls at 1010
  l.late_ok = true;
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);
  l.t += 30;
  l.w.restart();
  TEST_ASSERT_TRUE(l.wait(1000, false) == Got::None);     // dropped, and no other edge comes
  TEST_ASSERT_EQUAL_UINT32(1, l.w.dropped);
  TEST_ASSERT_EQUAL_UINT32(0, l.w.late);
}

void test_edge_only_change_keeps_the_plane_data() {
  ScanConfig a;
  a.trig_set = true;
  a.trig_ns[0] = 2000; a.trig_ns[1] = 2300; a.trig_ns[2] = 3500; a.trig_ns[3] = 2400;
  ScanConfig b = a;
  TEST_ASSERT_TRUE(scan_same_planes(a, b));           // the same request again
  b.trig_rising = true;
  TEST_ASSERT_TRUE(scan_same_planes(a, b));           // the edge alone
  b.trig_late = true;
  TEST_ASSERT_TRUE(scan_same_planes(a, b));           // and the late flag
  TEST_ASSERT_TRUE(scan_trig_late(b));
  TEST_ASSERT_FALSE(scan_trig_late(a));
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
  RUN_TEST(test_falling_edge_with_the_line_low_at_the_start);
  RUN_TEST(test_rising_edge_from_low);
  RUN_TEST(test_rising_edge_with_the_line_high_at_the_start);
  RUN_TEST(test_a_held_line_gives_no_edge);
  RUN_TEST(test_one_transition_of_the_other_kind_gives_no_edge);
  RUN_TEST(test_no_second_row_without_a_second_edge);
  RUN_TEST(test_square_wave_one_row_per_period_at_the_chosen_edge);
  RUN_TEST(test_row_longer_than_the_period_takes_every_second_edge);
  RUN_TEST(test_row_longer_than_the_pulse);
  RUN_TEST(test_timeout_is_counted_from_the_call);
  RUN_TEST(test_an_edge_between_two_waits_is_taken_with_the_late_flag);
  RUN_TEST(test_an_edge_between_two_waits_is_counted_without_the_late_flag);
  RUN_TEST(test_slow_train_at_every_period_of_the_sweep);
  RUN_TEST(test_a_line_clock_that_restarts_never_gives_a_late_row);
  RUN_TEST(test_an_edge_during_a_frame_build_after_a_row_is_not_shown_late);
  RUN_TEST(test_an_edge_during_a_hold_of_the_core_is_not_shown);
  RUN_TEST(test_an_old_edge_is_not_taken);
  RUN_TEST(test_restart_forgets_that_the_wait_ran_out);
  RUN_TEST(test_edge_only_change_keeps_the_plane_data);
  return UNITY_END();
}
