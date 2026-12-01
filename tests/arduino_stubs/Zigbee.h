#pragma once
// Host stub, just the calls of the example sketch (not the real API surface).
#include <cstdint>
class ZigbeeDimmableLight {
 public:
  explicit ZigbeeDimmableLight(uint8_t) {}
  void setManufacturerAndModel(const char *, const char *) {}
  void onLightChange(void (*)(bool, uint8_t)) {}
  void onIdentify(void (*)(uint16_t)) {}
  void setLightLevel(uint8_t) {}
  void setLightState(bool) {}
};
class ZigbeeClass {
 public:
  void addEndpoint(ZigbeeDimmableLight *) {}
  bool begin() { return true; }
};
inline ZigbeeClass Zigbee;
