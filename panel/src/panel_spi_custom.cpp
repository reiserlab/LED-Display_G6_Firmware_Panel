#include <hardware/spi.h>
#include <hardware/gpio.h>
#include <hardware/dma.h>
#include <hardware/structs/spi.h>
#include <hardware/structs/io_bank0.h>
#include <hardware/resets.h>
#include <pico/time.h>
#include "constants.h"
#include "panel_spi_custom.h"

// Bounded bus waits. Production waits on CS (and the TX/RX FIFOs) without a
// timeout: core 0 has nothing else to do. Builds with a USB console on the
// production path — SPI_DIAG (heartbeat + d/z) and PANEL_CONSOLE (the LAB-286
// bank-window bench console) — bound every wait at a few ms so a quiet bus
// returns a 0-byte read and the console runs. During streaming CS toggles
// constantly and none of the bounds trip.
#define SPI_IDLE_TIMEOUTS (SPI_DIAG || PANEL_CONSOLE)

// ----------------------------------------------------------------------------
// SPI peripheral: DMA-paced RX, direct-FIFO TX.
//
// RX is captured by a DMA channel off the SPI RX DREQ, so reception is immune
// to core-0 processing latency within a burst (the polled predecessor lost
// bytes when core 0 entered the read loop late and the 8-deep RX FIFO overran).
// Framing comes from CS edges — core 0 polls the CS level (with a hardware
// backstop for missed pulses, see CS_MISS_FIX below), never per byte —
// and the received length is read from the RX DMA's residual transfer_count.
//
//   - RX: SPI DR -> msg.data_ via DMA, paced by RX DREQ, count = MESSAGE_MAXIMUM.
//   - TX: the 3-byte CIPO confirmation (+ two 0x00 filler bytes) is written
//         straight into the TX FIFO before the transaction (no DMA). A full
//         frame clocks all five out, so the FIFO self-empties and leaves no
//         residue to shift the next reply. The filler keeps the CRC byte from
//         being last in the FIFO, where TX underflow would truncate its tail.
//
// (A previous revision used a TX DMA over-provisioned to MESSAGE_MAXIMUM_SIZE.
// It left up to 8 filler bytes in the FIFO between transactions, which clocked
// out first and shifted the confirmation off byte 0 — and the mid-burst DMA
// refill raced the clock and corrupted the trailing bytes. Direct FIFO writes
// avoid both.)
//
// Remaining limitation: if core 0 is busy past a whole CS window the frame is
// skipped, not corrupted (we never arm mid-burst). The fully IRQ-driven variant
// noted at the bottom removes even that.
//
// [VERIFY] items must be confirmed on hardware / against the RP2350 datasheet.
// ----------------------------------------------------------------------------

// ----------------------------------------------------------------------------
// Missed chip-select pulses. Core 0 frames a transaction by polling the CS
// level, so a CS pulse shorter than an interrupt on core 0 can pass unseen: a
// 5-byte block at 25 MHz holds CS low for about 3 us. The RX DMA keeps
// running, the next block is appended, and the panel rejects a 10-byte message
// (PE03, seen on the arena 2026-12-13, about 1 in 8000 five-byte blocks).
//
// CS_MISS_FIX selects how panel_spi_read() notices such a pulse while it waits
// for CS to fall:
//   0  level poll only (the behavior up to panel-fw v1.3.1).
//   1  hardware edge latch: the IO bank latches CS edges with no interrupt
//      enabled; a latched rising edge ends the wait, with or without data
//      (so a clockless pulse for the panel sharing this CS line gives a
//      0-byte read).
//   2  edge latch, accepted only if bytes were received; a latched edge with no
//      bytes is cleared and ignored.
//   3  no latch: the wait ends when CS is high and the RX DMA (or RX FIFO)
//      already holds bytes. Bytes can only arrive while CS is low, so bytes
//      with CS high mean a transaction came and went. (default)
// Limit of 1-3: if one transaction ends and the next begins while core 0 is
// still away, CS is low again when it looks and the two are still counted as
// one message. That needs an interruption longer than the gap between two
// transactions on this panel.
// ----------------------------------------------------------------------------
#ifndef CS_MISS_FIX
#define CS_MISS_FIX 3
#endif
#ifndef CS_LATCH_BENCH
#define CS_LATCH_BENCH 0
#endif

// ----------------------------------------------------------------------------
// Stale TX bytes. Every reply is queued before the controller clocks it, and
// the PL022 has no TX flush. A transaction that clocks fewer bytes than were
// queued (an ISP reply read of len + 1 against len + 2 queued, a reply read
// that is cut short, a 5-byte message when more than 5 are queued) leaves
// bytes that would lead the NEXT reply and shift it (arena 2026-12-13: a 0x02
// reply one byte late after every ISP exchange).
//
// TX_FLUSH_FIX 1 (default): before queuing a confirmation or a reply, if the
// TX FIFO is not empty and CS is high, reset the SPI block and restore its
// registers, which empties both FIFOs. (An SSE toggle does not reliably clear
// them on this silicon.) In normal traffic the FIFO is empty here and nothing
// happens. A transaction that starts during the reset (a few microseconds) is
// lost, like one that lands before the RX drain.
// TX_FLUSH_FIX 0: detect and count only (bench A/B).
// ----------------------------------------------------------------------------
#ifndef TX_FLUSH_FIX
#define TX_FLUSH_FIX 1
#endif

static int rx_dma_chan_ = -1;

#if SPI_DIAG
// Transactions found only through the fix (CS already back high), and latched
// edges ignored because no bytes came with them (mode 2).
static uint32_t cs_latch_catches_ = 0;
static uint32_t cs_blips_ignored_ = 0;
static uint32_t cs_test_pulses_   = 0;
uint32_t panel_spi_debug_latch_catches() { return cs_latch_catches_; }
uint32_t panel_spi_debug_blips_ignored() { return cs_blips_ignored_; }
uint32_t panel_spi_debug_test_pulses()   { return cs_test_pulses_; }
// Times stale TX bytes were found before queuing, and times they were flushed.
static uint32_t tx_stale_seen_ = 0;
static uint32_t tx_flushes_    = 0;
uint32_t panel_spi_debug_tx_stale()   { return tx_stale_seen_; }
uint32_t panel_spi_debug_tx_flushes() { return tx_flushes_; }
#endif

// Call with CS high and the RX DMA not armed, before queuing TX bytes.
static inline void tx_flush_stale() {
    spi_hw_t *hw = spi_get_hw(SPI_INST);
    if (hw->sr & SPI_SSPSR_TFE_BITS) return;        // empty: the normal case
#if SPI_DIAG
    tx_stale_seen_++;
#endif
#if TX_FLUSH_FIX
    if (!gpio_get(SPI_CS_PIN)) return;              // a transaction has begun
    const uint32_t cr0 = hw->cr0, cr1 = hw->cr1, cpsr = hw->cpsr, dmacr = hw->dmacr;
    const uint32_t bits = (SPI_INST == spi0) ? RESETS_RESET_SPI0_BITS
                                             : RESETS_RESET_SPI1_BITS;
    reset_block_mask(bits);
    unreset_block_mask_wait_blocking(bits);
    hw->cpsr  = cpsr;
    hw->cr0   = cr0;
    hw->dmacr = dmacr;
    hw->cr1   = cr1;                                // slave mode + SSE last
#if SPI_DIAG
    tx_flushes_++;
#endif
#endif
}

static inline void cs_edges_clear() {
    gpio_acknowledge_irq(SPI_CS_PIN, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE);
}

static inline bool cs_rise_latched() {
    return ((io_bank0_hw->intr[SPI_CS_PIN / 8] >> (4u * (SPI_CS_PIN % 8)))
            & GPIO_IRQ_EDGE_RISE) != 0;
}

// True when the armed RX DMA has taken at least one byte, or one is waiting.
static inline bool rx_bytes_seen() {
    return dma_channel_hw_addr(rx_dma_chan_)->transfer_count != MESSAGE_MAXIMUM_SIZE
           || spi_is_readable(SPI_INST);
}

// Call only while CS reads high and the RX DMA is armed. True when a
// transaction came and went without the level poll seeing CS low.
static inline bool cs_missed_pulse() {
#if CS_MISS_FIX == 1
    return cs_rise_latched();
#elif CS_MISS_FIX == 2
    if (!cs_rise_latched()) return false;
    if (rx_bytes_seen()) return true;
    cs_edges_clear();                 // an edge with no data: ignore it
#if SPI_DIAG
    cs_blips_ignored_++;
#endif
    return false;
#elif CS_MISS_FIX == 3
    return rx_bytes_seen();
#else
    return false;
#endif
}

#if SPI_DIAG && CS_LATCH_BENCH
// Bench self-test, lone panel only (nothing else may drive the bus). From
// inside a timer interrupt on this core, so the poll loop cannot see it, drive
// the panel's own CS (and for a block also SCK and COPI) through the pad
// output overrides. It DRIVES bus lines, so it is compiled only with
// -DCS_LATCH_BENCH=1, never into a plain SPI_DIAG build.
static inline void pad_drive(uint pin, bool level) {
    gpio_set_outover(pin, level ? GPIO_OVERRIDE_HIGH : GPIO_OVERRIDE_LOW);
    gpio_set_oeover(pin, GPIO_OVERRIDE_HIGH);
}
static inline void pad_release(uint pin) {
    gpio_set_oeover(pin, GPIO_OVERRIDE_NORMAL);
    gpio_set_outover(pin, GPIO_OVERRIDE_NORMAL);
}
static void cs_test_release_cs() {
    pad_drive(SPI_CS_PIN, true);
    busy_wait_us(1);
    pad_release(SPI_CS_PIN);
}
// kind 0: CS pulse with no clock. kind 1: a 5-byte 0x61 block (index 80, range
// 1), CS released inside the interrupt (hidden). kind 2: the same block with
// CS left low; a second alarm releases it 40 us later, so the poll loop sees
// CS low like a normal transaction.
static int64_t cs_test_release_cb(alarm_id_t, void *) { cs_test_release_cs(); return 0; }
static int64_t cs_test_cb(alarm_id_t, void *arg) {
    uintptr_t kind = (uintptr_t)arg;
    if (kind == 0) {
        pad_drive(SPI_CS_PIN, false);
        busy_wait_us(4);
        cs_test_release_cs();
    } else {
        static const uint8_t blk[5] = {0x82, 0x61, 0x50, 0x00, 0x01};
        pad_drive(SPI_SCK_PIN, true);          // MODE3: clock idles high
        pad_drive(SPI_MOSI_PIN, false);
        pad_drive(SPI_CS_PIN, false);
        busy_wait_us(1);
        for (uint8_t byte : blk) {
            for (int bit = 7; bit >= 0; --bit) {
                pad_drive(SPI_SCK_PIN, false);             // shift edge
                pad_drive(SPI_MOSI_PIN, (byte >> bit) & 1);
                pad_drive(SPI_SCK_PIN, true);              // sample edge
            }
        }
        busy_wait_us(1);
        if (kind == 1) {
            cs_test_release_cs();
        } else if (add_alarm_in_us(40, cs_test_release_cb, nullptr, true) <= 0) {
            cs_test_release_cs();              // no alarm free: never leave CS low
        }
        pad_release(SPI_SCK_PIN);
        pad_release(SPI_MOSI_PIN);
    }
    cs_test_pulses_++;
    return 0;
}
void panel_spi_debug_inject(uint32_t delay_us, uint8_t kind) {
    add_alarm_in_us(delay_us, cs_test_cb, (void *)(uintptr_t)kind, true);
}

// Scripted exchanges, one byte per 40 us timer tick with CS held low between
// ticks, so the main loop sees each transaction and can feed a long reply.
// CIPO is sampled before each rising clock edge (MODE3) and kept per step.
struct XStep { uint8_t is_query; uint8_t n; int8_t cap; uint16_t gap_ticks; };
// A valid 5-byte display block (V2 0x60, slot 0, range 1; even parity).
static const uint8_t kXBlock[5] = {0x02, 0x60, 0x00, 0x00, 0x01};
static const uint8_t kXQuery[5] = {0x83, 0x02, 0x00, 0x00, 0x00};
// A message given on the bench console ('M'), sent by is_query == 3 steps.
static uint8_t xs_custom_[PANEL_SPI_SCRIPT_MSG_MAX];
static uint8_t xs_custom_len_ = 0;
static XStep   xs_steps_[12];
static int     xs_nsteps_ = 0, xs_i_ = 0, xs_byte_ = -1, xs_wait_ = 0;
static volatile bool xs_busy_ = false;
static uint8_t xs_cap_[PANEL_SPI_SCRIPT_CAPS][PANEL_SPI_SCRIPT_CAP_LEN];
static uint8_t xs_cap_len_[PANEL_SPI_SCRIPT_CAPS];
static repeating_timer_t xs_timer_;

static bool xs_tick(repeating_timer_t *) {
    if (xs_wait_ > 0) { xs_wait_--; return true; }
    if (xs_i_ >= xs_nsteps_) { xs_busy_ = false; return false; }
    const XStep &st = xs_steps_[xs_i_];
    if (xs_byte_ < 0) {                         // assert CS
        pad_drive(SPI_SCK_PIN, true);
        pad_drive(SPI_MOSI_PIN, false);
        pad_drive(SPI_CS_PIN, false);
        xs_byte_ = 0;
    } else if (xs_byte_ < st.n) {               // one byte
        uint8_t out = 0x00;
        if (xs_byte_ < 5) {
            if (st.is_query == 1) out = kXQuery[xs_byte_];
            else if (st.is_query == 2) out = kXBlock[xs_byte_];
        }
        if (st.is_query == 3 && xs_byte_ < xs_custom_len_) out = xs_custom_[xs_byte_];
        uint8_t in = 0;
        for (int bit = 7; bit >= 0; --bit) {
            pad_drive(SPI_SCK_PIN, false);
            pad_drive(SPI_MOSI_PIN, (out >> bit) & 1);
            busy_wait_us(1);
            in = (uint8_t)((in << 1) | (gpio_get(SPI_MISO_PIN) ? 1 : 0));
            pad_drive(SPI_SCK_PIN, true);
            busy_wait_us(1);
        }
        if (st.cap >= 0 && xs_byte_ < PANEL_SPI_SCRIPT_CAP_LEN) {
            xs_cap_[st.cap][xs_byte_] = in;
            xs_cap_len_[st.cap] = (uint8_t)(xs_byte_ + 1);
        }
        xs_byte_++;
    } else {                                    // release CS, then the gap
        cs_test_release_cs();
        pad_release(SPI_SCK_PIN);
        pad_release(SPI_MOSI_PIN);
        xs_wait_ = st.gap_ticks;
        xs_i_++;
        xs_byte_ = -1;
    }
    return true;
}

// Script: [query, read 40] to empty the queue, then four [query, read] pairs;
// the second pair reads `deficit` bytes fewer than the 24 the panel queues.
// cap 0 = clean-up read, 1 = baseline, 2 = short read, 3 and 4 = after it.
void panel_spi_debug_script(uint8_t deficit) {
    if (xs_busy_) return;
    if (deficit > 20) deficit = 20;
    const uint8_t rd[5] = {40, 24, (uint8_t)(24 - deficit), 24, 24};
    xs_nsteps_ = 0;
    for (int k = 0; k < 5; k++) {
        xs_steps_[xs_nsteps_++] = {1, 5, -1, 50};                 // 2 ms gap
        xs_steps_[xs_nsteps_++] = {0, rd[k], (int8_t)k, 50};
        xs_cap_len_[k] = 0;
    }
    xs_i_ = 0; xs_byte_ = -1; xs_wait_ = 0;
    xs_busy_ = add_repeating_timer_us(-40, xs_tick, nullptr, &xs_timer_);
}
// Script: five display blocks of `nbytes` clocked bytes each, `gap_ms` apart, each
// with its CIPO bytes captured (caps 0..4): shows the confirmation and the
// reply tail as the SPI hardware drives them.
void panel_spi_debug_blocks(uint8_t nbytes, uint16_t gap_ms) {
    if (xs_busy_) return;
    if (nbytes < 1) nbytes = 1;
    if (nbytes > PANEL_SPI_SCRIPT_CAP_LEN) nbytes = PANEL_SPI_SCRIPT_CAP_LEN;
    if (gap_ms > 2000) gap_ms = 2000;
    xs_nsteps_ = 0;
    for (int k = 0; k < PANEL_SPI_SCRIPT_CAPS; k++) {
        xs_steps_[xs_nsteps_++] = {2, nbytes, (int8_t)k, (uint16_t)(gap_ms * 25u)};
        xs_cap_len_[k] = 0;
    }
    xs_i_ = 0; xs_byte_ = -1; xs_wait_ = 0;
    xs_busy_ = add_repeating_timer_us(-40, xs_tick, nullptr, &xs_timer_);
}
// Script: one message of `len` given bytes (cap 0), then, if `read_len` is not
// 0, one read of that many zero bytes 2 ms later (cap 1): any command and its
// confirmation or extended reply, on a lone panel.
void panel_spi_debug_message(const uint8_t *msg, uint8_t len, uint8_t read_len) {
    if (xs_busy_) return;
    if (len < 1) return;
    if (len > PANEL_SPI_SCRIPT_MSG_MAX) len = PANEL_SPI_SCRIPT_MSG_MAX;
    if (read_len > PANEL_SPI_SCRIPT_CAP_LEN) read_len = PANEL_SPI_SCRIPT_CAP_LEN;
    for (uint8_t i = 0; i < len; i++) xs_custom_[i] = msg[i];
    xs_custom_len_ = len;
    for (int k = 0; k < PANEL_SPI_SCRIPT_CAPS; k++) xs_cap_len_[k] = 0;
    xs_nsteps_ = 0;
    xs_steps_[xs_nsteps_++] = {3, len, 0, 50};
    if (read_len) xs_steps_[xs_nsteps_++] = {0, read_len, 1, 50};
    // Start 2 ms from now: the console handler that called this must first
    // return to panel_spi_read(), or the message meets an unprimed panel.
    xs_i_ = 0; xs_byte_ = -1; xs_wait_ = 50;
    xs_busy_ = add_repeating_timer_us(-40, xs_tick, nullptr, &xs_timer_);
}
bool panel_spi_debug_script_busy() { return xs_busy_; }
const uint8_t *panel_spi_debug_script_cap(int i, uint8_t *len) {
    *len = xs_cap_len_[i];
    return xs_cap_[i];
}
#endif

// Armed 3-byte CIPO confirmation {header, cmd, checksum}. Boot/empty sentinel
// is {0x81, 0x00, 0x00}.
static uint8_t tx_buf_[3] = {0x81, 0x00, 0x00};

// Reply tail: the two bytes queued after the confirmation (reply_tail_logic.h).
// 00 00 unless the messenger sets a message for the next reply.
static uint8_t tail_[2] = {0x00, 0x00};

static bool dma_ready_   = false;

// ----------------------------------------------------------------------------
// Lazy one-time DMA setup. Called from the public entry points so neither
// messenger.cpp nor the header needs to change. Safe to call repeatedly.
// ----------------------------------------------------------------------------
static void ensure_dma_init() {
    if (dma_ready_) return;
    rx_dma_chan_ = dma_claim_unused_channel(true);
    dma_ready_   = true;
}

// ----------------------------------------------------------------------------
// Discard any residual RX bytes and clear a sticky overrun. RX-only: the
// peripheral stays continuously enabled to preserve byte alignment (an SSE
// toggle does not reliably clear the FIFOs on this silicon anyway). A no-op in
// the normal case, since the RX DMA already consumed exactly num_bytes.
// ----------------------------------------------------------------------------
static void spi_drain_rx() {
    spi_hw_t *hw = spi_get_hw(SPI_INST);
#if SPI_IDLE_TIMEOUTS
    // Diag builds: bound the drain so a bus that continuously clocks RX can't
    // wedge core 0 before the telemetry heartbeat runs.
    uint32_t t0 = time_us_32();
    while (spi_is_readable(SPI_INST)) {
        (void)hw->dr;
        if ((uint32_t)(time_us_32() - t0) > 5000u) break;
    }
#else
    while (spi_is_readable(SPI_INST)) { (void)hw->dr; }
#endif
    hw->icr = SPI_SSPICR_RORIC_BITS;                // clear overrun latch
}

// ----------------------------------------------------------------------------
// Write the 3-byte CIPO confirmation into the TX FIFO so it clocks out starting
// at byte 0 of the next transaction, followed by the two reply-tail bytes
// (00 00 unless panel_spi_set_tail() gave a message). Must run while CS is idle
// (FIFO writable).
//
// The filler matters: the PL022 truncates the trailing bits of the *last* FIFO
// byte when it underflows, so the CRC must not be last (observed without
// padding: CRC 0x62 clocked out as 0x60). Two trailing bytes put the underflow
// past the confirmation slot; the reply tail keeps its own last two bits unused
// for the same reason. The shortest real frame is ERROR_DISPLAY = 5
// bytes, so all five queued bytes clock out on any valid frame and the FIFO
// self-empties — no residue to shift the next reply.
// ----------------------------------------------------------------------------
static void prime_tx_confirmation() {
    spi_hw_t *hw = spi_get_hw(SPI_INST);
#if SPI_IDLE_TIMEOUTS
    // Diag builds: bound the FIFO-writable waits. On a quiet bus (CS idle high,
    // no SCK) the TX FIFO never drains, so successive primes would fill it and
    // this would spin forever — wedging core 0 before the heartbeat. Abort the
    // prime on timeout; RX (frame reception) is independent, and during real
    // streaming SCK drains the FIFO so this never trips. Only CIPO content on a
    // just-after-idle frame is affected, which the display path doesn't use.
    for (int i = 0; i < 3; i++) {
        uint32_t t0 = time_us_32();
        while (!spi_is_writable(SPI_INST)) {
            if ((uint32_t)(time_us_32() - t0) > 2000u) return;
            tight_loop_contents();
        }
        hw->dr = (uint32_t) tx_buf_[i];
    }
    for (int i = 0; i < 2; i++) {
        uint32_t t0 = time_us_32();
        while (!spi_is_writable(SPI_INST)) {
            if ((uint32_t)(time_us_32() - t0) > 2000u) return;
            tight_loop_contents();
        }
        hw->dr = (uint32_t) tail_[i];
    }
#else
    for (int i = 0; i < 3; i++) {
        while (!spi_is_writable(SPI_INST)) { tight_loop_contents(); }
        hw->dr = (uint32_t) tx_buf_[i];
    }
    for (int i = 0; i < 2; i++) {
        while (!spi_is_writable(SPI_INST)) { tight_loop_contents(); }
        hw->dr = (uint32_t) tail_[i];
    }
#endif
}

// ----------------------------------------------------------------------------
// Arm and start the RX DMA for one transaction of up to MESSAGE_MAXIMUM_SIZE
// bytes, writing into `rx_dst`.
// ----------------------------------------------------------------------------
static void arm_rx_dma(uint8_t *rx_dst) {
    spi_hw_t *hw = spi_get_hw(SPI_INST);
    dma_channel_config rc = dma_channel_get_default_config(rx_dma_chan_);
    channel_config_set_transfer_data_size(&rc, DMA_SIZE_8);
    channel_config_set_read_increment(&rc, false);
    channel_config_set_write_increment(&rc, true);
    channel_config_set_dreq(&rc, spi_get_dreq(SPI_INST, false));  // false = RX
    dma_channel_configure(rx_dma_chan_, &rc,
                          rx_dst,            // write addr
                          &hw->dr,           // read addr (SPI data reg)
                          MESSAGE_MAXIMUM_SIZE,
                          true);             // start now (waits on RX DREQ)
}

// ----------------------------------------------------------------------------
// Public API
// ----------------------------------------------------------------------------

void panel_spi_arm_confirmation(uint8_t header, uint8_t cmd, uint8_t checksum) {
    ensure_dma_init();
#if SPI_TX_STATIC
    // Diagnostic: ignore the real confirmation and emit a fixed, recognizable
    // pattern so a logic-analyzer CIPO capture isolates TX timing/alignment
    // from confirmation content. Build with -DSPI_TX_STATIC=1.
    tx_buf_[0] = 0xA5; tx_buf_[1] = 0x5A; tx_buf_[2] = 0xC3;
    (void)header; (void)cmd; (void)checksum;
#else
    tx_buf_[0] = header;
    tx_buf_[1] = cmd;
    tx_buf_[2] = checksum;
#endif
}

void panel_spi_set_tail(uint16_t word) {
    tail_[0] = (uint8_t)(word >> 8);
    tail_[1] = (uint8_t)word;
}

void panel_spi_clear_confirmation() {
    ensure_dma_init();
#if SPI_TX_STATIC
    tx_buf_[0] = 0xA5; tx_buf_[1] = 0x5A; tx_buf_[2] = 0xC3;
#else
    tx_buf_[0] = 0x81;
    tx_buf_[1] = 0x00;
    tx_buf_[2] = 0x00;
#endif
}

#if SPI_DIAG
// Copy the currently-armed 3-byte CIPO confirmation for diagnostics.
void panel_spi_debug_tx(uint8_t out[3]) {
    out[0] = tx_buf_[0];
    out[1] = tx_buf_[1];
    out[2] = tx_buf_[2];
}
#endif

void panel_spi_drive_response(const uint8_t *buf, size_t len) {
    ensure_dma_init();
    spi_hw_t *hw = spi_get_hw(SPI_INST);

    // Start from an idle bus so we drive from byte 0 of the next transaction.
    while (!gpio_get(SPI_CS_PIN)) { tight_loop_contents(); }
    tx_flush_stale();            // nothing may be queued ahead of the reply
    spi_drain_rx();

    // Pre-load up to the 8-deep TX FIFO so byte 0 is shifted out on the first
    // SCK edge (matches prime_tx_confirmation's pre-CS-fall loading).
    size_t i = 0;
    while (i < len && i < 8 && spi_is_writable(SPI_INST)) {
        hw->dr = (uint32_t)buf[i++];
    }

    while (gpio_get(SPI_CS_PIN)) { tight_loop_contents(); }   // CS falling: start

    // Feed the rest as the FIFO drains, then 2 filler bytes so the PL022 TX
    // underflow can't truncate the tail of the final real byte.
    while (i < len) {
        while (!spi_is_writable(SPI_INST)) {
            if (gpio_get(SPI_CS_PIN)) goto done;   // controller ended early
            tight_loop_contents();
        }
        hw->dr = (uint32_t)buf[i++];
    }
    for (int k = 0; k < 2; ++k) {
        while (!spi_is_writable(SPI_INST)) {
            if (gpio_get(SPI_CS_PIN)) goto done;
            tight_loop_contents();
        }
        hw->dr = 0x00;
    }
done:
    while (!gpio_get(SPI_CS_PIN)) { tight_loop_contents(); }  // CS rising: end
    spi_drain_rx();
}

void panel_spi_read(Message &msg) {
    ensure_dma_init();

    // Start from an idle bus so we never arm mid-burst (a partial-tail capture
    // would be a false short count). If we entered late with CS already low,
    // wait that burst out first.
#if SPI_IDLE_TIMEOUTS
    // Diag builds: bound this wait too, so a bus that idles/floats LOW (e.g. no
    // master, or between-frame level) can't wedge core 0 before the heartbeat.
    {
        uint32_t t0 = time_us_32();
        while (!gpio_get(SPI_CS_PIN)) {
            if ((uint32_t)(time_us_32() - t0) > 5000u) { msg.num_bytes_ = 0; return; }
            tight_loop_contents();
        }
    }
#else
    while (!gpio_get(SPI_CS_PIN)) { tight_loop_contents(); }
#endif

    // Latch modes: clear the edge latch first, so a pulse that slips in from
    // here on is latched. (In every mode a block that lands before the drain
    // below loses its bytes: it is dropped without a glyph.)
    tx_flush_stale();            // drop TX bytes a short read left behind
    cs_edges_clear();
    spi_drain_rx();              // clear residual RX + overrun
    prime_tx_confirmation();     // load the 3-byte CIPO reply into the TX FIFO
    arm_rx_dma(msg.data_.data());

#if SPI_IDLE_TIMEOUTS
    // Diag builds: don't spin forever when the master is idle/absent. Return
    // 0 bytes after a short CS-idle timeout so the messenger idle branch can
    // run the telemetry heartbeat + d/z commands (and so the instrument works
    // standalone). During real streaming CS toggles constantly, so this never
    // fires and reception stays production-identical.
    {
        uint32_t t0 = time_us_32();
        while (gpio_get(SPI_CS_PIN) && !cs_missed_pulse()) {   // CS falling: start
            if ((uint32_t)(time_us_32() - t0) > 5000u) {      // 5 ms idle
                dma_channel_abort(rx_dma_chan_);
                msg.num_bytes_ = 0;
                return;
            }
            tight_loop_contents();
        }
    }
#else
    // Also ends when a pulse was missed by the level poll (core 0 was in an
    // interrupt) and CS is already back high: see CS_MISS_FIX above.
    while (gpio_get(SPI_CS_PIN) && !cs_missed_pulse()) { tight_loop_contents(); }
#endif
#if SPI_DIAG
    if (gpio_get(SPI_CS_PIN)) cs_latch_catches_++;   // found by the fix only
#endif
#if SPI_IDLE_TIMEOUTS
    // Diag builds: bound the CS-rising (end-of-burst) wait too. A real frame
    // transaction is ~tens of µs, so 5 ms never trips during normal streaming;
    // it only rescues a bus that fell and is held LOW (idle default, or a
    // continuous-CS master), so the heartbeat/commands still run. Drop the
    // (abnormal) partial capture as 0 bytes.
    {
        uint32_t t0 = time_us_32();
        while (!gpio_get(SPI_CS_PIN)) {                        // CS rising: end
            if ((uint32_t)(time_us_32() - t0) > 5000u) {
                dma_channel_abort(rx_dma_chan_);
                msg.num_bytes_ = 0;
                return;
            }
            tight_loop_contents();
        }
    }
#else
    while (!gpio_get(SPI_CS_PIN)) { tight_loop_contents(); }   // CS rising: end
#endif

    // Let the final byte propagate shift-reg -> RX FIFO -> DMA. The controller's
    // cs_hold delay (~2.5 us at 10 MHz, Arena constants.h:65) covers most of it.
    // [VERIFY] 2 us comfortably exceeds FIFO drain time at sysclk.
    busy_wait_us(2);

    // [VERIFY] On RP2350, reading transfer_count returns transfers REMAINING.
    uint32_t remaining = dma_channel_hw_addr(rx_dma_chan_)->transfer_count;
    size_t   received  = (remaining > MESSAGE_MAXIMUM_SIZE)
                             ? 0
                             : (size_t)(MESSAGE_MAXIMUM_SIZE - remaining);

    dma_channel_abort(rx_dma_chan_);

    msg.num_bytes_ = received;

    // Clear the armed confirmation only once the controller clocked a full
    // 3-byte CIPO slot; fragmented transactions leave it armed (per spec).
    if (msg.num_bytes_ >= 3) {
        panel_spi_clear_confirmation();
    }
}

// ============================================================================
// NEXT STEP (not in this prototype): fully IRQ-driven, zero core-0 polling.
//   - Keep the RX DMA armed permanently.
//   - GPIO IRQ on CS rising: snapshot transfer_count -> received length, push
//     the message to a lock-free ring for core 0, re-arm RX DMA, re-prime the
//     TX FIFO. Core 0 never spins on CS at all, so even whole-frame misses go
//     away. Requires moving the validity gate off the IRQ hot path.
// ============================================================================
