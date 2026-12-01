#pragma once
// Host stub of ESPHome's preferences: a map in memory that survives "restarts" of a component
// inside one test (the test clears it with stub_preferences().clear()).
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace esphome {

inline std::map<uint32_t, std::vector<uint8_t>> &stub_preferences() {
  static std::map<uint32_t, std::vector<uint8_t>> store;
  return store;
}
inline int &stub_preference_saves() {
  static int saves = 0;
  return saves;
}

class ESPPreferenceObject {
 public:
  ESPPreferenceObject() = default;
  explicit ESPPreferenceObject(uint32_t key) : key_(key), valid_(true) {}
  template<typename T> bool save(const T *src) {
    if (!valid_)
      return false;
    auto *bytes = reinterpret_cast<const uint8_t *>(src);
    stub_preferences()[key_].assign(bytes, bytes + sizeof(T));
    stub_preference_saves()++;
    return true;
  }
  template<typename T> bool load(T *dest) {
    auto it = stub_preferences().find(key_);
    if (!valid_ || it == stub_preferences().end() || it->second.size() != sizeof(T))
      return false;
    std::memcpy(dest, it->second.data(), sizeof(T));
    return true;
  }

 private:
  uint32_t key_{0};
  bool valid_{false};
};

class ESPPreferences {
 public:
  template<typename T> ESPPreferenceObject make_preference(uint32_t key, bool = false) {
    return ESPPreferenceObject(key);
  }
};

inline ESPPreferences stub_preferences_manager;
inline ESPPreferences *global_preferences = &stub_preferences_manager;

}  // namespace esphome
