#ifndef DIAG_H
#define DIAG_H

#include "diag_logic.h"

// Panel diagnostics: on-die temperature (smoothed) plus a few delivery
// counters, returned by the v3 0x02 "Query diagnostics" command. Wire format
// and reply layout are in diag_logic.h.
//
// Everything here runs on core 0 (the SPI ingest core). The display scan on
// core 1 is not touched. A temperature sample is one ADC conversion (~2 us)
// taken after a transaction has been handled, at most once per
// DIAG_TEMP_INTERVAL_MS (default 100; 0 = sample after every message, for
// stress-testing the timing). Build with -DDIAG_TEMP_SAMPLING=0 to compile the
// sampling out for an A/B timing comparison.
namespace Diag {

// One-time ADC setup. Call from setup (Messenger::initialize()).
void init();

// Take a temperature sample if the interval has elapsed. Cheap when not due.
void maybe_sample();

// Arm the 0x02 reply from the current temperature state and the given
// Messenger counters. A fresh sample is taken first so the reply is current
// even when the bus has been idle.
void arm_reply(uint64_t msg_count, uint64_t queue_drops, uint64_t errors_shown,
               uint64_t frames_skipped, uint64_t scan_faults);

// True when a reply is armed and waiting to be clocked out by the controller.
bool response_pending();

// Drive the armed reply on CIPO for one transaction. Call once per update()
// while a reply is pending, in place of the normal command read.
void service_pending();

// Current temperature state (counters zero); for the SPI_DIAG serial dump.
Snapshot snapshot();

// True when a temperature sample was taken since the last call (several
// samples give one true); gives the smoothed value in 0.1 degC. Clears the
// flag, so it has one consumer: the reply tail (reply_tail_logic.h).
bool take_new_temperature(int16_t *decidegc);

// Zero the longest-sample timer (SPI_DIAG 'z').
void reset_sample_timing();

}  // namespace Diag

#endif
