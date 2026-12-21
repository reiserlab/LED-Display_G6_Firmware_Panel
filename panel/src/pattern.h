#ifndef PATTERN_H
#define PATTERN_H
#include <ArduinoEigen.h>
//#include "constants.h"
#include "protocol.h"

using PixelMatrix = Eigen::Matrix<uint8_t, PANEL_SIZE, PANEL_SIZE>; 

class Pattern {

    public:
        Pattern();

        uint8_t &at(size_t i, size_t j);

        GrayLevel gray_level();
        void set_gray_level(GrayLevel gray_level);

        // Brightness modulation: 0..255 = duty cycle scale (0 = strict off,
        // 255 = full brightness). With the fixed-period scan in Display::show()
        // this is literally the per-LED duty cycle factor applied on top of
        // the bit-plane weights. Renamed from "stretch" (issue #52) — see
        // g6_01-panel-protocol.md § Duty Cycle Value.
        uint8_t duty_cycle();
        void set_duty_cycle(uint8_t duty_cycle);

        DisplayMode mode();
        void set_mode(DisplayMode mode);

#if DIM_SCAN_TEST
        // Test build (dim_logic.h): this frame is shown with the dim scan.
        // Set only by the dim display commands; every other source of a
        // Pattern leaves it false.
        bool dim() const { return dim_; }
        void set_dim(bool dim) { dim_ = dim; }
#endif

        PixelMatrix &matrix();

        // DisplayMode::Static only (v3 0x04 debug hold): the one LED to hold
        // on, the longest on-time, and the sender's message count when the
        // command was queued (Display ends the hold when the count moves on).
        void set_static_led(uint8_t row, uint8_t col, uint16_t hold_ms, uint32_t token);
        uint8_t  static_row()     const { return static_row_; }
        uint8_t  static_col()     const { return static_col_; }
        uint16_t static_hold_ms() const { return static_hold_ms_; }
        uint32_t static_token()   const { return static_token_; }

    protected:
        PixelMatrix matrix_ = PixelMatrix::Zero();
        GrayLevel gray_level_ = GrayLevel::Gray_2;
        uint8_t duty_cycle_ = 0;
        DisplayMode mode_ = DisplayMode::Oneshot;  // default; messenger overrides for Persistent (cmd 0x11 / 0x31)
        uint8_t  static_row_ = 0;
        uint8_t  static_col_ = 0;
        uint16_t static_hold_ms_ = 0;
        uint32_t static_token_ = 0;
#if DIM_SCAN_TEST
        bool     dim_ = false;
#endif
};

#endif
