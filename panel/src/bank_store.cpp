#include "bank_store.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>
#include <pico/time.h>
#include <pico/unique_id.h>

#include "constants.h"
#include "isp.h"
#include "panel_spi_custom.h"
#include "scan_config.h"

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
bool check_trig(const uint8_t *r, size_t n) {
  uint16_t w[Bank::kNumBanks];
  uint8_t flags;
  return BankStore::unpack_trig_record(r, n, w, flags);
}
bool check_info(const uint8_t *r, size_t n) { BankStore::Info i; return BankStore::unpack_info_record(r, n, i); }

Slot std_slot_  {"/bankwin.bin",   "/bankwin.tmp",   check_std};
Slot trig_slot_ {"/trigwin.bin",   "/trigwin.tmp",   check_trig};
Slot info_slot_ {"/panelinfo.bin", "/panelinfo.tmp", check_info};
Slot *const slots_[] = {&std_slot_, &trig_slot_, &info_slot_};

uint8_t resp_buf_[BankStore::kReplyLen];
bool    resp_pending_ = false;

// The row of the panel's type (panel_types.h): nullptr while the panel has
// no known type. Then the scan is the neutral one and frames get PE06.
const PanelType::Row *row_ = PanelType::default_row();
// A type change whose scan request has not been accepted yet (queue full).
// Until it is, the panel counts as having no type: no frame is accepted on
// a scan that is not the new type's. (When the type is lost, core 1 drops
// what the panel shows as it takes the request: display.cpp.)
bool retype_pending_ = false;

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

// At boot. A record file that is there and does not read as a valid record
// (damaged, cut short) is not "nothing stored": it is reported as a failed
// store on its page, so a host does not take the panel for a new one and
// write over what it held (tools/set_panel_type.py refuses such a panel).
// An erase or a store that succeeds clears it.
void load(Slot &s) {
  s.valid = read_record(s, s.file, s.rec);
  if (!s.valid && LittleFS.exists(s.file)) s.failed = true;
}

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

void set_std(ScanConfig &s, const BankStore::Config &c) { scan_set_std(s, c); }

BankStore::Config std_of(const ScanConfig &s) {
  BankStore::Config c;
  c.mode = (s.mode == ScanMode::BankWindows) ? 1 : 0;
  for (int k = 0; k < Bank::kNumBanks; k++) c.window_ns[k] = s.window_ns[k];
  return c;
}

// The Triggered windows the scan uses for `s`: its table, or the derived one.
void trig_of(const ScanConfig &s, uint16_t out[Bank::kNumBanks]) { scan_trig_windows(s, out); }

// The trigger flags the scan uses for `s`, as page 1 reports them.
uint8_t trig_flags_active(const ScanConfig &s) {
  return scan_trig_rising(s) ? BankStore::kTrigRising : 0;
}

bool apply(const ScanConfig &s) { return scan_config_request(s) == ScanConfigResult::Ok; }

// The row of the type the flash holds: the stored label's, or the build's
// default type when there is no label (none in a release build).
const PanelType::Row *stored_row() {
  BankStore::Info info;
  if (info_slot_.valid && BankStore::unpack_info_record(info_slot_.rec, kRecordLen, info)) {
    return PanelType::find(info.type);
  }
  return PanelType::default_row();
}

// The scan of the row in use, with no stored record applied.
ScanConfig type_default() { return scan_config_of(row_); }

// What a boot gives this panel: the row in use, then the stored records.
ScanConfig boot_config() {
  BankStore::Config c;
  bool have_std = std_slot_.valid && BankStore::unpack_record(std_slot_.rec, kRecordLen, c);
  uint16_t trig[Bank::kNumBanks];
  uint8_t trig_flags = 0;
  bool have_trig = trig_slot_.valid &&
                   BankStore::unpack_trig_record(trig_slot_.rec, kRecordLen, trig, trig_flags);
  return scan_config_boot(row_, have_std ? &c : nullptr, have_trig ? trig : nullptr, trig_flags);
}

// After a label store or erase: take the type the flash holds now. A label
// that keeps the type (a new serial or date) leaves the scan as it runs.
//
// The scan request queue is emptied by core 1 at every pass of its loop. If
// it is full and `wait` is set, wait for it a little (up to 5 ms) before the
// change is left for the next message. Set only after the flash work of a
// label command, where the reply is armed already and milliseconds have
// gone by; a query must arm its reply at once (the controller clocks it
// 2 ms after the command) and makes one attempt.
void retype(bool wait) {
  const PanelType::Row *now = stored_row();
  if (now == row_ && !retype_pending_) return;
  row_ = now;
  bool ok = apply(boot_config());
  for (int tries = 0; wait && !ok && tries < 50; tries++) {
    sleep_us(100);
    ok = apply(boot_config());
  }
  retype_pending_ = !ok;
}

}  // namespace

namespace BankStore {

void boot_load() {
  if (!Isp::fs_mount(false)) return;        // unformatted region: no records, no type
  for (Slot *s : slots_) load(*s);
  row_ = stored_row();
  if (!info_slot_.valid && !std_slot_.valid && !trig_slot_.valid) return;   // nothing stored
  retype_pending_ = !apply(boot_config());
}

bool type_known() { return row_ != nullptr && !retype_pending_; }


bool use_type_for_session(uint16_t code) {
  const PanelType::Row *r = PanelType::find(code);
  if (!r) return false;
  // The scan request queue is full: nothing changes, the caller asks again.
  // (A retry later would take the stored type, not this one: retype().)
  const PanelType::Row *was = row_;
  row_ = r;
  if (!apply(boot_config())) { row_ = was; return false; }
  retype_pending_ = false;
  return true;
}

bool handle_set(const uint8_t *payload) {
  uint8_t action;
  Config c;
  if (!parse_set(payload, action, c)) return false;
  // No known type: the scan stays the neutral one. Only an erase is taken.
  if (!type_known() && action != kActionErase) return false;
  ScanConfig cfg = scan_config_requested();   // keeps the Triggered table
  if (action == kActionErase) c = std_of(type_default());   // the row of the type
  set_std(cfg, c);
  if (!apply(cfg)) return false;            // scan request queue full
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
  uint8_t flags = 0;                          // erase: derived table, falling edge
  if (!parse_set_trig(payload, action, w, flags)) return false;
  if (!type_known() && action != kActionErase) return false;   // as handle_set()
  ScanConfig cfg = scan_config_requested();   // keeps mode and standard table
  cfg.trig_set    = (action != kActionErase);
  cfg.trig_rising = (flags & kTrigRising) != 0;
  for (int k = 0; k < Bank::kNumBanks; k++) cfg.trig_ns[k] = w[k];
  if (!apply(cfg)) return false;
  if (action != kActionApply) {
    uint8_t rec[kRecordLen];
    pack_trig_record(w, flags, rec);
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
  return retype_pending_;
}

void service_deferred() {
  bool label_work = info_slot_.deferred != kActionApply;
  for (Slot *s : slots_) service(*s);
  if (label_work || retype_pending_) retype(label_work);
}

bool arm_reply(uint8_t page) {
  // A host that only reads must not keep a type change waiting: one try,
  // without a wait, so the reply is armed in time.
  if (retype_pending_) retype(false);
  const ScanConfig &cfg = scan_config_requested();
  if (page == kPageStd) {
    State s;
    s.active        = std_of(cfg);
    s.applied       = scan_config_applied();
    s.stored_valid  = std_slot_.valid && unpack_record(std_slot_.rec, kRecordLen, s.stored);
    s.build_default = std_of(type_default());
    s.store_failed  = std_slot_.failed;
    pack_reply(s, 0, resp_buf_);
  } else if (page == kPageTrig) {
    TrigState s;
    s.set          = cfg.trig_set;
    s.flags        = trig_flags_active(cfg);
    trig_of(cfg, s.active);
    s.applied      = scan_config_applied();
    s.stored_valid = trig_slot_.valid &&
                     unpack_trig_record(trig_slot_.rec, kRecordLen, s.stored, s.stored_flags);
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
    pack_info_reply(id.id, scan_config_applied() && !retype_pending_, valid, info, type_known(),
                    info_slot_.failed,
                    config_crc(c.mode, c.window_ns, cfg.trig_set, trig, trig_flags_active(cfg),
                               cfg.dead_ns),
                    0, resp_buf_);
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
