#pragma once
#include <stdint.h>

// One source for the API preview and the values applied by firmware.
namespace micprofiles {
struct Settings {
    uint32_t rate;
    float gain;
    uint16_t buffer;
    uint8_t shift;
    bool highpass;
    uint16_t cutoff;
    uint16_t cpu; // zero: preserve CPU setting
};

inline bool recommended(uint8_t format, Settings& out) {
    if (format != 0) return false; // Board-mounted INMP441, Philips I2S only.
    out = {48000, 1.5f, 512, 12, true, 500, 0};
    return true;
}
} // namespace micprofiles
