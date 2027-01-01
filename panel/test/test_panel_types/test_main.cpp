// Host tests for the panel types (src/panel_types.h) and for what the one
// firmware image makes of them (scan_config.h, scan_logic.h).
//
// The proof the one image needs: for every supported panel type, the unit
// pulses and the row length are the ones the matching build made before the
// type table existed. Those builds are written out here as literals (not
// taken from the table), with the pulses the bench measured:
//   four-color v0.5  bankon-v05-floor2: pico_v031_bankon,
//                    -DBANK_WINDOWS_NS=7700,9900,16100,11300 (dead times 39, 25, 26, 13)
//   four-color v0.4  bankon-v04-floor2: pico_v031_bankon,
//                    -DBANK_WINDOWS_NS=3200,4500,10200,29900 -DDEAD_NS=37,23,26,20
//   single-color     pico_v031 on main at 8f89854: scan mode 0, table 4200,
//                    5500, 12700, 22500, dead times 39, 25, 26, 13
// (panel/bench/dim-scan-2026-12-20.md, panel/bench/floor2-bench-request-2026-12-21.md).
//
// Run:  pixi run test   (= platformio test -d panel -e native)

#include <unity.h>

#include <stdint.h>

#include "bank_logic.h"
#include "bank_store_logic.h"
#include "panel_types.h"
#include "scan_config.h"
#include "scan_logic.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kCyclesPerUs = 150;   // the panel's 150 MHz system clock

// One earlier build, as its flags gave it.
struct Build {
  uint16_t code;            // the type that replaces it
  bool     per_bank;        // scan mode 1
  uint16_t window_ns[4];
  uint16_t dead_ns[4];
  uint32_t on[7][4];        // unit pulse, clock cycles, standard table, ranges 0 to 6
  uint32_t row[7];          // row length, clock cycles, standard table
  uint32_t trig_on[7][4];   // the same for the derived Triggered table
  uint32_t trig_row[7];
  uint16_t crc_first_18;    // the checksum that build reported (derived table, falling edge)
  uint16_t crc;             // the checksum of the same configuration now
};

// Pulses of the two four-color builds: test_scan_logic pins the same numbers
// (they are the bench report's, 2026-12-21). The rows follow from them:
// 15 x (sum of the four pulses + 12) + 10.
const Build kBuilds[] = {
    {205, true, {7700, 9900, 16100, 11300}, {39, 25, 26, 13},
     {{77, 99, 161, 113}, {41, 51, 82, 57}, {24, 28, 43, 30}, {15, 16, 24, 16},
      {10, 10, 14, 9}, {8, 7, 9, 5}, {7, 5, 6, 4}},
     {6940, 3655, 2065, 1255, 835, 625, 520},
     {{26, 33, 54, 38}, {16, 18, 29, 20}, {11, 11, 16, 11}, {8, 7, 10, 6},
      {7, 6, 7, 4}, {6, 5, 5, 3}, {6, 4, 5, 3}},
     {2455, 1435, 925, 655, 550, 475, 460},
     0x5790, 0x7BB8},
    {204, true, {3200, 4500, 10200, 29900}, {37, 23, 26, 20},
     {{32, 45, 102, 299}, {19, 24, 53, 151}, {12, 14, 28, 77}, {9, 9, 16, 40},
      {7, 6, 10, 22}, {6, 5, 7, 12}, {6, 4, 5, 8}},
     {7360, 3895, 2155, 1300, 865, 640, 535},
     {{11, 15, 34, 100}, {8, 9, 19, 51}, {7, 6, 11, 27}, {6, 5, 8, 15},
      {6, 4, 6, 9}, {6, 4, 5, 6}, {6, 4, 4, 5}},
     {2590, 1495, 955, 700, 565, 505, 475},
     0x3D29, 0x082A},
};

uint32_t row_of(const uint32_t on[4]) {
  return 15u * (on[0] + on[1] + on[2] + on[3] + 12u) + 10u;
}

void expect_on(const Scan::Units &u, const uint32_t on[4]) {
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT32(on[k], u.delay[k] + Bank::kOnOverheadCycles);
  }
}

bool same_units(const Scan::Units &a, const Scan::Units &b) {
  for (int k = 0; k < 4; k++) {
    if (a.mask[k] != b.mask[k] || a.delay[k] != b.delay[k]) return false;
  }
  return true;
}

// The units the firmware makes from a scan configuration for a frame of the
// given kind and range (Display::rebuild_scan_data()).
Scan::Units units_of(const ScanConfig &s, bool triggered, uint8_t range) {
  uint16_t win[4];
  if (triggered) {
    scan_trig_windows(s, win);
  } else {
    for (int k = 0; k < 4; k++) win[k] = s.window_ns[k];
  }
  return Scan::units_for(win, s.dead_ns, s.mode == ScanMode::BankWindows, range, kCyclesPerUs);
}

uint16_t crc_of(const ScanConfig &s) {
  uint16_t trig[4];
  scan_trig_windows(s, trig);
  return BankStore::config_crc(s.mode == ScanMode::BankWindows ? 1 : 0, s.window_ns, s.trig_set,
                               trig, scan_trig_rising(s) ? BankStore::kTrigRising : 0, s.dead_ns);
}

}  // namespace

// --- the table ---------------------------------------------------------------

void test_codes_and_lookup() {
  TEST_ASSERT_EQUAL(4, (int)PanelType::kNumRows);
  TEST_ASSERT_NOT_NULL(PanelType::find(103));
  TEST_ASSERT_NOT_NULL(PanelType::find(204));
  TEST_ASSERT_NOT_NULL(PanelType::find(205));
  TEST_ASSERT_NOT_NULL(PanelType::find(900));
  TEST_ASSERT_EQUAL_UINT16(205, PanelType::find(205)->code);
  // No row: what an unlabeled panel reports, the reserved red + IR code, and
  // codes next to the real ones.
  TEST_ASSERT_NULL(PanelType::find(0));
  TEST_ASSERT_NULL(PanelType::find(304));
  TEST_ASSERT_NULL(PanelType::find(203));
  TEST_ASSERT_NULL(PanelType::find(206));
  TEST_ASSERT_NULL(PanelType::find(0xFFFF));
  for (size_t i = 0; i < PanelType::kNumRows; i++) {
    TEST_ASSERT_NOT_EQUAL(0, PanelType::kRows[i].code);
    for (size_t j = i + 1; j < PanelType::kNumRows; j++) {
      TEST_ASSERT_NOT_EQUAL(PanelType::kRows[i].code, PanelType::kRows[j].code);
    }
  }
}

void test_every_row_is_a_table_the_scan_accepts() {
  for (size_t i = 0; i <= PanelType::kNumRows; i++) {
    const PanelType::Row &r = (i < PanelType::kNumRows) ? PanelType::kRows[i] : PanelType::kNeutral;
    TEST_ASSERT_TRUE(r.mode <= 1);
    TEST_ASSERT_TRUE(Bank::check_windows(r.window_ns) == Bank::WindowCheck::Ok);
    BankStore::Config c;
    c.mode = r.mode;
    for (int k = 0; k < 4; k++) c.window_ns[k] = r.window_ns[k];
    TEST_ASSERT_TRUE(BankStore::valid(c));
    // Lit, and inside the row slot, in every range, for both kinds of frame.
    ScanConfig s = scan_config_of(&r);
    for (uint8_t range = 0; range < Scan::kNumRanges; range++) {
      for (int trig = 0; trig < 2; trig++) {
        Scan::Units u = units_of(s, trig != 0, range);
        for (int k = 0; k < 4; k++) TEST_ASSERT_NOT_EQUAL(0, u.mask[k]);
        TEST_ASSERT_TRUE(Scan::row_fits(u, kCyclesPerUs));
      }
    }
  }
}

// --- the one image against the builds it replaces ----------------------------

void test_four_color_types_make_the_pulses_and_rows_of_their_bench_builds() {
  for (const Build &b : kBuilds) {
    const PanelType::Row *row = PanelType::find(b.code);
    TEST_ASSERT_NOT_NULL(row);
    ScanConfig s = scan_config_of(row);
    TEST_ASSERT_TRUE(s.mode == ScanMode::BankWindows);
    TEST_ASSERT_FALSE(s.trig_set);

    uint16_t build_trig[4];
    BankStore::derive_trig(b.window_ns, BankStore::kTrigDerivedScale, build_trig);
    for (uint8_t range = 0; range < Scan::kNumRanges; range++) {
      // What the earlier build made: its flags through the same scan math.
      Scan::Units was = Scan::units_for(b.window_ns, b.dead_ns, b.per_bank, range, kCyclesPerUs);
      Scan::Units was_trig = Scan::units_for(build_trig, b.dead_ns, b.per_bank, range, kCyclesPerUs);
      // And the numbers of the bench report, so the math itself is pinned.
      expect_on(was, b.on[range]);
      expect_on(was_trig, b.trig_on[range]);
      TEST_ASSERT_EQUAL_UINT32(b.row[range], Scan::row_cycles(was));
      TEST_ASSERT_EQUAL_UINT32(b.trig_row[range], Scan::row_cycles(was_trig));
      TEST_ASSERT_EQUAL_UINT32(row_of(b.on[range]), b.row[range]);
      TEST_ASSERT_EQUAL_UINT32(row_of(b.trig_on[range]), b.trig_row[range]);

      // What the one image makes for a panel of this type.
      Scan::Units now = units_of(s, false, range);
      Scan::Units now_trig = units_of(s, true, range);
      TEST_ASSERT_TRUE(same_units(was, now));
      TEST_ASSERT_TRUE(same_units(was_trig, now_trig));
      TEST_ASSERT_EQUAL_UINT32(Scan::row_cycles(was), Scan::row_cycles(now));
      TEST_ASSERT_EQUAL_UINT32(Scan::row_cycles(was_trig), Scan::row_cycles(now_trig));
      for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_HEX32(Bank::kBankMask[k], now.mask[k]);
    }
    // Row lengths the bench notes give in microseconds: v0.5 46.27 and 16.37,
    // v0.4 49.07 and 17.27.
    // The checksum: its first 18 bytes are the build's, the whole is new.
    uint16_t trig[4];
    scan_trig_windows(s, trig);
    uint8_t first18[18];
    first18[0] = 1;
    for (int k = 0; k < 4; k++) BankStore::put16(first18 + 1 + 2 * k, s.window_ns[k]);
    first18[9] = 0;
    for (int k = 0; k < 4; k++) BankStore::put16(first18 + 10 + 2 * k, trig[k]);
    TEST_ASSERT_EQUAL_HEX16(b.crc_first_18, BankStore::crc16(first18, sizeof(first18)));
    TEST_ASSERT_EQUAL_HEX16(b.crc, crc_of(s));
  }
  TEST_ASSERT_EQUAL_UINT32(6940, kBuilds[0].row[0]);   // 46.27 us
  TEST_ASSERT_EQUAL_UINT32(2455, kBuilds[0].trig_row[0]);   // 16.37 us
  TEST_ASSERT_EQUAL_UINT32(7360, kBuilds[1].row[0]);   // 49.07 us
  TEST_ASSERT_EQUAL_UINT32(2590, kBuilds[1].trig_row[0]);   // 17.27 us
}

void test_single_color_type_is_the_release_build_of_main() {
  // pico_v031 at 8f89854: scan mode 0, Option B table, default dead times.
  const uint16_t table[4] = {4200, 5500, 12700, 22500};
  const uint16_t dead[4]  = {39, 25, 26, 13};
  const PanelType::Row *row = PanelType::find(103);
  TEST_ASSERT_NOT_NULL(row);
  ScanConfig s = scan_config_of(row);
  TEST_ASSERT_TRUE(s.mode == ScanMode::OneType);
  TEST_ASSERT_EQUAL_UINT32(44900, Bank::window_total_ns(s.window_ns));
  uint16_t trig[4];
  BankStore::derive_trig(table, BankStore::kTrigDerivedScale, trig);
  for (uint8_t range = 0; range < Scan::kNumRanges; range++) {
    Scan::Units was = Scan::units_for(table, dead, false, range, kCyclesPerUs);
    Scan::Units now = units_of(s, false, range);
    TEST_ASSERT_TRUE(same_units(was, now));
    TEST_ASSERT_EQUAL_UINT32(Scan::row_cycles(was), Scan::row_cycles(now));
    TEST_ASSERT_TRUE(same_units(Scan::units_for(trig, dead, false, range, kCyclesPerUs),
                                units_of(s, true, range)));
    // One LED type: every window lights all 20 columns.
    for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_HEX32(Scan::kAllColumns, now.mask[k]);
  }
  // Range 0: 42, 55, 127, 225 cycles; the row is 15 x (449 + 12) + 10.
  const uint32_t on0[4] = {42, 55, 127, 225};
  expect_on(units_of(s, false, 0), on0);
  TEST_ASSERT_EQUAL_UINT32(6925, Scan::row_cycles(units_of(s, false, 0)));
  TEST_ASSERT_EQUAL_HEX16(0xDB55, crc_of(s));
}

// --- no known type -----------------------------------------------------------

void test_neutral_scan_is_safe_on_every_panel() {
  ScanConfig s = scan_config_of(nullptr);
  // One LED type per column: a plane never lights more than 5 columns.
  TEST_ASSERT_TRUE(s.mode == ScanMode::BankWindows);
  // Four equal windows and no dead time: every column gets the same pulse in
  // every range, so a single-color panel shows no stripes.
  for (uint8_t range = 0; range < Scan::kNumRanges; range++) {
    Scan::Units u = units_of(s, false, range);
    for (int k = 0; k < 4; k++) {
      TEST_ASSERT_EQUAL_HEX32(Bank::kBankMask[k], u.mask[k]);
      TEST_ASSERT_EQUAL_UINT32(u.delay[0], u.delay[k]);
      int lit = 0;
      for (int c = 0; c < 20; c++) lit += (u.mask[k] >> c) & 1u;
      TEST_ASSERT_EQUAL(5, lit);
    }
  }
  // 8000 ns windows: 80 cycles a pulse at range 0, 40 at the glyphs' range 1.
  TEST_ASSERT_EQUAL_UINT32(80, units_of(s, false, 0).delay[0] + Bank::kOnOverheadCycles);
  TEST_ASSERT_EQUAL_UINT32(40, units_of(s, false, 1).delay[0] + Bank::kOnOverheadCycles);
  TEST_ASSERT_EQUAL_HEX16(0x2251, crc_of(s));
  // A release build has no default type: a fresh ScanConfig is the neutral scan.
  TEST_ASSERT_EQUAL(0, PANEL_TYPE_DEFAULT);
  TEST_ASSERT_NULL(PanelType::default_row());
  ScanConfig fresh;
  TEST_ASSERT_TRUE(scan_same_planes(fresh, s));
  TEST_ASSERT_EQUAL_HEX16(crc_of(s), crc_of(fresh));
  // The development type is the same scan, but it is a known type.
  TEST_ASSERT_TRUE(scan_same_planes(scan_config_of(PanelType::find(900)), s));
}

void test_the_types_differ_from_each_other_and_from_neutral() {
  const PanelType::Row *rows[] = {nullptr, PanelType::find(103), PanelType::find(204),
                                  PanelType::find(205)};
  for (int i = 0; i < 4; i++) {
    for (int j = i + 1; j < 4; j++) {
      ScanConfig a = scan_config_of(rows[i]), b = scan_config_of(rows[j]);
      TEST_ASSERT_FALSE(scan_same_planes(a, b));
      TEST_ASSERT_NOT_EQUAL(crc_of(a), crc_of(b));
    }
  }
}

// --- boot order: the row, then the stored records -----------------------------

void test_boot_takes_the_row_then_the_stored_records() {
  const PanelType::Row *v04 = PanelType::find(204);
  // No stored record: the row.
  ScanConfig plain = scan_config_boot(v04, nullptr, nullptr, 0);
  TEST_ASSERT_TRUE(scan_same_planes(plain, scan_config_of(v04)));
  TEST_ASSERT_FALSE(scan_trig_rising(plain));

  // A stored scan record replaces mode and table; the dead times stay the row's.
  BankStore::Config rec;
  rec.mode = 1;
  const uint16_t w[4] = {5000, 6000, 7000, 8000};
  for (int k = 0; k < 4; k++) rec.window_ns[k] = w[k];
  ScanConfig with_std = scan_config_boot(v04, &rec, nullptr, 0);
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT16(w[k], with_std.window_ns[k]);
    TEST_ASSERT_EQUAL_UINT16(v04->dead_ns[k], with_std.dead_ns[k]);
  }
  TEST_ASSERT_FALSE(with_std.trig_set);

  // A stored Triggered record sets the Triggered table and the edge only.
  const uint16_t t[4] = {0, 0, 0, 16000};
  ScanConfig with_trig = scan_config_boot(v04, nullptr, t, BankStore::kTrigRising);
  TEST_ASSERT_TRUE(with_trig.trig_set);
  TEST_ASSERT_TRUE(scan_trig_rising(with_trig));
  for (int k = 0; k < 4; k++) {
    TEST_ASSERT_EQUAL_UINT16(t[k], with_trig.trig_ns[k]);
    TEST_ASSERT_EQUAL_UINT16(v04->window_ns[k], with_trig.window_ns[k]);
  }
  // 0 0 0 16000 makes a 17.87 us row (panel/README.md): 2680 cycles.
  TEST_ASSERT_EQUAL_UINT32(2680, Scan::row_cycles(units_of(with_trig, true, 0)));

  // The same stored scan record on two types: same windows, different dead
  // times, so different pulses from range 1 on and different checksums.
  ScanConfig on_v05 = scan_config_boot(PanelType::find(205), &rec, nullptr, 0);
  TEST_ASSERT_TRUE(same_units(units_of(with_std, false, 0), units_of(on_v05, false, 0)));
  TEST_ASSERT_FALSE(same_units(units_of(with_std, false, 4), units_of(on_v05, false, 4)));
  TEST_ASSERT_FALSE(scan_same_planes(with_std, on_v05));
  TEST_ASSERT_NOT_EQUAL(crc_of(with_std), crc_of(on_v05));

  // No known type: the neutral scan and nothing else. Stored records do not
  // apply (they stay in the flash for when the panel has a type): a stored
  // mode 0, or a table of zeros, must not decide how the glyph is drawn.
  BankStore::Config one_type = rec;
  one_type.mode = 0;
  const uint16_t zeros[4] = {0, 0, 0, 0};
  const ScanConfig neutral = scan_config_of(nullptr);
  const ScanConfig untyped[] = {
      scan_config_boot(nullptr, &rec, nullptr, 0),
      scan_config_boot(nullptr, &one_type, t, BankStore::kTrigRising),
      scan_config_boot(nullptr, nullptr, zeros, 0),
  };
  // A typed configuration says so, an untyped one does not. A typed panel
  // that loses its type or gets another one has its content taken off the
  // display; a first type, and the same type again, leave it.
  TEST_ASSERT_TRUE(with_std.typed);
  TEST_ASSERT_TRUE(scan_config_of(PanelType::find(900)).typed);
  TEST_ASSERT_FALSE(neutral.typed);
  TEST_ASSERT_FALSE(ScanConfig{}.typed);   // PANEL_TYPE_DEFAULT 0, as every release build
  TEST_ASSERT_EQUAL_UINT16(204, with_std.type_code);
  TEST_ASSERT_EQUAL_UINT16(205, on_v05.type_code);
  TEST_ASSERT_EQUAL_UINT16(0, neutral.type_code);
  TEST_ASSERT_EQUAL_UINT16(0, ScanConfig{}.type_code);
  TEST_ASSERT_TRUE(scan_type_changed(with_std, neutral));
  TEST_ASSERT_TRUE(scan_type_changed(with_std, on_v05));
  TEST_ASSERT_TRUE(scan_type_changed(on_v05, with_std));
  TEST_ASSERT_FALSE(scan_type_changed(neutral, with_std));
  TEST_ASSERT_FALSE(scan_type_changed(with_std, with_trig));   // same type, other records
  TEST_ASSERT_FALSE(scan_type_changed(with_std, with_std));
  TEST_ASSERT_FALSE(scan_type_changed(neutral, neutral));
  // The development type and the neutral scan are the same planes; the flag
  // is what tells them apart.
  TEST_ASSERT_TRUE(scan_same_planes(neutral, scan_config_of(PanelType::find(900))));
  for (const ScanConfig &u : untyped) {
    TEST_ASSERT_FALSE(u.typed);
    TEST_ASSERT_EQUAL_UINT16(0, u.type_code);
    TEST_ASSERT_TRUE(u.mode == ScanMode::BankWindows);
    TEST_ASSERT_FALSE(u.trig_set);
    TEST_ASSERT_FALSE(scan_trig_rising(u));
    TEST_ASSERT_TRUE(scan_same_planes(neutral, u));
    TEST_ASSERT_EQUAL_HEX16(0x2251, crc_of(u));
    for (int k = 0; k < 4; k++) {
      TEST_ASSERT_EQUAL_UINT16(PanelType::kNeutralWindowNs, u.window_ns[k]);
      TEST_ASSERT_EQUAL_UINT16(0, u.dead_ns[k]);
    }
  }
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_codes_and_lookup);
  RUN_TEST(test_every_row_is_a_table_the_scan_accepts);
  RUN_TEST(test_four_color_types_make_the_pulses_and_rows_of_their_bench_builds);
  RUN_TEST(test_single_color_type_is_the_release_build_of_main);
  RUN_TEST(test_neutral_scan_is_safe_on_every_panel);
  RUN_TEST(test_the_types_differ_from_each_other_and_from_neutral);
  RUN_TEST(test_boot_takes_the_row_then_the_stored_records);
  return UNITY_END();
}
