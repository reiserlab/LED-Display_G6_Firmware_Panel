#include "bank_store.h"

#include <Arduino.h>
#include <LittleFS.h>

#include "isp.h"
#include "panel_spi_custom.h"
#include "scan_config.h"

namespace {

const char kFile[]    = "/bankwin.bin";
const char kTmpFile[] = "/bankwin.tmp";

bool              stored_valid_ = false;
BankStore::Config stored_;
bool              store_failed_ = false;
uint8_t           deferred_     = BankStore::kActionApply;   // kActionStore / kActionErase when due
BankStore::Config deferred_cfg_;

uint8_t resp_buf_[BankStore::kReplyLen];
bool    resp_pending_ = false;

BankStore::Config from_scan(const ScanConfig &s) {
  BankStore::Config c;
  c.mode = (s.mode == ScanMode::BankWindows) ? 1 : 0;
  for (int k = 0; k < Bank::kNumBanks; k++) c.window_ns[k] = s.window_ns[k];
  return c;
}

ScanConfig to_scan(const BankStore::Config &c) {
  ScanConfig s;
  s.mode = c.mode ? ScanMode::BankWindows : ScanMode::Legacy;
  for (int k = 0; k < Bank::kNumBanks; k++) s.window_ns[k] = c.window_ns[k];
  return s;
}

bool apply(const BankStore::Config &c) {
  return scan_config_request(to_scan(c)) == ScanConfigResult::Ok;
}

}  // namespace

namespace BankStore {

// Read and check the record in `path`. False if it is missing or not valid.
static bool read_record(const char *path, Config &c) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  uint8_t rec[kRecordLen + 1];
  size_t n = f.read(rec, sizeof(rec));      // one byte more, to see a long file
  f.close();
  return unpack_record(rec, n, c);
}

void boot_load() {
  if (!Isp::fs_mount(false)) return;        // unformatted region: no record
  Config c;
  if (!read_record(kFile, c)) return;       // none, or bad: keep the build default
  stored_valid_ = true;
  stored_ = c;
  apply(c);
}

bool handle_set(const uint8_t *payload) {
  uint8_t action;
  Config c;
  if (!parse_set(payload, action, c)) return false;
  if (action == kActionErase) c = from_scan(ScanConfig{});   // build default
  if (!apply(c)) return false;              // scan request queue full
  if (action != kActionApply) {
    deferred_ = action;
    deferred_cfg_ = c;
  }
  return true;
}

bool deferred_pending() { return deferred_ != kActionApply; }

void service_deferred() {
  if (deferred_ == kActionApply) return;
  uint8_t action = deferred_;
  deferred_ = kActionApply;

  if (action == kActionErase) {
    // No mount means nothing was read at boot either, but it does not prove
    // the flash holds no record: report that as a failure. (An unformatted
    // region is not formatted just to erase from it.)
    store_failed_ = true;
    if (!Isp::fs_mount(false)) return;
    LittleFS.remove(kTmpFile);
    if (!LittleFS.exists(kFile) || LittleFS.remove(kFile)) {
      stored_valid_ = false;
      store_failed_ = false;
    }
    return;
  }

  // Storing what is already stored: no flash write.
  if (stored_valid_ && same(stored_, deferred_cfg_)) { store_failed_ = false; return; }

  // Write the new record beside the old one, check it, then rename it over
  // the old one (one atomic step in LittleFS): a power loss at any point
  // leaves the old record or the new one, never an empty file.
  store_failed_ = true;
  if (!Isp::fs_mount(true)) return;
  uint8_t rec[kRecordLen];
  pack_record(deferred_cfg_, rec);
  File f = LittleFS.open(kTmpFile, "w");
  if (!f) return;
  size_t n = f.write(rec, sizeof(rec));
  f.close();
  Config c;
  if (n != sizeof(rec) || !read_record(kTmpFile, c) || !same(c, deferred_cfg_)) {
    LittleFS.remove(kTmpFile);              // old record untouched
    return;
  }
  if (!LittleFS.rename(kTmpFile, kFile)) {
    LittleFS.remove(kTmpFile);
    return;
  }
  // Report what the flash holds now, not what was sent.
  stored_valid_ = read_record(kFile, c);
  if (stored_valid_) {
    stored_ = c;
    store_failed_ = !same(c, deferred_cfg_);
  }
}

void arm_reply() {
  State s;
  s.active        = from_scan(scan_config_requested());
  s.applied       = scan_config_applied();
  s.stored_valid  = stored_valid_;
  s.stored        = stored_;
  s.build_default = from_scan(ScanConfig{});
  s.store_failed  = store_failed_;
  pack_reply(s, 0, resp_buf_);
  resp_pending_ = true;
}

bool response_pending() { return resp_pending_; }

void service_pending() {
  panel_spi_drive_response(resp_buf_, sizeof(resp_buf_));
  resp_pending_ = false;
}

}  // namespace BankStore
