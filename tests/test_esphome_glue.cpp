// Tests the REAL ESPHome glue (components/logitech_z906/logitech_z906.cpp) on the
// host, with stubs for the ESPHome core and a UART that behaves like ESPHome's:
// reading a byte when none is available is an error (and blocks on hardware).

#include <algorithm>
#include <cstdio>
#include <vector>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "logitech_z906.h"
#include "z906_binary_sensor.h"
#include "z906_number.h"
#include "z906_select.h"
#include "z906_sensor.h"
#include "z906_switch.h"
#include "z906_text_sensor.h"

using namespace esphome;

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)

class FakePin : public GPIOPin {
 public:
  FakeAmp *amp = nullptr;
  std::vector<bool> events;
  void setup() override {}
  void digital_write(bool value) override {
    events.push_back(value);
    amp->set_pin(value);
  }
};

struct Rig {
  FakeClock clock;
  FakeAmp amp{clock};
  uart::UARTComponent uart{amp};
  FakePin pin;
  logitech_z906::LogitechZ906Component comp;
  int state_changes = 0;

  // fresh_flash = false keeps what an earlier Rig stored: a restart of the ESP
  explicit Rig(bool fresh_flash = true) {
    pin.amp = &amp;
    stub_clock() = 0;
    stub_log().clear();
    if (fresh_flash)
      stub_preferences().clear();
    comp.set_uart_parent(&uart);
    comp.set_power_pin(&pin);
    comp.add_on_state_callback([this]() { state_changes++; });
    comp.setup();
  }
  // runs the component like ESPHome's main loop, update() every 2 s
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      clock.now = stub_clock();
      if (stub_clock() % 2000 == 0)
        comp.update();
      comp.loop();
      stub_clock()++;
    }
  }
  bool logged(const char *needle) const {
    for (const auto &line : stub_log())
      if (line.find(needle) != std::string::npos)
        return true;
    return false;
  }
};

static void test_idle_never_reads_without_data() {
  Rig r;
  CHECK((r.pin.events == std::vector<bool>{false}));  // setup() switches the power line off
  r.run(10000);
  CHECK(r.uart.read_errors == 0);
  CHECK(!r.comp.is_on());
}

static void test_power_on_and_polling() {
  Rig r;
  r.comp.set_power(true);
  r.run(4000);
  CHECK(r.uart.read_errors == 0);  // the regression: never read from an empty UART
  CHECK(r.comp.is_on());
  CHECK((r.pin.events == std::vector<bool>{false, true}));
  CHECK(r.state_changes >= 1);
  CHECK(r.logged("TX: 34"));  // tracing at verbose level
  // the ESPHome defaults: after power-on the stored effect of the active input is sent again. The fake
  // amplifier's active input 3 is digital with a 2.0 signal, where effects are mandatory, so the stored
  // "none" becomes 4.1 (command 15): probe, power on, mute off, refresh, effect
  const std::vector<uint8_t> power_on_sequence = {0x34, 0x11, 0x39, 0x34, 0x15};
  CHECK(std::search(r.amp.tx_log.begin(), r.amp.tx_log.end(), power_on_sequence.begin(), power_on_sequence.end()) ==
        r.amp.tx_log.begin());
  CHECK(r.logged("RX: AA 0A"));

  r.amp.volume_all = 33;  // changed with the remote, picked up by the 2 s poll
  r.run(2500);
  CHECK(r.uart.read_errors == 0);
  CHECK(r.comp.get_volume_raw() == 33);
}

static void test_no_answer_switches_the_pin_off() {
  Rig r;
  r.amp.silent = true;
  r.comp.set_power(true);
  r.run(6000);
  CHECK(r.uart.read_errors == 0);
  CHECK((r.pin.events == std::vector<bool>{false, true, false}));
  CHECK(!r.comp.is_on());
  CHECK(r.logged("no answer after power-on"));
  size_t status_requests = 0;
  for (uint8_t b : r.amp.tx_log)
    if (b == 0x34)
      status_requests++;
  CHECK(status_requests == 2);  // never more than two probes
}

static void test_controls() {
  Rig r;
  r.comp.set_power(true);
  r.run(4000);
  r.comp.set_volume_raw(30);  // not a command byte, so the byte counts below are unambiguous
  r.comp.select_input(4);  // input 5
  r.comp.set_muted(true);
  r.run(3000);
  CHECK(r.uart.read_errors == 0);
  CHECK(r.amp.volume_all == 30);
  CHECK(r.amp.active_input == 4);
  // the ESPHome defaults re-apply the stored effect of the new input (input 5 has 2.1, command 16)
  const std::vector<uint8_t> expected = {0x06, 0x36, 0x34, 0x16};  // input 5, save, refresh, effect 2.1
  CHECK(std::search(r.amp.tx_log.begin(), r.amp.tx_log.end(), expected.begin(), expected.end()) != r.amp.tx_log.end());
  CHECK(r.amp.mute == 1);
  CHECK(r.comp.is_muted());
  CHECK(r.comp.get_active_input() == 4);
  r.comp.set_power(false);
  r.run(3000);
  CHECK(!r.comp.is_on());
  CHECK(r.pin.events.back() == false);
}

static void test_auto_effect_switch() {
  Rig r;
  logitech_z906::Z906AutoEffectSwitch auto_effect;
  auto_effect.set_parent(&r.comp);
  auto_effect.setup();
  CHECK(!auto_effect.state);  // the hub's default, nothing is restored by the switch itself

  // while the amplifier is off the switch cannot be turned on and shows the old state
  auto_effect.turn_on();
  CHECK(!auto_effect.state);
  CHECK(!r.comp.auto_effect_active());

  // input 3 is digital and receives 5.1: with the switch on the effect goes to none
  r.amp.active_input = 2;
  r.amp.digital_status = 0x01;
  r.amp.effects[2] = 2;  // 4.1 stored
  r.amp.effects[3] = 2;  // input 4 as well
  r.comp.set_power(true);
  r.run(6000);
  CHECK(r.uart.read_errors == 0);
  CHECK(!auto_effect.state);
  r.amp.effects[2] = 2;
  r.run(3000);
  CHECK(r.amp.effects[2] == 2);  // off: left alone
  auto_effect.turn_on();
  CHECK(auto_effect.state && r.comp.auto_effect_active());
  r.run(3000);
  CHECK(r.amp.effects[2] == 3);  // none

  // the switch follows the input: input 4 has no value of its own, so it is off there
  r.comp.select_input(3);
  r.run(3000);
  CHECK(!auto_effect.state);
  r.amp.effects[3] = 2;
  r.run(4000);
  CHECK(r.amp.effects[3] == 2);  // left alone
  r.comp.select_input(2);
  r.run(3000);
  CHECK(auto_effect.state);  // and back on input 3 it is on again

  // turning it off again affects only this input
  auto_effect.turn_off();
  CHECK(!auto_effect.state);
  r.comp.select_input(3);
  r.run(3000);
  auto_effect.turn_on();
  r.comp.select_input(2);
  r.run(3000);
  CHECK(!auto_effect.state);  // input 3 was turned off
}

static void test_settings_per_input_are_kept_in_the_flash() {
  stub_preferences().clear();
  int saves_before = stub_preference_saves();
  {
    Rig r;  // fresh flash
    r.comp.set_power(true);
    r.run(5000);
    r.comp.set_volume_raw(14);  // input 3 (the fake amplifier's active input)
    r.run(3000);
    r.amp.volume_all = 14;
    r.run(2500);
    r.comp.select_input(1);
    r.run(3000);
    r.comp.set_volume_raw(31);
    r.run(3000);
    r.run(2500);
    logitech_z906::Z906AutoEffectSwitch sw;
    sw.set_parent(&r.comp);
    sw.setup();
    sw.turn_on();  // input 2
    r.run(500);
  }
  CHECK(stub_preference_saves() > saves_before);  // written when something changed

  // "restart": a new component with the same flash
  Rig again(false);
  const auto &p2 = again.comp.profile_for_test(2);
  const auto &p1 = again.comp.profile_for_test(1);
  CHECK(p2.has_volume && p2.volume == 14);
  CHECK(p1.has_volume && p1.volume == 31);
  CHECK(p1.has_auto_effect && p1.auto_effect);
  CHECK(!p2.has_auto_effect);

  // data that cannot be right is ignored
  CHECK(!stub_preferences().empty());
  if (!stub_preferences().empty())
    stub_preferences().begin()->second[0] ^= 0xFF;  // damages the version
  Rig damaged(false);
  CHECK(!damaged.comp.profile_for_test(2).has_volume);

  // nothing is stored if the feature is off
  stub_preferences().clear();
  int saves = stub_preference_saves();
  {
    Rig r;
    r.comp.set_per_input_settings(false);
    r.comp.setup();
    r.comp.set_power(true);
    r.run(5000);
    r.comp.set_volume_raw(9);
    r.run(6000);
  }
  CHECK(stub_preference_saves() == saves);
}

static void test_effect_select_rejects_what_the_input_does_not_accept() {
  Rig r;
  logitech_z906::Z906EffectSelect effect;
  effect.options = {"3D", "4.1", "2.1", "None"};
  effect.set_parent(&r.comp);
  effect.setup();
  r.amp.active_input = 2;       // input 3: digital
  r.amp.digital_status = 0x00;  // not applicable
  r.amp.effects[2] = 3;
  r.comp.set_power(true);
  r.run(6000);
  CHECK(effect.has_state && effect.state == "None");

  size_t sent = r.amp.tx_log.size();
  size_t shown = effect.published.size();
  effect.set("4.1");  // refused: the effect is disabled
  CHECK(effect.published.size() == shown + 1);  // the real state is published again, so the UI snaps back
  r.run(3000);
  CHECK(r.amp.effects[2] == 3);
  CHECK(effect.state == "None");  // shows what the amplifier really uses
  CHECK(r.logged("not accepted"));
  const std::vector<uint8_t> effect_command = {0x15};
  // nothing but status polls was sent
  for (size_t i = sent; i < r.amp.tx_log.size(); i++)
    CHECK(r.amp.tx_log[i] == 0x34 || r.amp.tx_log[i] == 0x25 || r.amp.tx_log[i] == 0x2F || r.amp.tx_log[i] == 0x31);

  // "unknown": nothing usable arrives (a pause), the effect can be chosen in advance
  r.amp.digital_status = 0x0E;
  r.run(2500);
  effect.set("4.1");
  r.run(3000);
  CHECK(r.amp.effects[2] == 2);
  CHECK(effect.state == "4.1");

  r.amp.digital_status = 0x0C;  // a stereo stream: effects are mandatory
  r.run(2500);
  effect.set("2.1");
  r.run(3000);
  CHECK(r.amp.effects[2] == 1);
  CHECK(effect.state == "2.1");
  shown = effect.published.size();
  effect.set("None");  // refused now
  CHECK(effect.published.size() == shown + 1);
  r.run(3000);
  CHECK(r.amp.effects[2] == 1);
  CHECK(effect.state == "2.1");

  // an analog input accepts everything
  r.comp.select_input(1);
  r.run(3000);
  effect.set("None");
  r.run(3000);
  CHECK(r.amp.effects[1] == 3);
  effect.set("3D");
  r.run(3000);
  CHECK(r.amp.effects[1] == 0);
}

static void test_volume_jump_and_percent() {
  Rig r;
  r.comp.set_max_volume_jump(9);
  logitech_z906::Z906VolumeNumber steps, percent;
  steps.set_parent(&r.comp);
  steps.set_channel(0);
  percent.set_parent(&r.comp);
  percent.set_channel(0);
  percent.set_percent(true);
  steps.setup();
  percent.setup();
  r.comp.set_power(true);
  r.run(5000);
  CHECK(r.uart.read_errors == 0);

  r.amp.volume_all = 10;  // set at the amplifier
  r.run(2500);
  CHECK(steps.state == 10.0f);
  CHECK(percent.state == z906lib::raw_to_percent(10));

  // a jump bigger than the limit, e.g. a controller that sends 100 % after connecting: ignored, nothing is
  // written, and the numbers show the volume the amplifier really has again
  size_t published = percent.published.size();
  percent.set(100);
  r.run(3000);
  CHECK(r.amp.volume_all == 10);
  CHECK(percent.published.size() > published);
  CHECK(percent.state == z906lib::raw_to_percent(10));
  published = steps.published.size();
  steps.set(43);
  r.run(3000);
  CHECK(r.amp.volume_all == 10);
  CHECK(steps.published.size() > published);
  CHECK(steps.state == 10.0f);

  // up to the limit and down is fine
  percent.set(40);  // 17 steps, 7 more
  r.run(3000);
  CHECK(r.amp.volume_all == 17);
  CHECK(percent.state == z906lib::raw_to_percent(17));
  CHECK(steps.state == 17.0f);
  steps.set(26);  // 9 more
  r.run(3000);
  CHECK(r.amp.volume_all == 26);
  steps.set(3);
  r.run(3000);
  CHECK(r.amp.volume_all == 3);

  // 100 % is step 43
  r.amp.volume_all = 40;
  r.run(2500);
  percent.set(100);
  r.run(3000);
  CHECK(r.amp.volume_all == 43);
  CHECK(percent.state == 100.0f);

  // the amplifier is off: the change is not accepted either, the last known volume stays
  r.comp.set_power(false);
  r.run(5000);
  percent.set(10);
  r.run(1000);
  CHECK(percent.state == 100.0f);

  // no limit by default
  Rig q;
  logitech_z906::Z906VolumeNumber full;
  full.set_parent(&q.comp);
  full.set_percent(true);
  full.setup();
  q.comp.set_power(true);
  q.run(5000);
  full.set(100);
  q.run(3000);
  CHECK(q.amp.volume_all == 43);
}

static void test_channel_numbers() {
  Rig r;
  logitech_z906::Z906VolumeNumber rear, center, sub;
  rear.set_parent(&r.comp);
  rear.set_channel(1);
  center.set_parent(&r.comp);
  center.set_channel(2);
  sub.set_parent(&r.comp);
  sub.set_channel(3);
  rear.setup();
  center.setup();
  sub.setup();

  rear.set(5);  // ignored while off
  r.run(1000);
  CHECK(r.amp.tx_log.empty());

  r.comp.set_power(true);
  r.run(4000);
  CHECK(rear.state == 21 && center.state == 22 && sub.state == 23);  // as the amplifier reports them
  rear.set(10);
  sub.set(500);  // clamped
  r.run(3000);
  CHECK(r.uart.read_errors == 0);
  CHECK(r.amp.volume_rear == 10 && r.amp.volume_sub == 43);
  CHECK(r.amp.volume_center == 22 && r.amp.volume_all == 20);
  CHECK(rear.state == 10 && sub.state == 43);

  r.amp.volume_center = 4;  // changed with the remote
  r.run(2500);
  CHECK(center.state == 4);
}

static void test_diagnostic_entities() {
  Rig r;
  r.comp.enable_readouts();
  logitech_z906::Z906TemperatureSensor temp1, temp3;
  logitech_z906::Z906IdleTimeSensor idle;
  logitech_z906::Z906InputGainSensor gain;
  logitech_z906::Z906DigitalSignalTextSensor signal;
  logitech_z906::Z906VersionTextSensor version;
  logitech_z906::Z906AutoStandbyBinarySensor standby;
  temp1.set_parent(&r.comp);
  temp1.set_index(0);
  temp3.set_parent(&r.comp);
  temp3.set_index(2);
  idle.set_parent(&r.comp);
  gain.set_parent(&r.comp);
  signal.set_parent(&r.comp);
  version.set_parent(&r.comp);
  standby.set_parent(&r.comp);
  for (auto *e : std::vector<logitech_z906::Z906SensorBase *>{&temp1, &temp3, &idle, &gain})
    e->setup();
  signal.setup();
  version.setup();
  standby.setup();

  // nothing is published while the amplifier is off
  r.run(3000);
  CHECK(!temp1.has_state && !idle.has_state && !signal.has_state && !version.has_state && !standby.has_state);
  CHECK(r.amp.tx_log.empty());

  r.amp.digital_status = 0x01;
  r.amp.auto_standby = 1;
  r.comp.set_power(true);
  r.run(6000);
  CHECK(r.uart.read_errors == 0);
  CHECK(temp1.state == 30 && temp3.state == 32);
  CHECK(idle.state == 0x000102);
  CHECK(gain.state == 0x010203);
  CHECK(signal.state == "5.1");
  CHECK(version.state == "1.2.3");
  CHECK(standby.has_state && !standby.state);  // the amplifier reports 1 = disabled

  r.amp.digital_status = 0x0C;
  r.amp.auto_standby = 0;
  r.run(2500);
  CHECK(signal.state == "2.0");
  CHECK(standby.state);
  r.amp.digital_status = 0x00;
  r.run(2500);
  CHECK(signal.state == "none");
  r.amp.digital_status = 0x0E;
  r.run(2500);
  CHECK(signal.state == "unknown");
  r.amp.digital_status = 0x42;
  r.run(2500);
  CHECK(signal.state == "0x42");
}

static void test_readouts_only_when_used() {
  // without an entity that needs them the temperatures etc. are never requested
  Rig r;
  r.comp.set_power(true);
  r.run(8000);
  CHECK(std::count(r.amp.tx_log.begin(), r.amp.tx_log.end(), 0x25) == 0);
  CHECK(std::count(r.amp.tx_log.begin(), r.amp.tx_log.end(), 0x31) == 0);

  // with one: right after power-on, then every readout_interval
  Rig q;
  q.comp.enable_readouts();
  q.comp.set_readout_interval(10000);
  logitech_z906::Z906TemperatureSensor temp;
  temp.set_parent(&q.comp);
  temp.set_index(0);
  temp.setup();
  q.comp.set_power(true);
  q.run(6000);
  CHECK(std::count(q.amp.tx_log.begin(), q.amp.tx_log.end(), 0x25) == 1);
  q.run(20000);
  const auto n = std::count(q.amp.tx_log.begin(), q.amp.tx_log.end(), 0x25);
  CHECK(n >= 2 && n <= 4);  // about every 10 s, never every 2 s
  CHECK(q.uart.read_errors == 0);

  // after a power cycle the values are read again, and not shown while off
  q.comp.set_power(false);
  q.run(4000);
  q.amp.temps[0] = 55;
  q.comp.set_power(true);
  q.run(6000);
  CHECK(temp.state == 55);
}

static void test_entities() {
  Rig r;
  logitech_z906::Z906PowerSwitch power;
  logitech_z906::Z906MuteSwitch mute;
  logitech_z906::Z906VolumeNumber volume;
  for (auto *e : std::vector<logitech_z906::LogitechZ906Component *>{&r.comp}) {
    power.set_parent(e);
    mute.set_parent(e);
    volume.set_parent(e);
  }
  power.setup();
  mute.setup();
  volume.setup();
  CHECK(!power.state && !mute.state);

  // while the amplifier is off, mute and volume are ignored and the switch stays off
  mute.turn_on();
  volume.set(10);
  r.run(2000);
  CHECK(!mute.state);
  CHECK(r.amp.tx_log.empty());

  // power: the switch turns on once the amplifier really is on
  power.turn_on();
  r.run(4000);
  CHECK(r.uart.read_errors == 0);
  CHECK(power.state);
  CHECK(r.comp.is_on());
  CHECK(volume.state == r.amp.volume_all);  // the number follows the amplifier

  volume.set(22);
  mute.turn_on();
  r.run(3000);
  CHECK(r.amp.volume_all == 22);
  CHECK(volume.state == 22);
  CHECK(r.amp.mute == 1);
  CHECK(mute.state);
  // regression (real hardware): the amplifier's status frame does not follow mute, the switch must
  // stay on over several polls and must never flicker off after being turned on
  r.run(6000);
  CHECK(mute.state);
  size_t first_on = 0;
  while (first_on < mute.published.size() && !mute.published[first_on])
    first_on++;
  for (size_t i = first_on; i < mute.published.size(); i++)
    CHECK(mute.published[i]);
  volume.set(500);  // out of range is clamped to the maximum
  r.run(3000);
  CHECK(r.amp.volume_all == 43);

  mute.turn_off();
  r.amp.volume_all = 5;  // changed with the remote
  r.run(3000);
  CHECK(!mute.state);
  CHECK(volume.state == 5);

  power.turn_off();
  r.run(3000);
  CHECK(!power.state);
  CHECK(r.uart.read_errors == 0);
}

int main() {
  test_idle_never_reads_without_data();
  test_power_on_and_polling();
  test_no_answer_switches_the_pin_off();
  test_controls();
  test_entities();
  test_auto_effect_switch();
  test_settings_per_input_are_kept_in_the_flash();
  test_effect_select_rejects_what_the_input_does_not_accept();
  test_volume_jump_and_percent();
  test_channel_numbers();
  test_diagnostic_entities();
  test_readouts_only_when_used();
  if (failures == 0)
    std::printf("esphome glue: all tests passed\n");
  return failures == 0 ? 0 : 1;
}
