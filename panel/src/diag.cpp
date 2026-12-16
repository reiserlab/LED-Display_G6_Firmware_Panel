#include "diag.h"

#include <hardware/adc.h>
#include <pico/time.h>

#include "panel_spi_custom.h"

#ifndef DIAG_TEMP_SAMPLING
#define DIAG_TEMP_SAMPLING 1
#endif
#ifndef DIAG_TEMP_INTERVAL_MS
#define DIAG_TEMP_INTERVAL_MS 100
#endif

#if DIAG_TEMP_SAMPLING && defined(PANEL_REV) && PANEL_REV == 31
// v0.3.1 is the 80-pin RP2354B: the on-die sensor must be ADC channel 8.
// A build configured for the 60-pin part would silently read channel 4.
static_assert(ADC_TEMPERATURE_CHANNEL_NUM == 8,
              "build is not configured for the 80-pin RP2350B ADC mux");
#endif

namespace {

Diag::TempFilter filter_;
uint8_t  sample_us_max_ = 0;
uint32_t last_sample_us_ = 0;
bool     adc_ready_     = false;
bool     new_sample_    = false;   // for the reply tail

uint8_t  resp_buf_[Diag::kReplyLen];
bool     resp_pending_  = false;

// One conversion of the on-die sensor. The sensor stays enabled and the mux
// stays on its channel (nothing else in this firmware uses the ADC), so there
// is no settling delay: just the ~2 us conversion.
void sample_now() {
#if DIAG_TEMP_SAMPLING
  if (!adc_ready_) return;
  uint32_t t0 = time_us_32();
  uint16_t raw = adc_read();
  filter_.add(raw);
  uint32_t dt = time_us_32() - t0;   // ADC read + filter update
  if (dt > 255u) dt = 255u;
  if (dt > sample_us_max_) sample_us_max_ = (uint8_t)dt;
  last_sample_us_ = t0;
  new_sample_ = true;
#endif
}

}  // namespace

namespace Diag {

void init() {
#if DIAG_TEMP_SAMPLING
  adc_init();
  adc_set_temp_sensor_enabled(true);
  // RP2350B (80-pin) puts the sensor on channel 8; the 60-pin part uses 4.
  adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
  adc_ready_ = true;
  last_sample_us_ = time_us_32();
#endif
}

void maybe_sample() {
#if DIAG_TEMP_SAMPLING
  if ((uint32_t)(time_us_32() - last_sample_us_) <
      (uint32_t)DIAG_TEMP_INTERVAL_MS * 1000u) return;
  sample_now();
#endif
}

Snapshot snapshot() {
  Snapshot s;
  if (filter_.samples) {
    s.temp_avg  = raw_to_decidegc(filter_.average());
    s.temp_last = raw_to_decidegc(filter_.last);
  }
  s.samples       = filter_.samples;
  s.sample_us_max = sample_us_max_;
  return s;
}

bool take_new_temperature(int16_t *decidegc) {
  if (!new_sample_) return false;
  new_sample_ = false;
  *decidegc = raw_to_decidegc(filter_.average());
  return true;
}

void reset_sample_timing() { sample_us_max_ = 0; }

void arm_reply(uint64_t msg_count, uint64_t queue_drops, uint64_t errors_shown,
               uint64_t frames_skipped, uint64_t scan_faults) {
  sample_now();   // current even after an idle bus
  Snapshot s = snapshot();
  s.msg_count    = sat32(msg_count);
  s.queue_drops  = sat16(queue_drops);
  s.errors_shown = sat16(errors_shown);
  s.frames_skipped = sat16(frames_skipped);
  s.scan_faults  = sat16(scan_faults);
  pack_reply(s, 0, resp_buf_);
  resp_pending_ = true;
}

bool response_pending() { return resp_pending_; }

void service_pending() {
  panel_spi_drive_response(resp_buf_, sizeof(resp_buf_));
  resp_pending_ = false;
}

}  // namespace Diag
