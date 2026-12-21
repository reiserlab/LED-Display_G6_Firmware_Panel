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

// Tight-poll wait for a trigger edge with a time limit. First waits for the
// level before the edge (re-arm: the pin may still sit at the level a prior
// edge left it), then for the transition. True on an edge; false if
// `timeout_us` runs out in either phase. A line held at either level never
// gives true, with either polarity.
//
// `pin_high()` reads the pin; `now_us()` reads a clock in microseconds.
template <typename PinHigh, typename NowUs>
inline bool wait(PinHigh pin_high, NowUs now_us, uint32_t timeout_us, bool rising) {
    const uint64_t deadline = now_us() + timeout_us;

    // Phase 1: wait for the level before the edge. Skipped if already there.
    while (pin_high() == rising) {
        if (now_us() >= deadline) return false;
    }
    // Phase 2: wait for the trigger edge.
    while (pin_high() != rising) {
        if (now_us() >= deadline) return false;
    }
    return true;
}

}  // namespace EintEdge

#endif // EINT_EDGE_LOGIC_H
