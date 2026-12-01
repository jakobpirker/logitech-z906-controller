// Compile-only check of the framework independent headers under the flags of a
// typical embedded build: C++17, no exceptions, no RTTI, pedantic.
// (Not meant to be run, see tests/run_tests.sh.)

#include "../lib/logitech_z906/src/logitech_z906_blocking.hpp"
#include "../lib/logitech_z906/src/logitech_z906_codec.hpp"
#include "../lib/logitech_z906/src/logitech_z906_core.hpp"
#include "../lib/logitech_z906/src/logitech_z906_port.hpp"
#include "../lib/logitech_z906/src/logitech_z906_protocol.hpp"

namespace {
class NullPort : public z906lib::Port {
 public:
  void write(const uint8_t *, size_t) override {}
  bool read_byte(uint8_t &) override { return false; }
  uint32_t now_ms() override { return 0; }
  void set_power_pin(bool) override {}
};
}  // namespace

int z906_header_check() {
  NullPort port;
  z906lib::BlockingClient client(port);
  client.begin();
  z906lib::Controller ctl(port);
  ctl.begin();
  ctl.loop();
  return ctl.busy() ? 1 : 0;
}
