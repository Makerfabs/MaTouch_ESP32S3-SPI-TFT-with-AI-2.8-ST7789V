#pragma once
#include <stdint.h>
#include <sdkconfig.h>
#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "This firmware supports only the MaTouch ESP32-S3 2.8-inch board."
#endif
namespace matouchboard {
enum Variant : uint8_t { MaTouch = 3 };
inline bool valid(uint8_t value) { return value == MaTouch; }
inline const char* name(uint8_t = MaTouch) { return "MaTouch ESP32-S3 2.8-inch"; }
inline const char* id(uint8_t = MaTouch) { return "matouch-esp32s3-st7789v"; }
inline int mclkPin(uint8_t, int) { return -1; }
inline int clockPin(uint8_t, int) { return 42; }
inline int lrclkPin(uint8_t, int) { return 2; }
inline int dataPin(uint8_t, int) { return 41; }
}
