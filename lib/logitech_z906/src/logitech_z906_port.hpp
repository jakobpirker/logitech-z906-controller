#pragma once

#include <cstddef>
#include <cstdint>

namespace z906lib {

enum class LogLevel : uint8_t { Debug, Warn, Error };
enum class TraceDir : uint8_t { Tx, Rx };

/// What the core needs from the outside world. Implemented by the adapters
/// (Arduino HardwareSerial, ESPHome UART, test doubles).
class Port {
 public:
  virtual ~Port() = default;

  /// Writes bytes to the amplifier.
  virtual void write(const uint8_t *data, size_t len) = 0;
  /// Reads one byte if available, returns false otherwise. Must not block and must not
  /// report an error when nothing is available: the core calls it on every loop().
  virtual bool read_byte(uint8_t &out) = 0;
  /// Monotonic millisecond clock (wraps after ~49 days, the core handles that).
  virtual uint32_t now_ms() = 0;
  /// Switches the power line of the amplifier's control side.
  virtual void set_power_pin(bool on) = 0;

  // ---- optional hooks ------------------------------------------------------
  /// If true, trace() is called for every transmitted frame and once per
  /// transaction with the received bytes.
  virtual bool tracing() { return false; }
  virtual void trace(TraceDir, const uint8_t *, size_t) {}
  /// Static strings only.
  virtual void log(LogLevel, const char *) {}
  /// Called while a blocking facade waits for the core.
  virtual void yield() {}
};

}  // namespace z906lib
