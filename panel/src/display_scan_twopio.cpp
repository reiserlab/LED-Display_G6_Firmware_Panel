// LAB-43 — v0.3.1 two-PIO scanner implementation. See display_scan_twopio.h.
//
// Ported from G6_Panels_Test_Firmware/test_firmware/single_led/src/main.cpp
// (Phase 4 "PIOFULL", commit bb26a44), adapted for production: per-row
// arm+poll, columns DMA'd directly out of bcm_plane_data[], no jitter-measure
// scaffolding (multicore_lockout / noInterrupts / DWT / GP43 probe stripped).
// Hardened per codex-diff-review (LAB-43): coherent self-healing timeout path,
// start-race-proof completion poll, SDK gpiobase accessor, partial-init unwind,
// input guards, surfaced timeout counter.

#include "constants.h"
#include "bcm.h"
#include "display_scan_twopio.h"


#include <Arduino.h>
#include <hardware/pio.h>
#include <hardware/dma.h>
#include <pico/time.h>

// ---------------------------------------------------------------------------
// PIO programs (identical shape on both axes; same as the donor's PIOFULL).
//
// Row SM (PIO1, GPIOBASE=16, out base GP20, 20 pins). Init pulls all-rows-OFF
// (0xFFFFF) into Y; per row: pull pattern (active row LOW), OUT rows, pull
// delay, delay loop (holds the row for the whole column burst), restore Y,
// OUT all-rows-OFF, wrap to pull (stall for next row).
//   addr 0: pull block            ; init: all-rows-OFF mask
//   addr 1: mov y, osr            ; y = permanent all-rows-OFF
//   addr 2: pull block   [wrap tgt]; row pattern (active row LOW, others HIGH)
//   addr 3: out pins, 20          ; drive rows
//   addr 4: pull block            ; delay count
//   addr 5: mov x, osr
//   addr 6: jmp x--, 6            ; delay loop
//   addr 7: mov osr, y            ; restore all-rows-OFF
//   addr 8: out pins, 20  [wrap]  ; all rows OFF, wrap to addr 2 (stall)
static const uint16_t twopio_row_program_insn[] = {
    0x80a0, 0xa047, 0x80a0, 0x6014, 0x80a0, 0xa027, 0x0046, 0xa0e2, 0x6014,
};
#define TWOPIO_ROW_WRAP_TARGET 2
#define TWOPIO_ROW_WRAP        8
// Per-row non-delay cycles: pull+out+pull+mov+jmp_entry+mov+out = 7.
#define TWOPIO_ROW_OVERHEAD    7

static const pio_program_t twopio_row_program = {
    .instructions = twopio_row_program_insn,
    .length = 9,
    .origin = -1,
    .pio_version = 0,
#if PICO_PIO_VERSION > 0
    .used_gpio_ranges = 0x06,   // ranges 1+2: GPIO 16-47 (PIO1 GPIOBASE=16)
#endif
};

// Col SM (PIO0, GPIOBASE=0, out base GP0, 20 pins). The retired v0.2.1
// single-PIO led_col_program with the terminal `irq wait 0` removed — the col SM
// loops autonomously, pulling the next {pattern, delay} as soon as DMA
// provides it, and stalls at `pull block` when DMA stops feeding it.
static const uint16_t twopio_col_program_insn[] = {
    0x80a0, 0xa047, 0x80a0, 0x6014, 0x80a0, 0xa027, 0x0046, 0xa0e2, 0x6014,
};
#define TWOPIO_COL_WRAP_TARGET 2
#define TWOPIO_COL_WRAP        8
// Per-bit-plane non-delay cycles (for the row-hold sum), distinct from
// bcm.cpp's PIO_ON_OVERHEAD_CYCLES (=5) which governs column ON brightness.
#define TWOPIO_COL_OVERHEAD    7

static const pio_program_t twopio_col_program = {
    .instructions = twopio_col_program_insn,
    .length = 9,
    .origin = -1,
    .pio_version = 0,
#if PICO_PIO_VERSION > 0
    .used_gpio_ranges = 0x03,   // ranges 0+1: GPIO 0-31 (PIO0 GPIOBASE=0)
#endif
};

// ---------------------------------------------------------------------------
// Runtime state
// ---------------------------------------------------------------------------
static PIO  row_pio = nullptr;   // PIO1
static PIO  col_pio = nullptr;   // PIO0
static uint row_sm  = 0;
static uint col_sm  = 0;
static uint row_off = 0;
static uint col_off = 0;
static int  ch_row  = -1;
static int  ch_col  = -1;
static bool twopio_loaded = false;
static bool row_prog_added = false;
static bool col_prog_added = false;

// Surfaced fault telemetry: incremented on every per-row completion-poll
// timeout (see twopio_scan_row). Read by the SPI_DIAG dump.
static volatile uint32_t scan_timeouts = 0;

// Per-row {pattern, delay} pairs. Pattern is 20-bit inverted one-hot (active
// row LOW). Delay = sum of the row's column bit-plane durations + overhead +
// margin, in PIO cycles. Columns are DMA'd straight from bcm_plane_data[r].
static uint32_t row_data[PANEL_SIZE * 2];

// Per-row completion-poll timeout. A full-duty Gray_16 row burst is ~50 us;
// 2 ms is a generous backstop that only fires on a genuine SM/DMA hang.
// Overridable via build_flags (see pico_v031_twopiotimeouttest in
// platformio.ini) to force the timeout path for repro testing.
#ifndef TWOPIO_ROW_TIMEOUT_US
#define TWOPIO_ROW_TIMEOUT_US 2000u
#endif

uint32_t twopio_get_timeouts() { return scan_timeouts; }

#if SPI_DIAG
// LAB-43 rare-burst hunt: per-row completion-poll duration instrumentation.
// A row whose wait_burst_done() runs longer than its neighbours (but under the
// 2 ms self-heal timeout, so scan_timeouts stays 0) holds that row driven the
// whole time → a localized bright burst. Thresholdless: track the worst single
// -row wait per heartbeat window (read-and-cleared each window) plus the worst
// ever, so a stall shows at ANY duty as rowmax >> the ~scan_us/20 per-row norm.
static volatile uint32_t rowmax_win_us  = 0;   // worst row wait this window
static volatile uint32_t rowmax_win_row = 0;
static volatile uint32_t rowmax_all_us  = 0;   // worst row wait ever
static volatile uint32_t rowmax_all_row = 0;
// win_* = worst since last call (then cleared); all_* = worst since boot.
void twopio_get_longrow(uint32_t &win_us, uint32_t &win_row,
                        uint32_t &all_us, uint32_t &all_row) {
    win_us = rowmax_win_us; win_row = rowmax_win_row;
    all_us = rowmax_all_us; all_row = rowmax_all_row;
    rowmax_win_us = 0; rowmax_win_row = 0;      // read-and-clear per window
}
#endif

// ---------------------------------------------------------------------------
void twopio_fail_dark() {
    if (row_pio) pio_sm_set_enabled(row_pio, row_sm, false);
    if (col_pio) pio_sm_set_enabled(col_pio, col_sm, false);
    for (int c = 0; c < PANEL_SIZE; c++) {
        gpio_set_function(COL_PIN[c], GPIO_FUNC_SIO);
        gpio_set_dir(COL_PIN[c], GPIO_OUT);
        gpio_put(COL_PIN[c], 0);          // cols LOW = OFF (normal polarity)
    }
    for (int r = 0; r < PANEL_SIZE; r++) {
        gpio_set_function(ROW_PIN[r], GPIO_FUNC_SIO);
        gpio_set_dir(ROW_PIN[r], GPIO_OUT);
        gpio_put(ROW_PIN[r], 1);          // rows HIGH = OFF
    }
}

// Release whatever twopio_init() managed to claim, in reverse order. Safe to
// call at any partial-init stage (sentinels guard each step). Restores PIO1's
// GPIO base to 0 only because this module is its only consumer on v0.3.1.
static void twopio_release_resources() {
    if (ch_row >= 0) { dma_channel_abort(ch_row); dma_channel_unclaim(ch_row); ch_row = -1; }
    if (ch_col >= 0) { dma_channel_abort(ch_col); dma_channel_unclaim(ch_col); ch_col = -1; }
    if (row_pio) {
        pio_sm_set_enabled(row_pio, row_sm, false);
        if (row_prog_added) { pio_remove_program(row_pio, &twopio_row_program, row_off); row_prog_added = false; }
        pio_sm_unclaim(row_pio, row_sm);
        pio_set_gpio_base(row_pio, 0);
        row_pio = nullptr;
    }
    if (col_pio) {
        pio_sm_set_enabled(col_pio, col_sm, false);
        if (col_prog_added) { pio_remove_program(col_pio, &twopio_col_program, col_off); col_prog_added = false; }
        pio_sm_unclaim(col_pio, col_sm);
        col_pio = nullptr;
    }
}

// Reset both SMs to entry, clear FIFOs, re-enable, and push the one-time
// all-OFF masks (consumed into Y), leaving both SMs stalled at wrap_target
// (pull block) ready for the first per-row DMA word. Used at init and to
// recover from a completion-poll timeout.
//
// next-steps-pr-15.md #1: a row/col aborted mid-hold is left driven at
// whatever level it had when the timeout fired. Merely pushing the all-off
// word only latches it into Y/OSR for the *next* row's end-of-hold
// restore (addr 7-8, `mov osr,y; out pins,20`) — it doesn't touch the pins
// now. So each axis's all-off level is asserted immediately here via an
// injected `pull` + `out pins` (pio_sm_exec() runs instructions even while
// the SM is disabled — same mechanism the SDK's pio_sm_set_pins() uses).
// The injected `out` goes through the SM's own out-pin mapping (the one
// that demonstrably drives the panel during normal scanning), updating the
// PIO's output latch for real. Do NOT try to do this via SIO + funcsel
// round-trip instead: switching funcsel back to PIO reverts the pad to the
// PIO's stale output latch, undoing the SIO-forced level.
static void twopio_prime() {
    pio_sm_set_enabled(row_pio, row_sm, false);
    pio_sm_set_enabled(col_pio, col_sm, false);
    pio_sm_clear_fifos(row_pio, row_sm);
    pio_sm_clear_fifos(col_pio, col_sm);

    pio_sm_put_blocking(row_pio, row_sm, 0xFFFFFu);   // all rows OFF (HIGH)
    pio_sm_exec(row_pio, row_sm, pio_encode_pull(false, true));
    pio_sm_exec(row_pio, row_sm, pio_encode_out(pio_pins, PANEL_SIZE));
    pio_sm_put_blocking(col_pio, col_sm, 0x00000u);   // all cols OFF (LOW)
    pio_sm_exec(col_pio, col_sm, pio_encode_pull(false, true));
    pio_sm_exec(col_pio, col_sm, pio_encode_out(pio_pins, PANEL_SIZE));

    pio_sm_exec(row_pio, row_sm, pio_encode_jmp(row_off));
    pio_sm_exec(col_pio, col_sm, pio_encode_jmp(col_off));
    pio_sm_set_enabled(row_pio, row_sm, true);
    pio_sm_set_enabled(col_pio, col_sm, true);
    pio_sm_put_blocking(row_pio, row_sm, 0xFFFFFu);   // primes Y for the next row's restore
    pio_sm_put_blocking(col_pio, col_sm, 0x00000u);
}

// ---------------------------------------------------------------------------
// Static hold (debug). Same mechanism as twopio_prime(): with the state
// machines stopped, a word is pushed and an injected `pull` + `out pins` puts
// it on the pins through the SM's own pin mapping. Columns first, so the LED
// lights on the row edge; twopio_prime() ends the hold (all off, then re-arm).
bool twopio_static_hold(int sch_row, int sch_col) {
    if (!twopio_loaded) return false;
    if ((unsigned)sch_row >= (unsigned)PANEL_SIZE ||
        (unsigned)sch_col >= (unsigned)PANEL_SIZE) return false;
    pio_sm_set_enabled(row_pio, row_sm, false);
    pio_sm_set_enabled(col_pio, col_sm, false);
    pio_sm_clear_fifos(row_pio, row_sm);
    pio_sm_clear_fifos(col_pio, col_sm);

    pio_sm_put_blocking(col_pio, col_sm, 1u << (COL_PIN[sch_col] - COL_PIN[0]));
    pio_sm_exec(col_pio, col_sm, pio_encode_pull(false, true));
    pio_sm_exec(col_pio, col_sm, pio_encode_out(pio_pins, PANEL_SIZE));
    pio_sm_put_blocking(row_pio, row_sm, 0xFFFFFu & ~(1u << (ROW_PIN[sch_row] - ROW_PIN[0])));
    pio_sm_exec(row_pio, row_sm, pio_encode_pull(false, true));
    pio_sm_exec(row_pio, row_sm, pio_encode_out(pio_pins, PANEL_SIZE));
    return true;
}

void twopio_static_release() {
    if (twopio_loaded) twopio_prime();
}

// ---------------------------------------------------------------------------
bool twopio_init() {
    if (twopio_loaded) return true;

    // Hardware-layout assumptions this scanner bakes in (v0.3.1 constants):
    // columns contiguous from GP0, rows contiguous from GP20. If the pin table
    // ever changes, fail loudly here rather than silently driving wrong pins.
    if (COL_PIN[0] != 0 || ROW_PIN[0] != 20) {
        Serial.println("ERR: twopio expects COL_PIN[0]=0, ROW_PIN[0]=20");
        return false;
    }
    for (int i = 0; i < PANEL_SIZE; i++) {
        if (COL_PIN[i] != (uint8_t)i || ROW_PIN[i] != (uint8_t)(20 + i)) {
            Serial.println("ERR: twopio expects contiguous COL GP0-19 / ROW GP20-39");
            return false;
        }
    }

    // Row program on PIO1 with GPIOBASE=16 (covers GP16-47 → reaches GP20-39).
    // Use the SDK accessor (state-checked) rather than a raw gpiobase write.
    row_pio = pio1;
    if (pio_set_gpio_base(row_pio, 16) != PICO_OK) {
        Serial.println("ERR: twopio pio_set_gpio_base(pio1,16) failed");
        row_pio = nullptr;
        return false;
    }
    int rsm = pio_claim_unused_sm(row_pio, false);
    if (rsm < 0 || !pio_can_add_program(row_pio, &twopio_row_program)) {
        Serial.println("ERR: twopio row program: no SM/space on PIO1");
        if (rsm >= 0) pio_sm_unclaim(row_pio, (uint)rsm);
        pio_set_gpio_base(row_pio, 0);
        row_pio = nullptr;
        return false;
    }
    row_sm  = (uint)rsm;
    row_off = pio_add_program(row_pio, &twopio_row_program);
    row_prog_added = true;

    // Col program on PIO0 (GPIOBASE 0 → reaches GP0-19); set explicitly.
    col_pio = pio0;
    if (pio_set_gpio_base(col_pio, 0) != PICO_OK) {
        Serial.println("ERR: twopio pio_set_gpio_base(pio0,0) failed");
        col_pio = nullptr;
        twopio_release_resources();
        return false;
    }
    int csm = pio_claim_unused_sm(col_pio, false);
    if (csm < 0 || !pio_can_add_program(col_pio, &twopio_col_program)) {
        Serial.println("ERR: twopio col program: no SM/space on PIO0");
        if (csm >= 0) pio_sm_unclaim(col_pio, (uint)csm);
        col_pio = nullptr;
        twopio_release_resources();
        return false;
    }
    col_sm  = (uint)csm;
    col_off = pio_add_program(col_pio, &twopio_col_program);
    col_prog_added = true;

    // SM configs. out_pins takes the absolute GPIO number; hardware subtracts
    // the per-PIO GPIOBASE. Shift right, manual pull, 20 OUT pins, full sysclk.
    pio_sm_config rc = pio_get_default_sm_config();
    sm_config_set_wrap(&rc, row_off + TWOPIO_ROW_WRAP_TARGET, row_off + TWOPIO_ROW_WRAP);
    sm_config_set_out_pins(&rc, ROW_PIN[0], PANEL_SIZE);
    sm_config_set_clkdiv(&rc, 1.0f);
    sm_config_set_out_shift(&rc, true, false, 32);
    pio_sm_init(row_pio, row_sm, row_off, &rc);
    pio_sm_set_consecutive_pindirs(row_pio, row_sm, ROW_PIN[0], PANEL_SIZE, true);

    pio_sm_config cc = pio_get_default_sm_config();
    sm_config_set_wrap(&cc, col_off + TWOPIO_COL_WRAP_TARGET, col_off + TWOPIO_COL_WRAP);
    sm_config_set_out_pins(&cc, COL_PIN[0], PANEL_SIZE);
    sm_config_set_clkdiv(&cc, 1.0f);
    sm_config_set_out_shift(&cc, true, false, 32);
    pio_sm_init(col_pio, col_sm, col_off, &cc);
    pio_sm_set_consecutive_pindirs(col_pio, col_sm, COL_PIN[0], PANEL_SIZE, true);

    // Switch pin funcsel from SIO (set by Display::initialize()) to PIO. After
    // this, any gpio_init() on these pins silently breaks PIO output — do not
    // re-init col/row pins downstream.
    for (int r = 0; r < PANEL_SIZE; r++) pio_gpio_init(row_pio, ROW_PIN[r]);
    for (int c = 0; c < PANEL_SIZE; c++) pio_gpio_init(col_pio, COL_PIN[c]);

    // Two DMA channels, DREQ-paced by the two TX FIFOs. write addr fixed at the
    // FIFO, read addr incrementing; per-row code sets read addr + trans count.
    ch_row = dma_claim_unused_channel(false);
    ch_col = dma_claim_unused_channel(false);
    if (ch_row < 0 || ch_col < 0) {
        Serial.println("ERR: twopio cannot claim 2 DMA channels");
        twopio_release_resources();   // unclaims SMs/programs/gpiobase + any DMA
        return false;
    }
    dma_channel_config dr = dma_channel_get_default_config(ch_row);
    channel_config_set_transfer_data_size(&dr, DMA_SIZE_32);
    channel_config_set_read_increment(&dr, true);
    channel_config_set_write_increment(&dr, false);
    channel_config_set_dreq(&dr, pio_get_dreq(row_pio, row_sm, true));
    dma_channel_configure(ch_row, &dr, &row_pio->txf[row_sm], &row_data[0], 2, false);

    dma_channel_config dc = dma_channel_get_default_config(ch_col);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pio_get_dreq(col_pio, col_sm, true));
    dma_channel_configure(ch_col, &dc, &col_pio->txf[col_sm], &bcm_plane_data[0][0][0], 2, false);

    twopio_prime();
    twopio_loaded = true;
    Serial.print("TWOPIO OK: row=pio");
    Serial.print(pio_get_index(row_pio)); Serial.print("/sm"); Serial.print(row_sm);
    Serial.print(" col=pio");
    Serial.print(pio_get_index(col_pio)); Serial.print("/sm"); Serial.print(col_sm);
    Serial.print(" dma row="); Serial.print(ch_row);
    Serial.print(" col="); Serial.println(ch_col);
    return true;
}

// ---------------------------------------------------------------------------
void twopio_precompute(int nplanes) {
    if (nplanes < 1) nplanes = 1;
    if (nplanes > BCM_MAX_PLANES) nplanes = BCM_MAX_PLANES;
    const uint32_t ALL_ROWS_OFF_20  = 0xFFFFFu;   // 20-bit, all rows HIGH = OFF
    const uint32_t ROW_SAFETY_MARGIN = 10;        // PIO cycles of overshoot
#if DIM_SCAN_TEST
    // dim_logic.h computes the row length from the same two numbers.
    static_assert(TWOPIO_COL_OVERHEAD == Dim::kPlaneOverheadCycles, "dim row budget: plane overhead");
    static_assert(ROW_SAFETY_MARGIN == Dim::kRowMarginCycles, "dim row budget: row margin");
#endif
#if FRAME_FAST_PATH
    // Test build: every builder in bcm.cpp writes the same delay words in all
    // 20 rows (they depend on the table, duty and gray level, not on the
    // pixels), so the row hold is summed once, from row 0, and not 20 times
    // over up to 60 planes on every frame change. A builder with per-row
    // delays would need the per-row sum below again.
    uint32_t total_col_cycles = 0;
    for (int p = 0; p < nplanes; p++) {
        total_col_cycles += bcm_plane_data[0][p][1] + TWOPIO_COL_OVERHEAD;
    }
    total_col_cycles += ROW_SAFETY_MARGIN;
    const uint32_t hold = (total_col_cycles > TWOPIO_ROW_OVERHEAD)
                        ? (total_col_cycles - TWOPIO_ROW_OVERHEAD) : 1;
    for (int r = 0; r < PANEL_SIZE; r++) {
        // Inverted one-hot on the GP20 base (ROW_PIN[r]-20 → bit 0..19).
        row_data[r * 2 + 0] = ALL_ROWS_OFF_20 & ~(1UL << (ROW_PIN[r] - 20));
        row_data[r * 2 + 1] = hold;
    }
#else
    for (int r = 0; r < PANEL_SIZE; r++) {
        // Inverted one-hot on the GP20 base (ROW_PIN[r]-20 → bit 0..19).
        row_data[r * 2 + 0] = ALL_ROWS_OFF_20 & ~(1UL << (ROW_PIN[r] - 20));
        // Row hold = sum of the row's column plane wall-clock durations.
        uint32_t total_col_cycles = 0;
        for (int p = 0; p < nplanes; p++) {
            total_col_cycles += bcm_plane_data[r][p][1] + TWOPIO_COL_OVERHEAD;
        }
        total_col_cycles += ROW_SAFETY_MARGIN;
        row_data[r * 2 + 1] = (total_col_cycles > TWOPIO_ROW_OVERHEAD)
                            ? (total_col_cycles - TWOPIO_ROW_OVERHEAD) : 1;
    }
#endif
}

// Block until the in-flight row burst completes, or timeout. The col-DMA
// completion gate uses transfer_count==0 (not dma_channel_is_busy): the count
// only reaches 0 after the DMA has DREQ-fed every word, i.e. the col SM ran
// the burst — this defeats the "SM is at wrap_target before it started" race
// (right after a start, or between rows, the SMs sit at wrap_target with empty
// FIFOs, which would otherwise read as "done"). Returns false on timeout.
static bool wait_burst_done() {
    uint32_t t0 = time_us_32();
    while (dma_channel_hw_addr(ch_col)->transfer_count != 0) {
        if ((uint32_t)(time_us_32() - t0) > TWOPIO_ROW_TIMEOUT_US) return false;
    }
    while (!(pio_sm_is_tx_fifo_empty(col_pio, col_sm) &&
             pio_sm_get_pc(col_pio, col_sm) == col_off + TWOPIO_COL_WRAP_TARGET)) {
        if ((uint32_t)(time_us_32() - t0) > TWOPIO_ROW_TIMEOUT_US) return false;
    }
    // Row SM drove its all-rows-OFF and stalled at wrap_target — panel dark.
    while (pio_sm_get_pc(row_pio, row_sm) != row_off + TWOPIO_ROW_WRAP_TARGET) {
        if ((uint32_t)(time_us_32() - t0) > TWOPIO_ROW_TIMEOUT_US) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
bool twopio_scan_row(int r, int nplanes) {
    if ((unsigned)r >= (unsigned)PANEL_SIZE || nplanes < 1 || nplanes > BCM_MAX_PLANES) {
        return false;
    }
    // Row: 2 words {pattern, delay}. Col: nplanes {col_word, pio_delay} pairs,
    // straight out of bcm_plane_data[r] (contiguous [BCM_MAX_PLANES][2]
    // layout). Start both in lockstep so they share a common phase origin.
    dma_channel_set_read_addr(ch_row, &row_data[r * 2], false);
    dma_channel_set_trans_count(ch_row, 2, false);
    dma_channel_set_read_addr(ch_col, &bcm_plane_data[r][0][0], false);
    dma_channel_set_trans_count(ch_col, (uint)(nplanes * 2), false);
    dma_start_channel_mask((1u << ch_row) | (1u << ch_col));

#if STAGE2_SELFTEST
    // Bench: the row burst now runs autonomously on DMA+PIO, so this simulated
    // "free work" overlaps it — it stays hidden from scan time until it exceeds
    // the per-row burst. (Contrast the CPU-row path, where it adds directly.)
    extern volatile uint32_t g_bench_inject_us;
    if (g_bench_inject_us) busy_wait_us(g_bench_inject_us);
#endif

#if SPI_DIAG
    uint32_t wb0 = time_us_32();
    bool wb_ok = wait_burst_done();
    uint32_t wb_us = (uint32_t)(time_us_32() - wb0);
    // Track the worst single-row completion wait (this row held driven the whole
    // time). Thresholdless: a stall shows as rowmax >> the per-row norm.
    if (wb_us > rowmax_win_us) { rowmax_win_us = wb_us; rowmax_win_row = (uint32_t)r; }
    if (wb_us > rowmax_all_us) { rowmax_all_us = wb_us; rowmax_all_row = (uint32_t)r; }
    if (!wb_ok) {
#else
    if (!wait_burst_done()) {
#endif
        // Genuine SM/DMA hang. Leave hardware coherent and self-heal: abort the
        // (possibly still-busy) channels, count the fault, and re-prime both
        // SMs to a clean stall so the next row/frame can scan. The next frame
        // re-drives every row, clearing any row left LOW by the aborted burst.
        dma_channel_abort(ch_col);
        dma_channel_abort(ch_row);
        scan_timeouts++;
#if STAGE2_SELFTEST
        Serial.print("TWOPIO TIMEOUT row="); Serial.print(r);
        Serial.print(" planes="); Serial.print(nplanes);
        Serial.print(" total="); Serial.println((unsigned long)scan_timeouts);
#endif
        twopio_prime();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
bool twopio_scan_frame(int nplanes) {
    for (int r = 0; r < PANEL_SIZE; r++) {
        if (!twopio_scan_row(r, nplanes)) return false;
    }
    return true;
}

