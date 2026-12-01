#pragma once
// Host stub of ESPHome's select: a fixed list of options, publish_state() records what is shown.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#define LOG_SELECT(prefix, type, obj) (void) TAG

namespace esphome {
namespace select {
class Select {
 public:
  virtual ~Select() = default;
  std::vector<std::string> options;
  std::string state;
  bool has_state = false;
  std::vector<std::string> published;

  std::optional<size_t> index_of(const std::string &option) const {
    for (size_t i = 0; i < options.size(); i++)
      if (options[i] == option)
        return i;
    return std::nullopt;
  }
  void publish_state(const std::string &value) {
    state = value;
    has_state = true;
    published.push_back(value);
  }
  void set(const std::string &value) { control(value); }  // stands in for a command from Home Assistant

 protected:
  virtual void control(const std::string &value) = 0;
};
}  // namespace select
}  // namespace esphome
