#pragma once
// Host stub of ESPHome's sensor.
#include <vector>

#define LOG_SENSOR(prefix, type, obj) (void) TAG

namespace esphome {
namespace sensor {
class Sensor {
 public:
  virtual ~Sensor() = default;
  void publish_state(float value) {
    state = value;
    has_state = true;
    published.push_back(value);
  }
  float state = 0.0f;
  bool has_state = false;
  std::vector<float> published;
};
}  // namespace sensor
}  // namespace esphome
