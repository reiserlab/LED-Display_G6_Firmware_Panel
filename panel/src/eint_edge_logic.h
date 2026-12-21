#ifndef EINT_EDGE_LOGIC_H
#define EINT_EDGE_LOGIC_H
// The trigger-edge wait of the Triggered display mode, free of pico-sdk so the
// host tests (test/test_trig_edge/) run the same loop the scan core runs.
//
// A Triggered row starts on one edge of EINT: falling (HIGH -> LOW) by
// default, rising (LOW -> HIGH) if the Triggered configuration says so
// (bank_store_logic.h, TRIGGER EDGE).

#include <stdint.h>

namespace EintEdge {

// The pin's edge is read from a latch the hardware sets on the transition and
// keeps until it is cleared (display.cpp: IO_BANK0 INTR, raw), not from the
// pin's level. The scan core leaves the wait every `timeout_us` to look at its
// queues (display.cpp, Triggered case). With a level poll an edge in that time
// was lost without a trace: the level after it looked like "no edge yet", and
// the next wait waited for the line to go back (bench, 2026-12-21: up to every
// second edge of a slow train at an unlucky period). The latch holds it, so it
// can be counted, and taken if the configuration allows a late row.
//
// A row must start at its edge. An edge the wait finds in the latch while it
// polls is at most one poll old. Any other edge is old by an unknown time, up
// to the time since the last poll:
//   - found when the wait is entered: it came while the scan core was outside
//     the wait (a row, a pass through update(), a frame build);
//   - found by a poll while more than `poll_gap_max_us` went by over the last
//     two polls: the core was held meanwhile (core 0 parks it for flash
//     writes).
// Such an edge gives no row and is counted in `dropped`, with one exception:
// `late_ok` (the Triggered configuration's late flag, bank_store_logic.h) and
// the wait before this one ran out and was left at most `late_max_us` ago.
// Then the edge found at entry is taken and counted in `late`: the row starts
// late by the length of that pass (tens of microseconds; one frame build more
// if a new frame came). That is for a trigger with edges more than
// `timeout_us` apart, where a lost row matters more than a late one. It is NOT
// for a line clock: a clock that starts again after a pause looks the same to
// this code, and its first row would start late, outside the time the clock
// allows.
// A line held at either level has no edge and gives None, with either polarity.
// The latch is one bit: several edges while nobody looked count as one.
//
// Not closed by this code: the core can be held between the poll that finds an
// edge and the start of the row (display.cpp), and the row then starts late by
// the hold. The level poll before had the same gap. Only a row started by the
// hardware on the edge removes it. A host must not send a command that writes
// flash (a store, an erase, a firmware update) while a Triggered frame shows.

enum class Got : uint8_t {
    None,   // the time limit ran out
    Edge,   // an edge, seen while polling: the row starts within a poll of it
    Late,   // an edge from the latch at entry, taken (late_ok only)
};

struct Wait {
    bool     ran_out = false;   // the wait before this one ended with None
    uint64_t left_us = 0;       // a time before its last poll of the latch
    // Written by the scan core, read by the other core for the console (a
    // 32-bit read; the value may be one behind).
    volatile uint32_t late    = 0;   // edges taken late
    volatile uint32_t dropped = 0;   // times an edge (one or more) was in the latch and gave no row
    // The line or its meaning changed (Triggered begins, another edge is
    // chosen): whatever the latch holds is not a late edge of this train.
    void restart() { ran_out = false; }
};

// `latched()`: an edge of the chosen kind since the last `clear()`.
// `clear()`: clears that latch. `now_us()`: a clock in microseconds.
template <typename Latched, typename Clear, typename NowUs>
inline Got wait(Wait &w, Latched latched, Clear clear, NowUs now_us, uint32_t timeout_us,
                bool late_ok, uint32_t late_max_us, uint32_t poll_gap_max_us) {
    const uint64_t t0 = now_us();
    if (latched()) {
        clear();
        const bool take = late_ok && w.ran_out && (t0 - w.left_us) <= late_max_us;
        w.ran_out = false;
        if (take) {
            w.late = w.late + 1;
            return Got::Late;
        }
        w.dropped = w.dropped + 1;
    }
    const uint64_t deadline = t0 + timeout_us;
    // An edge this poll finds came after the poll before it, and that poll
    // came after the clock read one further back: `before` bounds its age.
    uint64_t before = t0, prev = t0;
    for (;;) {
        const bool edge = latched();
        const uint64_t t = now_us();
        if (edge) {
            clear();
            if (t - before <= poll_gap_max_us) {
                w.ran_out = false;
                return Got::Edge;
            }
            w.dropped = w.dropped + 1;   // the core was held: the edge may be old
        }
        if (t >= deadline) {
            // `prev`, not `t`: an edge after this pass's poll of the latch is
            // as old as that poll, and the core may have been held since.
            w.ran_out = true;
            w.left_us = prev;
            return Got::None;
        }
        before = prev;
        prev = t;
    }
}

}  // namespace EintEdge

#endif // EINT_EDGE_LOGIC_H
