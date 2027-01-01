#include "constants.h"
#include "display.h"
#include "bcm.h"
#include "display_scan_twopio.h"
#include "layout.h"
#include "predef_patterns.h"
#include "scan_config.h"
#include "protocol.h"
#include <hardware/pio.h>
#include <hardware/gpio.h>
#include <hardware/sync.h>
#include <pico/time.h>


// EINT (GP45) fast read. The pin is in the high GPIO bank (bits 32..47 of
// sio_hw->gpio_hi_in). Reading the SIO register directly is ~10 ns vs
// gpio_get()'s function-call overhead. Same pattern as the prototype's
// G6_Panels_Test_Firmware/single_led/src/main.cpp:wait_for_trigger.
static inline bool eint_high() {
    return (sio_hw->gpio_hi_in & (1u << (EINT_PIN - 32))) != 0;
}

// Triggered fires on the FALLING edge; Gated is lit while EINT is HIGH
// (constants.h). Only Triggered changed polarity in v1.3.0 — the 2P line clock
// is LOW during the turnaround gap, the window the display may light.


// Tight-poll wait for an EINT falling (HIGH->LOW) edge with a wall-clock
// timeout. First waits for HIGH (re-arm — handles the case where the pin is
// still LOW from a prior edge), then for the HIGH->LOW transition. Returns
// false if the timeout expires in either phase, true on edge detected. The
// 64-bit `time_us_64()` read is ~50 ns; well below the 125 µs
// min-edge-period at the spec's 8 kHz target.
static bool wait_eint_edge(uint32_t timeout_us) {
    uint64_t deadline = time_us_64() + timeout_us;

    // Phase 1: wait for HIGH (re-arm). If already HIGH we skip.
    while (!eint_high()) {
        if (time_us_64() >= deadline) return false;
        tight_loop_contents();
    }
    // Phase 2: wait for HIGH -> LOW (the trigger edge).
    while (eint_high()) {
        if (time_us_64() >= deadline) return false;
        tight_loop_contents();
    }
    return true;
}

// ---- Scan timing instrumentation + target-period enforcement ----
//
// Default 1000 µs = 1 kHz refresh. Tunable at runtime via the selftest 'r'
// command. At low duty_cycle the scan completes in tens of µs and we busy-
// wait for the remaining time to maintain a constant scan period; this is
// what gives duty_cycle its intended linear-PWM brightness semantics.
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
// level, duty cycle and display mode (mode selects the BCM base). ~400 byte
// compares — far cheaper than precompute_bcm_data().
static bool same_scan_content(Pattern &a, Pattern &b) {
    return a.mode() == b.mode() && a.gray_level() == b.gray_level()
        && a.duty_cycle() == b.duty_cycle() && a.matrix() == b.matrix();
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
    // LOW has no falling edge (Triggered never fires) and is below the Gated
    // HIGH = visible level.
    gpio_init(EINT_PIN);
    gpio_set_dir(EINT_PIN, GPIO_IN);
    gpio_pull_down(EINT_PIN);
}


void Display::update() {
    // LAB-286: a scan-mode / window-table change from core 0 takes effect
    // before the next frame. Rebuild whatever is showing now (pattern or
    // error glyph); later rebuilds pick up scan_cfg_ on their own.
    if (scan_config_poll(scan_cfg_) && have_pattern_
            && pat_.mode() != DisplayMode::Static) {
        rebuild_scan_data();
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
    Pattern latest;
    int pops = 0;
    while (queue_try_remove(&display_queue_, &latest)) {
        pops++;
    }
    if (pops > 0) {
        // Whatever arrived replaces a single-LED hold (a new hold included).
        if (static_active_) static_end();
        static_pending_ = (latest.mode() == DisplayMode::Static);
        // The controller re-streams the same frame continuously (300 Hz on the
        // 2P rigs). Rebuilding scan data costs ~100-150 µs — one or two line
        // clock edges in Triggered — so skip it when nothing would change:
        // the scan data already describes pat_ (every pat_ assignment is
        // followed by a rebuild) and was built with the base `latest` needs
        // (the selftest 'b' retune re-pushes the same pattern to rebuild).
        // (A Static pattern needs no scan data: it never scans.)
        bool unchanged = latest.mode() == DisplayMode::Static
                      || (have_pattern_ && same_scan_content(latest, pat_)
                          && bcm_base_on_us_for(latest) == precomputed_base_us_);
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
        if (!unchanged) rebuild_scan_data();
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
            // row per EINT asserting (HIGH->LOW) edge, wrapping 19 -> 0,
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
            if (!wait_eint_edge(1'000)) break;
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
    rebuild_scan_data();
    error_until_us_       = time_us_64() + ERROR_DISPLAY_DURATION_US;
    error_display_active  = true;      // single-writer; volatile suffices
}


void Display::rebuild_scan_data() {
    float base_on_us = bcm_base_on_us_for(pat_);   // read once (see bcm.h)
    if (scan_cfg_.mode != ScanMode::BankWindows) {
        scan_planes_ = precompute_bcm_data(pat_, base_on_us);
    } else if (pat_.mode() == DisplayMode::Triggered && scan_cfg_.trig_set) {
        // The Triggered table is in ns as lit: no base scaling.
        scan_planes_ = precompute_bank_data(pat_, BCM_BASE_ON_US, scan_cfg_.trig_ns);
    } else {
        scan_planes_ = precompute_bank_data(pat_, base_on_us, scan_cfg_.window_ns);
    }
    twopio_precompute(scan_planes_);
    precomputed_base_us_ = base_on_us;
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
    rebuild_scan_data();
}


bool Display::show_row(int r) {
    // Drive one row × all bit-planes for the current pat_. Called by:
    //   - show_gated() in the 20-row loop with per-row EINT check
    //   - V1 Triggered: one call per EINT trigger edge
    //
    // (show() scans whole frames through twopio_scan_frame() instead.)
    //
    // Returns false if the row faulted (two-PIO completion-poll timeout).
    //
    //   N = 1 for Gray_2 (single weight-15 plane)
    //   N = 4 for Gray_16 (weights {1, 2, 4, 8})
    //   LAB-286 bank windows: N = 4 / 16 (one window per LED bank, the
    //   Gray_16 bit-planes inside each window). The row length is the sum
    //   of the window table (44.9 µs at Option B, duty 255) instead of 45 µs.
    //
    // Strict-off (duty_cycle == 0): bcm_plane_data column words are all
    // zero (precompute_bcm_data guard); the row still scans but drives no
    // LEDs.
    //
    // ---- Timing (duty_cycle controls LED-on window) ----------------------
    // Per-row drive time = the window the row pin is LOW (LEDs enabled).
    // Scales with duty_cycle and gray_level, at the 3 µs base (Persistent,
    // Oneshot, Gated):
    //   Gray_2  duty=255: ~45 µs   duty=128: ~23 µs   duty=85: ~15 µs
    //   Gray_2  duty=64:  ~11 µs   duty=1:    ~1-3 µs (PIO floor)
    //   Gray_16 duty=255: ~50 µs   duty=128: ~25 µs   duty=85: ~17 µs
    //   Gray_16 duty=1:   ~5 µs (4× plane floor)
    // After the planes complete, show_row sets the row HIGH (=OFF) on exit;
    // the panel is naturally dark between rows.
    //
    // Implications for V1 Triggered (0x12 / 0x32), 1 µs base (constants.h):
    //   Canonical use case is resonant-scanner line sync: one row per line
    //   clock edge, and the whole row must finish inside the turnaround gap
    //   (~18 µs on the Bergamo). Gray_16 duty=255 ≈ 15 µs + ~1 µs
    //   trigger→LED latency; duty=191 ≈ 11 µs, the rig-recommended ceiling.
    //   See g6_01-panel-protocol.md § Timing considerations for the full
    //   table. **Bench-test the intended (duty_cycle, EINT freq, gray level)
    //   combination before production.**
    //
    // Implications for V1 Gated (0x13 / 0x33):
    //   Mid-scan HIGH->LOW response latency ≈ one per_row_drive_time
    //   (we check eint_high() before each row in show_gated). At full
    //   duty that's ~50 µs; at low duty it's a few µs. Spec wording is
    //   "within one bit-plane interval" — per-row is a documented
    //   departure (see plan).
    // ----------------------------------------------------------------------
    // v0.3.1: both axes are PIO/DMA-driven — one autonomous burst scans this
    // row through all planes. Reached by Triggered (one call per EINT
    // trigger edge) and Gated (one call per row, level checked between rows).
    return twopio_scan_row(r, scan_planes_);
}


void Display::show() {
    // Full 20-row BCM scan. Walks all rows pushing N bit-planes' worth of
    // (col_word, pio_delay) pairs through the PIO TX FIFO via show_row().
    //
    // After the scan, busy-wait until `display_target_period_us` has elapsed
    // since the start of this scan. This enforces a fixed scan rate so that
    // brightness ∝ ON_time / Period. Without this, low-duty_cycle scans
    // complete in tens of µs and loop1() calls show() back-to-back — the
    // LED-off portion of the duty cycle shrinks, collapsing the
    // duty_cycle=1 vs duty_cycle=255 brightness ratio from the intended
    // ~260x to a useless ~4x.

    uint32_t t_start = time_us_32();
#if STAGE2_SELFTEST || PANEL_CONSOLE
    dwt_ensure();
    uint32_t c_start = m33_hw->dwt_cyccnt;   // cycle-precise scan-time start
#endif

    // One DMA-fed two-PIO burst per row; core 1 only arms + polls.
    if (!twopio_scan_frame(scan_planes_)) {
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

    // Pad to target period. If the scan already overran the target (e.g.,
    // Gray_16 duty_cycle=255 needs ~920 µs which is close to 1000 µs), skip
    // padding and let the scan rate degrade gracefully.
    uint32_t target = display_target_period_us;
    if (scan_us < target) {
        uint32_t remaining = target - scan_us;
        busy_wait_us(remaining);
    }

    uint32_t t_period_end = time_us_32();
    uint32_t period_us    = t_period_end - t_start;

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
    // Gated full-frame scan: 20 rows with a per-row EINT-level check, then
    // pad to display_target_period_us (1 kHz default) so per-pixel duty
    // matches Persistent — the spec's "standard BCM scan rate" at line 217
    // (g6_01-panel-protocol.md). Without padding, scans would back-to-back
    // and brightness would saturate to ~100% regardless of duty_cycle.
    //
    // EINT mid-scan response: per-row granularity (~one row_drive_time,
    // which itself depends on duty_cycle + gray_level — see show_row).
    // Spec wants "one bit-plane interval"; ~50 µs at full duty is well
    // below behavior-rig-observer perception. Per-plane granularity is a
    // future refinement if needed.
    //
    // On EINT deassert mid-scan: abandon remaining rows AND skip the pad —
    // the goal is "panel dark within one row interval", so we return ASAP
    // and let update() see EINT deasserted and not call show_gated() again.
    // LEDs are already OFF for any rows that didn't fire and rows that DID
    // fire have already had their row pin set HIGH=OFF by show_row's exit.
    //
    // On a row fault (two-PIO completion-poll timeout, gh-16 #1): same
    // abort-and-skip-pad shape. twopio's self-heal already drove the pins
    // dark; the next update() re-enters show_gated() (EINT still asserted)
    // and rescans from row 0, so the faulted row is retried rather than
    // silently skipped for the rest of this pass.
    uint32_t t_start = time_us_32();
    for (int r = 0; r < PANEL_SIZE; r++) {
        if (!eint_high()) return;
        if (!show_row(r)) return;
    }
    // Full scan completed. Pad to target period — LEDs are OFF during the
    // pad (last row's row-OFF already ran), so this neither delays the
    // gate-drop response nor lights anything.
    uint32_t scan_us = time_us_32() - t_start;
    uint32_t target  = display_target_period_us;
    if (scan_us < target) {
        busy_wait_us(target - scan_us);
    }
}
