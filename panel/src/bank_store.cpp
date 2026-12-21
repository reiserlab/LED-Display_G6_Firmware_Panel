#include "bank_store.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>
#include <pico/unique_id.h>

#include "constants.h"
#include "isp.h"
#include "panel_spi_custom.h"
#include "scan_config.h"
#if DIM_SCAN_TEST
#include "bcm.h"   // cycles_per_us
#endif

namespace {

using BankStore::kRecordLen;

// One stored record: a 16-byte file, written through a temporary file.
struct Slot {
  const char *file;
  const char *tmp;
  bool (*check)(const uint8_t *rec, size_t len);   // tag, version, CRC, limits
  bool    valid    = false;                // rec holds what the flash holds
  uint8_t rec[kRecordLen] = {};
  bool    failed   = false;                // the last store or erase failed
  uint8_t deferred = BankStore::kActionApply;   // kActionStore / kActionErase when due
  uint8_t deferred_rec[kRecordLen] = {};
};

bool check_std(const uint8_t *r, size_t n)  { BankStore::Config c; return BankStore::unpack_record(r, n, c); }
bool check_trig(const uint8_t *r, size_t n) { uint16_t w[Bank::kNumBanks]; return BankStore::unpack_trig_record(r, n, w); }
bool check_info(const uint8_t *r, size_t n) { BankStore::Info i; return BankStore::unpack_info_record(r, n, i); }

Slot std_slot_  {"/bankwin.bin",   "/bankwin.tmp",   check_std};
Slot trig_slot_ {"/trigwin.bin",   "/trigwin.tmp",   check_trig};
Slot info_slot_ {"/panelinfo.bin", "/panelinfo.tmp", check_info};
Slot *const slots_[] = {&std_slot_, &trig_slot_, &info_slot_};

uint8_t resp_buf_[BankStore::kReplyLen];
bool    resp_pending_ = false;

// Read and check the record in `path`. False if it is missing or not valid.
bool read_record(const Slot &s, const char *path, uint8_t out[kRecordLen]) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  uint8_t rec[kRecordLen + 1];
  size_t n = f.read(rec, sizeof(rec));      // one byte more, to see a long file
  f.close();
  if (!s.check(rec, n)) return false;
  memcpy(out, rec, kRecordLen);
  return true;
}

void load(Slot &s) { s.valid = read_record(s, s.file, s.rec); }

void defer(Slot &s, uint8_t action, const uint8_t *rec) {
  s.deferred = action;
  if (rec) memcpy(s.deferred_rec, rec, kRecordLen);
}

void service(Slot &s) {
  if (s.deferred == BankStore::kActionApply) return;
  uint8_t action = s.deferred;
  s.deferred = BankStore::kActionApply;

  if (action == BankStore::kActionErase) {
    // No mount means nothing was read at boot either, but it does not prove
    // the flash holds no record: report that as a failure. (An unformatted
    // region is not formatted just to erase from it.)
    s.failed = true;
    if (!Isp::fs_mount(false)) return;
    LittleFS.remove(s.tmp);
    if (!LittleFS.exists(s.file) || LittleFS.remove(s.file)) {
      s.valid  = false;
      s.failed = false;
    }
    return;
  }

  // Storing what is already stored: no flash write.
  if (s.valid && memcmp(s.rec, s.deferred_rec, kRecordLen) == 0) { s.failed = false; return; }

  // Write the new record beside the old one, check it, then rename it over
  // the old one (one atomic step in LittleFS): a power loss at any point
  // leaves the old record or the new one, never an empty file.
  s.failed = true;
  if (!Isp::fs_mount(true)) return;
  File f = LittleFS.open(s.tmp, "w");
  if (!f) return;
  size_t n = f.write(s.deferred_rec, kRecordLen);
  f.close();
  uint8_t back[kRecordLen];
  if (n != kRecordLen || !read_record(s, s.tmp, back)
      || memcmp(back, s.deferred_rec, kRecordLen) != 0) {
    LittleFS.remove(s.tmp);                 // old record untouched
    return;
  }
  if (!LittleFS.rename(s.tmp, s.file)) {
    LittleFS.remove(s.tmp);
    return;
  }
  // Report what the flash holds now, not what was sent.
  s.valid = read_record(s, s.file, back);
  if (s.valid) {
    memcpy(s.rec, back, kRecordLen);
    s.failed = memcmp(back, s.deferred_rec, kRecordLen) != 0;
  }
}

#if DIM_SCAN_TEST
// Test build: the last accepted 0x05 request was a dim unit table, so page 0
// of 0x06 reads that table back (handle_set, arm_reply). Core 0 only.
bool page0_dim_ = false;
#endif

void set_std(ScanConfig &s, const BankStore::Config &c) {
  s.mode = c.mode ? ScanMode::BankWindows : ScanMode::Legacy;
  for (int k = 0; k < Bank::kNumBanks; k++) s.window_ns[k] = c.window_ns[k];
}

BankStore::Config std_of(const ScanConfig &s) {
  BankStore::Config c;
  c.mode = (s.mode == ScanMode::BankWindows) ? 1 : 0;
  for (int k = 0; k < Bank::kNumBanks; k++) c.window_ns[k] = s.window_ns[k];
  return c;
}

// The Triggered windows the scan uses for `s`: its table, or the derived one.
void trig_of(const ScanConfig &s, uint16_t out[Bank::kNumBanks]) {
  if (s.trig_set) {
    for (int k = 0; k < Bank::kNumBanks; k++) out[k] = s.trig_ns[k];
  } else {
    BankStore::derive_trig(s.window_ns, BCM_TRIGGERED_BASE_ON_US / BCM_BASE_ON_US, out);
  }
}

bool apply(const ScanConfig &s) { return scan_config_request(s) == ScanConfigResult::Ok; }

}  // namespace

namespace BankStore {

void boot_load() {
  if (!Isp::fs_mount(false)) return;        // unformatted region: no records
  for (Slot *s : slots_) load(*s);
  if (!std_slot_.valid && !trig_slot_.valid) return;   // keep the build default
  ScanConfig cfg;                           // build default
  Config c;
  if (std_slot_.valid && unpack_record(std_slot_.rec, kRecordLen, c)) set_std(cfg, c);
  if (trig_slot_.valid && unpack_trig_record(trig_slot_.rec, kRecordLen, cfg.trig_ns))
    cfg.trig_set = true;
  apply(cfg);
}

bool handle_set(const uint8_t *payload) {
  uint8_t action;
  Config c;
  if (!parse_set(payload, action, c)) return false;
#if DIM_SCAN_TEST
  // Test build (dim_logic.h): a session-only request for scan mode 0 carries
  // the dim unit table. It changes nothing else: normal frames keep the scan
  // mode and window table they had. Refused: a table over the row budget or
  // with a reserved bit set, and a store of mode 0 (a dim table must never
  // replace a panel's stored record).
  if (action == kActionStore && c.mode == 0) return false;
  if (action == kActionApply && c.mode == 0) {
    if (!Dim::table_valid(c.window_ns, cycles_per_us)) return false;
    ScanConfig dim_cfg = scan_config_requested();
    for (int k = 0; k < Bank::kNumBanks; k++) dim_cfg.dim_ns[k] = c.window_ns[k];
    if (!apply(dim_cfg)) return false;      // scan request queue full
    page0_dim_ = true;                      // page 0 reads back this table
    return true;
  }
#endif
  ScanConfig cfg = scan_config_requested();   // keeps the Triggered table
  if (action == kActionErase) c = std_of(ScanConfig{});   // build default
  set_std(cfg, c);
#if DIM_SCAN_TEST
  // An erase also puts the dim unit table back to the build default.
  if (action == kActionErase) {
    for (int k = 0; k < Bank::kNumBanks; k++) cfg.dim_ns[k] = Dim::kDefaultUnitNs[k];
  }
#endif
  if (!apply(cfg)) return false;            // scan request queue full
#if DIM_SCAN_TEST
  page0_dim_ = false;                       // page 0 reads back the normal scan again
#endif
  if (action != kActionApply) {
    uint8_t rec[kRecordLen];
    pack_record(c, rec);
    defer(std_slot_, action, rec);
  }
  return true;
}

bool handle_set_trig(const uint8_t *payload) {
  uint8_t action;
  uint16_t w[Bank::kNumBanks] = {0, 0, 0, 0};
  if (!parse_set_trig(payload, action, w)) return false;
  ScanConfig cfg = scan_config_requested();   // keeps mode and standard table
  cfg.trig_set = (action != kActionErase);
  for (int k = 0; k < Bank::kNumBanks; k++) cfg.trig_ns[k] = w[k];
  if (!apply(cfg)) return false;
  if (action != kActionApply) {
    uint8_t rec[kRecordLen];
    pack_trig_record(w, rec);
    defer(trig_slot_, action, rec);
  }
  return true;
}

bool handle_set_info(const uint8_t *payload) {
  uint8_t action;
  Info info;
  if (!parse_set_info(payload, action, info)) return false;
  uint8_t rec[kRecordLen];
  pack_info_record(info, rec);
  defer(info_slot_, action, rec);
  return true;
}

bool deferred_pending() {
  for (Slot *s : slots_) if (s->deferred != kActionApply) return true;
  return false;
}

void service_deferred() {
  for (Slot *s : slots_) service(*s);
}

bool arm_reply(uint8_t page) {
  const ScanConfig &cfg = scan_config_requested();
  if (page == kPageStd) {
    State s;
    s.active        = std_of(cfg);
    s.applied       = scan_config_applied();
    s.stored_valid  = std_slot_.valid && unpack_record(std_slot_.rec, kRecordLen, s.stored);
    s.build_default = std_of(ScanConfig{});
    s.store_failed  = std_slot_.failed;
#if DIM_SCAN_TEST
    // After a dim-table request, page 0 reads back that table as "mode 0",
    // so the controller's set-and-check passes unchanged, with flag bit 6
    // set: mode 0 alone reads the same as the legacy scan, also on firmware
    // without the dim scan. The "matches stored / default" flags are about
    // the normal scan and are cleared.
    if (page0_dim_) {
      s.active.mode = 0;
      for (int k = 0; k < Bank::kNumBanks; k++) s.active.window_ns[k] = cfg.dim_ns[k];
    }
#endif
    pack_reply(s, 0, resp_buf_);
#if DIM_SCAN_TEST
    if (page0_dim_) {
      resp_buf_[2] = (uint8_t)((resp_buf_[2] & ~(kFlagMatchStored | kFlagMatchDefault))
                               | Dim::kReplyFlagDim);   // flags = payload[1]
      resp_buf_[kReplyLen - 1] = crc8(resp_buf_, kReplyLen - 1);
    }
#endif
  } else if (page == kPageTrig) {
    TrigState s;
    s.set          = cfg.trig_set;
    trig_of(cfg, s.active);
    s.applied      = scan_config_applied();
    s.stored_valid = trig_slot_.valid && unpack_trig_record(trig_slot_.rec, kRecordLen, s.stored);
    s.store_failed = trig_slot_.failed;
    pack_trig_reply(s, 0, resp_buf_);
  } else if (page == kPageInfo) {
    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    Info info;
    bool valid = info_slot_.valid && unpack_info_record(info_slot_.rec, kRecordLen, info);
    uint16_t trig[Bank::kNumBanks];
    trig_of(cfg, trig);
    Config c = std_of(cfg);
    pack_info_reply(id.id, scan_config_applied(), valid, info, info_slot_.failed,
                    config_crc(c.mode, c.window_ns, cfg.trig_set, trig), 0, resp_buf_);
  } else {
    return false;
  }
  resp_pending_ = true;
  return true;
}

bool response_pending() { return resp_pending_; }

void service_pending() {
  panel_spi_drive_response(resp_buf_, sizeof(resp_buf_));
  resp_pending_ = false;
}

}  // namespace BankStore
