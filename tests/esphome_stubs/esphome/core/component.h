#pragma once
// Host stub of the ESPHome core, just enough to compile components/logitech_z906/logitech_z906.cpp.
#include <cstdint>

#define YESNO(b) ((b) ? "YES" : "NO")
#define LOG_UPDATE_INTERVAL(c)

namespace esphome {
namespace setup_priority {
constexpr float DATA = 600.0f;
}
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0.0f; }
};
class PollingComponent : public Component {
 public:
  virtual void update() = 0;
};
}  // namespace esphome
