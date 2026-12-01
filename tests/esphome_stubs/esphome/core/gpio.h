#pragma once
// Host stub of ESPHome's GPIOPin.
#define LOG_PIN(prefix, pin)
namespace esphome {
class GPIOPin {
 public:
  virtual ~GPIOPin() = default;
  virtual void setup() = 0;
  virtual void digital_write(bool value) = 0;
};
}  // namespace esphome
