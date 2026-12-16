// Host-side unit tests for the stored scan configuration and the 0x05 / 0x06
// wire formats in src/bank_store_logic.h. Runs on the native platform (no
// hardware): pixi run test
#include <string.h>
#include <unity.h>

#include "bank_store_logic.h"
#include "isp_logic.h"
#include "protocol.h"
// The native test env does not build src/. protocol.cpp is Arduino-free, so
// it is compiled into this test directly.
#include "../../src/protocol.cpp"

using namespace BankStore;

void setUp() {}
void tearDown() {}

static Config v05() {
  Config c;
  c.mode = 1;
  const uint16_t w[4] = {7700, 9900, 16100, 11300};
  for (int k = 0; k < 4; k++) c.window_ns[k] = w[k];
  return c;
}

static void set_payload(uint8_t *p, uint8_t action, uint8_t mode,
                        uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
  p[0] = action; p[1] = mode;
  put16(p + 2, a); put16(p + 4, b); put16(p + 6, c); put16(p + 8, d);
  p[10] = crc8(p, kSetCheckedLen);
}

// --- CRCs --------------------------------------------------------------------

void test_crc16_check_value() {
  TEST_ASSERT_EQUAL_HEX16(0x29B1, crc16((const uint8_t *)"123456789", 9));
}

void test_crc8_check_value() {
  // CRC-8/AUTOSAR check value.
  TEST_ASSERT_EQUAL_HEX8(0xDF, crc8((const uint8_t *)"123456789", 9));
}

// --- SET payload -------------------------------------------------------------

void test_set_apply_and_store_parse() {
  uint8_t p[kSetPayloadLen];
  set_payload(p, kActionStore, 1, 7700, 9900, 16100, 11300);
  uint8_t action = 99;
  Config c;
  TEST_ASSERT_TRUE(parse_set(p, action, c));
  TEST_ASSERT_EQUAL(kActionStore, action);
  TEST_ASSERT_TRUE(same(c, v05()));

  set_payload(p, kActionApply, 0, 4200, 5500, 12700, 22500);
  TEST_ASSERT_TRUE(parse_set(p, action, c));
  TEST_ASSERT_EQUAL(kActionApply, action);
  TEST_ASSERT_EQUAL(0, c.mode);
  TEST_ASSERT_EQUAL_UINT16(22500, c.window_ns[3]);
}

void test_set_bytes_are_little_endian() {
  uint8_t p[kSetPayloadLen] = {1, 1, 0x14, 0x1E, 0xAC, 0x26, 0xE4, 0x3E, 0x24, 0x2C, 0};
  p[10] = crc8(p, kSetCheckedLen);
  uint8_t action;
  Config c;
  TEST_ASSERT_TRUE(parse_set(p, action, c));
  TEST_ASSERT_TRUE(same(c, v05()));   // 0x1E14 = 7700 ... 0x2C24 = 11300
}

void test_set_rejects_bad_action_mode_and_windows() {
  uint8_t p[kSetPayloadLen];
  uint8_t action;
  Config c = v05(), before = v05();

  set_payload(p, 3, 1, 7700, 9900, 16100, 11300);          // unknown action
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  set_payload(p, kActionStore, 2, 7700, 9900, 16100, 11300);   // unknown mode
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  set_payload(p, kActionStore, 1, 45001, 0, 0, 0);          // one window too long
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  set_payload(p, kActionApply, 1, 12000, 12000, 12000, 12001);  // sum 48001
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  set_payload(p, kActionApply, 0, 45001, 0, 0, 0);          // legacy mode, bad table
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  TEST_ASSERT_TRUE(same(c, before));                        // untouched on reject

  set_payload(p, kActionApply, 1, 12000, 12000, 12000, 12000);  // sum 48000: the limit
  TEST_ASSERT_TRUE(parse_set(p, action, c));
  set_payload(p, kActionApply, 1, 0, 0, 0, 0);              // all dark is allowed
  TEST_ASSERT_TRUE(parse_set(p, action, c));
}

void test_set_erase_ignores_the_rest() {
  uint8_t p[kSetPayloadLen];
  memset(p, 0xFF, sizeof(p));
  p[0] = kActionErase;
  p[10] = crc8(p, kSetCheckedLen);
  uint8_t action = 0;
  Config c = v05();
  TEST_ASSERT_TRUE(parse_set(p, action, c));
  TEST_ASSERT_EQUAL(kActionErase, action);
  TEST_ASSERT_TRUE(same(c, v05()));                         // cfg untouched
}

void test_set_check_byte_guards_every_action() {
  uint8_t p[kSetPayloadLen];
  uint8_t action;
  Config c = v05(), before = v05();

  // The case the check byte exists for: two flipped bits turn "store" (1)
  // into "erase" (2) with the message parity unchanged.
  set_payload(p, kActionStore, 1, 7700, 9900, 16100, 11300);
  p[0] = kActionErase;
  TEST_ASSERT_FALSE(parse_set(p, action, c));

  // Any single-bit error in any of the 11 bytes is rejected.
  for (size_t i = 0; i < kSetPayloadLen; i++) {
    for (int b = 0; b < 8; b++) {
      set_payload(p, kActionStore, 1, 7700, 9900, 16100, 11300);
      p[i] ^= (uint8_t)(1u << b);
      TEST_ASSERT_FALSE(parse_set(p, action, c));
    }
  }
  // Erase needs a good check byte too.
  memset(p, 0, sizeof(p));
  p[0] = kActionErase;
  TEST_ASSERT_FALSE(parse_set(p, action, c));
  TEST_ASSERT_TRUE(same(c, before));
}

// --- stored record -----------------------------------------------------------

void test_record_round_trip() {
  uint8_t rec[kRecordLen];
  pack_record(v05(), rec);
  TEST_ASSERT_EQUAL('B', rec[0]);
  TEST_ASSERT_EQUAL('W', rec[1]);
  TEST_ASSERT_EQUAL(kRecordVersion, rec[2]);
  Config c;
  TEST_ASSERT_TRUE(unpack_record(rec, kRecordLen, c));
  TEST_ASSERT_TRUE(same(c, v05()));
}

void test_record_rejects_every_single_bit_error() {
  uint8_t rec[kRecordLen];
  pack_record(v05(), rec);
  for (size_t i = 0; i < kRecordLen; i++) {
    for (int b = 0; b < 8; b++) {
      uint8_t bad[kRecordLen];
      memcpy(bad, rec, sizeof(bad));
      bad[i] ^= (uint8_t)(1u << b);
      Config c;
      TEST_ASSERT_FALSE(unpack_record(bad, kRecordLen, c));
    }
  }
}

void test_record_rejects_wrong_length_blank_and_invalid_table() {
  uint8_t rec[kRecordLen + 1] = {0};
  pack_record(v05(), rec);
  Config c;
  TEST_ASSERT_FALSE(unpack_record(rec, kRecordLen - 1, c));
  TEST_ASSERT_FALSE(unpack_record(rec, kRecordLen + 1, c));
  TEST_ASSERT_FALSE(unpack_record(rec, 0, c));

  uint8_t blank[kRecordLen];
  memset(blank, 0xFF, sizeof(blank));                       // erased flash
  TEST_ASSERT_FALSE(unpack_record(blank, kRecordLen, c));
  memset(blank, 0x00, sizeof(blank));
  TEST_ASSERT_FALSE(unpack_record(blank, kRecordLen, c));

  // A record with a correct CRC but a table over the limits is not used.
  Config over = v05();
  over.window_ns[3] = 46000;
  pack_record(over, rec);
  TEST_ASSERT_FALSE(unpack_record(rec, kRecordLen, c));
}

// --- GET reply ---------------------------------------------------------------

void test_reply_layout_with_stored_record() {
  State s;
  s.active = v05();
  s.applied = true;
  s.stored_valid = true;
  s.stored = v05();
  s.build_default.mode = 0;
  const uint16_t d[4] = {4200, 5500, 12700, 22500};
  for (int k = 0; k < 4; k++) s.build_default.window_ns[k] = d[k];

  uint8_t out[kReplyLen];
  pack_reply(s, 0, out);
  TEST_ASSERT_EQUAL(22, kReplyLen);
  TEST_ASSERT_EQUAL(24, kReplyReadLen);
  TEST_ASSERT_EQUAL(0, out[0]);                              // status
  const uint8_t *p = out + 1;
  TEST_ASSERT_EQUAL(kReplyFormat, p[0]);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid | kFlagMatchStored, p[1]);
  TEST_ASSERT_EQUAL(1, p[2]);
  TEST_ASSERT_EQUAL_UINT16(7700,  get16(p + 3));
  TEST_ASSERT_EQUAL_UINT16(9900,  get16(p + 5));
  TEST_ASSERT_EQUAL_UINT16(16100, get16(p + 7));
  TEST_ASSERT_EQUAL_UINT16(11300, get16(p + 9));
  TEST_ASSERT_EQUAL(1, p[11]);
  TEST_ASSERT_EQUAL_UINT16(7700,  get16(p + 12));
  TEST_ASSERT_EQUAL_UINT16(11300, get16(p + 18));
  TEST_ASSERT_EQUAL_HEX8(crc8(out, kReplyLen - 1), out[kReplyLen - 1]);
}

void test_reply_without_record_and_flag_cases() {
  State s;                                                   // nothing stored
  s.build_default = v05();
  s.active = v05();
  s.applied = true;
  uint8_t out[kReplyLen];
  pack_reply(s, 0, out);
  const uint8_t *p = out + 1;
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagMatchDefault, p[1]);
  TEST_ASSERT_EQUAL_HEX8(kNoStoredMode, p[11]);
  for (int i = 12; i < 20; i++) TEST_ASSERT_EQUAL(0, p[i]);

  // RAM-only change on top of a stored record: matches neither.
  s.stored_valid = true;
  s.stored = v05();
  s.active.window_ns[0] = 8000;
  s.applied = false;
  s.store_failed = true;
  TEST_ASSERT_EQUAL_HEX8(kFlagStoredValid | kFlagStoreFailed, flags_of(s));
}

// --- protocol table ----------------------------------------------------------

void test_opcodes_lengths_and_version() {
  TEST_ASSERT_EQUAL_HEX8(0x04, CMD_ID_HOLD_SINGLE_LED);
  TEST_ASSERT_EQUAL_HEX8(0x05, CMD_ID_SET_BANK_WINDOWS);
  TEST_ASSERT_EQUAL_HEX8(0x06, CMD_ID_GET_BANK_WINDOWS);
  TEST_ASSERT_EQUAL(kSetPayloadLen, PAYLOAD_SIZE_UMAP.at(CMD_ID_SET_BANK_WINDOWS));
  TEST_ASSERT_EQUAL(kQueryLen, PAYLOAD_SIZE_UMAP.at(CMD_ID_GET_BANK_WINDOWS) + HEADER_SIZE);
  TEST_ASSERT_EQUAL(5, PAYLOAD_SIZE_UMAP.at(CMD_ID_HOLD_SINGLE_LED) + HEADER_SIZE);
  for (uint8_t c : {(uint8_t)CMD_ID_HOLD_SINGLE_LED, (uint8_t)CMD_ID_SET_BANK_WINDOWS,
                    (uint8_t)CMD_ID_GET_BANK_WINDOWS})
    TEST_ASSERT_EQUAL(CMD_PROTOCOL_V3, command_protocol_version(c));
}

void test_none_of_the_new_commands_counts_as_content() {
  // Content commands trigger flash work (boot-flag retire); a hold must not.
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_HOLD_SINGLE_LED));
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_SET_BANK_WINDOWS));
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_GET_BANK_WINDOWS));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_crc16_check_value);
  RUN_TEST(test_crc8_check_value);
  RUN_TEST(test_set_apply_and_store_parse);
  RUN_TEST(test_set_bytes_are_little_endian);
  RUN_TEST(test_set_rejects_bad_action_mode_and_windows);
  RUN_TEST(test_set_erase_ignores_the_rest);
  RUN_TEST(test_set_check_byte_guards_every_action);
  RUN_TEST(test_record_round_trip);
  RUN_TEST(test_record_rejects_every_single_bit_error);
  RUN_TEST(test_record_rejects_wrong_length_blank_and_invalid_table);
  RUN_TEST(test_reply_layout_with_stored_record);
  RUN_TEST(test_reply_without_record_and_flag_cases);
  RUN_TEST(test_opcodes_lengths_and_version);
  RUN_TEST(test_none_of_the_new_commands_counts_as_content);
  return UNITY_END();
}
