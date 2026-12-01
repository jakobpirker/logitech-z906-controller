// Tests of the framework independent blocking facade (BlockingClient).

#include <cstdio>
#include <vector>

#include "../lib/logitech_z906/src/logitech_z906_blocking.hpp"
#include "fake_port.hpp"

using namespace z906lib;

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)

using Bytes = std::vector<uint8_t>;

struct Rig {
  FakePort port;
  BlockingClient client;
  Rig() : client(port) { client.begin(); }
};

static void test_get_status() {
  Rig r;
  r.port.amp.pin = true;
  StatusResponse s;
  CHECK(r.client.getStatus(s));
  CHECK(s.volume_all == 20 && s.active_input == 2);
  CHECK((r.port.amp.tx_log == Bytes{0x34}));
}

static void test_failure_leaves_out_parameters_untouched_and_takes_the_timeout() {
  Rig r;
  r.port.amp.silent = true;
  StatusResponse s;
  s.volume_all = 99;
  TemperatureResponse t;
  t.temperature_1 = 99;
  uint32_t t0 = r.port.clock.now;
  CHECK(!r.client.getStatus(s));
  uint32_t elapsed = r.port.clock.now - t0;
  CHECK(elapsed >= 1000 && elapsed < 1010);  // does not hang, takes the response timeout
  CHECK(s.volume_all == 99);
  CHECK(!r.client.getTemperature(t));
  CHECK(t.temperature_1 == 99);
  CHECK(r.client.getInputGain() == 0);
  CHECK(r.client.getIdleTime() == 0);
  CHECK(r.port.yields > 0);  // the port is given the chance to yield while waiting
}

static void test_readouts() {
  Rig r;
  r.port.amp.pin = true;
  TemperatureResponse t;
  CHECK(r.client.getTemperature(t));
  CHECK(t.temperature_1 == 30 && t.temperature_2 == 31 && t.temperature_3 == 32);
  CHECK(r.client.getInputGain() == 0x010203);
  CHECK(r.client.getIdleTime() == 0x000102);
}

static void test_power_state() {
  Rig r;
  CHECK(!r.client.getPowerState());
  CHECK(r.client.setPowerState(true));
  CHECK(r.client.getPowerState());
  CHECK((r.port.amp.tx_log == Bytes{0x34, 0x11, 0x39}));
  CHECK((r.port.pin_events == std::vector<bool>{false, true}));

  CHECK(r.client.setPowerState(false));  // true even if the amplifier does not answer
  CHECK(!r.client.getPowerState());
  CHECK((r.port.pin_events == std::vector<bool>{false, true, false}));
}

static void test_power_on_silent() {
  Rig r;
  r.port.amp.silent = true;
  CHECK(!r.client.setPowerState(true));
  CHECK(!r.client.getPowerState());
  CHECK((r.port.amp.tx_log == Bytes{0x34, 0x34}));
  CHECK((r.port.pin_events == std::vector<bool>{false, true, false}));
}

static void test_set_power_state_false_always_runs_the_sequence() {
  Rig r;
  CHECK(r.client.setPowerState(false));  // never powered on, the amplifier is silent
  CHECK((r.port.amp.tx_log == Bytes{0x36, 0x10}));
}

static void test_mute() {
  Rig r;
  r.client.setPowerState(true);
  size_t before = r.port.amp.tx_log.size();
  CHECK(r.client.setMuteState(false));  // unchanged: no traffic
  CHECK(r.port.amp.tx_log.size() == before);
  CHECK(r.client.setMuteState(true));
  CHECK(r.client.getMuteState());
  CHECK(r.port.amp.tx_log.back() == 0x38);
  before = r.port.amp.tx_log.size();
  CHECK(r.client.setMuteState(true));
  CHECK(r.port.amp.tx_log.size() == before);
  CHECK(r.client.setMuteState(false));
  CHECK(!r.client.getMuteState());
}

static void test_set_status_and_commands() {
  Rig r;
  r.client.setPowerState(true);
  StatusResponse s;
  CHECK(r.client.getStatus(s));
  s.volume_all = 5;
  CHECK(r.client.setStatus(s));
  CHECK(r.port.amp.volume_all == 5);
  CHECK(r.client.sendCommand(Command::SET_INPUT_5));
  CHECK(r.port.amp.active_input == 4);
  r.port.amp.silent = true;
  CHECK(!r.client.sendCommand(Command::SET_INPUT_1));
}

static void test_speaker_test() {
  Rig r;
  r.port.amp.pin = true;
  CHECK(r.client.startSpeakerTest(TestSpeaker::ALL));
  CHECK(r.port.amp.last_test_speaker == 0xFF);
  CHECK(r.client.stopSpeakerTest());
  CHECK(r.port.amp.last_test_speaker == 0x00);
}

int main() {
  test_get_status();
  test_failure_leaves_out_parameters_untouched_and_takes_the_timeout();
  test_readouts();
  test_power_state();
  test_power_on_silent();
  test_set_power_state_false_always_runs_the_sequence();
  test_mute();
  test_set_status_and_commands();
  test_speaker_test();
  if (failures == 0)
    std::printf("blocking: all tests passed\n");
  return failures == 0 ? 0 : 1;
}
