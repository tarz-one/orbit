#pragma once
#include <stdint.h>

namespace cst9217 {
constexpr uint8_t address = 0x5a;
constexpr uint8_t ack = 0xab;
using Report = uint8_t[15];

// First contact only. Reject corrupt reports instead of clamping them onto
// the display. The 1.75 panel mirrors both touch axes before LVGL rotation.
inline bool decode(const Report& data, uint16_t& x, uint16_t& y) {
    const unsigned count = data[5] & 0x7f;
    if (data[6] != ack || count == 0 || count > 2 || (data[5] & 0x80) ||
        (data[4] & 0xf0) || (data[0] & 0xf) != 6 || (data[0] >> 4) >= 2)
        return false;
    const unsigned rawX = (data[1] << 4) | (data[3] >> 4);
    const unsigned rawY = (data[2] << 4) | (data[3] & 15);
    if (rawX >= 466 || rawY >= 466) return false;
    x = 465 - rawX;
    y = 465 - rawY;
    return true;
}
}
