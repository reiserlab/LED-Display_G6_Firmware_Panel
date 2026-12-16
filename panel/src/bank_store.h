#ifndef BANK_STORE_H
#define BANK_STORE_H

#include <stdint.h>

#include "bank_store_logic.h"

// Stored scan configuration (scan mode + bank-window table) and the v3
// commands 0x05 SET_BANK_WINDOWS / 0x06 GET_BANK_WINDOWS. Wire formats and the
// record layout are in bank_store_logic.h.
//
// Everything here runs on core 0. A configuration reaches the scan through
// scan_config_request() (scan_config.h); core 1 applies it before its next
// frame. The record is one small file in the panel's LittleFS region; writing
// it parks core 1 and blocks core 0 for tens of milliseconds, so the write is
// deferred until the current transaction's confirmation is armed.
namespace BankStore {

// Call once from the production loop() on core 0, after
// Isp::boot_indicator_check() (LittleFS rule: not from setup()). Reads the
// stored record and, if it is valid, makes it the scan configuration in place
// of the build default. Reads only; never formats.
void boot_load();

// 0x05: validate the 10-byte payload, apply it to the scan and schedule the
// flash work, if any, for service_deferred(). False = rejected, nothing
// changed.
bool handle_set(const uint8_t *payload);

// True when handle_set() left a store or erase to do.
bool deferred_pending();

// Do the scheduled store or erase. Call after the confirmation is armed and
// with no single-LED hold lit (Display::wait_static_led_dark()).
void service_deferred();

// 0x06 two-phase reply, same shape as the 0x02 diagnostics reply.
void arm_reply();
bool response_pending();
void service_pending();

}  // namespace BankStore

#endif
