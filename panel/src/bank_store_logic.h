#ifndef BANK_STORE_LOGIC_H
#define BANK_STORE_LOGIC_H

#include <stddef.h>
#include <stdint.h>

#include "bank_logic.h"

// Arduino-free logic for the stored scan configuration (scan mode + the
// bank-window table) and the two v3 commands that set and read it. Shared by
// the firmware (bank_store.cpp) and the host unit tests
// (test/test_bank_store_logic/): keep it free of Arduino, pico-sdk and Eigen.
//
// The scan configuration is per panel: which LEDs a panel carries decides its
// window table. It used to be fixed at build time (BANK_WINDOWS_NS and
// SCAN_BANK_WINDOWS_DEFAULT); a stored record now overrides the build default,
// so one firmware image serves panels with different tables. The record lives
// in the panel's LittleFS region, which a firmware update (ISP or USB) leaves
// alone.
//
// WIRE PROTOCOL (the controller side must match).
//
//   SET_BANK_WINDOWS  0x05, v3 header, 11-byte payload (13 bytes in all):
//     [0]     action   0 = apply now, do not store (lost at the next reboot)
//                      1 = apply now and store
//                      2 = erase the stored record and return to the build
//                          default now (bytes 1..9 are ignored)
//     [1]     mode     0 = legacy scan, 1 = bank windows
//     [2..9]  window   4 x uint16 little-endian, ns at duty 255 and the
//                      3.0 us base: bank 0 (violet), 1 (blue), 2 (green),
//                      3 (yellow-orange). Limits: bank_logic.h (one window at
//                      most 45000, the four together at most 48000).
//     [10]    check    CRC-8/AUTOSAR over payload bytes 0..9. The message
//                      parity bit alone would let a two-bit error turn a
//                      store into an erase; this command changes flash, so it
//                      carries its own check. Required for every action.
//     Reply: the normal 3-byte confirmation. A payload that fails the checks
//     changes nothing and shows the PE05 glyph. Read the result back with
//     GET_BANK_WINDOWS; the confirmation alone does not prove it was applied.
//     Storing writes flash: the panel does not answer for up to about 200 ms
//     after action 1 or 2 (about 1 s the first time on a panel whose
//     filesystem was never formatted), and its display blinks once. Send
//     nothing to that panel in that time. (Storing the table that is already
//     stored writes nothing.) The new record replaces the old one in one
//     step: a power loss during a store leaves the old record or the new one.
//     A stored record outlives firmware updates in both directions: erase it
//     (action 2) to get a panel back to its build default.
//
//   GET_BANK_WINDOWS  0x06, v3 header, 3 reserved bytes (5 bytes in all).
//     Reply: driven on the controller's NEXT transaction on this panel, like
//     the 0x02 diagnostics reply and with the same length:
//     [status(1)] [payload(20)] [crc8] = 22 bytes; clock 24. CRC-8/AUTOSAR
//     over status + payload; status 0 = OK. The controller rules of the 0x02
//     query apply (diag_logic.h): 2 MHz or less, query and read back to back.
//     Payload, format 1:
//       [0]      format = kReplyFormat
//       [1]      flags  bit 0 the scan runs the active configuration
//                       bit 1 a valid stored record exists
//                       bit 2 active configuration == stored record
//                       bit 3 active configuration == build default
//                       bit 4 the last store or erase failed; what the
//                             flash holds is then not known for certain
//       [2]      active mode (0 legacy, 1 bank windows)
//       [3..10]  active windows, 4 x uint16 little-endian, ns
//       [11]     stored mode, kNoStoredMode (0xFF) if there is no record
//       [12..19] stored windows, 0 if there is no record
//     Answered while an error glyph is showing.
namespace BankStore {

constexpr size_t  kSetPayloadLen   = 11;
constexpr size_t  kSetCheckedLen   = 10;   // bytes covered by the check byte
constexpr size_t  kQueryLen        = 5;
constexpr uint8_t kReplyFormat     = 1;
constexpr size_t  kReplyPayloadLen = 20;
constexpr size_t  kReplyLen        = 1 + kReplyPayloadLen + 1;
constexpr size_t  kReplyReadLen    = kReplyLen + 2;
constexpr uint8_t kNoStoredMode    = 0xFF;

constexpr uint8_t kActionApply = 0;
constexpr uint8_t kActionStore = 1;
constexpr uint8_t kActionErase = 2;

constexpr uint8_t kFlagApplied      = 1u << 0;
constexpr uint8_t kFlagStoredValid  = 1u << 1;
constexpr uint8_t kFlagMatchStored  = 1u << 2;
constexpr uint8_t kFlagMatchDefault = 1u << 3;
constexpr uint8_t kFlagStoreFailed  = 1u << 4;

// A scan configuration as it travels and as it is stored.
struct Config {
  uint8_t  mode = 0;                       // 0 legacy, 1 bank windows
  uint16_t window_ns[Bank::kNumBanks] = {0, 0, 0, 0};
};

inline bool same(const Config &a, const Config &b) {
  if (a.mode != b.mode) return false;
  for (int k = 0; k < Bank::kNumBanks; k++)
    if (a.window_ns[k] != b.window_ns[k]) return false;
  return true;
}

inline uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

// Mode and window limits. A legacy-mode configuration still carries a table
// (it is what bank windows would use), so the table is checked in both modes.
inline bool valid(const Config &c) {
  return c.mode <= 1 && Bank::check_windows(c.window_ns) == Bank::WindowCheck::Ok;
}

// CRC-8/AUTOSAR (poly 0x2F, init 0xFF, xorout 0xFF), as in every panel reply.
inline uint8_t crc8(const uint8_t *d, size_t n) {
  uint8_t c = 0xFF;
  for (size_t i = 0; i < n; ++i) {
    c ^= d[i];
    for (int b = 0; b < 8; ++b)
      c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x2F) : (uint8_t)(c << 1);
  }
  return c ^ 0xFF;
}

// Parse a SET payload (kSetPayloadLen bytes). Returns false if the check byte
// is wrong, the action is unknown or, for actions 0 and 1, the configuration
// fails valid(). `cfg` is untouched for erase and on false.
inline bool parse_set(const uint8_t *payload, uint8_t &action, Config &cfg) {
  if (crc8(payload, kSetCheckedLen) != payload[kSetCheckedLen]) return false;
  action = payload[0];
  if (action == kActionErase) return true;
  if (action != kActionApply && action != kActionStore) return false;
  Config c;
  c.mode = payload[1];
  for (int k = 0; k < Bank::kNumBanks; k++) c.window_ns[k] = get16(payload + 2 + 2 * k);
  if (!valid(c)) return false;
  cfg = c;
  return true;
}

// ---- Stored record ---------------------------------------------------------
// 16 bytes: 'B' 'W', version, mode, 4 x uint16 LE, 2 reserved (0), CRC-16.
constexpr size_t  kRecordLen     = 16;
constexpr uint8_t kRecordVersion = 1;

// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). Check value 0x29B1.
inline uint16_t crc16(const uint8_t *d, size_t n) {
  uint16_t c = 0xFFFF;
  for (size_t i = 0; i < n; ++i) {
    c ^= (uint16_t)(d[i] << 8);
    for (int b = 0; b < 8; ++b)
      c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  }
  return c;
}

inline void pack_record(const Config &c, uint8_t out[kRecordLen]) {
  out[0] = 'B'; out[1] = 'W'; out[2] = kRecordVersion; out[3] = c.mode;
  for (int k = 0; k < Bank::kNumBanks; k++) put16(out + 4 + 2 * k, c.window_ns[k]);
  out[12] = 0; out[13] = 0;
  put16(out + 14, crc16(out, 14));
}

// False for a wrong length, tag, version or CRC, or a configuration that
// fails valid() (so a record from a build with looser limits is not used).
inline bool unpack_record(const uint8_t *in, size_t len, Config &cfg) {
  if (len != kRecordLen) return false;
  if (in[0] != 'B' || in[1] != 'W' || in[2] != kRecordVersion) return false;
  if (get16(in + 14) != crc16(in, 14)) return false;
  Config c;
  c.mode = in[3];
  for (int k = 0; k < Bank::kNumBanks; k++) c.window_ns[k] = get16(in + 4 + 2 * k);
  if (!valid(c)) return false;
  cfg = c;
  return true;
}

// ---- GET reply -------------------------------------------------------------
struct State {
  Config active;                 // what was last requested of the scan
  bool   applied      = false;   // the scan has picked it up
  bool   stored_valid = false;
  Config stored;
  Config build_default;
  bool   store_failed = false;
};

inline uint8_t flags_of(const State &s) {
  uint8_t f = 0;
  if (s.applied) f |= kFlagApplied;
  if (s.stored_valid) f |= kFlagStoredValid;
  if (s.stored_valid && same(s.active, s.stored)) f |= kFlagMatchStored;
  if (same(s.active, s.build_default)) f |= kFlagMatchDefault;
  if (s.store_failed) f |= kFlagStoreFailed;
  return f;
}

// Build the full reply [status][payload][crc8] into out[kReplyLen].
inline void pack_reply(const State &s, uint8_t status, uint8_t *out) {
  out[0] = status;
  uint8_t *p = out + 1;
  p[0] = kReplyFormat;
  p[1] = flags_of(s);
  p[2] = s.active.mode;
  for (int k = 0; k < Bank::kNumBanks; k++) put16(p + 3 + 2 * k, s.active.window_ns[k]);
  p[11] = s.stored_valid ? s.stored.mode : kNoStoredMode;
  for (int k = 0; k < Bank::kNumBanks; k++)
    put16(p + 12 + 2 * k, s.stored_valid ? s.stored.window_ns[k] : (uint16_t)0);
  out[kReplyLen - 1] = crc8(out, kReplyLen - 1);
}

}  // namespace BankStore

#endif
