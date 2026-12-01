#pragma once
// Host stub of ESPHome's binary sensor.
#include <vector>

#define LOG_BINARY_SENSOR(prefix, type, obj) (void) TAG

namespace esphome {
namespace binary_sensor {
class BinarySensor {
 public:
  virtual ~BinarySensor() = default;
  void publish_state(bool value) {
    state = value;
    has_state = true;
    published.push_back(value);
  }
  bool state = false;
  bool has_state = false;
  std::vector<bool> published;
};
}  // namespace binary_sensor
}  // namespace esphome
