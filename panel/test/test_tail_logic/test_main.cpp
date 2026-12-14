// Host-side unit tests for the reply-tail logic in src/reply_tail_logic.h
// (wire encoding and the choice of which message goes on the next reply).
// Runs on the native platform (no hardware): pixi run test
#include <unity.h>

#include "reply_tail_logic.h"

using namespace Tail;

void setUp() {}
void tearDown() {}

// Independent decoder, written the way a controller would.
struct Decoded {
  bool valid = false;
  bool is_temp = false;
  uint16_t temp = 0;
  uint8_t type = 0;
  uint8_t payload = 0;
};

// CRC-3 by long division of the 14 used bits by x^3 + x + 1: a valid word
// leaves no remainder. Deliberately does not call Tail::crc3().
static bool check_ok(uint16_t w) {
  uint16_t r = (uint16_t)(w >> 2);                   // 11 data bits + 3 check bits
  for (int i = 13; i >= 3; --i)
    if (r & (1u << i)) r ^= (uint16_t)(0xBu << (i - 3));
  return r == 0;
}

static Decoded decode(uint16_t w) {
  Decoded d;
  const uint16_t v11 = (uint16_t)(w >> 5);
  if (!check_ok(w)) return d;
  if (w & 0x8000u) {
    d.is_temp = true;
    d.temp = (uint16_t)(v11 & 0x3FFu);
    d.valid = d.temp != 1023u;
  } else {
    d.type = (uint8_t)((v11 >> 7) & 7u);
    d.payload = (uint8_t)(v11 & 0x7Fu);
    d.valid = d.type >= 1 && d.type <= 6;
  }
  return d;
}

// --- encoding ----------------------------------------------------------------

void test_spec_vectors() {
  // Section 2 of the spec (draft 2, 2026-12-14).
  TEST_ASSERT_EQUAL_HEX16(0x9FA0, encode_temp(253));
  TEST_ASSERT_EQUAL_HEX16(0xB38C, encode_temp(412));
  TEST_ASSERT_EQUAL_HEX16(0x8014, encode_temp(0));
  TEST_ASSERT_EQUAL_HEX16(0xFFD0, encode_temp(1022));
  TEST_ASSERT_EQUAL_HEX16(0x100C, encode_msg(kTypeStatus, 0));
  TEST_ASSERT_EQUAL_HEX16(0x1020, encode_msg(kTypeStatus, kFlagRestarted));
  TEST_ASSERT_EQUAL_HEX16(0x1078, encode_msg(kTypeStatus,
                                             kFlagRestarted | kFlagErrorShowing));
  TEST_ASSERT_EQUAL_HEX16(0x206C, encode_msg(kTypeError, 3));
}

void test_round_trip_all_values() {
  for (uint16_t t = 0; t <= kTempMax; ++t) {
    Decoded d = decode(encode_temp(t));
    TEST_ASSERT_TRUE(d.valid && d.is_temp);
    TEST_ASSERT_EQUAL_UINT16(t, d.temp);
  }
  for (uint8_t type = 1; type <= 6; ++type) {
    for (uint16_t p = 0; p < 128; ++p) {
      Decoded d = decode(encode_msg(type, (uint8_t)p));
      TEST_ASSERT_TRUE(d.valid && !d.is_temp);
      TEST_ASSERT_EQUAL_UINT8(type, d.type);
      TEST_ASSERT_EQUAL_UINT8(p, d.payload);
    }
  }
}

void test_unused_bits_are_zero() {
  for (uint16_t t = 0; t <= kTempMax; ++t)
    TEST_ASSERT_EQUAL_UINT16(0, encode_temp(t) & 3u);
  for (uint16_t p = 0; p < 128; ++p)
    TEST_ASSERT_EQUAL_UINT16(0, encode_msg(kTypeStatus, (uint8_t)p) & 3u);
}

void test_idle_and_stuck_bus_are_not_messages() {
  TEST_ASSERT_FALSE(decode(0x0000).valid);   // old firmware / nothing to send
  TEST_ASSERT_FALSE(decode(0xFFFF).valid);   // line stuck high
  TEST_ASSERT_FALSE(decode(0xFFFC).valid);   // same, last two bits lost
  // No encoded word is the idle value.
  for (uint16_t t = 0; t <= kTempMax; ++t) TEST_ASSERT_NOT_EQUAL(0, encode_temp(t));
  for (uint16_t p = 0; p < 128; ++p)
    TEST_ASSERT_NOT_EQUAL(0, encode_msg(kTypeStatus, (uint8_t)p));
}

void test_temperature_is_clamped() {
  TEST_ASSERT_EQUAL_UINT16(0, temp_code(-50));
  TEST_ASSERT_EQUAL_UINT16(0, temp_code(0));
  TEST_ASSERT_EQUAL_UINT16(253, temp_code(253));
  TEST_ASSERT_EQUAL_UINT16(kTempMax, temp_code(1022));
  TEST_ASSERT_EQUAL_UINT16(kTempMax, temp_code(1500));
  TEST_ASSERT_EQUAL_UINT16(0, temp_code(INT16_MIN));   // "no sample" value
  TEST_ASSERT_EQUAL_HEX16(encode_temp(kTempMax), encode_temp(1023));
}

void test_every_single_bit_error_is_detected() {
  for (uint16_t v = 0; v < (1u << 11); ++v) {
    const uint16_t w = pack(v);
    for (int bit = 2; bit < 16; ++bit) {            // the 14 used bits
      const uint16_t x = (uint16_t)(w ^ (1u << bit));
      TEST_ASSERT_NOT_EQUAL(crc3((uint16_t)(x >> 5)), (x >> 2) & 7u);
      TEST_ASSERT_FALSE(check_ok(x));
    }
  }
}

// --- scheduler ---------------------------------------------------------------

// Run until the scheduler has no status due, as replies that all get sent.
static Inputs at(uint32_t ms) {
  Inputs in;
  in.now_ms = ms;
  return in;
}

static uint16_t send(Scheduler &s, const Inputs &in) {
  uint16_t w = s.next(in);
  s.sent(in.now_ms);
  return w;
}

void test_first_reply_is_status_with_restarted() {
  Scheduler s;
  Decoded d = decode(send(s, at(5)));
  TEST_ASSERT_TRUE(d.valid);
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, d.type);
  TEST_ASSERT_EQUAL_UINT8(kFlagRestarted, d.payload);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(6)));        // then nothing
}

void test_status_repeats_once_a_second() {
  Scheduler s;
  send(s, at(0));
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(999)));
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, decode(send(s, at(1000))).type);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(1500)));
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, decode(send(s, at(2000))).type);
}

void test_restarted_clears_after_ten_seconds() {
  Scheduler s;
  send(s, at(0));
  Decoded d = decode(send(s, at(kRestartedMs)));     // a change: sent at once
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, d.type);
  TEST_ASSERT_EQUAL_UINT8(0, d.payload);
  // Stays clear even if the millisecond clock wraps.
  d = decode(send(s, at(kRestartedMs + kStatusPeriodMs)));
  TEST_ASSERT_EQUAL_UINT8(0, d.payload);
  d = decode(send(s, at(5)));
  TEST_ASSERT_EQUAL_UINT8(0, d.payload);
}

void test_temperature_sent_once_per_sample() {
  Scheduler s;
  send(s, at(20000));                                // status out of the way
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(20001)));
  s.note_temperature(253);
  Decoded d = decode(send(s, at(20002)));
  TEST_ASSERT_TRUE(d.valid && d.is_temp);
  TEST_ASSERT_EQUAL_UINT16(253, d.temp);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(20003)));    // not repeated
}

void test_unsent_message_is_offered_again() {
  Scheduler s;
  send(s, at(20000));
  s.note_temperature(300);
  const uint16_t w = s.next(at(20001));              // offered, never clocked
  TEST_ASSERT_EQUAL_HEX16(w, s.next(at(20002)));
  s.note_temperature(301);                           // newer sample replaces it
  Decoded d = decode(send(s, at(20003)));
  TEST_ASSERT_EQUAL_UINT16(301, d.temp);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(20004)));
}

void test_sample_noted_between_offer_and_sent_is_kept() {
  Scheduler s;
  send(s, at(20000));
  s.note_temperature(300);
  s.next(at(20001));
  s.note_temperature(310);                           // while 300 is in the FIFO
  s.sent(20001);
  TEST_ASSERT_EQUAL_UINT16(310, decode(send(s, at(20002))).temp);
}

void test_priority_error_then_status_then_temperature() {
  Scheduler s;
  send(s, at(20000));
  Inputs in = at(20001);
  s.note_temperature(253);
  s.note_error(3);
  in.errors_shown = 1;
  in.error_showing = true;
  Decoded d = decode(send(s, in));
  TEST_ASSERT_EQUAL_UINT8(kTypeError, d.type);
  TEST_ASSERT_EQUAL_UINT8(3, d.payload);
  d = decode(send(s, in));
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, d.type);
  TEST_ASSERT_EQUAL_UINT8(kFlagErrorShowing | kFlagErrorEvent, d.payload);
  d = decode(send(s, in));
  TEST_ASSERT_TRUE(d.is_temp);
  TEST_ASSERT_EQUAL_UINT16(253, d.temp);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, in));
}

void test_event_flag_lasts_two_status_messages() {
  Scheduler s;
  Inputs in = at(20000);
  send(s, in);
  in.now_ms = 20100;
  in.queue_drops = 4;                                // any increase
  Decoded d = decode(send(s, in));                   // 1st: change, at once
  TEST_ASSERT_EQUAL_UINT8(kFlagQueueDrop, d.payload);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, in));
  in.now_ms = 21100;
  d = decode(send(s, in));                           // 2nd: periodic repeat
  TEST_ASSERT_EQUAL_UINT8(kFlagQueueDrop, d.payload);
  d = decode(send(s, in));                           // then cleared, at once
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, d.type);
  TEST_ASSERT_EQUAL_UINT8(0, d.payload);
  TEST_ASSERT_EQUAL_HEX16(0, send(s, in));
}

void test_counters_at_first_call_are_not_events() {
  Scheduler s;
  Inputs in = at(20000);
  in.errors_shown = 7;
  in.scan_faults = 2;
  Decoded d = decode(send(s, in));
  TEST_ASSERT_EQUAL_UINT8(0, d.payload);
}

void test_lost_status_does_not_consume_the_event() {
  Scheduler s;
  Inputs in = at(20000);
  send(s, in);
  in.scan_faults = 1;
  in.now_ms = 20100;
  s.next(in);                                        // offered, not clocked
  s.next(in);                                        // offered again, not clocked
  Decoded d = decode(send(s, in));
  TEST_ASSERT_EQUAL_UINT8(kFlagScanFault, d.payload);
  in.now_ms = 21100;
  TEST_ASSERT_EQUAL_UINT8(kFlagScanFault, decode(send(s, in)).payload);
}

void test_psram_missing_and_error_code_clamp() {
  Scheduler s;
  Inputs in = at(20000);
  in.psram_missing = true;
  TEST_ASSERT_EQUAL_UINT8(kFlagPsramMissing, decode(send(s, in)).payload);
  s.note_error(200);
  TEST_ASSERT_EQUAL_UINT8(127, decode(send(s, in)).payload);
}

// The firmware offers a message, then may wait a long time for the
// transaction. The status period runs from when it was sent.
void test_status_period_runs_from_send_time() {
  Scheduler s;
  send(s, at(20000));
  uint16_t w = s.next(at(21000));                    // offered at 21 s ...
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, decode(w).type);
  s.sent(25000);                                     // ... clocked at 25 s
  TEST_ASSERT_EQUAL_HEX16(0, send(s, at(25001)));    // not due again at once
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, decode(send(s, at(26000))).type);
}

// One block every two seconds: status would be due on every reply. It must
// alternate with temperature.
void test_sparse_traffic_does_not_starve_temperature() {
  Scheduler s;
  send(s, at(20000));
  int temps = 0, statuses = 0;
  for (uint32_t t = 22000; t < 62000; t += 2000) {
    s.note_temperature((int16_t)(250 + (t / 2000) % 5));
    uint16_t w = s.next(at(t - 1900));               // offered early
    s.sent(t);                                       // clocked 1.9 s later
    Decoded d = decode(w);
    TEST_ASSERT_TRUE(d.valid);
    if (d.is_temp) temps++; else statuses++;
  }
  TEST_ASSERT_EQUAL_INT(10, temps);
  TEST_ASSERT_EQUAL_INT(10, statuses);
}

// A flag change is still sent ahead of a waiting temperature.
void test_flag_change_beats_waiting_temperature() {
  Scheduler s;
  Inputs in = at(20000);
  send(s, in);
  s.note_temperature(260);
  in.now_ms = 20050;
  in.error_showing = true;
  TEST_ASSERT_EQUAL_UINT8(kTypeStatus, decode(send(s, in)).type);
  TEST_ASSERT_TRUE(decode(send(s, in)).is_temp);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_spec_vectors);
  RUN_TEST(test_round_trip_all_values);
  RUN_TEST(test_unused_bits_are_zero);
  RUN_TEST(test_idle_and_stuck_bus_are_not_messages);
  RUN_TEST(test_temperature_is_clamped);
  RUN_TEST(test_every_single_bit_error_is_detected);
  RUN_TEST(test_first_reply_is_status_with_restarted);
  RUN_TEST(test_status_repeats_once_a_second);
  RUN_TEST(test_restarted_clears_after_ten_seconds);
  RUN_TEST(test_temperature_sent_once_per_sample);
  RUN_TEST(test_unsent_message_is_offered_again);
  RUN_TEST(test_sample_noted_between_offer_and_sent_is_kept);
  RUN_TEST(test_priority_error_then_status_then_temperature);
  RUN_TEST(test_event_flag_lasts_two_status_messages);
  RUN_TEST(test_counters_at_first_call_are_not_events);
  RUN_TEST(test_lost_status_does_not_consume_the_event);
  RUN_TEST(test_psram_missing_and_error_code_clamp);
  RUN_TEST(test_status_period_runs_from_send_time);
  RUN_TEST(test_sparse_traffic_does_not_starve_temperature);
  RUN_TEST(test_flag_change_beats_waiting_temperature);
  return UNITY_END();
}
