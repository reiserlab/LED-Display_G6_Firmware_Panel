// Host-side unit tests for the pure diagnostics logic in src/diag_logic.h
// (temperature filter, ADC-count conversion, 0x02 reply layout).
// Runs on the native platform (no hardware): pixi run test
#include <string.h>

#include <unity.h>

#include "diag_logic.h"
#include "isp_logic.h"   // retires_boot_indicator
#include "protocol.h"

// The native test env does not build src/. protocol.cpp is Arduino-free, so
// compile it into this test to check the real payload-size and version tables.
#include "../../src/protocol.cpp"

using namespace Diag;

void setUp() {}
void tearDown() {}

// --- raw_to_decidegc ---------------------------------------------------------

void test_conversion_reference_point() {
  // 0.706 V is 27.0 degC: raw = 0.706 / 3.3 * 4096 = 876.3.
  TEST_ASSERT_INT16_WITHIN(3, 270, raw_to_decidegc(876));
}

void test_conversion_slope_is_negative() {
  // One count is 0.806 mV = 0.468 degC; more counts means colder.
  TEST_ASSERT_TRUE(raw_to_decidegc(860) > raw_to_decidegc(876));
  TEST_ASSERT_INT16_WITHIN(2, 75, raw_to_decidegc(860) - raw_to_decidegc(876));
}

void test_conversion_extremes_stay_in_range() {
  TEST_ASSERT_TRUE(raw_to_decidegc(0) > 0);
  TEST_ASSERT_TRUE(raw_to_decidegc(4095) < 0);
  TEST_ASSERT_TRUE(raw_to_decidegc(4095) != kTempInvalid);
}

// --- TempFilter --------------------------------------------------------------

void test_filter_first_sample_seeds_average() {
  TempFilter f;
  f.add(900);
  TEST_ASSERT_EQUAL_UINT16(900, f.average());
  TEST_ASSERT_EQUAL_UINT16(900, f.last);
  TEST_ASSERT_EQUAL_UINT16(1, f.samples);
}

void test_filter_constant_input_is_stable() {
  TempFilter f;
  for (int i = 0; i < 1000; ++i) f.add(876);
  TEST_ASSERT_EQUAL_UINT16(876, f.average());
}

void test_filter_smooths_a_step() {
  TempFilter f;
  f.add(800);
  f.add(900);
  // One step moves the average by 1/8 of the change, not all of it.
  TEST_ASSERT_UINT16_WITHIN(1, 813, f.average());
  TEST_ASSERT_EQUAL_UINT16(900, f.last);
  for (int i = 0; i < 100; ++i) f.add(900);
  TEST_ASSERT_UINT16_WITHIN(1, 900, f.average());
}

void test_filter_rejects_a_single_spike() {
  TempFilter f;
  for (int i = 0; i < 50; ++i) f.add(876);
  f.add(4095);
  TEST_ASSERT_TRUE(f.average() < 876 + 420);
}

void test_filter_sample_count_saturates() {
  TempFilter f;
  for (uint32_t i = 0; i < 70000u; ++i) f.add(876);
  TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, f.samples);
  TEST_ASSERT_EQUAL_UINT16(876, f.average());
}

// --- pack_reply --------------------------------------------------------------

void test_reply_layout() {
  Snapshot s;
  s.temp_avg = 312;  s.temp_last = -15;  s.samples = 0x1234;
  s.msg_count = 0xA1B2C3D4u;  s.queue_drops = 7;  s.errors_shown = 0x0102;
  s.frames_skipped = 0x0A0B;  s.sample_us_max = 3;
  s.scan_faults = 0x0C0D;
  uint8_t r[kReplyLen];
  pack_reply(s, 0, r);
  TEST_ASSERT_EQUAL_UINT8(0, r[0]);                 // status
  TEST_ASSERT_EQUAL_UINT8(kReplyFormat, r[1]);
  TEST_ASSERT_EQUAL_UINT8(0x38, r[2]);              // 312 LE
  TEST_ASSERT_EQUAL_UINT8(0x01, r[3]);
  TEST_ASSERT_EQUAL_UINT8(0xF1, r[4]);              // -15 LE
  TEST_ASSERT_EQUAL_UINT8(0xFF, r[5]);
  TEST_ASSERT_EQUAL_UINT8(0x34, r[6]);
  TEST_ASSERT_EQUAL_UINT8(0x12, r[7]);
  TEST_ASSERT_EQUAL_UINT8(0xD4, r[8]);
  TEST_ASSERT_EQUAL_UINT8(0xC3, r[9]);
  TEST_ASSERT_EQUAL_UINT8(0xB2, r[10]);
  TEST_ASSERT_EQUAL_UINT8(0xA1, r[11]);
  TEST_ASSERT_EQUAL_UINT8(7, r[12]);
  TEST_ASSERT_EQUAL_UINT8(0, r[13]);
  TEST_ASSERT_EQUAL_UINT8(0x02, r[14]);
  TEST_ASSERT_EQUAL_UINT8(0x01, r[15]);
  TEST_ASSERT_EQUAL_UINT8(0x0B, r[16]);
  TEST_ASSERT_EQUAL_UINT8(0x0A, r[17]);
  TEST_ASSERT_EQUAL_UINT8(3, r[18]);
  TEST_ASSERT_EQUAL_UINT8(0x0D, r[19]);             // scan_faults LE
  TEST_ASSERT_EQUAL_UINT8(0x0C, r[20]);
  TEST_ASSERT_EQUAL_UINT8(crc8(r, kReplyLen - 1), r[21]);
}

void test_reply_and_query_lengths() {
  TEST_ASSERT_EQUAL_size_t(22, kReplyLen);
  // The controller clocks the reply plus the panel's 2 queued fillers.
  TEST_ASSERT_EQUAL_size_t(24, kReplyReadLen);
  // The query must be at least as long as the 5 bytes the panel queues on
  // CIPO before every transaction, or leftovers would precede the reply.
  TEST_ASSERT_EQUAL_size_t(5, kQueryLen);
  TEST_ASSERT_EQUAL_size_t(kQueryLen, HEADER_SIZE + PAYLOAD_QUERY_DIAGNOSTIC);
  TEST_ASSERT_EQUAL_size_t(kQueryLen,
      HEADER_SIZE + PAYLOAD_SIZE_UMAP.at(CMD_ID_QUERY_DIAGNOSTIC));
}

void test_query_is_a_v3_command() {
  TEST_ASSERT_EQUAL_UINT8(CMD_PROTOCOL_V3,
                          command_protocol_version(CMD_ID_QUERY_DIAGNOSTIC));
  TEST_ASSERT_EQUAL_UINT8(CMD_PROTOCOL_V1,
                          command_protocol_version(CMD_ID_DISPLAY_GRAY_16));
}

void test_reply_default_snapshot_marks_temperature_invalid() {
  Snapshot s;
  uint8_t r[kReplyLen];
  pack_reply(s, 0, r);
  TEST_ASSERT_EQUAL_UINT8(0x00, r[2]);              // INT16_MIN LE
  TEST_ASSERT_EQUAL_UINT8(0x80, r[3]);
  TEST_ASSERT_EQUAL_UINT8(0, r[6]);                 // samples == 0
}

void test_crc8_known_vector() {
  // CRC-8/AUTOSAR check value for "123456789" is 0xDF.
  const uint8_t v[] = {'1','2','3','4','5','6','7','8','9'};
  TEST_ASSERT_EQUAL_UINT8(0xDF, crc8(v, sizeof(v)));
}

void test_saturating_helpers() {
  TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, sat16(70000));
  TEST_ASSERT_EQUAL_UINT16(12, sat16(12));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, sat32(0x100000000ull));
}

// --- protocol integration ----------------------------------------------------

void test_query_does_not_retire_boot_indicator() {
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_QUERY_DIAGNOSTIC));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_conversion_reference_point);
  RUN_TEST(test_conversion_slope_is_negative);
  RUN_TEST(test_conversion_extremes_stay_in_range);
  RUN_TEST(test_filter_first_sample_seeds_average);
  RUN_TEST(test_filter_constant_input_is_stable);
  RUN_TEST(test_filter_smooths_a_step);
  RUN_TEST(test_filter_rejects_a_single_spike);
  RUN_TEST(test_filter_sample_count_saturates);
  RUN_TEST(test_reply_layout);
  RUN_TEST(test_reply_and_query_lengths);
  RUN_TEST(test_query_is_a_v3_command);
  RUN_TEST(test_reply_default_snapshot_marks_temperature_invalid);
  RUN_TEST(test_crc8_known_vector);
  RUN_TEST(test_saturating_helpers);
  RUN_TEST(test_query_does_not_retire_boot_indicator);
  return UNITY_END();
}
