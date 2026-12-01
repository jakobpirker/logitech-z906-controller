#pragma once
// Host stub of ESPHome's switch.
#include <optional>
#include <vector>

#define LOG_SWITCH(prefix, type, obj) (void) TAG

namespace esphome {
namespace switch_ {
class Switch {
 public:
  virtual ~Switch() = default;
  void publish_state(bool value) {
    state = value;
    published.push_back(value);
  }
  void turn_on() { write_state(true); }
  void turn_off() { write_state(false); }

  // state the test wants ESPHome to hand out as the restored one (nothing = no stored state)
  std::optional<bool> restored;
  std::optional<bool> get_initial_state_with_restore_mode() { return restored; }

  bool state = false;
  std::vector<bool> published;

 protected:
  virtual void write_state(bool state) = 0;
};
}  // namespace switch_
}  // namespace esphome
