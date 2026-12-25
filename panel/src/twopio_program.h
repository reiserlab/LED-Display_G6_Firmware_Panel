#ifndef TWOPIO_PROGRAM_H
#define TWOPIO_PROGRAM_H
// The two PIO programs of the scanner (display_scan_twopio.cpp), as plain
// instruction words with no SDK header, so the host test
// (test/test_twopio_program) can step them cycle by cycle.
//
// Both state machines run at the system clock (150 MHz, 6.67 ns a cycle),
// shift right, no autopull, 20 OUT pins. Each is fed by DMA (the row a
// {pattern, hold} pair per row, the columns one word per plane) and stalls
// at its `pull block` when the DMA stops.
//
// ROW (PIO1, rows active LOW). Unchanged since the v0.3.1 port.
//   0: pull block            ; once: the all-rows-OFF word
//   1: mov y, osr            ; y = all rows OFF, kept
//   2: pull block   [wrap tgt]; row pattern (active row LOW)
//   3: out pins, 20          ; row ON
//   4: pull block            ; hold count
//   5: mov x, osr
//   6: jmp x--, 6            ; hold + 1 cycles
//   7: mov osr, y
//   8: out pins, 20   [wrap] ; rows OFF
// The row is ON for hold + 5 cycles; a row takes hold + 7.
//
// COLUMN (PIO0, columns active HIGH). Since 2026-12-21 (owner: "2 cycles as
// min on time would be awesome"): ONE word per plane, the delay in bits 0 to
// 11 and the 20-bit column pattern in bits 12 to 31 (Scan::plane_word()), and
// one instruction clears the columns.
//   0: pull block            ; once: the priming word (twopio_prime() pushes
//   1: mov y, osr            ;   one; y is not used after that)
//   2: pull block   [wrap tgt]; the plane word
//   3: out x, 12             ; delay
//   4: out pins, 20          ; columns ON
//   5: jmp x--, 5            ; delay + 1 cycles
//   6: mov pins, null [wrap] ; columns OFF (LOW = OFF)
// A plane lights its columns for delay + 2 cycles (kColOnOverhead): 2 cycles
// (13 ns) at delay 0. A plane takes delay + 5 cycles (kColPlaneOverhead), and
// the columns are dark for 3 cycles (20 ns) between two planes.
//
// The program this replaces took two words per plane (pull, out pins ON,
// pull, mov x, jmp, mov osr y, out pins OFF): delay + 5 cycles lit (33 ns at
// the least), delay + 7 per plane, 2 dark cycles between planes, and its
// delay word was taken while the columns were lit, so a late DMA word
// stretched that pulse. Here a late word only lengthens the dark gap, and
// the DMA has half the words to deliver (one per 5 cycles at the least,
// where the old program needed two per 7).
//
// `mov pins` uses the OUT pin mapping and OUT count (20), as `out pins` does.

#include <stdint.h>

namespace TwoPio {

constexpr uint16_t kRowProgram[] = {
    0x80a0, 0xa047, 0x80a0, 0x6014, 0x80a0, 0xa027, 0x0046, 0xa0e2, 0x6014,
};
constexpr uint16_t kColProgram[] = {
    0x80a0, 0xa047, 0x80a0, 0x602c, 0x6014, 0x0045, 0xa003,
};
constexpr int kRowProgramLength = 9;
constexpr int kRowWrap          = 8;
constexpr int kColProgramLength = 7;
constexpr int kColWrap          = 6;
constexpr int kWrapTarget       = 2;      // both programs

// Cycles of a row or a plane that are not its count.
constexpr uint32_t kRowOverhead      = 7;
constexpr uint32_t kColPlaneOverhead = 5;
// Cycles the columns of a plane are lit, on top of its delay.
constexpr uint32_t kColOnOverhead    = 2;
// The plane word: delay in the low bits, then the column pattern.
constexpr unsigned kColDelayBits     = 12;

} // namespace TwoPio

#endif // TWOPIO_PROGRAM_H
