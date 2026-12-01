#pragma once
// Host stub: the test drives the clock.
#include <cstdint>
namespace esphome {
inline uint32_t &stub_clock() {
  static uint32_t now = 0;
  return now;
}
inline uint32_t millis() { return stub_clock(); }
}  // namespace esphome
