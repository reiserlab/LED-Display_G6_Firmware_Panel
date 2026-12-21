#ifndef DIM_LOGIC_H
#define DIM_LOGIC_H
// Dim scan (bench test build, -DDIM_SCAN_TEST=1) — pure math, no Arduino, so
// the host tests in test/test_dim_logic/ can check it.
//
// Why: every other brightness control (window table, duty, gray level) changes
// the WIDTH of a column pulse, and the light of a pulse is not proportional to
// its width below about 500 ns (10-10 bench, 2026-12-20). The dim scan changes
// the NUMBER of pulses instead, and every pulse of a bank has the same width:
//
//   - Gray level: the row slot has 15 rounds. In each round the four banks get
//     one unit pulse each (violet, blue, green, yellow-orange). A pixel at
//     gray level g is lit in rounds 0..g-1, so it gets g pulses. (Gray_2: a
//     lit pixel gets all 15.) 15 x 4 = 60 planes per row. The banks are
//     interleaved so two pulses of one LED are never back to back: the other
//     three banks' planes lie between them (at least 3 x 7 + 2 cycles = 153 ns
//     dark, also when those banks are dark). There is no extra gap plane: the
//     bench showed that 400 and 1000 ns more between rounds change nothing
//     (10-10 bench 2026-12-20; measured with the gap plane, which made the
//     shortest spacing 200 ns).
//   - Density (Persistent and Gated patterns): a row is scanned in `duty` of
//     every 255 scan periods, evenly spaced, and the 20 rows are staggered so
//     the panel does not flash as a whole. Each LED is then lit at scan rate x
//     duty/255 (1000 Hz x duty/255), so duty 51 is 200 Hz per LED. The
//     duty byte does NOT change the pulse width in this scan. Gated: the
//     periods are scanned while the gate is HIGH, as in the normal scan.
//     As there, a scan the gate cuts short starts again at row 0 on the
//     next HIGH level, so HIGH times shorter than a scan light the first
//     rows only; with a density below 255 the rows whose turn was cut off
//     lose it. Gated is for HIGH times of many scan periods.
//   - One-shot patterns: every row once per frame received, no density (any
//     duty but 0). The light is locked to the controller's refresh rate.
//   - Triggered patterns: one row per trigger edge, as in the normal scan; no
//     density (any duty but 0). Each LED is lit at trigger rate / 20. The
//     dim unit table is NOT used: the unit pulse of a bank is a 15th of its
//     Triggered window (bank_store_logic.h: the 0x07 table, or the standard
//     table / 3 when none is set), so level 15 lights a bank for its
//     Triggered window, as the normal scan does at duty 255, and the row
//     stays tied to the Triggered table. THE ROW IS LONGER than the normal
//     Triggered row with the same table, and not by a fixed amount: it is
//     row_cycles() = 15 x (sum over the banks of: unit ON cycles + 2 for a
//     lit bank, 7 for a bank with window 0) + 10 cycles. With four lit
//     banks that is the windows + 0.87 us (normal scan: + 0.28 us), give or
//     take the rounding of each unit to a cycle; every dark bank adds
//     another 0.51 us (15 empty planes against the normal scan's 4), so
//     one lit bank of 16 us makes an 18.37 us row where the normal scan
//     makes 16.68 us. A table checked against a rig's window for the
//     normal scan is therefore NOT checked for a dim frame: the host has to
//     check this row, plus the trigger latency, against the window and the
//     line period. The duty byte does not shorten it. A table whose
//     counted row is over the 48 us budget is dark. To dim a Triggered
//     frame, set a shorter Triggered table (0x07, session-only).
//   - Unit pulse width: per bank, in ns as lit. It sets the range and has to be
//     calibrated once (width is not a proportional control). 0 keeps the bank
//     dark; below 5 clock cycles (33 ns) it is 33 ns.
//
// Light of a pixel = (light of one unit pulse) x gray level x lit row slots
// per second (Persistent and Gated-while-HIGH: scan rate x duty/255;
// One-shot: the refresh rate; Triggered: trigger rate / 20).
// The counts are exact, so the light is proportional to each of them.
//
// TEST-BUILD CONTROL, per frame: the display command says which scan shows
// the frame. Four new commands, payload exactly as 0x30 to 0x33 (V1 header):
//     0x34  Gray_16, One-shot, dim scan
//     0x35  Gray_16, Persistent, dim scan (duty byte = row density)
//     0x36  Gray_16, Triggered, dim scan (duty byte: 0 = dark, else no effect)
//     0x37  Gray_16, Gated, dim scan (duty byte = row density)
// (the normal command + 4; the low 2 bits stay the display mode, which the
// arena controller writes into every frame command). Every other display
// command, the stored-frame commands, the ISP indicators and the error
// glyphs run the normal scan, on the same image, with nothing to switch
// between them. (Images before 2026-12-21 accepted 0x36 / 0x37 and showed
// them dark.) Firmware without the dim scan does not know 0x34 to 0x37 and
// shows an error glyph (normal brightness, 3 s) instead of the frame.
//
// DIM UNIT TABLE: four values, one per bank, read as
//     bits 0..11   unit pulse width in ns (0..4095)
//     bits 12..15  reserved, 0 in every value (the first builds read a gap
//                  between rounds from the first value's bits; that is gone)
// Build default: DIM_UNITS_NS (53, 40, 53, 33). Equal width RATIOS do not
// keep the color balance: each LED type loses a fixed time at the start of a
// pulse (10-10 bench 2026-12-20, v0.5 panel: violet about 41 ns, blue 24,
// green 22, yellow-orange 12), so a balanced table is that time plus a
// share of the type's window. The default is the shortest such table
// (measured N / 37.9 at level 15, the four types within 11 %; 73 67 93 60
// gives N / 15.3 within 3.3 %). No new command sets it: a session-only request for scan mode 0 (v3 0x05 / controller 0xDD with
// action 0, mode 0) loads its four values as the dim unit table and changes
// nothing else; normal frames keep their scan mode and window table. The
// 0x06 page-0 reply then reads back mode 0 and that table with flag bit 6
// (kReplyFlagDim) set, which no other firmware sets (PR 41 firmware accepts
// the same request and switches to the legacy scan); any other 0x05 request
// makes page 0 read the normal scan again, with the dim table still loaded.
// An erase (action 2) and a reset put the build default back. Load a table
// only while no dim frame is showing or queued: the
// table and the frames travel separately, so a frame sent in the same
// instant can be shown once with the table before it. A stored mode-0 record and a mode-0 boot stay
// the legacy scan, as without the flag. REFUSED (nothing changes, PE05
// glyph): a store of scan mode 0 (action 1), so a dim table can never be
// written over a panel's stored record, and a table that is over the row
// budget or has a reserved bit set.
//
// ROW BUDGET: a row may take 48 µs (kMaxRowNs), the same budget as the
// bank-window table, so 20 rows fit the 1 ms scan period. That is the four
// widths at about 3130 ns or less together (table_fits() is the exact
// rule). A longer row would stretch the scan period and the light would no
// longer be proportional to the density.
//
// LIMITS of the density control (by design, see the bench report): the row
// pattern repeats every 255 scan periods, so it is exact for a frame that
// stays up for a multiple of that; frames that change in step with the scan
// can alias against it. Below duty 13 some scan periods light no row at all.

#include <stdint.h>
#include "bank_logic.h"

#ifndef DIM_SCAN_TEST
#define DIM_SCAN_TEST 0
#endif

// The faster frame-change path, on in the test build: the plane builders of
// plane_build.h (bcm.cpp), one row-hold sum per frame (display_scan_twopio.cpp)
// and the scan period waited out BEFORE a scan (display.cpp), so that building
// a new frame does not lengthen the period. -DFRAME_FAST_PATH=0 builds the
// test image without it (the code of the 60-plane image), for A/B timing.
#ifndef FRAME_FAST_PATH
#define FRAME_FAST_PATH DIM_SCAN_TEST
#endif

namespace Dim {

constexpr int kRounds         = 15;                      // one per gray step
constexpr int kPlanesPerRound = Bank::kNumBanks;         // one unit pulse per bank
constexpr int kPlanes         = kRounds * kPlanesPerRound;

constexpr int kSize = 20;                                // rows (and columns) of a panel

constexpr uint16_t kWidthMask = 0x0FFF;

// 0x06 page-0 reply, flags byte: the table read back is the dim unit table
// of the per-frame test build. Bit 6 on purpose: the first test image
// (session switch, CRC 0x55361BD6) used bit 7 for "dim scan on", and a host
// script written for it must not take this image for that one (it would
// stream normal frames and expect them dim).
constexpr uint8_t kReplyFlagDim = 0x40;

// Dim unit table a boot starts with (ns, violet, blue, green, yellow-orange).
#ifndef DIM_UNITS_NS
#define DIM_UNITS_NS 53, 40, 53, 33
#endif
constexpr uint16_t kDefaultUnitNs[Bank::kNumBanks] = {DIM_UNITS_NS};

// Longest row the dim scan runs, in ns (Bank::kMaxTotalNs: 20 rows of it plus
// the per-row arm and poll fit the 1 ms scan period).
constexpr uint32_t kMaxRowNs = Bank::kMaxTotalNs;

// Fixed cycles of the column program per plane, on top of its delay word, and
// the margin the row is held past its columns (display_scan_twopio.cpp).
constexpr uint32_t kPlaneOverheadCycles = 7;
constexpr uint32_t kRowMarginCycles     = 10;

// Row density is counted in 255ths, the duty byte's own scale.
constexpr uint16_t kDensityFull = 255;

inline uint32_t unit_ns(uint16_t table_value) { return table_value & kWidthMask; }

// ON time of a unit pulse in clock cycles: nearest cycle, never below the 5
// cycles the column program needs. 0 ns stays 0 (bank dark).
inline uint32_t unit_on_cycles(uint32_t ns, uint32_t cycles_per_us) {
    if (ns == 0) return 0;
    uint32_t c = (ns * cycles_per_us + 500u) / 1000u;
    return (c < Bank::kOnOverheadCycles) ? Bank::kOnOverheadCycles : c;
}

// Plane index inside a row: round-major, then the four banks.
inline int plane_index(int round, int bank) { return round * kPlanesPerRound + bank; }

// Number of unit pulses for a pixel value. Gray_2 "on" is the same light as
// Gray_16 level 15, as in the normal scan.
inline int pulses_for(uint8_t pixel, bool gray2) {
    return gray2 ? ((pixel & 0x01) ? kRounds : 0) : (pixel & 0x0F);
}

inline bool lit_in_round(int pulses, int round) { return round < pulses; }

// The four unit pulses, as the column program takes them.
struct Units {
    uint32_t mask[Bank::kNumBanks];    // the bank's column mask, 0 if the bank is dark
    uint32_t delay[Bank::kNumBanks];   // PIO delay word: ON cycles - 5
};

// Clock cycles one row takes: 15 rounds of four bank planes, each delay + 7
// cycles, plus the row's hold margin. This is the sum twopio_precompute()
// makes from the plane table.
inline uint32_t row_cycles(const Units &u) {
    uint32_t round = 0;
    for (int k = 0; k < Bank::kNumBanks; k++) round += u.delay[k] + kPlaneOverheadCycles;
    return (uint32_t)kRounds * round + kRowMarginCycles;
}

inline bool row_fits(const Units &u, uint32_t cycles_per_us) {
    return (uint64_t)row_cycles(u) * 1000u <= (uint64_t)kMaxRowNs * cycles_per_us;
}

// The units a table asks for, whatever their length.
inline Units decode_units(const uint16_t table[Bank::kNumBanks], uint32_t cycles_per_us) {
    Units u{};
    for (int k = 0; k < Bank::kNumBanks; k++) {
        uint32_t on = unit_on_cycles(unit_ns(table[k]), cycles_per_us);
        u.mask[k]  = on ? Bank::kBankMask[k] : 0u;
        u.delay[k] = Bank::pio_delay(on);
    }
    return u;
}

// Is the table inside the row budget?
inline bool table_fits(const uint16_t table[Bank::kNumBanks], uint32_t cycles_per_us) {
    return row_fits(decode_units(table, cycles_per_us), cycles_per_us);
}

// Bits 12 to 15 are reserved and must be 0 in every value, so a host packing
// mistake (or a table written for the builds that had a gap) is refused and
// not taken for a narrower pulse.
inline bool reserved_bits_clear(const uint16_t table[Bank::kNumBanks]) {
    for (int k = 0; k < Bank::kNumBanks; k++) {
        if (table[k] & ~kWidthMask) return false;
    }
    return true;
}

// A dim table the command handler accepts: no reserved bits, inside the row
// budget.
inline bool table_valid(const uint16_t table[Bank::kNumBanks], uint32_t cycles_per_us) {
    return reserved_bits_clear(table) && table_fits(table, cycles_per_us);
}

// The units the scan uses. The command handler passes valid tables only; any
// other table is dark (every bank masked, shortest planes), never a longer
// row or a guessed width.
inline Units units_for(const uint16_t table[Bank::kNumBanks], uint32_t cycles_per_us) {
    if (!table_valid(table, cycles_per_us)) return Units{};
    return decode_units(table, cycles_per_us);
}

// Triggered dim frames: the units from a window table (ns a bank is lit per
// row at level 15; the Triggered table). Unit pulse = window / 15, nearest
// cycle, never below the 5 cycles the column program needs; window 0 keeps
// the bank dark. A table whose row is over the budget is dark.
inline uint32_t unit_on_cycles_of_window(uint32_t window_ns, uint32_t cycles_per_us) {
    if (window_ns == 0) return 0;
    uint32_t c = (window_ns * cycles_per_us + 500u * kRounds) / (1000u * kRounds);
    return (c < Bank::kOnOverheadCycles) ? Bank::kOnOverheadCycles : c;
}

inline Units units_for_windows(const uint16_t window_ns[Bank::kNumBanks], uint32_t cycles_per_us) {
    Units u{};
    for (int k = 0; k < Bank::kNumBanks; k++) {
        uint32_t on = unit_on_cycles_of_window(window_ns[k], cycles_per_us);
        u.mask[k]  = on ? Bank::kBankMask[k] : 0u;
        u.delay[k] = Bank::pio_delay(on);
    }
    if (!row_fits(u, cycles_per_us)) return Units{};
    return u;
}

// Add one pixel (schematic column, pulse count) to its row's per-round column
// words: bit set in rounds 0..pulses-1.
inline void add_pixel(uint32_t round_words[kRounds], int sch_col, int pulses) {
    for (int j = 0; j < kRounds; j++) {
        if (lit_in_round(pulses, j)) round_words[j] |= (1UL << sch_col);
    }
}

// One row's kPlanes {column word, delay} pairs from its per-round words.
inline void row_planes(const uint32_t round_words[kRounds], const Units &u,
                       uint32_t out[][2]) {
    for (int j = 0; j < kRounds; j++) {
        for (int k = 0; k < Bank::kNumBanks; k++) {
            int p = plane_index(j, k);
            out[p][0] = round_words[j] & u.mask[k];
            out[p][1] = u.delay[k];
        }
    }
}

// Density: add the duty byte to the row's accumulator every scan period; the
// row is scanned when it passes 255. Exactly `duty` lit periods in every 255,
// as evenly spaced as whole periods allow. duty 255 lights every period.
inline bool density_step(uint16_t &acc, uint8_t duty) {
    acc = (uint16_t)(acc + duty);
    if (acc >= kDensityFull) {
        acc = (uint16_t)(acc - kDensityFull);
        return true;
    }
    return false;
}

// Start value of a row's accumulator. Neighboring rows are 7/20 of a cycle
// apart and the 20 rows cover the cycle evenly, so at any density the panel's
// total light is spread over the scan periods instead of arriving in bursts.
inline uint16_t density_phase(int row) {
    return (uint16_t)(((row * 7) % 20) * kDensityFull / 20);
}

// One scan period for the whole panel: step every row's accumulator and
// return the rows to scan (bit r = row r). All 20 rows step together, before
// any row is scanned, so a scan that ends early cannot shift the rows against
// each other.
inline uint32_t density_step_rows(uint16_t acc[kSize], uint8_t duty) {
    uint32_t lit = 0;
    for (int r = 0; r < kSize; r++) {
        if (density_step(acc[r], duty)) lit |= (1UL << r);
    }
    return lit;
}

} // namespace Dim

#endif // DIM_LOGIC_H
