#ifndef SCAN_CONFIG_H
#define SCAN_CONFIG_H
// LAB-286 — runtime scan configuration: the scan mode (one LED type on the
// whole panel, or one LED type per column: bank windows), the 4-entry window
// table (bank_logic.h) and the Triggered table.
//
// Core 0 (the USB bench console, or the v3 0x05 / 0x07 commands and the
// records they can store: bank_store.h) requests a config; core 1 picks it up
// in Display::update() and rebuilds the scan data before its next frame, so a
// frame never mixes two configs. A boot starts from the build default (one
// LED type; the four-color builds, SCAN_BANK_WINDOWS_DEFAULT=1, start in bank
// windows) and then takes the panel's stored record, if it has one. The
// firmware cannot tell a four-color panel from a single-color one (same
// board, same pins), so only an explicit build flag or stored record turns
// bank windows on.
//
// Both modes run the counted scan (scan_logic.h) with the same window table:
// mode 1 lights each bank's columns in that bank's window; mode 0 lights all
// 20 columns in every window, so an LED is lit for the sum of the four.

#include <stdint.h>
#include "bank_logic.h"
#include "bank_store_logic.h"
#include "scan_logic.h"

enum class ScanMode : uint8_t { OneType = 0, BankWindows = 1 };

// Boot scan mode. 0 (pico_v031, pico_v031_bankwin): one LED type.
// 1 (pico_v031_bankon, four-color panels): bank windows with the build's
// table from the first frame, no console needed.
#ifndef SCAN_BANK_WINDOWS_DEFAULT
#define SCAN_BANK_WINDOWS_DEFAULT 0
#endif

struct ScanConfig {
    ScanMode mode = SCAN_BANK_WINDOWS_DEFAULT ? ScanMode::BankWindows : ScanMode::OneType;
    // Standard table: ns a bank is lit per row at level 15 and range 0, in
    // One-shot, Persistent and Gated frames.
    uint16_t window_ns[Bank::kNumBanks] = {
        Bank::kDefaultWindowNs[0], Bank::kDefaultWindowNs[1],
        Bank::kDefaultWindowNs[2], Bank::kDefaultWindowNs[3]};
    // Triggered table (bank_store_logic.h): the same for Triggered frames.
    // Not set: the standard table / 3 (scan_trig_windows()).
    bool     trig_set = false;
    uint16_t trig_ns[Bank::kNumBanks] = {0, 0, 0, 0};
    // Trigger edge of a Triggered frame: false = falling (HIGH -> LOW), the
    // default; true = rising. Set with the Triggered table (0x07 flags).
    bool     trig_rising = false;
    // Late flag of a Triggered frame (0x07 flags, kTrigLate): an edge that
    // came between two waits of the scan core gives a late row instead of
    // none (eint_edge_logic.h). For slow triggers only; off by default.
    bool     trig_late = false;
};

// The Triggered windows the scan uses for `s`: its table, or the derived one.
inline void scan_trig_windows(const ScanConfig &s, uint16_t out[Bank::kNumBanks]) {
    if (s.trig_set) {
        for (int k = 0; k < Bank::kNumBanks; k++) out[k] = s.trig_ns[k];
    } else {
        BankStore::derive_trig(s.window_ns, BankStore::kTrigDerivedScale, out);
    }
}

// The trigger edge the scan uses for `s`: rising only with a table set (the
// derived table always goes with the falling edge).
inline bool scan_trig_rising(const ScanConfig &s) { return s.trig_set && s.trig_rising; }

// The late flag the scan uses for `s`: only with a table set, as the edge.
inline bool scan_trig_late(const ScanConfig &s) { return s.trig_set && s.trig_late; }

// True if `a` and `b` give the same plane data for every frame: same scan
// mode, standard table and Triggered windows. The trigger edge is not plane
// data. (Display::update() skips the rebuild then.)
inline bool scan_same_planes(const ScanConfig &a, const ScanConfig &b) {
    if (a.mode != b.mode || a.trig_set != b.trig_set) return false;
    for (int k = 0; k < Bank::kNumBanks; k++) {
        if (a.window_ns[k] != b.window_ns[k]) return false;
        if (a.trig_set && a.trig_ns[k] != b.trig_ns[k]) return false;
    }
    return true;
}

enum class ScanConfigResult : uint8_t { Ok, WindowTooLong, TotalTooLong, QueueFull };

// Core 0, from setup(): create the core 0 -> core 1 request queue.
void scan_config_init();

// Core 0: validate `cfg` and queue it for core 1. On anything but Ok nothing
// changes. The request is applied before core 1's next frame.
ScanConfigResult scan_config_request(const ScanConfig &cfg);

// Core 0: the last accepted request (what core 1 is running, or will be once
// scan_config_applied() turns true).
const ScanConfig &scan_config_requested();
bool scan_config_applied();

// Core 1: take the newest pending request, if any (drain-to-latest). Returns
// true if `out` was updated; that also marks the request applied, so call it
// only where the caller rebuilds the scan data right away.
bool scan_config_poll(ScanConfig &out);

#endif // SCAN_CONFIG_H
