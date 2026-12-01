#pragma once
// Host stub of ESPHome's text sensor.
#include <string>
#include <vector>

#define LOG_TEXT_SENSOR(prefix, type, obj) (void) TAG

namespace esphome {
namespace text_sensor {
class TextSensor {
 public:
  virtual ~TextSensor() = default;
  void publish_state(const std::string &value) {
    state = value;
    has_state = true;
    published.push_back(value);
  }
  std::string state;
  bool has_state = false;
  std::vector<std::string> published;
};
}  // namespace text_sensor
}  // namespace esphome
