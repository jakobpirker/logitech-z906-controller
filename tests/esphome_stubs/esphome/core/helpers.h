#pragma once
// Host stub: just what the component needs.
#include <cstdint>

namespace esphome {
inline uint32_t fnv1_hash(const char *str) {
  uint32_t hash = 2166136261UL;
  while (*str) {
    hash *= 16777619UL;
    hash ^= static_cast<uint8_t>(*str++);
  }
  return hash;
}
}  // namespace esphome
