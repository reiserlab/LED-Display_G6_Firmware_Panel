#ifndef DISPLAY_H
#define DISPLAY_H
#include <pico.h>
#include "pico/util/queue.h"
#include "pattern.h"
#include "scan_config.h"
#include "dim_logic.h"

class Display {

    public:
        Display(queue_t &display_queue, queue_t &error_request_queue);
        void initialize();
        void update();
        void show();

        // V1 Gated (cmd 0x13 / 0x33): show one full 20-row scan with a
        // per-row EINT-level check. EINT deasserting mid-scan abandons the
        // remaining rows; spec requires "within one bit-plane interval"
        // but we sample per-row (~50 us granularity) — see plan.
        // (Gated: EINT HIGH = visible; constants.h.)
        void show_gated();

        // Drive a single row × all bit-planes of the current pat_. Used by
        // both show_gated() (in its 20-row loop) and the V1 Triggered state
        // machine (one call per EINT trigger edge). Returns false if the row
        // faulted (two-PIO completion-poll timeout) so
        // Triggered can retry the same row on the next edge instead of
        // silently advancing past it (next-steps-pr-15.md #1 / gh-16 #1).
        bool show_row(int r);

        // S2.2: counters surfaced in Messenger serial heartbeat.
        uint32_t frames_skipped() const { return frames_skipped_; }

        // Cross-core flag used by Messenger to skip command dispatch + CIPO
        // confirmation while the panel is rendering an error glyph. Single
        // writer (core 1) / single reader (core 0); volatile is sufficient
        // — see plan §8 for the staleness-bound rationale.
        //
        // (Static-storage to allow access from a non-`Display` context if
        // ever needed; in practice only Messenger reads it.)
        static volatile bool error_display_active;

        // Debug single-LED hold (v3 0x04, single_led_logic.h). Core 0 counts
        // every message it receives here (single writer); a queued Static
        // pattern carries the count at the time it was queued, and core 1 ends
        // the hold as soon as the count has moved on, i.e. at the next message
        // of any kind.
        static volatile uint32_t message_count;

        // True from just before core 1 decides to light a single-LED hold
        // until the pins are dark again (single writer: core 1).
        static volatile bool static_led_lit;

        // Core 0: call after counting a message and before any flash work
        // (which parks core 1). Waits, briefly, until no single-LED hold is
        // lit, so a parked scan core never leaves an LED on at full current.
        static void wait_static_led_dark();

    protected:
        uint64_t col_pin_mask_ = 0;
        uint64_t row_pin_mask_ = 0;
        queue_t &display_queue_;
        queue_t &error_request_queue_;   // carries uint32_t pattern slot indices
        Pattern pat_;
        bool have_pattern_ = false;     // true once a Pattern has been dequeued at least once
        bool oneshot_pending_ = false;  // S1.9: latch for Oneshot — true between dequeue and first scan

        // Error-display state (all on core 1).
        Pattern error_pattern_;
        Pattern saved_pattern_;
        bool    saved_have_pattern_      = false;
        bool    saved_oneshot_pending_   = false;
        uint64_t error_until_us_         = 0;

        // V1 Triggered (cmd 0x12 / 0x32) free-running state. The row counter
        // starts at 0 on the transition into Triggered, wraps 19->0, and is
        // NOT reset by a re-streamed Triggered frame. `triggered_active_`
        // stays true until a non-Triggered pattern arrives.
        bool    triggered_active_     = false;
        uint8_t triggered_next_row_   = 0;

        // Debug single-LED hold state (core 1). static_pending_: a Static
        // pattern was dequeued and its LED is not lit yet. static_active_: the
        // LED is lit and the scanner is stopped; ends at the next message, at
        // static_until_us_, or when anything else takes the display.
        bool     static_pending_  = false;
        bool     static_active_   = false;
        uint64_t static_until_us_ = 0;
        void static_begin();
        void static_end();

        // S2.2: drain-to-latest. Bumped by (pops - 1) when update() finds
        // more than one pattern queued at frame boundary. In practice this
        // should stay zero; non-zero indicates either controller is over-
        // pushing or Display::update() is starving (e.g., scan loop hung).
        uint32_t frames_skipped_ = 0;

        // Rebuild bcm_plane_data + the two-PIO row tables for pat_ and record
        // the BCM base they were built with (precomputed_base_us_), so
        // update() can skip the rebuild for a byte-identical re-streamed frame.
        // Builds legacy or bank-window planes per scan_cfg_ (LAB-286) and sets
        // scan_planes_, the planes per row the scanner runs.
        void rebuild_scan_data();
        float precomputed_base_us_ = -1.0f;
        int   scan_planes_ = 1;

        // LAB-286: core 1's copy of the scan configuration (legacy scan vs
        // bank windows). Updated from scan_config_poll() at the top of
        // update(); boots as legacy.
        ScanConfig scan_cfg_;

#if DIM_SCAN_TEST
        // Dim scan (dim_logic.h, test build). dim_scan_ is set by
        // rebuild_scan_data() when the scan data are dim-scan planes (the
        // frame came with a dim display command); dim_acc_ is the per-row
        // density accumulator of Persistent and Gated dim frames (never
        // reset, so a new frame or duty does not restart the rows in phase).
        bool     dim_scan_   = false;
        uint16_t dim_acc_[PANEL_SIZE] = {};
        bool dim_scan_frame();
#endif

#if FRAME_FAST_PATH
        // Test build, scan period: show() waits BEFORE a scan until one
        // period after the start of the scan before it (pace_start_us_),
        // instead of waiting out the period after the scan. Whatever runs
        // between two scans (taking a frame from the queue, building its
        // planes) is then inside the period and does not lengthen it, as
        // long as scan plus that work fit in one period. scan_due() lets a
        // Persistent pattern go back to the queue while more than a short
        // slice of the period is left, so a frame that arrives during the
        // wait is built in it. A Gated pattern keeps the period the same
        // way while its gate is HIGH (show_gated()).
        bool     pace_armed_    = false;
        uint32_t pace_start_us_ = 0;
        bool     pace_persistent_ = false;   // the scan at pace_start_us_ was a Persistent one
        bool scan_due();
        void pace_wait();
        // pat_ has been scanned by show() at least once (frames_skipped_).
        // True for patterns that did not come from the display queue.
        bool     pat_scanned_ = true;
#endif

        // Begin / end the error-display window (called only from core 1).
        void enter_error_display(uint32_t slot);
        void exit_error_display();
};

// ---- Scan timing instrumentation + target-period enforcement (S2.x) ----
//
// `display_target_period_us` is the wall-clock period that Display::show()
// pads to. At low duty_cycle the scan completes quickly and we busy-wait for
// the remainder, ensuring the LED-off portion of the duty cycle dominates.
// This is critical for duty_cycle semantics: brightness ∝ ON_time / Period,
// and the spec assumes Period is fixed (1 kHz refresh). Without this,
// the scan rate scales with duty_cycle and the perceived brightness ratio
// between duty_cycle=1 and duty_cycle=255 collapses to ~3-5x instead of ~260x.
//
// Default: 1000 µs = 1 kHz refresh.
extern volatile uint32_t display_target_period_us;

// Rolling per-scan timing stats. Display::show() updates these every scan.
// Reset via display_reset_scan_stats(); read via display_get_scan_stats().
struct ScanStats {
    uint32_t count;
    uint32_t period_us_total;   // sum of measured scan periods (post-padding)
    uint32_t scan_us_total;     // sum of "scan only" times (pre-padding)
    uint32_t period_us_min;
    uint32_t period_us_max;
    uint32_t scan_us_min;
    uint32_t scan_us_max;
};
void display_reset_scan_stats();
void display_get_scan_stats(ScanStats &out);

#if STAGE2_SELFTEST
// Bench only: simulated per-row "free work" (µs) for the 'k' reclaimable-
// headroom test. The busy-wait overlaps the autonomous two-PIO DMA burst
// (hidden from scan time until it exceeds the per-row burst). 0 = disabled.
extern volatile uint32_t g_bench_inject_us;
#endif

#if STAGE2_SELFTEST || PANEL_CONSOLE
// Cycle-precise (DWT CYCCNT) per-frame scan-time stats for the 'j' jitter
// command (bcmtest) and the 'S' console command (pico_v031_bankwin): min/max/
// avg in core cycles over the frames since the last display_reset_scan_stats().
// Jitter = max - min.
void display_get_scan_cycle_stats(uint32_t &cmin, uint32_t &cmax,
                                  uint32_t &cavg, uint32_t &ccount);
#endif

#if DIM_SCAN_TEST && PANEL_CONSOLE
// Bench console of the test build: core cycles per frame change on the scan
// core (min/max/avg, count) since the last display_reset_scan_stats().
void display_get_build_cycle_stats(uint32_t &cmin, uint32_t &cmax,
                                   uint32_t &cavg, uint32_t &ccount);
// Start-to-start interval of consecutive Persistent scans (us; sum, longest,
// count), the same measure in every build of this console; `gaps` =
// intervals of 4 periods or more, left out of the sum.
void display_get_start_interval_stats(uint32_t &total_us, uint32_t &max_us,
                                      uint32_t &count, uint32_t &gaps);
#endif

#endif
