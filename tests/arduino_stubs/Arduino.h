#pragma once

// Minimal host stub of the Arduino core, just enough for the Z906 library:
// HardwareSerial/Serial, millis(), yield(). The serial port is wired to the
// FakeAmp. millis() advances the fake clock by 1 ms per call, so busy-wait loops
// of the library make (simulated) time pass.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "../fake_amp.hpp"

inline FakeClock g_clock;
inline FakeAmp *g_amp = nullptr;

inline unsigned long millis() { return g_clock.now++; }
inline void delay(unsigned long ms) { g_clock.now += static_cast<uint32_t>(ms); }
inline void yield() {}

constexpr uint32_t SERIAL_8O1 = 0x8000023;

// only what the example sketch uses besides the serial port
constexpr uint8_t HIGH = 1;
constexpr uint8_t LOW = 0;
constexpr uint8_t OUTPUT = 1;
inline void pinMode(uint8_t, uint8_t) {}
inline void digitalWrite(uint8_t, uint8_t) {}
struct EspClass {
  void restart() {}
};
inline EspClass ESP;

class HardwareSerial {
 public:
  void begin(unsigned long baud, uint32_t config = 0) {
    baud_ = baud;
    config_ = config;
    began_ = true;
  }
  void setTimeout(unsigned long t) { timeout_ = t; }
  size_t write(const uint8_t *data, size_t len) {
    g_amp->host_write(data, len);
    return len;
  }
  size_t write(uint8_t b) { return write(&b, 1); }
  int available() { return static_cast<int>(g_amp->available()); }
  int read() {
    uint8_t b;
    return g_amp->host_read(b) ? b : -1;
  }
  size_t readBytes(uint8_t *buf, size_t n) {
    unsigned long start = millis();
    size_t count = 0;
    while (count < n && millis() - start < timeout_) {
      int v = read();
      if (v >= 0)
        buf[count++] = static_cast<uint8_t>(v);
    }
    return count;
  }

  unsigned long baud_ = 0;
  uint32_t config_ = 0;
  bool began_ = false;
  unsigned long timeout_ = 1000;
};

class SerialClass {
 public:
  void begin(unsigned long) {}
  explicit operator bool() const { return true; }
  void print(const char *s) { out += s; }
  void print(int v) { out += std::to_string(v); }
  void println() { out += "\n"; }
  void println(const char *s) {
    out += s;
    out += "\n";
  }
  void println(int v) {
    out += std::to_string(v);
    out += "\n";
  }
  std::string out;
};

inline HardwareSerial Serial1;
inline SerialClass Serial;
