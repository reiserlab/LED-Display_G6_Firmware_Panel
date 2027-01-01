#include "constants.h"
#include "display.h"
#include "scan_build.h"
#include "display_scan_twopio.h"
#include "layout.h"
#include "predef_patterns.h"
#include "predef_patterns_table.h"
#include "scan_config.h"
#include "bank_store_logic.h"
#include "protocol.h"
#include "isp.h"
#include <hardware/pio.h>
#include <hardware/gpio.h>
#include <hardware/sync.h>
#include <pico/time.h>
#include "eint_edge_logic.h"


// EINT (GP45) fast read. The pin is in the high GPIO bank (bits 32..47 of
// sio_hw->gpio_hi_in). Reading the SIO register directly is ~10 ns vs
// gpio_get()'s function-call overhead. Same pattern as the prototype's
// G6_Panels_Test_Firmware/single_led/src/main.cpp:wait_for_trigger.
static inline bool eint_high() {
    return (sio_hw->gpio_hi_in & (1u << (EINT_PIN - 32))) != 0;
}

// Triggered fires on the FALLING edge unless the Triggered configuration says
// rising (ScanConfig::trig_rising, set with 0x07); Gated is lit while EINT is
// HIGH (constants.h). The 2P line clock is LOW during the turnaround gap, the
// window the display may light, so falling is the default.


// Tight-poll wait for an EINT trigger edge (falling: HIGH->LOW; rising:
// LOW->HIGH) with a wall-clock timeout: the loop is EintEdge::wait()
// (eint_edge_logic.h, host-tested). The 64-bit `time_us_64()` read is ~50 ns;
// well below the 125 µs min-edge-period at the spec's 8 kHz target.
static bool wait_eint_edge(uint32_t timeout_us, bool rising) {
    return EintEdge::wait([] { return eint_high(); },
                          [] { return time_us_64(); }, timeout_us, rising);
}

// ---- Scan timing instrumentation + target-period enforcement ----
//
// Default 1000 µs = 1 kHz refresh. Tunable at runtime via the selftest 'r'
// command. A scan that completes early waits out the rest of the period, so
// the light of a Persistent frame is proportional to its rows' lit time.
volatile uint32_t display_target_period_us = 1000;

static volatile uint32_t s_scan_count        = 0;
static volatile uint32_t s_period_us_total   = 0;
static volatile uint32_t s_scan_us_total     = 0;
static volatile uint32_t s_period_us_min     = UINT32_MAX;
static volatile uint32_t s_period_us_max     = 0;
static volatile uint32_t s_scan_us_min       = UINT32_MAX;
static volatile uint32_t s_scan_us_max       = 0;

#if STAGE2_SELFTEST
// Bench: per-row "free work" injection (µs) — see display.h / the 'k' command.
volatile uint32_t g_bench_inject_us = 0;
#endif

#if STAGE2_SELFTEST || PANEL_CONSOLE
// Cycle-precise (DWT CYCCNT, ~6.67 ns @ 150 MHz) per-frame scan-time stats for
// the 'j' jitter command and the bankwin 'S' command — finer than the 1 µs
// time_us_32 stats. DWT is
// core-local on the M33, so it is enabled lazily here on core 1 (where show()
// runs). Ported from G6_Panels_Test_Firmware dwt_init().
#include <hardware/structs/m33.h>
static volatile uint32_t s_scan_cyc_min   = UINT32_MAX;
static volatile uint32_t s_scan_cyc_max   = 0;
static volatile uint64_t s_scan_cyc_total = 0;
static volatile uint32_t s_scan_cyc_count = 0;
static bool s_dwt_ready = false;
static inline void dwt_ensure() {
    if (s_dwt_ready) return;
    m33_hw->demcr    |= (1UL << 24);   // TRCENA
    m33_hw->dwt_ctrl |= (1UL << 0);    // CYCCNTENA
    m33_hw->dwt_cyccnt = 0;
    s_dwt_ready = true;
}
void display_get_scan_cycle_stats(uint32_t &cmin, uint32_t &cmax,
                                  uint32_t &cavg, uint32_t &ccount) {
    ccount = s_scan_cyc_count;
    cmin   = (s_scan_cyc_min == UINT32_MAX) ? 0 : s_scan_cyc_min;
    cmax   = s_scan_cyc_max;
    cavg   = s_scan_cyc_count ? (uint32_t)(s_scan_cyc_total / s_scan_cyc_count) : 0;
}
#endif

#if PANEL_CONSOLE
// Bench console: core cycles one frame change costs the
// scan core (rebuild_scan_data() for a frame whose content differs from the
// one showing), for the console's 'S' line.
static volatile uint32_t s_build_cyc_min   = UINT32_MAX;
static volatile uint32_t s_build_cyc_max   = 0;
static volatile uint64_t s_build_cyc_total = 0;
static volatile uint32_t s_build_cyc_count = 0;
void display_get_build_cycle_stats(uint32_t &cmin, uint32_t &cmax,
                                   uint32_t &cavg, uint32_t &ccount) {
    ccount = s_build_cyc_count;
    cmin   = (s_build_cyc_min == UINT32_MAX) ? 0 : s_build_cyc_min;
    cmax   = s_build_cyc_max;
    cavg   = s_build_cyc_count ? (uint32_t)(s_build_cyc_total / s_build_cyc_count) : 0;
}

// The same console: time from the start of one Persistent scan to the start
// of the next. The light of a Persistent frame goes as 1 / (average interval).
// Intervals of 4 periods or more (a pause, another display mode between) are
// counted in `gaps` and left out of the average.
static volatile uint32_t s_start_us_total = 0;
static volatile uint32_t s_start_us_max   = 0;
static volatile uint32_t s_start_count    = 0;
static volatile uint32_t s_start_gaps     = 0;
static uint32_t s_start_last_us  = 0;      // core 1 only
static bool     s_start_last_ok  = false;  // core 1 only: last scan was Persistent
void display_get_start_interval_stats(uint32_t &total_us, uint32_t &max_us,
                                      uint32_t &count, uint32_t &gaps) {
    count    = s_start_count;
    total_us = s_start_us_total;
    max_us   = s_start_us_max;
    gaps     = s_start_gaps;
}
static inline void note_scan_start(uint32_t t_start, bool persistent) {
    if (persistent && s_start_last_ok) {
        uint32_t dt = t_start - s_start_last_us;
        if (dt < 4u * display_target_period_us) {
            s_start_count    = s_start_count + 1;
            s_start_us_total = s_start_us_total + dt;
            if (dt > s_start_us_max) s_start_us_max = dt;
        } else {
            s_start_gaps = s_start_gaps + 1;
        }
    }
    s_start_last_us = t_start;
    s_start_last_ok = persistent;
}
#endif

void display_reset_scan_stats() {
    s_scan_count       = 0;
    s_period_us_total  = 0;
    s_scan_us_total    = 0;
    s_period_us_min    = UINT32_MAX;
    s_period_us_max    = 0;
    s_scan_us_min      = UINT32_MAX;
    s_scan_us_max      = 0;
#if STAGE2_SELFTEST || PANEL_CONSOLE
    s_scan_cyc_min     = UINT32_MAX;
    s_scan_cyc_max     = 0;
    s_scan_cyc_total   = 0;
    s_scan_cyc_count   = 0;
#endif
#if PANEL_CONSOLE
    s_build_cyc_min    = UINT32_MAX;
    s_build_cyc_max    = 0;
    s_build_cyc_total  = 0;
    s_build_cyc_count  = 0;
    s_start_us_total   = 0;
    s_start_us_max     = 0;
    s_start_count      = 0;
    s_start_gaps       = 0;
#endif
}

void display_get_scan_stats(ScanStats &out) {
    out.count            = s_scan_count;
    out.period_us_total  = s_period_us_total;
    out.scan_us_total    = s_scan_us_total;
    out.period_us_min    = (s_period_us_min == UINT32_MAX) ? 0 : s_period_us_min;
    out.period_us_max    = s_period_us_max;
    out.scan_us_min      = (s_scan_us_min == UINT32_MAX) ? 0 : s_scan_us_min;
    out.scan_us_max      = s_scan_us_max;
}


// True if `a` and `b` would produce identical scan data: same pixels, gray
// level, range and display mode (the mode selects the window table). ~400
// byte compares — far cheaper than precompute_scan_data().
static bool same_scan_content(Pattern &a, Pattern &b) {
    return a.mode() == b.mode() && a.gray_level() == b.gray_level()
        && a.range() == b.range() && a.matrix() == b.matrix();
}


// Cross-core flag — defined here, declared in display.h.
volatile bool Display::error_display_active = false;
volatile uint32_t Display::message_count = 0;
volatile bool Display::static_led_lit = false;

void Display::wait_static_led_dark() {
    // The caller (core 0) has already advanced message_count, so core 1 ends
    // a lit hold on its next pass (microseconds) and will not start one that
    // was queued earlier. Bounded, so a stuck scan core cannot stall SPI.
    __dmb();
    uint32_t t0 = time_us_32();
    while (static_led_lit && (uint32_t)(time_us_32() - t0) < 20000u) {
        tight_loop_contents();
    }
}


Display::Display(queue_t &display_queue, queue_t &error_request_queue)
    : display_queue_(display_queue),
      error_request_queue_(error_request_queue)
{}

void Display::initialize() {
    // S2.2: Initialize col and row pins as plain SIO outputs in their dark
    // resting state. PIO will take over the col + row pins later via
    // twopio_init() (in setup1, AFTER this function returns). The ordering matters — see
    // the comment block in main.cpp::setup1().
    col_pin_mask_ = 0;
    for (size_t i=0; i<PANEL_SIZE; i++) {
        gpio_init(COL_PIN[i]);
        col_pin_mask_ |= (uint64_t(1) << COL_PIN[i]);
    }
    row_pin_mask_ = 0;
    for (size_t i=0; i<PANEL_SIZE; i++) {
        gpio_init(ROW_PIN[i]);
        row_pin_mask_ |= (uint64_t(1) << ROW_PIN[i]);
    }

    gpio_set_dir_out_masked64(col_pin_mask_);
    gpio_clr_mask64(col_pin_mask_);          // cols LOW = OFF (normal polarity)

    gpio_set_dir_out_masked64(row_pin_mask_);
    gpio_set_mask64(row_pin_mask_);          // rows HIGH = OFF (normal polarity)

    // EINT input for V1 Triggered (0x12 / 0x32) and Gated (0x13 / 0x33).
    // Pull-down, so a disconnected EINT is dark in BOTH modes: a line held
    // LOW has no edge, falling or rising (Triggered never fires), and is
    // below the Gated HIGH = visible level.
    gpio_init(EINT_PIN);
    gpio_set_dir(EINT_PIN, GPIO_IN);
    gpio_pull_down(EINT_PIN);

}


void Display::update() {
    // LAB-286: a scan-mode / window-table change from core 0 takes effect
    // before the next frame. Rebuild whatever is showing now (pattern or
    // error glyph); later rebuilds pick up scan_cfg_ on their own.
    // A request that leaves the plane data as it is (the trigger edge alone,
    // or the same configuration sent again) costs no rebuild.
    ScanConfig next;
    if (scan_config_poll(next)) {
        bool same = scan_same_planes(scan_cfg_, next);
        bool type_changed = scan_type_changed(scan_cfg_, next);
        bool type_given   = !scan_cfg_.typed && next.typed;
        scan_cfg_ = next;
        // The panel got its type while PE06 shows: the glyph has said what
        // it had to. End it now (the window check below does so on this
        // pass), so core 0 takes display commands again at once and the
        // first frame after a label store is not lost to a glyph that is
        // no longer true. Any other glyph runs its time.
        if (type_given && error_display_active && error_slot_ == PREDEF_SLOT_PE06) {
            error_until_us_ = 0;
        }
        // The panel lost its type (label erased, or a code without a row
        // stored) or got another one: what it shows, and what an error glyph
        // would restore, was sent for the old type and must not stay lit on
        // the new scan. Done here, on the core that owns the display state,
        // so it needs no further message and cannot be undone by a glyph
        // that ends later.
        if (type_changed) drop_host_content();
        if (!same && have_pattern_ && pat_.mode() != DisplayMode::Static) {
            rebuild_scan_data();
        }
    }

    // Debug single-LED hold: ends at the next message core 0 receives (of any
    // kind) or when its time limit runs out. The panel then stays dark until
    // the next display command.
    if (static_active_ && (message_count != pat_.static_token()
                           || time_us_64() >= static_until_us_)) {
        static_end();
        have_pattern_ = false;
    }

    // Error-display window: highest priority. Drain (and discard) any
    // patterns queued by core 0 while the window is active so they don't
    // pile up to be replayed when the window ends. The display keeps
    // refreshing the error glyph until the timer expires.
    if (error_display_active) {
        // Discard any patterns queued during the error window; do NOT
        // mutate pat_/have_pattern_. The saved snapshot is what we restore.
        Pattern discarded;
        while (queue_try_remove(&display_queue_, &discarded)) { /* drop */ }
        // The ISP indicator (below) is dropped with them, as its queued
        // frames were before it moved to this core.
        Isp::indicator_withdraw(Isp::indicator_snapshot());
        // Also drain any redundant error-raises that arrived during the
        // window (rate-limit should prevent this, but be defensive).
        uint32_t dropped_slot;
        while (queue_try_remove(&error_request_queue_, &dropped_slot)) { /* drop */ }

        if (time_us_64() >= error_until_us_) {
            exit_error_display();
            // Fall through to the normal path below — restored state will
            // be scanned this iteration.
        } else {
            show();   // continue rendering the error glyph
            return;
        }
    }

    // Pending error-raise from core 0? Enter the error window before
    // touching the display queue, so we capture the current state cleanly.
    uint32_t slot;
    if (queue_try_remove(&error_request_queue_, &slot)) {
        enter_error_display(slot);
        show();
        return;
    }

    // S2.2: drain-to-latest. In practice the queue should never have more than
    // one pending pattern; if it does (controller over-pushing or scan loop
    // stalling), keep only the most recent. Older frames are accounted for in
    // frames_skipped_ and surfaced in the serial heartbeat.
    // Read before the queue: a request posted after this look is newer than
    // anything the drain below can return (isp_logic.h, "Indicator hand-over").
    const uint16_t ind_before = Isp::indicator_snapshot();
    Pattern latest;
    int pops = 0;
    while (queue_try_remove(&display_queue_, &latest)) {
        pops++;
    }
    // A panel with no known type shows no host frame. Core 0 refuses them
    // (PE06, messenger.cpp); this is the same rule on the core that owns the
    // display, for a frame that was on its way when the type was lost, and
    // with the same test: only a frame that would light an LED is dropped. A
    // dark frame (a Stop, or any frame with a range the scan does not have)
    // and a single-LED hold pass and replace what is shown; the update bar
    // and faces do not come through this queue.
    if (pops > 0 && !scan_cfg_.typed && latest.mode() != DisplayMode::Static
        && latest.any_lit() && Scan::range_valid(latest.range())) {
        pops = 0;
    }
    // ISP progress bar and faces (isp.h): the SPI core posts a request and
    // the frame is made here, a little later, so that core's page receipt
    // does not wait for it. A frame from the queue is newer content and
    // withdraws a waiting request; otherwise a due indicator is taken as
    // if it had come from the queue.
    if (pops > 0) {
        Isp::indicator_withdraw(ind_before);
    } else if (Isp::indicator_poll(latest)) {
        pops = 1;
    }
    if (pops > 0) {
        // The queue is looked at during the idle part of a period now, so a
        // Persistent frame can be taken, built and then replaced by the next
        // one before its first scan, one pop at a time. Count it as skipped,
        // as the frames dropped by a multi-frame pop below are.
        if (have_pattern_ && !pat_scanned_ && pat_.mode() == DisplayMode::Persistent) {
            frames_skipped_ += 1;
        }
        pat_scanned_ = false;
        // Whatever arrived replaces a single-LED hold (a new hold included).
        if (static_active_) static_end();
        static_pending_ = (latest.mode() == DisplayMode::Static);
        // The controller re-streams the same frame continuously (300 Hz on the
        // 2P rigs). Rebuilding scan data costs ~100-150 µs — one or two line
        // clock edges in Triggered — so skip it when nothing would change:
        // the scan data already describes pat_ (every pat_ assignment is
        // followed by a rebuild; a new scan configuration rebuilds at the
        // top of update()).
        // (A Static pattern needs no scan data: it never scans.)
        bool unchanged = latest.mode() == DisplayMode::Static
                      || (have_pattern_ && same_scan_content(latest, pat_));
        pat_ = latest;
        have_pattern_ = true;
        oneshot_pending_ = (pat_.mode() == DisplayMode::Oneshot);
        // V1 Triggered free-runs (constants.h): a re-streamed frame must NOT
        // restart the row walk at 0 — that would light rows 0..k more often
        // than the rest and re-impose the controller's refresh period on the
        // light. Keep the row phase; only a transition from a non-Triggered
        // pattern starts at row 0. Drain-to-latest above already drops
        // intermediate patterns.
        if (pat_.mode() == DisplayMode::Triggered) {
            if (!triggered_active_) triggered_next_row_ = 0;
            triggered_active_ = true;
        } else {
            triggered_active_   = false;
        }
#if PANEL_CONSOLE
        if (!unchanged) {
            dwt_ensure();
            uint32_t c0 = m33_hw->dwt_cyccnt;
            rebuild_scan_data();
            uint32_t cyc = m33_hw->dwt_cyccnt - c0;
            s_build_cyc_count = s_build_cyc_count + 1;
            s_build_cyc_total = s_build_cyc_total + cyc;
            if (cyc < s_build_cyc_min) s_build_cyc_min = cyc;
            if (cyc > s_build_cyc_max) s_build_cyc_max = cyc;
        }
#else
        if (!unchanged) rebuild_scan_data();
#endif
        if (pops > 1) frames_skipped_ += (pops - 1);
    }

    if (!have_pattern_) {
        return;  // boot state — rows already OFF + cols already OFF via initialize()
    }

    switch (pat_.mode()) {
        case DisplayMode::Persistent:
            // V1 Persistent: scan one frame; loop1() re-enters update() and
            // we scan again. Pattern stays loaded until next message replaces
            // it.
            // Not time for the next scan yet: back to loop1(), which re-enters
            // update() and looks at the queues again (display.h, pace_*).
            if (!scan_due()) break;
            show();
            break;

        case DisplayMode::Oneshot:
            // V1 Oneshot: scan exactly one full frame after the message
            // arrives, then go idle (display dark) until the next message.
            if (oneshot_pending_) {
                show();
                oneshot_pending_ = false;
            }
            break;

        case DisplayMode::Triggered: {
            // V1 Triggered (0x12 / 0x32 / 0x52 / 0x62), free-running: one
            // row per EINT trigger edge (falling, or rising if the
            // Triggered configuration says so), wrapping 19 -> 0,
            // forever, until a non-Triggered pattern arrives. Return after
            // EVERY row so loop1() re-enters update() and a re-streamed frame
            // is dequeued between rows (drain-to-latest), not one whole frame
            // late. A missing trigger source leaves the panel dark but armed.
            // The 1 ms bound keeps the 5-deep display queue serviced while
            // edges are absent: the controller re-streams at 300 Hz (3.3 ms)
            // and core 0 drops on a full queue, so anything longer than
            // ~15 ms here would leave a stale frame as the first one shown
            // when the scanner restarts (Codex review, 2026-09-22). With
            // edges present (63 µs apart on the Bergamo) it never fires.
            if (!triggered_active_) break;
            if (!wait_eint_edge(1000, scan_trig_rising(scan_cfg_))) break;
            // next-steps-pr-15.md #1 / gh-16 #1: a faulted row must not
            // advance the row counter — that would consume the EINT edge
            // without the row ever displaying. Retry the SAME row on the
            // next edge instead.
            if (show_row(triggered_next_row_)) {
                triggered_next_row_ = (uint8_t)((triggered_next_row_ + 1) % PANEL_SIZE);
            }
            break;
        }

        case DisplayMode::Gated:
            // V1 Gated (0x13 / 0x33): EINT level is a global LED output-
            // enable mask. While HIGH, refresh the latest queued pattern
            // (Persistent-like behavior — the spec's "continuous refresh
            // while HIGH" matches this without requiring the controller to
            // re-stream at 1 kHz). While LOW, do nothing — drain-to-
            // latest above keeps the queue from backing up; new patterns are
            // accepted but not visibly displayed (g6_01:218).
            if (eint_high()) {
                // Not time for the next scan yet (as Persistent above).
                if (!scan_due()) break;
                show_gated();
            }
            break;

        case DisplayMode::Static:
            // Debug single-LED hold: light the LED once, then leave the pins
            // alone until the hold ends (top of update()).
            if (static_pending_) {
                static_pending_ = false;
                static_begin();
            }
            break;
    }
}


void Display::static_begin() {
    // Announce first, then look at the message count (core 0 does the mirror
    // image in wait_static_led_dark: count first, then look at the flag), so
    // one side always sees the other and the LED is never lit across flash
    // work. A message that arrived after this command was queued has already
    // ended the hold before it began.
    static_led_lit = true;
    __dmb();
    uint8_t r = pat_.static_row(), c = pat_.static_col();
    if (message_count != pat_.static_token()
            || r >= PANEL_SIZE || c >= PANEL_SIZE
            || !twopio_static_hold(layout_to_sch_row[r][c], layout_to_sch_col[r][c])) {
        static_led_lit = false;
        have_pattern_ = false;
        return;
    }
    static_until_us_ = time_us_64() + (uint64_t)pat_.static_hold_ms() * 1000u;
    static_active_ = true;
}


void Display::static_end() {
    twopio_static_release();
    static_active_ = false;
    static_led_lit = false;
}


void Display::enter_error_display(uint32_t slot) {
    // Snapshot the live display state. Pattern is copyable (only an Eigen
    // 20x20 + scalars), so by-value is fine. A Triggered pattern does not
    // resume after the window (exit_error_display), so its row state isn't
    // saved.
    // An error glyph ends a single-LED hold for good: the glyph needs the
    // scanner, and the hold does not resume after the window.
    if (static_active_) static_end();
    static_pending_ = false;
    if (pat_.mode() == DisplayMode::Static) have_pattern_ = false;

    saved_pattern_            = pat_;
    saved_have_pattern_       = have_pattern_;
    saved_oneshot_pending_    = oneshot_pending_;
    // A panel with no known type keeps no content: after the glyph (PE06, or
    // any other) it is dark. What could be on it is the face shown after a
    // firmware update, which the refused frame has already retired, and a
    // Stop sent while the glyph shows is not seen (messenger.cpp).
    if (!scan_cfg_.typed) saved_have_pattern_ = false;

    // Load the error glyph. Fall back to slot 0 ("ERR") if the requested
    // slot is unprogrammed, and fall back to the compiled-in glyph if even
    // that fails (blob missing/corrupt).
    bool ok = predef::load_into(error_pattern_, slot);
    if (!ok && slot != 0) {
        ok = predef::load_into(error_pattern_, 0);
    }
    if (!ok) {
        predef::load_fallback_err(error_pattern_);
    }

    pat_                  = error_pattern_;
    have_pattern_         = true;
    oneshot_pending_      = false;     // Persistent within the error window
    triggered_active_     = false;     // Triggered does not resume (exit_error_display)
    pat_scanned_          = true;      // not a queued frame
    rebuild_scan_data();
    error_slot_           = slot;
    error_until_us_       = time_us_64() + ERROR_DISPLAY_DURATION_US;
    error_display_active  = true;      // single-writer; volatile suffices
}


void Display::rebuild_scan_data() {
    // The counted scan (scan_logic.h) for every frame: the unit pulses come
    // from the window table of the pattern's display mode (Triggered: the
    // Triggered table, set or derived; every other mode: the standard
    // table), the dead times of the panel's type, the scan mode and the
    // pattern's range. A range
    // that does not exist, or a table whose row is over the budget, gives
    // dark units.
    uint16_t win[Bank::kNumBanks];
    if (pat_.mode() == DisplayMode::Triggered) {
        scan_trig_windows(scan_cfg_, win);
    } else {
        for (int k = 0; k < Bank::kNumBanks; k++) win[k] = scan_cfg_.window_ns[k];
    }
    Scan::Units units = Scan::units_for(win, scan_cfg_.dead_ns,
                                        scan_cfg_.mode == ScanMode::BankWindows,
                                        pat_.range(), cycles_per_us);
    scan_planes_ = precompute_scan_data(pat_, units);
    twopio_precompute(scan_planes_);
}


void Display::drop_host_content() {
    // Frames core 0 queued for the old type.
    Pattern discarded;
    while (queue_try_remove(&display_queue_, &discarded)) { /* drop */ }
    // Whatever an error glyph would restore.
    saved_have_pattern_ = false;
    // While a glyph shows, pat_ is the glyph: it stays until its time is up.
    if (error_display_active) return;
    if (static_active_) static_end();
    static_pending_   = false;
    have_pattern_     = false;
    oneshot_pending_  = false;
    triggered_active_ = false;
}


void Display::exit_error_display() {
    error_display_active = false;

    if (!saved_have_pattern_) {
        // Nothing was displayed before the error — go dark.
        have_pattern_     = false;
        oneshot_pending_  = false;
        triggered_active_ = false;
        return;
    }

    if (saved_pattern_.mode() == DisplayMode::Triggered) {
        // Free-running Triggered does not resume after an error: go dark
        // until the next command. Messenger ignores every command during the
        // window (spec receive-and-ignore), so a STOP / ALL_OFF sent then is
        // lost — resuming would light the stale frame on every line edge
        // forever. A controller mid-trial re-streams within ~3 ms, which
        // restarts Triggered at row 0.
        have_pattern_     = false;
        oneshot_pending_  = false;
        triggered_active_ = false;
        return;
    }

    if (saved_pattern_.mode() == DisplayMode::Oneshot && !saved_oneshot_pending_) {
        // The previous Oneshot had already completed its single scan; the
        // panel was dark before the error. Don't re-display it.
        have_pattern_     = false;
        oneshot_pending_  = false;
        triggered_active_ = false;
        return;
    }

    pat_                = saved_pattern_;
    have_pattern_       = true;
    oneshot_pending_    = saved_oneshot_pending_;
    triggered_active_   = false;       // only non-Triggered patterns get here
    pat_scanned_        = true;        // restored, not a newly queued frame
    rebuild_scan_data();
}


// Is it time (within a short slice) for the next Persistent or Gated scan?
// show() and show_gated() wait out the slice themselves (pace_wait()), so
// the scan still starts on the period. The slice only has to be longer than
// one pass of update() with empty queues.
bool Display::scan_due() {
    const uint32_t kSliceUs = 30;
    if (!pace_armed_) return true;
    uint32_t since = time_us_32() - pace_start_us_;
    return since + kSliceUs >= display_target_period_us;
}

// Wait until one period after the start of the last completed scan. The
// first scan, and one that comes later than that, start at once.
void Display::pace_wait() {
    if (!pace_armed_) return;
    uint32_t since = time_us_32() - pace_start_us_;
    uint32_t period = display_target_period_us;
    if (since < period) busy_wait_us(period - since);
}


bool Display::show_row(int r) {
    // Drive one row, all 60 planes, for the current pat_. Called by:
    //   - show_gated() in the 20-row loop with per-row EINT check
    //   - Triggered: one call per EINT trigger edge
    // (show() scans whole frames through twopio_scan_frame() instead.)
    //
    // Returns false if the row faulted (two-PIO completion-poll timeout).
    //
    // The row pin is LOW (LEDs enabled) for the row length of scan_logic.h:
    // the four windows of the table in use, scaled by the range, plus about
    // 1.3 us. After the planes complete the row goes HIGH (= OFF); the panel
    // is dark between rows.
    //
    // Triggered: the canonical use is resonant-scanner line sync, one row
    // per line clock edge, and the whole row must finish inside the
    // turnaround gap (~18 us on the Bergamo). The row is set by the
    // Triggered table (0x07; standard table / 3 when none is set) and the
    // range; the host checks it, plus ~1 us trigger-to-LED latency, against
    // the gap and the line period.
    //
    // Gated: the mid-scan HIGH->LOW response latency is one row (the level
    // is checked before each row in show_gated()), at most 50 us.
    return twopio_scan_row(r, scan_planes_);
}


void Display::show() {
    // One full 20-row scan.
    //
    // The scan period is fixed (display_target_period_us, 1 kHz), so a
    // Persistent frame's light is proportional to the lit time of its rows.
    // The wait is here, before the scan, measured from the start of the scan
    // before it (display.h, pace_*), so the frame build that ran since then
    // is inside the period. The first scan, and one that comes later than a
    // period after the last, start at once.
    pace_wait();
    uint32_t t_start = time_us_32();
#if PANEL_CONSOLE
    note_scan_start(t_start, pat_.mode() == DisplayMode::Persistent);
#endif
#if STAGE2_SELFTEST || PANEL_CONSOLE
    dwt_ensure();
    uint32_t c_start = m33_hw->dwt_cyccnt;   // cycle-precise scan-time start
#endif

    // One DMA-fed two-PIO burst per row; core 1 only arms + polls.
    bool frame_ok = twopio_scan_frame(scan_planes_);
    if (!frame_ok) {
        // Faulted frame: twopio already aborted DMA + re-primed the SMs. Skip
        // this frame's period pad + scan-stats accounting (a timeout would skew
        // the timing stats) and let loop1() re-enter. twopio_get_timeouts()
        // surfaces the fault count in the SPI_DIAG dump.
        return;
    }

    uint32_t t_scan_end = time_us_32();
    uint32_t scan_us    = t_scan_end - t_start;
#if STAGE2_SELFTEST || PANEL_CONSOLE
    uint32_t scan_cyc   = m33_hw->dwt_cyccnt - c_start;   // scan-only cycles
#endif

    uint32_t target = display_target_period_us;
    // No wait after the scan (it is before the next one). The period in the
    // stats is start to start for a Persistent pattern that is scanning in
    // step, so a frame build that lengthens a period shows in them; for any
    // other scan (a One-shot frame, the first scan after a pause) it is the
    // time this scan claims, as before: the scan time, at least one period.
    uint32_t since_last = t_start - pace_start_us_;
    bool persistent = (pat_.mode() == DisplayMode::Persistent);
    bool in_step = pace_armed_ && pace_persistent_ && persistent
                && since_last < 4u * target;
    uint32_t period_us = in_step ? since_last
                                 : ((scan_us < target) ? target : scan_us);
    pace_start_us_   = t_start;
    pace_armed_      = true;
    pace_persistent_ = persistent;
    pat_scanned_     = true;

    // Update rolling stats. Single-writer (core 1 only); reader on core 0
    // tolerates the racy snapshot.
    s_scan_count++;
    s_period_us_total += period_us;
    s_scan_us_total   += scan_us;
    if (period_us < s_period_us_min) s_period_us_min = period_us;
    if (period_us > s_period_us_max) s_period_us_max = period_us;
    if (scan_us   < s_scan_us_min)   s_scan_us_min   = scan_us;
    if (scan_us   > s_scan_us_max)   s_scan_us_max   = scan_us;
#if STAGE2_SELFTEST || PANEL_CONSOLE
    s_scan_cyc_count++;
    s_scan_cyc_total += scan_cyc;
    if (scan_cyc < s_scan_cyc_min) s_scan_cyc_min = scan_cyc;
    if (scan_cyc > s_scan_cyc_max) s_scan_cyc_max = scan_cyc;
#endif
}


void Display::show_gated() {
    // Gated full-frame scan: 20 rows with a per-row EINT-level check, at
    // the scan period of Persistent (1 kHz default), so the light while the
    // gate is HIGH matches Persistent.
    //
    // EINT mid-scan response: per-row granularity (one row, at most 48 us).
    //
    // On EINT deassert mid-scan: abandon the remaining rows and return, so
    // the panel is dark within one row. Rows that fired have already had
    // their row pin set HIGH = OFF.
    //
    // On a row fault (two-PIO completion-poll timeout, gh-16 #1): the same
    // abort. twopio's self-heal already drove the pins dark; the next
    // update() re-enters show_gated() (EINT still asserted) and rescans from
    // row 0, so the faulted row is retried.
    //
    // The period wait is before the scan, counted from the start of the last
    // completed scan, as in show() (display.h, pace_*). update() comes here
    // only when at most a short slice of the period is left (scan_due()), so
    // this wait is some tens of microseconds. A scan that the gate or a
    // fault ends early leaves the pace where it was, so the next HIGH level
    // starts a scan at once if a period has gone by.
    pace_wait();
    // The gate can have dropped during that wait: no scan.
    if (!eint_high()) return;
    uint32_t t_start = time_us_32();
    for (int r = 0; r < PANEL_SIZE; r++) {
        if (!eint_high()) return;
        if (!show_row(r)) return;
    }
    // Full scan completed: no wait here (it is before the next scan).
    pace_start_us_   = t_start;
    pace_armed_      = true;
    pace_persistent_ = false;
    pat_scanned_     = true;
}
