// Host-side unit tests for the pure ISP logic in src/isp_logic.h.
// Runs on the native platform (no hardware): pixi run test
#include <string.h>

#include <unity.h>

#include "isp_logic.h"

using namespace Isp;

void setUp() {}
void tearDown() {}

// --- progress_cols -----------------------------------------------------------

void test_progress_empty_is_zero() {
  TEST_ASSERT_EQUAL_UINT8(0, progress_cols(0));
}

void test_progress_monotonic_below_nominal() {
  uint8_t prev = 0;
  for (uint32_t pages = 0; pages <= kNominalPages; ++pages) {
    uint8_t cols = progress_cols(pages);
    TEST_ASSERT_TRUE(cols >= prev);
    prev = cols;
  }
}

void test_progress_full_at_nominal() {
  TEST_ASSERT_EQUAL_UINT8(kUploadCols, progress_cols(kNominalPages));
}

void test_progress_real_images_never_wrap() {
  // Real images are ~96-140 KB (~380..550 pages); the upload segment must
  // fill near-linearly and never fall back during a normal flash.
  uint8_t prev = 0;
  for (uint32_t pages = 0; pages <= 550; ++pages) {
    uint8_t cols = progress_cols(pages);
    TEST_ASSERT_TRUE(cols >= prev);
    prev = cols;
  }
  TEST_ASSERT_EQUAL_UINT8(15, progress_cols(550));  // 140.8 KB: near segment end
}

void test_progress_never_exceeds_upload_segment() {
  for (uint32_t pages = 0; pages <= kMaxPages; ++pages) {
    TEST_ASSERT_TRUE(progress_cols(pages) <= kUploadCols);
  }
}

void test_progress_wraps_past_nominal() {
  // Oversize images fall back to indeterminate wrap-and-refill WITHIN the
  // upload segment (612 pages -> filled 17 -> wraps to 1).
  TEST_ASSERT_EQUAL_UINT8(kUploadCols, progress_cols(605));  // still in segment
  TEST_ASSERT_EQUAL_UINT8(1, progress_cols(612));
  TEST_ASSERT_EQUAL_UINT8(0, progress_cols(2 * kNominalPages));
}

// --- commit_progress_cols ----------------------------------------------------

void test_segment_layout() {
  TEST_ASSERT_TRUE(0 < kUploadCols);
  TEST_ASSERT_TRUE(kUploadCols < kVerifyEntryCols);
  TEST_ASSERT_TRUE(kVerifyEntryCols <= PANEL_SIZE);
}

void test_commit_progress_endpoints() {
  TEST_ASSERT_EQUAL_UINT8(kVerifyEntryCols, commit_progress_cols(0, 130048));
  TEST_ASSERT_EQUAL_UINT8(PANEL_SIZE, commit_progress_cols(130048, 130048));
}

void test_commit_progress_monotonic_chunks() {
  // Sweep in the real 4096-byte staging chunks over totals that do not divide
  // evenly by the 3-column commit segment: nondecreasing, stays in
  // [kVerifyEntryCols, PANEL_SIZE], hits PANEL_SIZE exactly at written==total.
  const uint32_t totals[] = {130048, 100000, 98304};
  for (uint32_t total : totals) {
    uint8_t prev = kVerifyEntryCols;
    for (uint32_t written = 0; written < total;) {
      uint32_t chunk = (total - written < 4096) ? (total - written) : 4096;
      written += chunk;
      uint8_t cols = commit_progress_cols(written, total);
      TEST_ASSERT_TRUE(cols >= prev);
      TEST_ASSERT_TRUE(cols >= kVerifyEntryCols);
      TEST_ASSERT_TRUE(cols <= PANEL_SIZE);
      if (written == total) TEST_ASSERT_EQUAL_UINT8(PANEL_SIZE, cols);
      if (written < total) TEST_ASSERT_TRUE(cols < PANEL_SIZE);
      prev = cols;
    }
  }
}

void test_commit_progress_degenerate() {
  TEST_ASSERT_EQUAL_UINT8(PANEL_SIZE, commit_progress_cols(0, 0));
  TEST_ASSERT_EQUAL_UINT8(PANEL_SIZE, commit_progress_cols(5000, 4096));  // clamps
  // Largest legal image: no uint32 overflow in the segment math.
  TEST_ASSERT_EQUAL_UINT8(PANEL_SIZE - 1, commit_progress_cols(kStageMax - 1, kStageMax));
}

// --- write_page_in_bounds ----------------------------------------------------

void test_write_page_bounds() {
  TEST_ASSERT_TRUE(write_page_in_bounds(0));
  TEST_ASSERT_TRUE(write_page_in_bounds(kMaxPages - 1));
  TEST_ASSERT_FALSE(write_page_in_bounds(kMaxPages));
}

void test_write_page_rejects_wrapping_index() {
  // 0xFFFFFF is the largest 24-bit index the wire format can carry;
  // 0xFFFFFF * 256 wraps uint32, so the old offset-based check passed it.
  TEST_ASSERT_FALSE(write_page_in_bounds(0xFFFFFFu));
  // Smallest index whose byte offset wraps uint32.
  TEST_ASSERT_FALSE(write_page_in_bounds(0x1000000u));
}

// --- retires_boot_indicator --------------------------------------------------

void test_retire_on_display_commands() {
  const uint8_t content[] = {
      CMD_ID_DISPLAY_GRAY_2,      CMD_ID_DISPLAY_GRAY_2_PERSIST,
      CMD_ID_DISPLAY_GRAY_2_TRIGGERED, CMD_ID_DISPLAY_GRAY_2_GATED,
      CMD_ID_DISPLAY_GRAY_16,     CMD_ID_DISPLAY_GRAY_16_PERSIST,
      CMD_ID_DISPLAY_GRAY_16_TRIGGERED, CMD_ID_DISPLAY_GRAY_16_GATED,
      CMD_ID_DISPLAY_PSRAM,       CMD_ID_DISPLAY_PSRAM_PERSIST,
      CMD_ID_DISPLAY_PSRAM_TRIGGERED, CMD_ID_DISPLAY_PSRAM_GATED,
      CMD_ID_DISPLAY_PSRAM_RANGE,  CMD_ID_DISPLAY_PSRAM_RANGE_PERSIST,
      CMD_ID_DISPLAY_PSRAM_RANGE_TRIGGERED, CMD_ID_DISPLAY_PSRAM_RANGE_GATED,
  };
  for (uint8_t cmd : content) {
    TEST_ASSERT_TRUE_MESSAGE(retires_boot_indicator(cmd),
                             "display command must retire the indicator");
  }
}

void test_no_retire_on_non_content_commands() {
  TEST_ASSERT_FALSE(retires_boot_indicator(CMD_ID_COMMS_CHECK));
  TEST_ASSERT_FALSE(retires_boot_indicator(CMD_ID_ERROR_DISPLAY));
  const uint8_t isp[] = {
      CMD_ID_ISP_ENTER,  CMD_ID_ISP_WRITE_PAGE, CMD_ID_ISP_VERIFY_STAGED,
      CMD_ID_ISP_COMMIT, CMD_ID_ISP_VERIFY_CRC, CMD_ID_ISP_EXIT_REBOOT,
  };
  for (uint8_t cmd : isp) {
    TEST_ASSERT_FALSE_MESSAGE(retires_boot_indicator(cmd),
                              "ISP opcode must not retire the indicator");
  }
}

// --- glyph geometry ----------------------------------------------------------

void assert_glyph_well_formed(const char *const rows[PANEL_SIZE]) {
  for (int r = 0; r < PANEL_SIZE; ++r) {
    TEST_ASSERT_NOT_NULL(rows[r]);
    TEST_ASSERT_EQUAL_size_t(PANEL_SIZE, strlen(rows[r]));
    for (int c = 0; c < PANEL_SIZE; ++c) {
      TEST_ASSERT_TRUE(rows[r][c] == '.' || rows[r][c] == '#');
    }
  }
}

int count_lit(const char *const rows[PANEL_SIZE]) {
  int lit = 0;
  for (int r = 0; r < PANEL_SIZE; ++r)
    for (int c = 0; c < PANEL_SIZE; ++c)
      if (rows[r][c] == '#') ++lit;
  return lit;
}

void assert_glyph_left_right_symmetric(const char *const rows[PANEL_SIZE]) {
  for (int r = 0; r < PANEL_SIZE; ++r)
    for (int c = 0; c < PANEL_SIZE; ++c)
      TEST_ASSERT_EQUAL_CHAR(rows[r][c], rows[r][PANEL_SIZE - 1 - c]);
}

void test_smiley_well_formed() {
  assert_glyph_well_formed(kSmiley);
  assert_glyph_left_right_symmetric(kSmiley);
  TEST_ASSERT_TRUE(count_lit(kSmiley) > 0);
}

void test_sad_smiley_well_formed() {
  assert_glyph_well_formed(kSadSmiley);
  assert_glyph_left_right_symmetric(kSadSmiley);
  TEST_ASSERT_TRUE(count_lit(kSadSmiley) > 0);
}

void test_faces_are_distinct() {
  bool differ = false;
  for (int r = 0; r < PANEL_SIZE && !differ; ++r)
    differ = strcmp(kSmiley[r], kSadSmiley[r]) != 0;
  TEST_ASSERT_TRUE_MESSAGE(differ, "success and failure faces must differ");
}

// --- Indicator hand-over to the scan core ------------------------------------

static uint16_t req(uint8_t gen, uint8_t code) { return Isp::indicator_request(gen, code); }

void test_indicator_waits_then_draws_once() {
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(0, Isp::kIndNone), 0));  // nothing asked
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 3), 1000));           // first seen
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 3), 1000 + Isp::kIndicatorDelayUs - 1));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 3), 1000 + Isp::kIndicatorDelayUs));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 3), 5000));           // drawn once
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 3), 900000));
}

void test_indicator_change_restarts_the_wait() {
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 3), 0));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 4), 500));            // changed while waiting
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 4), 700));            // 200 us after the change
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 4), 500 + Isp::kIndicatorDelayUs));
  // Only the latest request was drawn; 3 never was.
  TEST_ASSERT_EQUAL_UINT16(req(1, 4), s.shown);
}

void test_indicator_new_session_redraws_same_count() {
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 0), 0));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 0), Isp::kIndicatorDelayUs));
  // ISP_ENTER raises the generation and posts nothing: the old request stays.
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 0), 10000));
  // The first bar of the new session (0 columns again) is a new request.
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(2, 0), 20000));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(2, 0), 20000 + Isp::kIndicatorDelayUs));
}

void test_indicator_enter_does_not_cancel_a_waiting_smiley() {
  // Boot smiley posted, a verify-only session starts inside the wait: ENTER
  // only raises the generation, so the request the scan core reads is still
  // the smiley and it is drawn.
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(0, Isp::kIndSmiley), 0));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(0, Isp::kIndSmiley), Isp::kIndicatorDelayUs));
}

void test_indicator_new_session_with_the_reset_never_seen() {
  // The scan core was busy between ISP_ENTER and the first page: it sees the
  // old bar of 0 columns and then the new session's bar of 0 columns, never
  // the "none" in between. The generation makes the second one a new request.
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 0), 0));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 0), Isp::kIndicatorDelayUs));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(2, 0), 50000));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(2, 0), 50000 + Isp::kIndicatorDelayUs));
}

void test_indicator_none_withdraws_a_waiting_request() {
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 7), 0));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(2, Isp::kIndNone), 100));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(2, Isp::kIndNone), 100 + 2 * Isp::kIndicatorDelayUs));
}

void test_indicator_host_frame_during_the_wait_wins() {
  // A bar is waiting; an all-off frame from the host is taken from the queue.
  // The bar must not be drawn over it afterwards.
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 9), 0));
  Isp::indicator_withdraw(s, req(1, 9));                               // host frame taken
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 9), Isp::kIndicatorDelayUs));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 9), 100 * Isp::kIndicatorDelayUs));
  // A later request is drawn as usual.
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 10), 200000));
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 10), 200000 + Isp::kIndicatorDelayUs));
}

void test_indicator_posted_after_the_queue_look_is_kept() {
  // The scan core reads the request (bar of 9), then takes an older host
  // frame from the queue; meanwhile the SPI core posts a bar of 10. Only the
  // request read before the look is withdrawn; the newer one is drawn.
  Isp::IndicatorLatch s;
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 9), 0));
  Isp::indicator_withdraw(s, req(1, 9));                               // snapshot before the look
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 10), 1000));          // posted during the look
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 10), 1000 + Isp::kIndicatorDelayUs));
}

void test_indicator_host_frame_before_the_first_look_wins() {
  // The smiley was posted, then a host frame arrived, and the scan core sees
  // both in the same pass: the host frame is taken, the smiley withdrawn.
  Isp::IndicatorLatch s;
  Isp::indicator_withdraw(s, req(0, Isp::kIndSmiley));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(0, Isp::kIndSmiley), 0));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(0, Isp::kIndSmiley), 10 * Isp::kIndicatorDelayUs));
}

void test_indicator_timer_wrap() {
  Isp::IndicatorLatch s;
  const uint32_t t0 = 0xFFFFFF00u;                                     // 256 us before the wrap
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 5), t0));
  TEST_ASSERT_FALSE(Isp::indicator_due(s, req(1, 5), t0 + 300));       // past the wrap, too early
  TEST_ASSERT_TRUE(Isp::indicator_due(s, req(1, 5), t0 + Isp::kIndicatorDelayUs));
}

void test_indicator_codes() {
  TEST_ASSERT_TRUE(Isp::kIndSmiley > PANEL_SIZE);
  TEST_ASSERT_TRUE(Isp::kIndSad > PANEL_SIZE);
  TEST_ASSERT_TRUE(Isp::kIndNone > PANEL_SIZE);
  TEST_ASSERT_TRUE(Isp::kIndSmiley != Isp::kIndSad);
  TEST_ASSERT_TRUE(Isp::kIndSad != Isp::kIndNone);
  TEST_ASSERT_TRUE(Isp::kIndSmiley != Isp::kIndNone);
  TEST_ASSERT_EQUAL_UINT8(17, Isp::indicator_code(req(200, 17)));
  TEST_ASSERT_TRUE(req(1, 0) != req(2, 0));
  // The latch starts at the request the firmware starts with.
  Isp::IndicatorLatch s;
  TEST_ASSERT_EQUAL_UINT16(req(0, Isp::kIndNone), s.shown);
}

void test_bar_rows_inside_panel() {
  TEST_ASSERT_TRUE(0 <= kBarRowFirst);
  TEST_ASSERT_TRUE(kBarRowFirst <= kBarRowLast);
  TEST_ASSERT_TRUE(kBarRowLast < PANEL_SIZE);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_progress_empty_is_zero);
  RUN_TEST(test_progress_monotonic_below_nominal);
  RUN_TEST(test_progress_full_at_nominal);
  RUN_TEST(test_progress_real_images_never_wrap);
  RUN_TEST(test_progress_never_exceeds_upload_segment);
  RUN_TEST(test_progress_wraps_past_nominal);
  RUN_TEST(test_segment_layout);
  RUN_TEST(test_commit_progress_endpoints);
  RUN_TEST(test_commit_progress_monotonic_chunks);
  RUN_TEST(test_commit_progress_degenerate);
  RUN_TEST(test_write_page_bounds);
  RUN_TEST(test_write_page_rejects_wrapping_index);
  RUN_TEST(test_retire_on_display_commands);
  RUN_TEST(test_no_retire_on_non_content_commands);
  RUN_TEST(test_smiley_well_formed);
  RUN_TEST(test_sad_smiley_well_formed);
  RUN_TEST(test_faces_are_distinct);
  RUN_TEST(test_bar_rows_inside_panel);
  RUN_TEST(test_indicator_waits_then_draws_once);
  RUN_TEST(test_indicator_change_restarts_the_wait);
  RUN_TEST(test_indicator_new_session_redraws_same_count);
  RUN_TEST(test_indicator_new_session_with_the_reset_never_seen);
  RUN_TEST(test_indicator_none_withdraws_a_waiting_request);
  RUN_TEST(test_indicator_host_frame_during_the_wait_wins);
  RUN_TEST(test_indicator_enter_does_not_cancel_a_waiting_smiley);
  RUN_TEST(test_indicator_posted_after_the_queue_look_is_kept);
  RUN_TEST(test_indicator_host_frame_before_the_first_look_wins);
  RUN_TEST(test_indicator_timer_wrap);
  RUN_TEST(test_indicator_codes);
  return UNITY_END();
}
