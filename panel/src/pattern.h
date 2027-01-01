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

        // Range: the last byte of a display command. Range r lights every
        // pixel at nominally 1 / 2^r of range 0 (0 = full ... 6 = 1/64, the
        // high ranges coarse: scan_logic.h); any other
        // value is dark (scan_logic.h).
        uint8_t range();
        void set_range(uint8_t range);

        DisplayMode mode();
        void set_mode(DisplayMode mode);

        PixelMatrix &matrix();

        // True if any pixel is not 0 (an all-off frame has none).
        bool any_lit() const;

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
        uint8_t range_ = 0;
        DisplayMode mode_ = DisplayMode::Oneshot;  // default; messenger overrides for Persistent (cmd 0x11 / 0x31)
        uint8_t  static_row_ = 0;
        uint8_t  static_col_ = 0;
        uint16_t static_hold_ms_ = 0;
        uint32_t static_token_ = 0;
};

#endif
