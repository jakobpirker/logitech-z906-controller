#pragma once

// Port for the core backed by the FakeAmp and a fake clock.

#include <cstdint>
#include <string>
#include <vector>

#include "../lib/logitech_z906/src/logitech_z906_port.hpp"
#include "fake_amp.hpp"

class FakePort : public z906lib::Port {
 public:
  FakeClock clock;
  FakeAmp amp{clock};

  std::vector<bool> pin_events;
  std::vector<std::string> logs;
  bool trace_on = false;
  struct Trace {
    z906lib::TraceDir dir;
    std::vector<uint8_t> bytes;
  };
  std::vector<Trace> traces;
  bool one_byte_per_ms = false;  // deliver the response byte by byte, one per clock tick
  int yields = 0;

  void write(const uint8_t *data, size_t len) override { amp.host_write(data, len); }
  bool read_byte(uint8_t &out) override {
    if (one_byte_per_ms) {
      if (have_read_ && last_read_ == clock.now)
        return false;
    }
    if (!amp.host_read(out))
      return false;
    have_read_ = true;
    last_read_ = clock.now;
    return true;
  }
  uint32_t now_ms() override { return clock.now; }
  void set_power_pin(bool on) override {
    pin_events.push_back(on);
    amp.set_pin(on);
  }
  bool tracing() override { return trace_on; }
  void trace(z906lib::TraceDir dir, const uint8_t *data, size_t len) override {
    traces.push_back({dir, std::vector<uint8_t>(data, data + len)});
  }
  void log(z906lib::LogLevel, const char *msg) override { logs.push_back(msg); }
  void yield() override {
    yields++;
    clock.now += 1;  // time passes while a blocking caller waits
  }

 private:
  bool have_read_ = false;
  uint32_t last_read_ = 0;
};
