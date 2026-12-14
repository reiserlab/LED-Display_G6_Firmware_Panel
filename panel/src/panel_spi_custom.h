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
#endif

#endif
