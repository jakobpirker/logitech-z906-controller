// Characterization test of the Arduino API of the library (class LogitechZ906),
// written from the calls the example sketch makes. It runs against a simulated
// amplifier and a host stub of the Arduino core.
//
// It was first run against the ORIGINAL blocking class, and is then run
// unchanged against the new adapter (define Z906_NEW_ADAPTER). Where the new
// behaviour differs on purpose, the check is split with CHECK_LEGACY/CHECK_NEW.
//
// Build: see tests/run_tests.sh

#include <cstdio>
#include <vector>

#include "Arduino.h"
#include "logitech_z906.hpp"

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)
#ifdef Z906_NEW_ADAPTER
#define CHECK_LEGACY(cond, cond_new) CHECK(cond_new)
#else
#define CHECK_LEGACY(cond, cond_new) CHECK(cond)
#endif

struct Rig {
  FakeAmp amp;
  std::vector<bool> pin_events;
  Rig() : amp((g_clock = FakeClock{}, g_clock)) {
    g_amp = &amp;
    Serial1 = HardwareSerial{};
    Serial.out.clear();
  }
  // the same shape as the sketch: LogitechZ906 z906(Serial1, setPowerPin, true)
  void power_cb(bool on) {
    pin_events.push_back(on);
    amp.set_pin(on);
  }
};

static const std::vector<uint8_t> &tx(const Rig &r) { return r.amp.tx_log; }
static int count_byte(const Rig &r, uint8_t b) {
  int n = 0;
  for (uint8_t x : r.amp.tx_log)
    if (x == b)
      n++;
  return n;
}

#define MAKE_Z906(rig) LogitechZ906 z906(Serial1, [&rig](bool on) { rig.power_cb(on); }, true)

static void test_constructor() {
  Rig r;
  MAKE_Z906(r);
  CHECK(Serial1.began_);
  CHECK(Serial1.baud_ == 57600);
  CHECK(Serial1.config_ == SERIAL_8O1);
  CHECK(r.pin_events == std::vector<bool>{false});
  CHECK(tx(r).empty());
  CHECK(!z906.getPowerState());
  CHECK(!z906.getMuteState());
}

static void test_power_on_off() {
  Rig r;
  MAKE_Z906(r);
  CHECK(z906.setPowerState(true));
  CHECK(z906.getPowerState());
  CHECK((tx(r) == std::vector<uint8_t>{0x34, 0x11, 0x39}));  // probe, power on, mute off
  CHECK((r.pin_events == std::vector<bool>{false, true}));
  CHECK(r.amp.standby == 0);

  CHECK(z906.setPowerState(false));
  CHECK(!z906.getPowerState());
  CHECK((std::vector<uint8_t>(tx(r).begin() + 3, tx(r).end()) == std::vector<uint8_t>{0x36, 0x10}));
  CHECK((r.pin_events == std::vector<bool>{false, true, false}));
}

static void test_power_on_silent_amp() {
  Rig r;
  r.amp.silent = true;
  MAKE_Z906(r);
  uint32_t t0 = g_clock.now;
  CHECK(!z906.setPowerState(true));
  CHECK(!z906.getPowerState());
  CHECK((r.pin_events == std::vector<bool>{false, true, false}));
  CHECK(count_byte(r, 0x34) == 2);  // never more than 2 status requests
  CHECK(count_byte(r, 0x11) == 0);
  CHECK(g_clock.now - t0 >= 2000 && g_clock.now - t0 < 2400);
  CHECK(!r.amp.tripped);
}

static void test_status_and_set_status() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);

  StatusResponse status;
  CHECK(z906.getStatus(status));
  CHECK(status.volume_all == 20 && status.volume_rear == 21 && status.volume_center == 22 &&
        status.volume_subwoofer == 23);
  CHECK(status.active_input == 2);
  CHECK(status.mute_state == 0);
  CHECK(status.standby_state == 0);
  // fake amp effects per input 1..AUX: 1, 2, 3, 0, 1, 3
  CHECK(status.input_1_effect == 1 && status.input_2_effect == 2 && status.input_3_effect == 3 &&
        status.input_4_effect == 0 && status.input_5_effect == 1 && status.input_aux_effect == 3);

  status.volume_all = 7;
  CHECK(z906.setStatus(status));
  CHECK(r.amp.volume_all == 7);
  CHECK(r.amp.frames_in.size() == 1);
  CHECK(r.amp.frames_in.back().size() == 24);
  CHECK(FakeAmp::checksum_of(r.amp.frames_in.back()) == r.amp.frames_in.back().back());
  CHECK(r.amp.frames_in.back()[3] == 7);
}

static void test_commands() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  CHECK(z906.sendCommand(Command::SET_INPUT_3));
  CHECK(r.amp.active_input == 2);
  CHECK(z906.sendCommand(Command::SET_INPUT_2));
  CHECK(r.amp.active_input == 1);  // command 0x05, status code 1
  CHECK(z906.sendCommand(Command::SET_EFFECT_41));
  CHECK(r.amp.effects[1] == 2);
  CHECK(z906.sendCommand(Command::VOLUME_ALL_UP));
  CHECK(r.amp.volume_all == 21);

  r.amp.silent = true;
  uint32_t t0 = g_clock.now;
  CHECK(!z906.sendCommand(Command::SET_INPUT_1));
  CHECK(g_clock.now - t0 >= 1000 && g_clock.now - t0 < 1200);
  CHECK(count_byte(r, 0x02) == 1);  // exactly one attempt
}

static void test_failing_get_status() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  r.amp.silent = true;
  StatusResponse status;
  status.volume_all = 99;
  uint32_t t0 = g_clock.now;
  CHECK(!z906.getStatus(status));
  CHECK(g_clock.now - t0 >= 1000 && g_clock.now - t0 < 1200);
  CHECK(status.volume_all == 99);  // out parameter untouched on failure
}

static void test_mute() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  size_t before = tx(r).size();
  CHECK(z906.setMuteState(false));  // already unmuted: no traffic
  CHECK(tx(r).size() == before);
  CHECK(z906.setMuteState(true));
  CHECK(z906.getMuteState());
  CHECK(r.amp.mute == 1);
  CHECK(tx(r).back() == 0x38);
  before = tx(r).size();
  CHECK(z906.setMuteState(true));  // already muted: no traffic
  CHECK(tx(r).size() == before);
  CHECK(z906.setMuteState(false));
  CHECK(!z906.getMuteState());
  CHECK(tx(r).back() == 0x39);
}

static void test_mute_across_power_cycle() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  z906.setMuteState(true);
  z906.setPowerState(false);
  z906.setPowerState(true);  // sends SET_MUTE_OFF
  CHECK(r.amp.mute == 0);
  // the original kept a stale "muted" flag, the new adapter follows the acked SET_MUTE_OFF (documented change)
  CHECK_LEGACY(z906.getMuteState(), !z906.getMuteState());
}

static void test_readouts() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  TemperatureResponse t;
  CHECK(z906.getTemperature(t));
  CHECK(t.temperature_1 == 30 && t.temperature_2 == 31 && t.temperature_3 == 32);
  CHECK(z906.getInputGain() == 0x010203);
  CHECK(z906.getIdleTime() == 0x000102);
  r.amp.silent = true;
  CHECK(z906.getInputGain() == 0);
  CHECK(z906.getIdleTime() == 0);
  CHECK(!z906.getTemperature(t));
}

static void test_speaker_test() {
  Rig r;
  MAKE_Z906(r);
  z906.setPowerState(true);
  size_t before = tx(r).size();
  CHECK(z906.startSpeakerTest(TestSpeaker::ALL));
  std::vector<uint8_t> sent(tx(r).begin() + before, tx(r).end());
  CHECK(sent.size() == 13);
  CHECK(sent[0] == 0x22);
  CHECK(sent[1] == 0xAA && sent[2] == 0x07 && sent[3] == 0x08 && sent[4] == 0x01 && sent[5] == 0xFF);
  CHECK(sent[10] == 0x09 && sent[11] == 0x2B);
  CHECK(r.amp.last_test_speaker == 0xFF);
  CHECK(FakeAmp::checksum_of(r.amp.frames_in.back()) == r.amp.frames_in.back().back());

  before = tx(r).size();
  CHECK(z906.stopSpeakerTest());
  CHECK(tx(r)[before] == 0x33);
  CHECK(r.amp.last_test_speaker == 0x00);
  CHECK(r.amp.speaker_test_stopped == 1);

  // no start command echo -> no selection frame
  r.amp.silent = true;
  size_t frames = r.amp.frames_in.size();
  CHECK(!z906.startSpeakerTest(TestSpeaker::ALL));
  CHECK(r.amp.frames_in.size() == frames);
}

static void test_print_serial_output() {
  Rig r;
  MAKE_Z906(r);  // print_serial_communication = true
  z906.setPowerState(true);
  Serial.out.clear();
  StatusResponse status;
  CHECK(z906.getStatus(status));
  CHECK(Serial.out.find("Sending:   0x34, \n") != std::string::npos);
  CHECK(Serial.out.find("Receiving: 0xAA, 0x0A, 0x14, ") != std::string::npos);
}

static void test_global_names_like_the_sketch() {
  // the sketch uses these names unqualified and has a global variable called z906
  Rig r;
  MAKE_Z906(r);
  StatusResponse status;
  status.digital_signal_status = static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_51);
  Command c = Command::SET_EFFECT_DISABLED;
  TestSpeaker s = TestSpeaker::NONE;
  CHECK(status.digital_signal_status == 0x01);
  CHECK(static_cast<uint8_t>(c) == 0x35);
  CHECK(static_cast<uint8_t>(s) == 0x00);
}

int main() {
  test_constructor();
  test_power_on_off();
  test_power_on_silent_amp();
  test_status_and_set_status();
  test_commands();
  test_failing_get_status();
  test_mute();
  test_mute_across_power_cycle();
  test_readouts();
  test_speaker_test();
  test_print_serial_output();
  test_global_names_like_the_sketch();
  if (failures == 0)
    std::printf("arduino api: all tests passed\n");
  return failures == 0 ? 0 : 1;
}
