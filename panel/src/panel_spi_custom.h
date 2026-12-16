#ifndef PANEL_SPI_CUSTOM_H
#define PANEL_SPI_CUSTOM_H
#include <Arduino.h>
#include "message.h"

// SPI read: blocks until a transaction completes (CS falling -> CS rising).
// On entry: ensures the TX FIFO is primed with the currently-armed CIPO
// confirmation (or the empty-buffer sentinel {0x81, 0x00, 0x00} if nothing
// armed). On exit (CS rising after >= 3 bytes), clears the armed confirmation.
void panel_spi_read(Message &msg);

// Arm a 3-byte CIPO confirmation: {header, cmd, checksum}. Called by
// Messenger::update() after dispatch on a VALID message. Staged for the next
// transaction's TX DMA so it's available before panel_spi_read runs again.
void panel_spi_arm_confirmation(uint8_t header, uint8_t cmd, uint8_t checksum);

// Drive a multi-byte reply on CIPO for one CS-asserted transaction (ISP phase
// B). Pre-loads the TX FIFO so byte 0 is ready at the first SCK edge, then feeds
// the rest as the FIFO drains (the FIFO is only 8 deep, so a >8-byte reply can't
// be primed all at once). Appends 2 filler bytes to cover the PL022 underflow.
// Used by the ISP receiver (isp.cpp) for ISP_ENTER / VERIFY replies.
void panel_spi_drive_response(const uint8_t *buf, size_t len);

// Reset the confirmation buffer to the empty-buffer sentinel
// {0x81, 0x00, 0x00}. Called: (a) at panel boot from Messenger::initialize()
// to prime the buffer before the controller's first transaction, (b) after a
// successful CIPO transmission (>= 3 bytes clocked, per spec).
void panel_spi_clear_confirmation();

// Set the two reply-tail bytes queued after the confirmation by the next
// panel_spi_read() (high byte first; 0 = the idle 00 00). The value stays until
// set again. Not used for ISP / 0x02 replies, whose fillers stay 00.
void panel_spi_set_tail(uint16_t word);

#if SPI_DIAG
// Copy the currently-armed 3-byte CIPO confirmation (tx_buf_[0..2]) for the
// SPI_DIAG heartbeat, so the intended reply can be compared against the wire.
void panel_spi_debug_tx(uint8_t out[3]);
// Missed-CS-pulse instrumentation (see CS_MISS_FIX in panel_spi_custom.cpp).
uint32_t panel_spi_debug_latch_catches();
uint32_t panel_spi_debug_blips_ignored();
uint32_t panel_spi_debug_test_pulses();
// Stale TX bytes found before queuing / flushed (see TX_FLUSH_FIX).
uint32_t panel_spi_debug_tx_stale();
uint32_t panel_spi_debug_tx_flushes();
#if defined(CS_LATCH_BENCH) && CS_LATCH_BENCH
// Self-generated bus activity from a timer interrupt. Drives bus lines: lone
// panel only. kind 0 = clockless CS pulse, 1 = hidden 5-byte block, 2 = 5-byte
// block that the level poll can see.
void panel_spi_debug_inject(uint32_t delay_us, uint8_t kind);
// Scripted query / reply-read exchanges on the panel's own pins, with CIPO
// captured. `deficit` = bytes the second reply read stops short of 24.
#define PANEL_SPI_SCRIPT_CAPS 5
#define PANEL_SPI_SCRIPT_CAP_LEN 40
void panel_spi_debug_script(uint8_t deficit);
void panel_spi_debug_blocks(uint8_t nbytes, uint16_t gap_ms);
// One given message (at most PANEL_SPI_SCRIPT_MSG_MAX bytes), then an optional
// read of read_len bytes; CIPO captured in caps 0 and 1.
#define PANEL_SPI_SCRIPT_MSG_MAX 16
void panel_spi_debug_message(const uint8_t *msg, uint8_t len, uint8_t read_len);
bool panel_spi_debug_script_busy();
const uint8_t *panel_spi_debug_script_cap(int i, uint8_t *len);
#endif
#endif

#endif
