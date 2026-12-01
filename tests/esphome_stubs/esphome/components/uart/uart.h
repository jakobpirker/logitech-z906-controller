#pragma once
// Host stub of ESPHome's UART, backed by the FakeAmp. It mimics the behaviour
// that bit us on real hardware: UARTDevice::read_byte() on an empty buffer is an
// ERROR (ESPHome logs "Reading from UART timed out" and waits for its rx timeout).
#include <cstddef>
#include <cstdint>

#include "../../../../fake_amp.hpp"

namespace esphome {
namespace uart {

class UARTComponent {
 public:
  explicit UARTComponent(FakeAmp &amp) : amp_(amp) {}
  FakeAmp &amp_;
  int read_errors = 0;  // read_byte() calls without data
  size_t available() { return amp_.available(); }
  void write_array(const uint8_t *data, size_t len) { amp_.host_write(data, len); }
  bool read_byte(uint8_t *data) {
    if (!amp_.host_read(*data)) {
      read_errors++;
      return false;
    }
    return true;
  }
};

class UARTDevice {
 public:
  void set_uart_parent(UARTComponent *parent) { parent_ = parent; }
  void write_array(const uint8_t *data, size_t len) { parent_->write_array(data, len); }
  bool read_byte(uint8_t *data) { return parent_->read_byte(data); }
  size_t available() { return parent_->available(); }

 protected:
  UARTComponent *parent_{nullptr};
};

}  // namespace uart
}  // namespace esphome
