#include "pattern.h"

Pattern::Pattern() {}

GrayLevel Pattern::gray_level() {
    return gray_level_;
}

uint8_t &Pattern::at(size_t i, size_t j) {
    return matrix_(i,j);
}

void Pattern::set_gray_level(GrayLevel gray_level) {
    gray_level_ = gray_level;
}


uint8_t Pattern::range() {
    return range_;
}


void Pattern::set_range(uint8_t range) {
    range_ = range;
}


DisplayMode Pattern::mode() {
    return mode_;
}


void Pattern::set_mode(DisplayMode mode) {
    mode_ = mode;
}


void Pattern::set_static_led(uint8_t row, uint8_t col, uint16_t hold_ms, uint32_t token) {
    mode_ = DisplayMode::Static;
    gray_level_ = GrayLevel::Gray_2;
    range_ = 0;
    matrix_.setZero();
    static_row_ = row;
    static_col_ = col;
    static_hold_ms_ = hold_ms;
    static_token_ = token;
}


PixelMatrix &Pattern::matrix() {
    return matrix_;
}


bool Pattern::any_lit() const {
    return matrix_.any();
}


