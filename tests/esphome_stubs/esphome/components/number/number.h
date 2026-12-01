#pragma once
// Host stub of ESPHome's number.
#include <vector>

#define LOG_NUMBER(prefix, type, obj) (void) TAG

namespace esphome {
namespace number {
class Number {
 public:
  virtual ~Number() = default;
  void publish_state(float value) {
    state = value;
    published.push_back(value);
  }
  void set(float value) { control(value); }  // stands in for a command from Home Assistant

  float state = -1.0f;
  std::vector<float> published;

 protected:
  virtual void control(float value) = 0;
};
}  // namespace number
}  // namespace esphome
