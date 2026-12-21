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

// --- Triggered table ---------------------------------------------------------

static void raw_payload(uint8_t cmd, uint8_t *p, uint8_t action, uint8_t b1,
                        const uint8_t body[8]) {
  p[0] = action; p[1] = b1;
  memcpy(p + 2, body, 8);
  p[10] = set_check(cmd, p);
}

static void trig_payload(uint8_t *p, uint8_t action, uint8_t b1,
                         uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
  uint8_t body[8];
  put16(body, a); put16(body + 2, b); put16(body + 4, c); put16(body + 6, d);
  raw_payload(kCmdSetTrig, p, action, b1, body);
}

void test_trig_derived_is_a_third_rounded() {
  const uint16_t std_ns[4] = {4200, 5500, 12700, 22500};
  uint16_t t[4];
  derive_trig(std_ns, 1.0f / 3.0f, t);
  const uint16_t want[4] = {1400, 1833, 4233, 7500};
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want, t, 4);
  const uint16_t edge[4] = {0, 1, 2, 45000};       // a bank that is on never reads 0
  derive_trig(edge, 1.0f / 3.0f, t);
  const uint16_t want2[4] = {0, 1, 1, 15000};
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want2, t, 4);
  // The longest standard table derives to no more than the Triggered limit.
  const uint16_t longest[4] = {12000, 12000, 12000, 12000};
  derive_trig(longest, 1.0f / 3.0f, t);
  TEST_ASSERT_EQUAL(Bank::WindowCheck::Ok, Bank::check_trig_windows(t));
}

void test_trig_set_parse_and_rejects() {
  uint8_t p[kSetPayloadLen];
  uint8_t action = 99;
  uint16_t w[4] = {1, 2, 3, 4};
  uint8_t tf = 0x77;
  trig_payload(p, kActionStore, 0, 3000, 0, 5000, 4000);    // one bank skipped
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL(kActionStore, action);
  const uint16_t want[4] = {3000, 0, 5000, 4000};
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want, w, 4);
  TEST_ASSERT_EQUAL_HEX8(0, tf);                            // falling edge

  trig_payload(p, kActionApply, 0, 45000, 0, 0, 0);         // one bank may take a whole row
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionStore, 0, 3000, 0, 5000, 4000);
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));

  trig_payload(p, kActionStore, kTrigRising, 3000, 0, 5000, 4000);   // rising edge
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, tf);
  trig_payload(p, kActionApply, kTrigLate, 3000, 0, 5000, 4000);     // late rows, falling edge
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL_HEX8(kTrigLate, tf);
  trig_payload(p, kActionApply, kTrigRising | kTrigLate, 3000, 0, 5000, 4000);
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL_HEX8(kTrigRising | kTrigLate, tf);
  // the late flag is for the session only: it cannot be stored
  trig_payload(p, kActionStore, kTrigLate, 3000, 0, 5000, 4000);
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionStore, kTrigRising | kTrigLate, 3000, 0, 5000, 4000);
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL_HEX8(kTrigRising | kTrigLate, tf);      // untouched by rejects
  trig_payload(p, kActionStore, kTrigRising, 3000, 0, 5000, 4000);
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  for (int bit = 2; bit < 8; bit++) {                       // reserved flag bits
    trig_payload(p, kActionApply, (uint8_t)(1u << bit), 3000, 0, 5000, 4000);
    TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
    trig_payload(p, kActionApply, (uint8_t)((1u << bit) | kTrigRising), 3000, 0, 5000, 4000);
    TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  }
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, tf);                  // untouched by rejects
  trig_payload(p, kActionApply, 0, 45001, 0, 0, 0);         // one window too long
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionApply, 0, 12000, 12000, 12000, 12001);   // total over 48 us
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionApply, 0, 12000, 12000, 12000, 12000);   // the longest legal table
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionStore, 0, 3000, 0, 5000, 4000);
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
  trig_payload(p, 3, 0, 3000, 0, 5000, 4000);               // unknown action
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  trig_payload(p, kActionStore, 0, 3000, 0, 5000, 4000);
  p[10] ^= 0x01;                                            // bad check byte
  TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want, w, 4);               // untouched by rejects

  tf = 0x5A;
  trig_payload(p, kActionErase, 0x55, 60000, 60000, 60000, 60000);
  TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));           // erase ignores the rest
  TEST_ASSERT_EQUAL(kActionErase, action);
  TEST_ASSERT_EQUAL_UINT16_ARRAY(want, w, 4);               // and reports no table
  TEST_ASSERT_EQUAL_HEX8(0x5A, tf);                         // nor an edge
}

void test_set_payloads_do_not_cross_between_commands() {
  // 0x05, 0x07 and 0x08 have the same length. A payload made for one must
  // not pass as another (bit errors in the command id), store or erase.
  uint8_t p[kSetPayloadLen];
  uint8_t action;
  Config c;
  uint16_t w[4];
  uint8_t tf;
  Info info;
  for (uint8_t act : {kActionStore, kActionErase}) {
    trig_payload(p, act, 0, 3000, 0, 5000, 4000);
    TEST_ASSERT_TRUE(parse_set_trig(p, action, w, tf));
    TEST_ASSERT_FALSE(parse_set(p, action, c));
    TEST_ASSERT_FALSE(parse_set_info(p, action, info));

    const uint8_t body[8] = {5, 0, 0x78, 0x56, 0x34, 0x12, 0x79, 0x26};
    raw_payload(kCmdSetInfo, p, act, 0, body);
    TEST_ASSERT_TRUE(parse_set_info(p, action, info));
    TEST_ASSERT_FALSE(parse_set(p, action, c));
    TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));

    set_payload(p, act, 0, 3000, 0, 5000, 4000);             // a 0x05 payload
    TEST_ASSERT_TRUE(parse_set(p, action, c));
    TEST_ASSERT_FALSE(parse_set_trig(p, action, w, tf));
    TEST_ASSERT_FALSE(parse_set_info(p, action, info));
  }
  TEST_ASSERT_EQUAL_HEX8(CMD_ID_SET_TRIG_WINDOWS, kCmdSetTrig);
  TEST_ASSERT_EQUAL_HEX8(CMD_ID_SET_PANEL_INFO, kCmdSetInfo);
  // Fixed bytes, worked out by hand outside this code base.
  trig_payload(p, kActionStore, 0, 3000, 3500, 5000, 0);
  TEST_ASSERT_EQUAL_HEX8(0x0D, p[10]);
}

void test_trig_record_round_trip_and_is_not_a_std_record() {
  const uint16_t w[4] = {3000, 0, 5000, 4000};
  uint8_t rec[kRecordLen];
  pack_trig_record(w, 0, rec);
  uint16_t back[4] = {9, 9, 9, 9};
  uint8_t bf = 0x77;
  TEST_ASSERT_TRUE(unpack_trig_record(rec, kRecordLen, back, bf));
  TEST_ASSERT_EQUAL_UINT16_ARRAY(w, back, 4);
  TEST_ASSERT_EQUAL_HEX8(0, bf);
  Config c;
  TEST_ASSERT_FALSE(unpack_record(rec, kRecordLen, c));     // tags keep the files apart
  Info i;
  TEST_ASSERT_FALSE(unpack_info_record(rec, kRecordLen, i));
  for (size_t bit = 0; bit < kRecordLen * 8; bit++) {
    uint8_t bad[kRecordLen];
    memcpy(bad, rec, kRecordLen);
    bad[bit / 8] ^= (uint8_t)(1u << (bit % 8));
    TEST_ASSERT_FALSE(unpack_trig_record(bad, kRecordLen, back, bf));
  }
  TEST_ASSERT_FALSE(unpack_trig_record(rec, kRecordLen - 1, back, bf));
  const uint16_t too_long[4] = {12000, 12000, 12000, 12001};   // a record from looser limits
  pack_trig_record(too_long, 0, rec);
  TEST_ASSERT_FALSE(unpack_trig_record(rec, kRecordLen, back, bf));
}

// Re-seal a record after a test edits its bytes.
static void reseal(uint8_t rec[kRecordLen]) { put16(rec + 14, crc16(rec, 14)); }

void test_trig_record_carries_the_trigger_edge() {
  const uint16_t w[4] = {3000, 0, 5000, 4000};
  uint8_t rec[kRecordLen];
  uint16_t back[4];
  uint8_t bf = 0x77;
  pack_trig_record(w, kTrigRising, rec);
  TEST_ASSERT_EQUAL_HEX8(2, rec[2]);                        // version 2
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, rec[3]);
  TEST_ASSERT_TRUE(unpack_trig_record(rec, kRecordLen, back, bf));
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, bf);
  TEST_ASSERT_EQUAL_UINT16_ARRAY(w, back, 4);
  // The two edges are different records, so a store of the other edge writes.
  uint8_t rec_fall[kRecordLen];
  pack_trig_record(w, 0, rec_fall);
  TEST_ASSERT_NOT_EQUAL(0, memcmp(rec, rec_fall, kRecordLen));

  // A reserved flag bit in a sealed record: not accepted. That includes the
  // late flag (bit 1), which is for the session only.
  for (int bit = 1; bit < 8; bit++) {
    pack_trig_record(w, (uint8_t)(1u << bit), rec);
    bf = 0x77;
    TEST_ASSERT_FALSE(unpack_trig_record(rec, kRecordLen, back, bf));
    TEST_ASSERT_EQUAL_HEX8(0x77, bf);
  }

  // A falling-edge table is the version 1 record of the firmware from before
  // the edge could be set, byte for byte (bytes worked out outside this code
  // base), so that firmware reads it after a downgrade and a store of an
  // unchanged table writes nothing.
  pack_trig_record(w, 0, rec);
  const uint8_t v1[kRecordLen] = {0x54, 0x57, 0x01, 0x00, 0xB8, 0x0B, 0x00, 0x00,
                                  0x88, 0x13, 0xA0, 0x0F, 0x00, 0x00, 0x6C, 0xCE};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(v1, rec, kRecordLen);
  TEST_ASSERT_TRUE(unpack_trig_record(rec, kRecordLen, back, bf));
  TEST_ASSERT_EQUAL_HEX8(0, bf);
  // Version 1 never checked its reserved byte: still the falling edge.
  rec[3] = 0xFF;
  reseal(rec);
  TEST_ASSERT_TRUE(unpack_trig_record(rec, kRecordLen, back, bf));
  TEST_ASSERT_EQUAL_HEX8(0, bf);
  // An unknown version is no record.
  rec[2] = 3; rec[3] = 0;
  reseal(rec);
  TEST_ASSERT_FALSE(unpack_trig_record(rec, kRecordLen, back, bf));
  rec[2] = 0;
  reseal(rec);
  TEST_ASSERT_FALSE(unpack_trig_record(rec, kRecordLen, back, bf));
}

void test_trig_reply_layout_and_flags() {
  TrigState s;
  s.set = true;
  const uint16_t a[4] = {3000, 0, 5000, 4000};
  memcpy(s.active, a, sizeof(a));
  s.applied = true;
  s.stored_valid = true;
  memcpy(s.stored, a, sizeof(a));
  uint8_t out[kReplyLen];
  pack_trig_reply(s, 0, out);
  TEST_ASSERT_EQUAL_HEX8(0, out[0]);
  TEST_ASSERT_EQUAL_HEX8(kFormatTrig, out[1]);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid | kFlagMatchStored, out[2]);
  TEST_ASSERT_EQUAL_HEX8(0, out[3]);
  TEST_ASSERT_EQUAL_UINT16(3000, get16(out + 4));
  TEST_ASSERT_EQUAL_UINT16(4000, get16(out + 10));
  TEST_ASSERT_EQUAL_HEX8(0, out[12]);
  TEST_ASSERT_EQUAL_UINT16(5000, get16(out + 17));
  TEST_ASSERT_EQUAL_HEX8(crc8(out, kReplyLen - 1), out[kReplyLen - 1]);

  TrigState d;                      // nothing set, nothing stored: derived
  const uint16_t dv[4] = {1400, 1833, 4233, 7500};
  memcpy(d.active, dv, sizeof(dv));
  d.applied = true;
  pack_trig_reply(d, 0, out);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagDerived, out[2]);
  TEST_ASSERT_EQUAL_UINT16(1833, get16(out + 6));
  TEST_ASSERT_EQUAL_HEX8(kNoStoredMode, out[12]);
  TEST_ASSERT_EQUAL_UINT16(0, get16(out + 13));

  s.active[0] = 3100;               // set for the session, differs from stored
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid, trig_flags_of(s));

  // Trigger edge: reported for the active and the stored configuration, and
  // "equals the stored one" needs the same edge as well as the same table.
  s.active[0] = 3000;
  s.flags = kTrigRising;            // rising for the session, stored falling
  pack_trig_reply(s, 0, out);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid, out[2]);
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, out[3]);
  TEST_ASSERT_EQUAL_HEX8(0, out[12]);
  s.stored_flags = kTrigRising;     // stored rising too
  pack_trig_reply(s, 0, out);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid | kFlagMatchStored, out[2]);
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, out[3]);
  TEST_ASSERT_EQUAL_HEX8(kTrigRising, out[12]);
  TEST_ASSERT_EQUAL_HEX8(crc8(out, kReplyLen - 1), out[kReplyLen - 1]);
  s.flags = 0;                      // falling for the session, stored rising
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid, trig_flags_of(s));
  s.stored_flags = 0;
  s.active[0] = 3100;
  s.set = false;                    // erased in RAM while a record exists
  s.store_failed = true;
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid | kFlagDerived | kFlagStoreFailed,
                         trig_flags_of(s));
}

// --- Panel info and the configuration checksum --------------------------------

void test_info_set_parse_record_and_reply() {
  const uint8_t body[8] = {0x05, 0x00, 0x78, 0x56, 0x34, 0x12, 0x4A, 0x26};
  uint8_t p[kSetPayloadLen];
  uint8_t action = 99;
  Info info;
  raw_payload(kCmdSetInfo, p, kActionStore, 0, body);
  TEST_ASSERT_TRUE(parse_set_info(p, action, info));
  TEST_ASSERT_EQUAL(kActionStore, action);
  TEST_ASSERT_EQUAL_UINT16(5, info.type);
  TEST_ASSERT_EQUAL_HEX32(0x12345678, info.serial);
  TEST_ASSERT_EQUAL_UINT16(0x264A, info.date);

  raw_payload(kCmdSetInfo, p, kActionApply, 0, body);                    // no "session only" label
  TEST_ASSERT_FALSE(parse_set_info(p, action, info));
  raw_payload(kCmdSetInfo, p, kActionStore, 1, body);                    // reserved byte set
  TEST_ASSERT_FALSE(parse_set_info(p, action, info));
  raw_payload(kCmdSetInfo, p, kActionStore, 0, body);
  p[10] ^= 0x80;
  TEST_ASSERT_FALSE(parse_set_info(p, action, info));
  raw_payload(kCmdSetInfo, p, kActionErase, 7, body);
  TEST_ASSERT_TRUE(parse_set_info(p, action, info));
  TEST_ASSERT_EQUAL(kActionErase, action);

  uint8_t rec[kRecordLen];
  pack_info_record(info, rec);
  Info back;
  TEST_ASSERT_TRUE(unpack_info_record(rec, kRecordLen, back));
  TEST_ASSERT_TRUE(same(info, back));
  for (size_t bit = 0; bit < kRecordLen * 8; bit++) {
    uint8_t bad[kRecordLen];
    memcpy(bad, rec, kRecordLen);
    bad[bit / 8] ^= (uint8_t)(1u << (bit % 8));
    TEST_ASSERT_FALSE(unpack_info_record(bad, kRecordLen, back));
  }

  const uint8_t chip[kChipIdLen] = {0x1C, 0x8D, 0x27, 0x44, 0x3D, 0xD6, 0x02, 0x0A};
  uint8_t out[kReplyLen];
  pack_info_reply(chip, true, true, info, false, 0xBEEF, 0, out);
  TEST_ASSERT_EQUAL_HEX8(kFormatInfo, out[1]);
  TEST_ASSERT_EQUAL_HEX8(kFlagApplied | kFlagStoredValid, out[2]);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(chip, out + 3, kChipIdLen);
  TEST_ASSERT_EQUAL_UINT16(5, get16(out + 11));
  TEST_ASSERT_EQUAL_HEX32(0x12345678, get32(out + 13));
  TEST_ASSERT_EQUAL_UINT16(0x264A, get16(out + 17));
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, get16(out + 19));
  TEST_ASSERT_EQUAL_HEX8(crc8(out, kReplyLen - 1), out[kReplyLen - 1]);

  pack_info_reply(chip, false, false, info, true, 0xBEEF, 0, out);  // no record: label reads 0
  TEST_ASSERT_EQUAL_HEX8(kFlagStoreFailed, out[2]);
  TEST_ASSERT_EQUAL_UINT16(0, get16(out + 11));
  TEST_ASSERT_EQUAL_HEX32(0, get32(out + 13));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(chip, out + 3, kChipIdLen);
}

void test_config_crc_covers_mode_and_both_tables() {
  const uint16_t a[4] = {7700, 9900, 16100, 11300};
  uint16_t t[4];
  derive_trig(a, 1.0f / 3.0f, t);
  uint16_t base = config_crc(1, a, false, t);
  // Fixed value, worked out outside this code base, so a host implementation
  // can be checked against it: mode 1, the table above, derived Triggered
  // table 2567, 3300, 5367, 3767.
  TEST_ASSERT_EQUAL_HEX16(0x5790, base);
  TEST_ASSERT_NOT_EQUAL(base, config_crc(0, a, false, t));
  TEST_ASSERT_NOT_EQUAL(base, config_crc(1, a, true, t));   // set or derived differ
  uint16_t a2[4] = {7700, 9900, 16100, 11301};
  TEST_ASSERT_NOT_EQUAL(base, config_crc(1, a2, false, t));
  uint16_t t2[4] = {t[0], t[1], t[2], 0};
  TEST_ASSERT_NOT_EQUAL(base, config_crc(1, a, false, t2));
  // The trigger edge is part of it; the falling edge leaves the value as it
  // was before the edge could be set.
  TEST_ASSERT_EQUAL_HEX16(base, config_crc(1, a, false, t, 0));
  uint16_t set_fall = config_crc(1, a, true, t, 0);
  uint16_t set_rise = config_crc(1, a, true, t, kTrigRising);
  TEST_ASSERT_EQUAL_HEX16(0xBCB3, set_fall);                // fixed value, as above
  TEST_ASSERT_EQUAL_HEX16(config_crc(1, a, true, t), set_fall);
  TEST_ASSERT_NOT_EQUAL(set_fall, set_rise);
  TEST_ASSERT_NOT_EQUAL(base, set_rise);
  // Fixed value for a host: the same tables, table set, rising edge
  // (Triggered state byte 0x03).
  TEST_ASSERT_EQUAL_HEX16(0x7AD4, set_rise);
  // The late flag is part of it too (state byte 0x05, and 0x07 with the
  // rising edge): four different values for the four flag settings.
  uint16_t set_late = config_crc(1, a, true, t, kTrigLate);
  uint16_t set_both = config_crc(1, a, true, t, kTrigRising | kTrigLate);
  TEST_ASSERT_NOT_EQUAL(set_fall, set_late);
  TEST_ASSERT_NOT_EQUAL(set_rise, set_late);
  TEST_ASSERT_NOT_EQUAL(set_fall, set_both);
  TEST_ASSERT_NOT_EQUAL(set_rise, set_both);
  TEST_ASSERT_NOT_EQUAL(set_late, set_both);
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
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_SET_TRIG_WINDOWS));
  TEST_ASSERT_FALSE(Isp::retires_boot_indicator(CMD_ID_SET_PANEL_INFO));
}

void test_trig_and_info_opcodes() {
  TEST_ASSERT_EQUAL_HEX8(0x07, CMD_ID_SET_TRIG_WINDOWS);
  TEST_ASSERT_EQUAL_HEX8(0x08, CMD_ID_SET_PANEL_INFO);
  TEST_ASSERT_EQUAL(kSetPayloadLen, PAYLOAD_SIZE_UMAP.at(CMD_ID_SET_TRIG_WINDOWS));
  TEST_ASSERT_EQUAL(kSetPayloadLen, PAYLOAD_SIZE_UMAP.at(CMD_ID_SET_PANEL_INFO));
  TEST_ASSERT_EQUAL(CMD_PROTOCOL_V3, command_protocol_version(CMD_ID_SET_TRIG_WINDOWS));
  TEST_ASSERT_EQUAL(CMD_PROTOCOL_V3, command_protocol_version(CMD_ID_SET_PANEL_INFO));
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
  RUN_TEST(test_trig_derived_is_a_third_rounded);
  RUN_TEST(test_trig_set_parse_and_rejects);
  RUN_TEST(test_trig_record_carries_the_trigger_edge);
  RUN_TEST(test_set_payloads_do_not_cross_between_commands);
  RUN_TEST(test_trig_record_round_trip_and_is_not_a_std_record);
  RUN_TEST(test_trig_reply_layout_and_flags);
  RUN_TEST(test_info_set_parse_record_and_reply);
  RUN_TEST(test_config_crc_covers_mode_and_both_tables);
  RUN_TEST(test_opcodes_lengths_and_version);
  RUN_TEST(test_trig_and_info_opcodes);
  RUN_TEST(test_none_of_the_new_commands_counts_as_content);
  return UNITY_END();
}
