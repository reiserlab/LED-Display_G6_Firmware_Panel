// Host tests for the two PIO programs of the scanner (twopio_program.h): a
// small PIO interpreter steps the instruction words one clock cycle at a time
// and the tests count the cycles the pins are driven.
//
// The interpreter knows only the instructions these programs use (pull block,
// mov between x / y / osr / pins / null, out pins, out x, jmp x--) and fails the
// test on any other word, so a mistyped opcode cannot pass as a no-op. It
// models: one cycle per instruction, a pin write visible from the next
// cycle, `pull block` waiting on an empty FIFO, shift right, 20 OUT pins.
// It is a model of the documented PIO behavior, not the silicon: it cannot
// show FIFO or DMA latency, pad delays or what an LED does with the pulse.
//
// Run:  pixi run test   (= platformio test -d panel -e native)

#include <unity.h>

#include <deque>
#include <vector>

#include "bank_logic.h"
#include "scan_logic.h"
#include "twopio_program.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kPinMask = 0xFFFFFu;   // 20 OUT pins

struct Sm {
  const uint16_t *prog;
  int wrap;
  uint32_t x = 0, y = 0, osr = 0;
  uint32_t pins;                     // the output latch
  int pc = 0;
  bool bad = false;                  // an instruction the model does not know
  std::deque<uint32_t> fifo;
  std::vector<uint32_t> trace;       // the pins during each cycle
  std::vector<int> pcs;              // the instruction each cycle ran (or waited on)

  Sm(const uint16_t *p, int wrap_at, uint32_t idle_pins) : prog(p), wrap(wrap_at), pins(idle_pins) {}

  uint32_t src(unsigned s) {
    switch (s) {
      case 1: return x;
      case 2: return y;
      case 3: return 0;              // null
      case 7: return osr;
      default: bad = true; return 0;
    }
  }

  // One clock cycle.
  void step() {
    trace.push_back(pins);
    pcs.push_back(pc);
    const uint16_t w = prog[pc];
    const unsigned op = w >> 13;
    if (w & 0x1F00) bad = true;      // no delay or side-set in these programs
    int next = (pc == wrap) ? TwoPio::kWrapTarget : pc + 1;
    if (op == 4) {                   // push / pull
      if ((w & 0xFF) != 0xA0) { bad = true; return; }   // pull block only
      if (fifo.empty()) return;      // wait: same instruction next cycle
      osr = fifo.front();
      fifo.pop_front();
    } else if (op == 5) {            // mov dst, src
      if (w & 0x18) { bad = true; return; }             // no invert / reverse
      const uint32_t v = src(w & 7);
      switch ((w >> 5) & 7) {
        case 0: pins = v & kPinMask; break;
        case 1: x = v; break;
        case 2: y = v; break;
        case 7: osr = v; break;
        default: bad = true; return;
      }
    } else if (op == 3) {            // out pins, 20  /  out x, n  (shift right)
      const unsigned n = w & 0x1F;
      const unsigned dst = (w >> 5) & 7;
      if (n == 0) { bad = true; return; }               // 32 bits: not used here
      const uint32_t v = osr & ((1u << n) - 1);
      if (dst == 0 && n == 20) pins = v & kPinMask;
      else if (dst == 1) x = v;
      else { bad = true; return; }
      osr >>= n;
    } else if (op == 0) {            // jmp x--, addr
      if (((w >> 5) & 7) != 2) { bad = true; return; }
      const bool taken = (x != 0);
      x--;
      if (taken) next = w & 0x1F;
    } else {
      bad = true;
      return;
    }
    pc = next;
  }

  void run(int cycles) { for (int i = 0; i < cycles; i++) step(); }
};

// Runs of cycles with the pins away from `idle`: {first cycle, length, value}.
struct Pulse { int start; int len; uint32_t value; };
std::vector<Pulse> pulses(const std::vector<uint32_t> &trace, uint32_t idle) {
  std::vector<Pulse> out;
  for (int i = 0; i < (int)trace.size(); i++) {
    if (trace[i] == idle) continue;
    if (!out.empty() && out.back().start + out.back().len == i && out.back().value == trace[i]) {
      out.back().len++;
    } else {
      out.push_back({i, 1, trace[i]});
    }
  }
  return out;
}

Sm col_sm() {
  Sm s(TwoPio::kColProgram, TwoPio::kColWrap, 0);      // columns LOW = OFF
  s.fifo.push_back(0);               // the priming word of twopio_prime()
  return s;
}

Sm row_sm() {
  Sm s(TwoPio::kRowProgram, TwoPio::kRowWrap, kPinMask);   // rows HIGH = OFF
  s.fifo.push_back(kPinMask);            // the all-rows-OFF word, kept in y
  return s;
}

}  // namespace

void test_programs_fit_the_declared_shape() {
  TEST_ASSERT_EQUAL(TwoPio::kRowProgramLength, (int)(sizeof(TwoPio::kRowProgram) / sizeof(uint16_t)));
  TEST_ASSERT_EQUAL(TwoPio::kColProgramLength, (int)(sizeof(TwoPio::kColProgram) / sizeof(uint16_t)));
  TEST_ASSERT_EQUAL(TwoPio::kRowProgramLength - 1, TwoPio::kRowWrap);
  TEST_ASSERT_EQUAL(TwoPio::kColProgramLength - 1, TwoPio::kColWrap);
  TEST_ASSERT_EQUAL(TwoPio::kColDelayBits, Scan::kPlaneDelayBits);
  // The plane word: delay below, columns above, nothing lost.
  TEST_ASSERT_EQUAL_HEX32(0xFFFFF000u | 450u, Scan::plane_word(0xFFFFFu, 450));
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFu, Scan::plane_columns(Scan::plane_word(0xFFFFFu, 4095)));
  TEST_ASSERT_EQUAL_UINT32(4095, Scan::plane_delay(Scan::plane_word(0, 4095)));
  // The constants the scan arithmetic uses are the program's.
  TEST_ASSERT_EQUAL_UINT32(TwoPio::kColOnOverhead, Bank::kOnOverheadCycles);
  TEST_ASSERT_EQUAL_UINT32(TwoPio::kColPlaneOverhead, Scan::kPlaneOverheadCycles);
}

void test_column_plane_is_lit_for_delay_plus_2() {
  const uint32_t delays[] = {0, 1, 2, 3, 8, 75, 448, 4095};
  for (uint32_t d : delays) {
    Sm s = col_sm();
    for (int n = 0; n < 3; n++) s.fifo.push_back(Scan::plane_word(0x11111u << n, d));
    s.run(2 + 3 * (int)(d + 7) + 20);
    TEST_ASSERT_FALSE(s.bad);
    std::vector<Pulse> p = pulses(s.trace, 0);
    TEST_ASSERT_EQUAL(3, (int)p.size());
    for (int n = 0; n < 3; n++) {
      TEST_ASSERT_EQUAL_UINT32(d + TwoPio::kColOnOverhead, (uint32_t)p[n].len);
      TEST_ASSERT_EQUAL_HEX32(0x11111u << n, p[n].value);
    }
    // A plane takes delay + 5 cycles: the planes start that far apart, with
    // 3 dark cycles between them.
    TEST_ASSERT_EQUAL_UINT32(d + TwoPio::kColPlaneOverhead, (uint32_t)(p[1].start - p[0].start));
    TEST_ASSERT_EQUAL_UINT32(d + TwoPio::kColPlaneOverhead, (uint32_t)(p[2].start - p[1].start));
    TEST_ASSERT_EQUAL(3, p[1].start - (p[0].start + p[0].len));
    // The first plane's columns light 3 cycles after its pull (2 cycles of
    // the one-time prologue come before that pull).
    TEST_ASSERT_EQUAL(2 + 3, p[0].start);
  }
}

void test_shortest_column_pulse_is_2_cycles() {
  Sm s = col_sm();
  s.fifo.push_back(Scan::plane_word(0xFFFFFu, Bank::pio_delay(0)));
  s.fifo.push_back(Scan::plane_word(0xFFFFFu, Bank::pio_delay(2)));
  s.fifo.push_back(Scan::plane_word(0xFFFFFu, Bank::pio_delay(3)));
  s.fifo.push_back(Scan::plane_word(0xFFFFFu, Bank::pio_delay(113)));
  s.run(200);
  TEST_ASSERT_FALSE(s.bad);
  std::vector<Pulse> p = pulses(s.trace, 0);
  TEST_ASSERT_EQUAL(4, (int)p.size());
  TEST_ASSERT_EQUAL(2, p[0].len);        // asked 0: still 2 cycles
  TEST_ASSERT_EQUAL(2, p[1].len);
  TEST_ASSERT_EQUAL(3, p[2].len);
  TEST_ASSERT_EQUAL(113, p[3].len);      // pio_delay() and the program agree
}

void test_columns_stay_dark_while_a_word_is_late() {
  // The plane word is the only thing the program waits for, and it waits
  // with the columns off: a word that comes late is not a longer pulse.
  Sm s = col_sm();
  s.run(50);
  TEST_ASSERT_FALSE(s.bad);
  for (uint32_t v : s.trace) TEST_ASSERT_EQUAL_HEX32(0, v);
  TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, s.pc);
  s.fifo.push_back(Scan::plane_word(0x44444u, 0));
  s.run(20);
  s.fifo.push_back(Scan::plane_word(0x22222u, 3));
  s.run(30);
  TEST_ASSERT_FALSE(s.bad);
  std::vector<Pulse> p = pulses(s.trace, 0);
  TEST_ASSERT_EQUAL(2, (int)p.size());
  TEST_ASSERT_EQUAL(2, p[0].len);
  TEST_ASSERT_EQUAL(3 + 2, p[1].len);
  // No instruction between the columns going on and going off waits on the
  // FIFO: the only pull of the loop is at the wrap target.
  for (int i = TwoPio::kWrapTarget + 1; i <= TwoPio::kColWrap; i++) {
    TEST_ASSERT_NOT_EQUAL(4, TwoPio::kColProgram[i] >> 13);
  }
}

void test_column_program_ends_dark_at_the_wrap_target() {
  // What wait_burst_done() looks for: FIFO empty, pc at the wrap target.
  Sm s = col_sm();
  for (int n = 0; n < 60; n++) s.fifo.push_back(Scan::plane_word(0x88888u, (uint32_t)(n % 7)));
  s.run(2000);
  TEST_ASSERT_FALSE(s.bad);
  TEST_ASSERT_TRUE(s.fifo.empty());
  TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, s.pc);
  TEST_ASSERT_EQUAL_HEX32(0, s.pins);
  TEST_ASSERT_EQUAL(60, (int)pulses(s.trace, 0).size());
}

void test_row_is_on_for_hold_plus_5() {
  const uint32_t holds[] = {1, 10, 423, 7053};
  for (uint32_t h : holds) {
    Sm s = row_sm();
    const uint32_t pat = kPinMask & ~(1u << 7);
    s.fifo.push_back(pat);
    s.fifo.push_back(h);
    s.run(2 + (int)h + 30);
    TEST_ASSERT_FALSE(s.bad);
    std::vector<Pulse> p = pulses(s.trace, kPinMask);
    TEST_ASSERT_EQUAL(1, (int)p.size());
    TEST_ASSERT_EQUAL_HEX32(pat, p[0].value);
    TEST_ASSERT_EQUAL_UINT32(h + 5, (uint32_t)p[0].len);
    TEST_ASSERT_EQUAL(2 + 2, p[0].start);            // 2 cycles after its first pull
    TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, s.pc);
    TEST_ASSERT_EQUAL_HEX32(kPinMask, s.pins);       // rows OFF again
  }
}

void test_row_covers_its_column_planes_with_the_margin() {
  // A row as twopio_precompute() and twopio_scan_row() run it: both state
  // machines start together, the row holds for the sum of the planes plus
  // the margin. The two standard tables, the two derived Triggered tables
  // and a table with two dark banks, at every range and at one that does
  // not exist (all dark).
  const uint16_t tables[][4] = {{7700, 9900, 16100, 11300}, {3200, 4500, 10200, 29900},
                                {2567, 3300, 5367, 3767},   {1067, 1500, 3400, 9967},
                                {200, 0, 300, 0}};
  const uint16_t dead05[4] = {39, 25, 26, 13};
  const uint16_t dead04[4] = {37, 23, 26, 20};
  const uint16_t *deads[] = {dead05, dead04, dead05, dead04, dead05};
  for (int n = 0; n < 5 * 8; n++) {
    const int range = n % 8;
    Scan::Units u = Scan::units_for(tables[n / 8], deads[n / 8], true, (uint8_t)range, 150);
    Sm col = col_sm();
    Sm row = row_sm();
    col.run(2);                                      // both wait at their wrap target
    row.run(2);
    col.trace.clear();
    row.trace.clear();
    uint32_t total = 0;
    for (int r = 0; r < Scan::kRounds; r++) {
      for (int k = 0; k < Bank::kNumBanks; k++) {
        col.fifo.push_back(Scan::plane_word(u.mask[k], u.delay[k]));
        total += u.delay[k] + TwoPio::kColPlaneOverhead;
      }
    }
    total += Scan::kRowMarginCycles;
    TEST_ASSERT_EQUAL_UINT32(Scan::row_cycles(u), total);
    row.fifo.push_back(kPinMask & ~1u);
    row.fifo.push_back(total - TwoPio::kRowOverhead);
    col.run((int)total + 20);
    row.run((int)total + 20);
    TEST_ASSERT_FALSE(col.bad);
    TEST_ASSERT_FALSE(row.bad);
    std::vector<Pulse> rp = pulses(row.trace, kPinMask);
    std::vector<Pulse> cp = pulses(col.trace, 0);
    TEST_ASSERT_EQUAL(1, (int)rp.size());
    // The row goes off `total` cycles after the start, the margin after the
    // last plane has ended.
    TEST_ASSERT_EQUAL_UINT32(total, (uint32_t)(rp[0].start + rp[0].len));
    if (range == 7) {                                // a range that does not exist: dark
      TEST_ASSERT_TRUE(cp.empty());
      continue;
    }
    int lit_banks = 0;
    for (int k = 0; k < Bank::kNumBanks; k++) lit_banks += u.mask[k] ? 1 : 0;
    TEST_ASSERT_EQUAL(Scan::kRounds * lit_banks, (int)cp.size());
    // The row is on before its first column pulse (one cycle, when the first
    // bank is lit) and stays on the margin past the last (more, when dark
    // planes follow the last lit one).
    TEST_ASSERT_TRUE(cp.front().start > rp[0].start);
    if (u.mask[0]) TEST_ASSERT_EQUAL(1, cp.front().start - rp[0].start);
    const uint32_t past = (uint32_t)(rp[0].start + rp[0].len - (cp.back().start + cp.back().len));
    TEST_ASSERT_TRUE(past >= Scan::kRowMarginCycles);
    if (u.mask[Bank::kNumBanks - 1]) TEST_ASSERT_EQUAL_UINT32(Scan::kRowMarginCycles, past);
    int q = 0;                                       // lit planes, in order
    for (int j = 0; j < Scan::kRounds; j++) {
      for (int k = 0; k < Bank::kNumBanks; k++) {
        if (!u.mask[k]) continue;
        TEST_ASSERT_EQUAL_UINT32(u.delay[k] + Bank::kOnOverheadCycles, (uint32_t)cp[q].len);
        TEST_ASSERT_EQUAL_HEX32(u.mask[k], cp[q].value);
        q++;
      }
    }
  }
}

void test_a_late_last_word_eats_the_row_margin() {
  // The row hold is fixed before the row starts (twopio_precompute()), so
  // column words that come late use up the row's 10-cycle margin. Shortest
  // row there is: 60 planes of 2 cycles. The last word comes `late` cycles
  // after the column program asked for it. Up to 10 cycles its pulse is
  // whole; from 12 on it falls after the row is off (no light), and both
  // programs still end at their stall points: the completion poll and the
  // fault count do not see it. Only light, or a scope, shows a DMA that
  // does not keep up.
  const int want_overlap[] = {2, 2, 2, 1, 0, 0};
  const int lates[]        = {0, 5, 10, 11, 12, 30};
  for (int t = 0; t < 6; t++) {
    const int late = lates[t];
    Sm col = col_sm();
    Sm row = row_sm();
    col.run(2);
    row.run(2);
    col.trace.clear();
    row.trace.clear();
    const uint32_t total = (uint32_t)Scan::kPlanes * TwoPio::kColPlaneOverhead + Scan::kRowMarginCycles;
    row.fifo.push_back(kPinMask & ~1u);
    row.fifo.push_back(total - TwoPio::kRowOverhead);
    for (int n = 0; n < Scan::kPlanes - 1; n++) col.fifo.push_back(Scan::plane_word(0x11111u, 0));
    col.run((Scan::kPlanes - 1) * (int)TwoPio::kColPlaneOverhead);
    TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, col.pc);          // waiting for the last word
    col.run(late);
    col.fifo.push_back(Scan::plane_word(0x11111u, 0));
    col.run(60);
    row.run((int)total + late + 60);
    TEST_ASSERT_FALSE(col.bad);
    TEST_ASSERT_FALSE(row.bad);
    std::vector<Pulse> rp = pulses(row.trace, kPinMask);
    std::vector<Pulse> cp = pulses(col.trace, 0);
    TEST_ASSERT_EQUAL(1, (int)rp.size());
    TEST_ASSERT_EQUAL(Scan::kPlanes, (int)cp.size());
    const int row_end = rp[0].start + rp[0].len;
    const int a = cp.back().start, b = cp.back().start + cp.back().len;
    const int overlap = (b <= row_end) ? (b - a) : ((a < row_end) ? (row_end - a) : 0);
    TEST_ASSERT_EQUAL(want_overlap[t], overlap);
    TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, col.pc);
    TEST_ASSERT_EQUAL(TwoPio::kWrapTarget, row.pc);
    TEST_ASSERT_EQUAL_HEX32(0, col.pins);
    TEST_ASSERT_EQUAL_HEX32(kPinMask, row.pins);
  }
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_programs_fit_the_declared_shape);
  RUN_TEST(test_column_plane_is_lit_for_delay_plus_2);
  RUN_TEST(test_shortest_column_pulse_is_2_cycles);
  RUN_TEST(test_columns_stay_dark_while_a_word_is_late);
  RUN_TEST(test_column_program_ends_dark_at_the_wrap_target);
  RUN_TEST(test_row_is_on_for_hold_plus_5);
  RUN_TEST(test_row_covers_its_column_planes_with_the_margin);
  RUN_TEST(test_a_late_last_word_eats_the_row_margin);
  return UNITY_END();
}
