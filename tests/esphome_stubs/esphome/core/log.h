#pragma once
// Host stub of the ESPHome logging macros: collects the formatted lines.
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#define ESPHOME_LOG_LEVEL_VERBOSE 5
#ifndef ESPHOME_LOG_LEVEL
#define ESPHOME_LOG_LEVEL ESPHOME_LOG_LEVEL_VERBOSE  // exercises the trace output
#endif

namespace esphome {
inline std::vector<std::string> &stub_log() {
  static std::vector<std::string> lines;
  return lines;
}
inline void stub_log_line(char level, const char *tag, const char *fmt, ...) {
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  stub_log().push_back(std::string(1, level) + " " + tag + ": " + buf);
}
}  // namespace esphome

#define ESP_LOGE(tag, ...) ::esphome::stub_log_line('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) ::esphome::stub_log_line('W', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) ::esphome::stub_log_line('D', tag, __VA_ARGS__)
#define ESP_LOGV(tag, ...) ::esphome::stub_log_line('V', tag, __VA_ARGS__)
#define ESP_LOGCONFIG(tag, ...) ::esphome::stub_log_line('C', tag, __VA_ARGS__)
